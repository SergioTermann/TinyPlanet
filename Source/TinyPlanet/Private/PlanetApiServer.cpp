// The ways into the API from outside the C++ code: the `tp` console command and a small HTTP server that only
// this machine can reach. Both end up in FPlanetApi::Run (PlanetApi.cpp).
//
//   GET  /                         what this is, and where the docs are
//   GET  /api/commands             every command with its parameters
//   GET  /api/docs                 the same as Markdown
//   GET  /api/<cmd>?key=value      run one command, arguments in the query string
//   POST /api/<cmd>   {json}       run one command, arguments as a JSON object
//   POST /api/call    {"cmd":"sit","args":{"target":"沙发"}}
//   POST /api/batch   {"calls":[{"cmd":..,"args":..},...],"stop_on_error":true}
//   POST /api/line    {"line":"sit 沙发"}      a line as typed after `tp` on the console
//   GET  /api/wait?until=walk      holds the reply until the walk (move, landing, activity...) is over
//
// Add ?compact=1 (or the header X-Compact: 1) for JSON without indentation.
//
// The server binds to the loopback address only, and turns away anything a web page on another site could
// send (cross-site requests, foreign Host names), so being in a browser on this machine is not enough.

#include "PlanetApi.h"
#include "PlanetApiCommands.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HttpPath.h"
#include "HttpServerModule.h"
#include "HttpServerRequest.h"
#include "HttpServerResponse.h"
#include "IHttpRouter.h"
#include "Containers/Ticker.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Policies/PrettyJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

DEFINE_LOG_CATEGORY_STATIC(LogPlanetApi, Log, All);

namespace PlanetApiServer
{
	static const int32 DefaultPort = 8765;
	static const TCHAR* IniSection = TEXT("TinyPlanet.Api");

	static TSharedPtr<FJsonObject> ParseObject(const FString& Text)
	{
		TSharedPtr<FJsonObject> Obj;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
		return FJsonSerializer::Deserialize(Reader, Obj) ? Obj : nullptr;
	}

	static TSharedPtr<FJsonValue> ParseValue(const FString& Text)
	{
		TSharedPtr<FJsonValue> Val;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
		return FJsonSerializer::Deserialize(Reader, Val) ? Val : nullptr;
	}

	/** Splits a console line into words; "double quotes" keep spaces together, and {...} / [...] stay whole. */
	static TArray<FString> Tokenize(const FString& Line)
	{
		TArray<FString> Out;
		FString Cur;
		bool bQuote = false, bAny = false;
		int32 Depth = 0;
		for (int32 i = 0; i < Line.Len(); ++i)
		{
			const TCHAR Ch = Line[i];
			if (Depth > 0)
			{
				// inside JSON: keep everything, quotes included
				Cur.AppendChar(Ch);
				if (Ch == TEXT('"')) bQuote = !bQuote;
				else if (bQuote && Ch == TEXT('\\') && i + 1 < Line.Len()) Cur.AppendChar(Line[++i]);
				else if (!bQuote && (Ch == TEXT('{') || Ch == TEXT('['))) ++Depth;
				else if (!bQuote && (Ch == TEXT('}') || Ch == TEXT(']'))) --Depth;
			}
			else if (bQuote)
			{
				if (Ch == TEXT('"')) bQuote = false;
				else Cur.AppendChar(Ch);
			}
			else if (Ch == TEXT('"')) { bQuote = true; bAny = true; }
			else if (Ch == TEXT('{') || Ch == TEXT('['))
			{
				// JSON starts a value: at the start of a word or right after "key="
				if (Cur.IsEmpty() || Cur.EndsWith(TEXT("="))) ++Depth;
				Cur.AppendChar(Ch);
			}
			else if (FChar::IsWhitespace(Ch))
			{
				if (!Cur.IsEmpty() || bAny) Out.Add(Cur);
				Cur.Reset();
				bAny = false;
			}
			else Cur.AppendChar(Ch);
		}
		if (!Cur.IsEmpty() || bAny) Out.Add(Cur);
		return Out;
	}

	/** A value typed on the console: JSON if it looks like JSON, otherwise text (commands convert as needed). */
	static TSharedPtr<FJsonValue> ValueOf(const FString& Text)
	{
		if (Text.StartsWith(TEXT("[")) || Text.StartsWith(TEXT("{")))
		{
			if (const TSharedPtr<FJsonValue> V = ParseValue(Text)) return V;
		}
		return MakeShared<FJsonValueString>(Text);
	}

	/** 18.170000000000002 -> 18.17: numbers the way a person would write them. */
	static void TidyNumbers(TSharedPtr<FJsonValue>& V)
	{
		if (!V.IsValid()) return;
		if (V->Type == EJson::Number && !V->PreferStringRepresentation())
		{
			const double N = V->AsNumber();
			FString Text = TEXT("0");
			if (FMath::IsFinite(N)) Text = (N == FMath::RoundToDouble(N) && FMath::Abs(N) < 1e15) ? FString::Printf(TEXT("%lld"), int64(N)) : FString::Printf(TEXT("%.10g"), N);
			V = MakeShared<FJsonValueNumberString>(Text);
		}
		else if (V->Type == EJson::Object)
		{
			for (TPair<FString, TSharedPtr<FJsonValue>>& KV : V->AsObject()->Values) TidyNumbers(KV.Value);
		}
		else if (V->Type == EJson::Array)
		{
			for (TSharedPtr<FJsonValue>& E : const_cast<TArray<TSharedPtr<FJsonValue>>&>(V->AsArray())) TidyNumbers(E);
		}
	}

	static FString BodyText(const TArray<uint8>& Body)
	{
		const FUTF8ToTCHAR Conv(reinterpret_cast<const ANSICHAR*>(Body.GetData()), Body.Num());
		return FString(Conv.Length(), Conv.Get());
	}

	static const FString* Header(const FHttpServerRequest& Request, const TCHAR* LowerKey)
	{
		const TArray<FString>* Values = Request.Headers.Find(LowerKey);
		return Values && Values->Num() > 0 ? &(*Values)[0] : nullptr;
	}

	/** "127.0.0.1:8765", "localhost", "[::1]:8765" -> is this one of this machine's own names? */
	static bool IsLocalHostName(FString Host)
	{
		Host.TrimStartAndEndInline();
		Host.ToLowerInline();
		if (Host.StartsWith(TEXT("[")))
		{
			int32 End;
			return Host.FindChar(TEXT(']'), End) && Host.Left(End + 1) == TEXT("[::1]");
		}
		int32 Colon;
		if (Host.FindChar(TEXT(':'), Colon)) Host.LeftInline(Colon);
		return Host == TEXT("127.0.0.1") || Host == TEXT("localhost");
	}

	/** Only programs on this machine talking to it directly: not a page from some website, not a tunnel. */
	static bool IsAllowed(const FHttpServerRequest& Request, FString& Why)
	{
		if (const FString* Host = Header(Request, TEXT("host")))
		{
			if (!IsLocalHostName(*Host)) { Why = TEXT("this API only answers to 127.0.0.1 / localhost"); return false; }
		}
		if (const FString* Site = Header(Request, TEXT("sec-fetch-site")))
		{
			if (!Site->Equals(TEXT("none"), ESearchCase::IgnoreCase) && !Site->Equals(TEXT("same-origin"), ESearchCase::IgnoreCase))
			{
				Why = TEXT("requests from other websites are not allowed");
				return false;
			}
		}
		if (const FString* Origin = Header(Request, TEXT("origin")))
		{
			FString Rest;
			if (!Origin->Split(TEXT("://"), nullptr, &Rest) || !IsLocalHostName(Rest)) { Why = TEXT("requests from other websites are not allowed"); return false; }
		}
		return true;
	}

	static TUniquePtr<FHttpServerResponse> Reply(const FString& Text, EHttpServerResponseCodes Code, const TCHAR* ContentType = TEXT("application/json"))
	{
		TUniquePtr<FHttpServerResponse> R = FHttpServerResponse::Create(Text, ContentType);
		R->Code = Code;
		R->Headers.Add(TEXT("Cache-Control"), { TEXT("no-store") });
		R->Headers.Add(TEXT("X-Content-Type-Options"), { TEXT("nosniff") });
		return R;
	}

	/** A wait call is over when it failed, its condition holds, or it ran out of time. */
	static bool WaitFinished(const TSharedRef<FJsonObject>& R)
	{
		bool bOk = false, bDone = false, bTimedOut = false;
		R->TryGetBoolField(TEXT("ok"), bOk);
		const TSharedPtr<FJsonObject>* Res = nullptr;
		if (bOk && R->TryGetObjectField(TEXT("result"), Res))
		{
			(*Res)->TryGetBoolField(TEXT("done"), bDone);
			(*Res)->TryGetBoolField(TEXT("timed_out"), bTimedOut);
		}
		return !bOk || bDone || bTimedOut;
	}

	static bool WantsCompact(const FHttpServerRequest& Request)
	{
		const FString* Flag = Request.QueryParams.Find(TEXT("compact"));
		if (Flag && (*Flag == TEXT("1") || Flag->Equals(TEXT("true"), ESearchCase::IgnoreCase))) return true;
		const FString* Pretty = Request.QueryParams.Find(TEXT("pretty"));
		if (Pretty && (*Pretty == TEXT("0") || Pretty->Equals(TEXT("false"), ESearchCase::IgnoreCase))) return true;
		const FString* H = Header(Request, TEXT("x-compact"));
		return H && (*H == TEXT("1") || H->Equals(TEXT("true"), ESearchCase::IgnoreCase));
	}

	static TUniquePtr<FHttpServerResponse> ReplyError(const FString& Message, EHttpServerResponseCodes Code)
	{
		const TSharedRef<FJsonObject> J = MakeShared<FJsonObject>();
		J->SetBoolField(TEXT("ok"), false);
		J->SetStringField(TEXT("error"), Message);
		return Reply(UPlanetApi::ToText(J, true), Code);
	}
}
using namespace PlanetApiServer;

// ==========================================================================================
// Calling
// ==========================================================================================

UPlanetApi* UPlanetApi::Get(const UObject* WorldContext)
{
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContext, EGetWorldErrorMode::ReturnNull) : nullptr;
	UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	return GI ? GI->GetSubsystem<UPlanetApi>() : nullptr;
}

FString UPlanetApi::ToText(const TSharedRef<FJsonObject>& Json, bool bPretty)
{
	for (TPair<FString, TSharedPtr<FJsonValue>>& KV : Json->Values) TidyNumbers(KV.Value);
	FString Text;
	if (bPretty)
	{
		const TSharedRef<TJsonWriter<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>> W = TJsonWriterFactory<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>::Create(&Text);
		FJsonSerializer::Serialize(Json, W);
	}
	else
	{
		const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> W = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Text);
		FJsonSerializer::Serialize(Json, W);
	}
	return Text;
}

TSharedRef<FJsonObject> UPlanetApi::CallJson(const FString& Command, const TSharedPtr<FJsonObject>& Args)
{
	return FPlanetApi::Run(this, Command, Args);
}

FString UPlanetApi::Call(const FString& Command, const FString& ArgsJson)
{
	TSharedPtr<FJsonObject> Args;
	if (!ArgsJson.TrimStartAndEnd().IsEmpty())
	{
		Args = ParseObject(ArgsJson);
		if (!Args.IsValid())
		{
			const TSharedRef<FJsonObject> J = MakeShared<FJsonObject>();
			J->SetBoolField(TEXT("ok"), false);
			J->SetStringField(TEXT("cmd"), Command);
			J->SetStringField(TEXT("error"), TEXT("参数不是合法的 JSON 对象"));
			return ToText(J, false);
		}
	}
	return ToText(CallJson(Command, Args), false);
}

TSharedRef<FJsonObject> UPlanetApi::CallLine(const FString& Line)
{
	const TArray<FString> Words = Tokenize(Line);
	if (Words.Num() == 0) return CallJson(TEXT("commands"), nullptr);
	const FString Name = Words[0].ToLower();
	const FPlanetApi::FCommand* Cmd = FPlanetApi::Find(Name);
	TSharedPtr<FJsonObject> Args = MakeShared<FJsonObject>();
	int32 NextPositional = 0;
	for (int32 i = 1; i < Words.Num(); ++i)
	{
		const FString& W = Words[i];
		if (W.StartsWith(TEXT("{")))
		{
			// a whole JSON object of arguments
			if (const TSharedPtr<FJsonObject> Obj = ParseObject(W))
			{
				for (const TPair<FString, TSharedPtr<FJsonValue>>& KV : Obj->Values) Args->SetField(KV.Key, KV.Value);
				continue;
			}
		}
		FString Key, Value;
		if (!W.StartsWith(TEXT("[")) && W.Split(TEXT("="), &Key, &Value) && !Key.IsEmpty() && !Key.Contains(TEXT(",")))
		{
			Args->SetField(Key.ToLower(), ValueOf(Value));
		}
		else if (Cmd && Cmd->Positional.IsValidIndex(NextPositional))
		{
			Args->SetField(Cmd->Positional[NextPositional++], ValueOf(W));
		}
		else if (Cmd && Cmd->Positional.Num() > 0)
		{
			// more bare words than parameters: they belong to the last one ("say 你好 世界")
			const FString& Last = Cmd->Positional.Last();
			Args->SetStringField(Last, Args->GetStringField(Last) + TEXT(" ") + W);
		}
	}
	return CallJson(Name, Args);
}

static FAutoConsoleCommandWithWorldArgsAndOutputDevice GPlanetApiConsole(
	TEXT("tp"),
	TEXT("TinyPlanet API: tp <command> [args]. Examples: tp commands | tp state | tp sit 沙发 | tp move forward=1 duration=2 | tp teleport dock"),
	FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World, FOutputDevice& Ar)
	{
		UPlanetApi* Api = UPlanetApi::Get(World);
		if (!Api)
		{
			Ar.Log(TEXT("TinyPlanet API: 游戏没有在运行（先点 Play）"));
			return;
		}
		// the console has already split the line at spaces: put it back together and split it our way
		FString Line;
		for (const FString& A : Args)
		{
			if (!Line.IsEmpty()) Line += TEXT(" ");
			Line += A;
		}
		const TSharedRef<FJsonObject> Result = Api->CallLine(Line);
		TArray<FString> Lines;
		UPlanetApi::ToText(Result, true).ParseIntoArrayLines(Lines);
		for (const FString& L : Lines) Ar.Log(L);
	}));

// ==========================================================================================
// HTTP
// ==========================================================================================

bool UPlanetApi::ShouldCreateSubsystem(UObject* Outer) const
{
	return !IsRunningCommandlet() && !IsRunningDedicatedServer();
}

void UPlanetApi::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	bool bEnabled = true;
	GConfig->GetBool(IniSection, TEXT("Enabled"), bEnabled, GGameIni);
	if (FParse::Param(FCommandLine::Get(), TEXT("TPNoApi"))) bEnabled = false;
	if (bEnabled) StartServer();
	else UE_LOG(LogPlanetApi, Display, TEXT("TinyPlanet API: HTTP server is switched off (the `tp` console command still works)"));
}

void UPlanetApi::Deinitialize()
{
	StopServer();
	Super::Deinitialize();
}

void UPlanetApi::StartServer()
{
	int32 Want = DefaultPort;
	GConfig->GetInt(IniSection, TEXT("Port"), Want, GGameIni);
	FParse::Value(FCommandLine::Get(), TEXT("TPApiPort="), Want);
	Want = FMath::Clamp(Want, 1024, 65500);

	FHttpServerModule& Http = FHttpServerModule::Get();
	Http.StartAllListeners();
	for (int32 Try = 0; Try < 10 && !Router.IsValid(); ++Try)
	{
		// (the engine binds listeners to the loopback address unless the project's ini says otherwise)
		Router = Http.GetHttpRouter(uint32(Want + Try), /*bFailOnBindFailure*/ true);
		if (Router.IsValid()) Port = Want + Try;
	}
	if (!Router.IsValid())
	{
		UE_LOG(LogPlanetApi, Warning, TEXT("TinyPlanet API: could not open a port in %d..%d; the HTTP server is off"), Want, Want + 9);
		return;
	}
	Preprocessor = Router->RegisterRequestPreprocessor(FHttpRequestHandler::CreateWeakLambda(this,
		[this](const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete) { return HandleHttp(Request, OnComplete); }));

	// so scripts can find the server without guessing
	const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Api"));
	IFileManager::Get().MakeDirectory(*Dir, true);
	FFileHelper::SaveStringToFile(FString::FromInt(Port), *(Dir / TEXT("port.txt")));
	UE_LOG(LogPlanetApi, Display, TEXT("TinyPlanet API: http://127.0.0.1:%d/  (commands: /api/commands, docs: /api/docs)"), Port);
}

void UPlanetApi::StopServer()
{
	if (Router.IsValid() && Preprocessor.IsValid()) Router->UnregisterRequestPreprocessor(Preprocessor);
	Preprocessor.Reset();
	Router.Reset();
	if (Port != 0)
	{
		// only take the note away if it is ours (another running copy of the game may have written its own)
		const FString File = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Api") / TEXT("port.txt"));
		FString Text;
		if (FFileHelper::LoadFileToString(Text, *File) && FCString::Atoi(*Text) == Port) IFileManager::Get().Delete(*File, false, true, true);
	}
	Port = 0;
}

bool UPlanetApi::HandleHttp(const FHttpServerRequest& Request, const TFunction<void(TUniquePtr<FHttpServerResponse>&&)>& OnComplete)
{
	FString Why;
	if (!IsAllowed(Request, Why))
	{
		OnComplete(ReplyError(Why, EHttpServerResponseCodes::Forbidden));
		return true;
	}
	const bool bGet = Request.Verb == EHttpServerRequestVerbs::VERB_GET;
	const bool bPost = Request.Verb == EHttpServerRequestVerbs::VERB_POST;
	if (!bGet && !bPost)
	{
		OnComplete(ReplyError(TEXT("use GET or POST"), EHttpServerResponseCodes::BadMethod));
		return true;
	}
	const bool bPretty = !WantsCompact(Request);
	FString Path = Request.RelativePath.GetPath();
	while (Path.Len() > 1 && Path.EndsWith(TEXT("/"))) Path.LeftChopInline(1);

	if (Path.IsEmpty() || Path == TEXT("/") || Path == TEXT("/api"))
	{
		const TSharedRef<FJsonObject> J = MakeShared<FJsonObject>();
		J->SetBoolField(TEXT("ok"), true);
		J->SetStringField(TEXT("name"), TEXT("TinyPlanet API"));
		J->SetNumberField(TEXT("port"), Port);
		J->SetNumberField(TEXT("commands"), FPlanetApi::Commands().Num());
		J->SetStringField(TEXT("list"), TEXT("GET /api/commands"));
		J->SetStringField(TEXT("docs"), TEXT("GET /api/docs"));
		J->SetStringField(TEXT("call"), TEXT("GET /api/<cmd>?key=value   or   POST /api/<cmd> {json}"));
		J->SetStringField(TEXT("batch"), TEXT("POST /api/batch {\"calls\":[{\"cmd\":\"...\",\"args\":{...}}]}"));
		J->SetStringField(TEXT("line"), TEXT("POST /api/line {\"line\":\"sit 沙发\"}"));
		OnComplete(Reply(ToText(J, bPretty), EHttpServerResponseCodes::Ok));
		return true;
	}
	if (!Path.StartsWith(TEXT("/api/")))
	{
		OnComplete(ReplyError(TEXT("not found (the API lives under /api/)"), EHttpServerResponseCodes::NotFound));
		return true;
	}
	const FString Name = Path.RightChop(5).ToLower();
	if (Name == TEXT("docs"))
	{
		OnComplete(Reply(FPlanetApi::DocsMarkdown(), EHttpServerResponseCodes::Ok, TEXT("text/markdown")));
		return true;
	}

	// the JSON body, if there is one
	TSharedPtr<FJsonValue> Body;
	if (Request.Body.Num() > 0)
	{
		const FString Text = BodyText(Request.Body).TrimStartAndEnd();
		if (!Text.IsEmpty())
		{
			Body = ParseValue(Text);
			if (!Body.IsValid())
			{
				OnComplete(ReplyError(TEXT("the request body is not valid JSON"), EHttpServerResponseCodes::BadRequest));
				return true;
			}
		}
	}
	const TSharedPtr<FJsonObject> BodyObj = Body.IsValid() && Body->Type == EJson::Object ? Body->AsObject() : nullptr;

	if (Name == TEXT("batch"))
	{
		const TArray<TSharedPtr<FJsonValue>>* Calls = nullptr;
		if (Body.IsValid() && Body->Type == EJson::Array) Calls = &Body->AsArray();
		else if (BodyObj.IsValid()) BodyObj->TryGetArrayField(TEXT("calls"), Calls);
		if (!bPost || !Calls)
		{
			OnComplete(ReplyError(TEXT("POST {\"calls\":[{\"cmd\":\"...\",\"args\":{...}}, ...]}"), EHttpServerResponseCodes::BadRequest));
			return true;
		}
		bool bStopOnError = false;
		if (BodyObj.IsValid()) BodyObj->TryGetBoolField(TEXT("stop_on_error"), bStopOnError);
		TArray<TSharedPtr<FJsonValue>> Results;
		bool bAllOk = true;
		for (const TSharedPtr<FJsonValue>& CallV : *Calls)
		{
			const TSharedPtr<FJsonObject> CallObj = CallV.IsValid() && CallV->Type == EJson::Object ? CallV->AsObject() : nullptr;
			FString Cmd;
			if (!CallObj.IsValid() || !CallObj->TryGetStringField(TEXT("cmd"), Cmd))
			{
				OnComplete(ReplyError(TEXT("every call needs a \"cmd\""), EHttpServerResponseCodes::BadRequest));
				return true;
			}
			const TSharedPtr<FJsonObject>* CallArgs = nullptr;
			CallObj->TryGetObjectField(TEXT("args"), CallArgs);
			const TSharedRef<FJsonObject> R = CallJson(Cmd, CallArgs ? *CallArgs : nullptr);
			Results.Add(MakeShared<FJsonValueObject>(R));
			if (!R->GetBoolField(TEXT("ok")))
			{
				bAllOk = false;
				if (bStopOnError) break;
			}
		}
		const TSharedRef<FJsonObject> J = MakeShared<FJsonObject>();
		J->SetBoolField(TEXT("ok"), bAllOk);
		J->SetArrayField(TEXT("results"), Results);
		OnComplete(Reply(ToText(J, bPretty), EHttpServerResponseCodes::Ok));
		return true;
	}

	if (Name == TEXT("line"))
	{
		FString Line;
		if (BodyObj.IsValid()) BodyObj->TryGetStringField(TEXT("line"), Line);
		if (Line.IsEmpty()) Line = Request.QueryParams.FindRef(TEXT("line"));
		if (Line.TrimStartAndEnd().IsEmpty())
		{
			OnComplete(ReplyError(TEXT("POST {\"line\":\"sit 沙发\"}"), EHttpServerResponseCodes::BadRequest));
			return true;
		}
		OnComplete(Reply(ToText(CallLine(Line), bPretty), EHttpServerResponseCodes::Ok));
		return true;
	}

	FString Cmd = Name;
	TSharedPtr<FJsonObject> Args = MakeShared<FJsonObject>();
	for (const TPair<FString, FString>& Q : Request.QueryParams)
	{
		const FString K = Q.Key.ToLower();
		if (K != TEXT("compact") && K != TEXT("pretty")) Args->SetField(K, ValueOf(Q.Value));
	}
	if (Name == TEXT("call"))
	{
		if (!BodyObj.IsValid() || !BodyObj->TryGetStringField(TEXT("cmd"), Cmd))
		{
			OnComplete(ReplyError(TEXT("POST {\"cmd\":\"...\",\"args\":{...}}"), EHttpServerResponseCodes::BadRequest));
			return true;
		}
		const TSharedPtr<FJsonObject>* CallArgs = nullptr;
		if (BodyObj->TryGetObjectField(TEXT("args"), CallArgs)) Args = *CallArgs;
	}
	else if (BodyObj.IsValid())
	{
		for (const TPair<FString, TSharedPtr<FJsonValue>>& KV : BodyObj->Values) Args->SetField(KV.Key, KV.Value);
	}
	else if (Body.IsValid())
	{
		OnComplete(ReplyError(TEXT("the request body must be a JSON object of arguments"), EHttpServerResponseCodes::BadRequest));
		return true;
	}
	const FPlanetApi::FCommand* Found = FPlanetApi::Find(Cmd.TrimStartAndEnd().ToLower());
	if (!Found)
	{
		OnComplete(ReplyError(FString::Printf(TEXT("没有「%s」这个指令（GET /api/commands 看全部指令）"), *Cmd), EHttpServerResponseCodes::NotFound));
		return true;
	}
	if (Args.IsValid()) Args->RemoveField(TEXT("_elapsed"));
	const TSharedRef<FJsonObject> First = CallJson(Cmd, Args);
	if (Found->Name != TEXT("wait") || WaitFinished(First))
	{
		OnComplete(Reply(ToText(First, bPretty), EHttpServerResponseCodes::Ok));
		return true;
	}
	// wait: ask again every 50 ms (on the game thread, between frames) and answer once it is over
	const double Start = FPlatformTime::Seconds();
	const TWeakObjectPtr<UPlanetApi> Self(this);
	const TSharedRef<FJsonObject> WaitArgs = Args.IsValid() ? Args.ToSharedRef() : MakeShared<FJsonObject>();
	TFunction<void(TUniquePtr<FHttpServerResponse>&&)> Done = OnComplete;
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Self, Done, WaitArgs, Cmd, Start, bPretty](float) -> bool
	{
		UPlanetApi* Api = Self.Get();
		if (!Api || Api->GetPort() == 0) return false;   // shutting down: the connection goes with the server
		WaitArgs->SetNumberField(TEXT("_elapsed"), FPlatformTime::Seconds() - Start);
		const TSharedRef<FJsonObject> R = Api->CallJson(Cmd, WaitArgs);
		if (!WaitFinished(R)) return true;
		Done(Reply(ToText(R, bPretty), EHttpServerResponseCodes::Ok));
		return false;
	}), 0.05f);
	return true;
}
