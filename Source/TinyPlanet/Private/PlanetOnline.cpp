// Playing online (see PlanetOnline.h): the game server's client.

#include "PlanetOnline.h"
#include "GenericPlatform/GenericPlatformHttp.h"
#include "HAL/FileManager.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace PlanetOnline
{
namespace
{
	struct FState
	{
		FString ForId;                  // whose state this is (the logged-in player's id)
		FString Server, Token, Name;
		FString Status;
		int32 Busy = 0;
		TArray<FRequest> In, Out;
		bool bRefreshed = false;        // the first answer only sets what counts as "already seen"
		TSet<int32> SeenPending;        // incoming requests already told about
		TSet<int32> SeenApproved;       // outgoing yeses already told about
		int32 Notes = -1;               // guestbook lines on all their planets they have been told about (kept)
		TMap<FString, FString> Uploaded;   // planet id -> what was uploaded last (name, seed, file stamps)
		double NextPoll = 0.0, NextUpload = 0.0;
		bool bUploading = false;
	};

	FString File() { return PlanetUser::Dir() / TEXT("Online.json"); }

	FString DefaultServer()
	{
#if PLATFORM_IOS || PLATFORM_ANDROID
		return FString();   // a phone has to be told where the computer is
#else
		return TEXT("http://127.0.0.1:8790");
#endif
	}

	void Save(const FState& S)
	{
		TSharedRef<FJsonObject> J = MakeShared<FJsonObject>();
		J->SetStringField(TEXT("server"), S.Server);
		J->SetStringField(TEXT("name"), S.Name);
		J->SetStringField(TEXT("token"), S.Token);
		J->SetNumberField(TEXT("seen_notes"), S.Notes);
		FString Text;
		FJsonSerializer::Serialize(J, TJsonWriterFactory<>::Create(&Text));
		FFileHelper::SaveStringToFile(Text, *File(), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	}

	/** The logged-in player's state, read from their Online.json the first time. */
	FState& St()
	{
		static FState S;
		const FString Id = PlanetUser::GetId();
		if (S.ForId == Id) return S;
		S = FState();
		S.ForId = Id;
		S.Server = DefaultServer();
		FString Text;
		TSharedPtr<FJsonObject> J;
		if (!Id.IsEmpty() && FFileHelper::LoadFileToString(Text, *File()) && FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), J) && J.IsValid())
		{
			FString Server;
			if (J->TryGetStringField(TEXT("server"), Server) && !Server.IsEmpty()) S.Server = Server;
			J->TryGetStringField(TEXT("name"), S.Name);
			J->TryGetStringField(TEXT("token"), S.Token);
			J->TryGetNumberField(TEXT("seen_notes"), S.Notes);
		}
		if (!S.Token.IsEmpty()) S.Status = FString::Printf(TEXT("已联机：%s（%s）"), *S.Name, *S.Server);
		return S;
	}

	FString ToJson(const TSharedPtr<FJsonObject>& O)
	{
		FString Text;
		FJsonSerializer::Serialize(O.ToSharedRef(), TJsonWriterFactory<>::Create(&Text));
		return Text;
	}

	FString Enc(const FString& S) { return FGenericPlatformHttp::UrlEncode(S); }

	/** One request to the server; Done runs on the game thread, and not at all if someone else has logged in meanwhile. */
	/** bQuiet: the live room's few-a-second updates: not counted as busy, failures not logged (the caller backs off). */
	void Send(const FString& Verb, const FString& Path, const TSharedPtr<FJsonObject>& Body, FDone Done, bool bAuth = true,
		float Timeout = 12.f, bool bQuiet = false)
	{
		FState& S = St();
		if (S.Server.IsEmpty())
		{
			FResult R;
			R.Error = TEXT("还没填服务器地址");
			if (Done) Done(R);
			return;
		}
		TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Req = FHttpModule::Get().CreateRequest();
		Req->SetURL(S.Server + TEXT("/api") + Path);
		Req->SetVerb(Verb);
		Req->SetHeader(TEXT("Content-Type"), TEXT("application/json; charset=utf-8"));
		if (bAuth && !S.Token.IsEmpty()) Req->SetHeader(TEXT("Authorization"), TEXT("Bearer ") + S.Token);
		if (Body.IsValid()) Req->SetContentAsString(ToJson(Body));
		Req->SetTimeout(Timeout);
		if (!bQuiet) ++S.Busy;
		const FString ForId = S.ForId;
		Req->OnProcessRequestComplete().BindLambda([Done, ForId, bQuiet](FHttpRequestPtr Sent, FHttpResponsePtr Resp, bool bConnected)
		{
			FState& Now = St();
			if (Now.ForId != ForId) return;
			if (!bQuiet) Now.Busy = FMath::Max(0, Now.Busy - 1);
			FResult R;
			if (!bConnected || !Resp.IsValid())
			{
				// Which way it failed tells the player what to check: nothing answered, nothing there, or the phone refused
				const EHttpFailureReason Why = Sent.IsValid() ? Sent->GetFailureReason() : EHttpFailureReason::Other;
				const TCHAR* Hint = Why == EHttpFailureReason::TimedOut
					? TEXT("等了 12 秒没回应：地址对吗？手机和电脑在同一个 Wi-Fi 吗？手机开着代理或 VPN 的话先关掉试试")
					: Why == EHttpFailureReason::ConnectionError
					? TEXT("这个地址上没有服务器：电脑上的服务器开着吗？端口对吗？")
					: TEXT("手机拦下了：到 设置 → 隐私与安全性 → 本地网络 里把小星球打开；开着代理或 VPN 的话也先关掉试试");
				R.Error = FString::Printf(TEXT("连不上服务器 %s（%s）"), *Now.Server, Hint);
				if (!bQuiet)
				{
					UE_LOG(LogTemp, Warning, TEXT("Online: request failed (%s) to %s"), LexToString(Why), *Now.Server);
					if (GLog) GLog->Flush();
				}
			}
			else
			{
				R.Code = Resp->GetResponseCode();
				TSharedPtr<FJsonObject> J;
				if (FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Resp->GetContentAsString()), J) && J.IsValid()) R.Json = J;
				R.bOk = R.Code == 200 && R.Json.IsValid();
				if (!R.bOk)
				{
					if (!R.Json.IsValid() || !R.Json->TryGetStringField(TEXT("error"), R.Error)) R.Error = FString::Printf(TEXT("服务器回答 %d"), R.Code);
					if (R.Code == 401 && !Now.Token.IsEmpty())
					{
						Now.Token.Reset();
						Save(Now);
						Now.Status = R.Error;
					}
				}
			}
			if (Done) Done(R);
		});
		Req->ProcessRequest();
	}

	bool AllowedHost(const FString& Host)
	{
		const FString H = Host.ToLower();
		if (H == TEXT("localhost") || H == TEXT("::1") || H.StartsWith(TEXT("127.")) || H.EndsWith(TEXT(".local"))) return true;
		if (H.StartsWith(TEXT("10.")) || H.StartsWith(TEXT("192.168."))) return true;
		if (H.StartsWith(TEXT("172.")))
		{
			const int32 B = FCString::Atoi(*H.Mid(4));
			return B >= 16 && B <= 31;
		}
		return false;
	}

	/** What a planet's upload would be now: name, seed and its two files' sizes and times. */
	FString Stamp(const PlanetUser::FPlanet& P)
	{
		const FString Dir = PlanetUser::PlanetDir(P.Id);
		FString Out = FString::Printf(TEXT("%s|%d"), *P.Name, P.Seed);
		for (const TCHAR* F : { TEXT("GodEdits.json"), TEXT("Places.json") })
		{
			const FString Path = Dir / F;
			Out += FString::Printf(TEXT("|%lld@%s"), IFileManager::Get().FileSize(*Path), *IFileManager::Get().GetTimeStamp(*Path).ToString());
		}
		return Out;
	}

	void ReadRequests(const TSharedPtr<FJsonObject>& J, const TCHAR* Field, const TCHAR* WhoField, TArray<FRequest>& Out)
	{
		Out.Reset();
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (!J.IsValid() || !J->TryGetArrayField(Field, Arr)) return;
		for (const TSharedPtr<FJsonValue>& V : *Arr)
		{
			const TSharedPtr<FJsonObject>* O = nullptr;
			if (!V.IsValid() || !V->TryGetObject(O)) continue;
			FRequest R;
			(*O)->TryGetNumberField(TEXT("id"), R.Id);
			(*O)->TryGetStringField(TEXT("pid"), R.Pid);
			(*O)->TryGetStringField(TEXT("planet"), R.Planet);
			(*O)->TryGetStringField(WhoField, R.Who);
			(*O)->TryGetStringField(TEXT("status"), R.Status);
			(*O)->TryGetStringField(TEXT("message"), R.Message);
			Out.Add(R);
		}
	}
}

FString GetServer() { return St().Server; }
FString GetName() { return St().Name; }
FString GetStatus() { return St().Status; }
bool IsBusy() { return St().Busy > 0; }
bool IsSignedIn() { return PlanetUser::IsLoggedIn() && !St().Token.IsEmpty(); }
const TArray<FRequest>& Incoming() { return St().In; }
const TArray<FRequest>& Outgoing() { return St().Out; }

int32 PendingCount()
{
	int32 N = 0;
	for (const FRequest& R : St().In) N += R.Status == TEXT("pending");
	return N;
}

bool SetServer(const FString& InUrl, FString& OutWhy)
{
	FString Url = InUrl.TrimStartAndEnd();
	if (Url.IsEmpty()) { OutWhy = TEXT("先填服务器地址，比如 http://192.168.1.5:8790"); return false; }
	if (!Url.Contains(TEXT("://"))) Url = TEXT("http://") + Url;
	while (Url.EndsWith(TEXT("/"))) Url.LeftChopInline(1);
	if (Url.EndsWith(TEXT("/api"))) Url.LeftChopInline(4);
	const bool bHttps = Url.StartsWith(TEXT("https://"), ESearchCase::IgnoreCase);
	if (!bHttps && !Url.StartsWith(TEXT("http://"), ESearchCase::IgnoreCase)) { OutWhy = TEXT("地址要以 http:// 或 https:// 开头"); return false; }
	FString Host = Url.Mid(Url.Find(TEXT("://")) + 3);
	int32 Cut = INDEX_NONE;
	if (Host.FindChar(TEXT('/'), Cut)) Host.LeftInline(Cut);
	if (Host.StartsWith(TEXT("[")))
	{
		if (Host.FindChar(TEXT(']'), Cut)) Host = Host.Mid(1, Cut - 1);
	}
	else if (Host.FindChar(TEXT(':'), Cut)) Host.LeftInline(Cut);
	if (Host.IsEmpty()) { OutWhy = TEXT("地址里没有主机名"); return false; }
	if (!bHttps && !AllowedHost(Host))
	{
		OutWhy = TEXT("不加密的 http 只能连这台设备或家里的局域网（192.168.x.x 之类）；外网的服务器要用 https");
		return false;
	}
	FState& S = St();
	if (S.Server != Url)
	{
		S.Server = Url;
		S.Token.Reset();   // a sign-in belongs to one server
		S.Uploaded.Reset();
		S.Status = FString::Printf(TEXT("服务器改成 %s 了，再登录一次"), *Url);
	}
	Save(S);
	return true;
}

void SignIn(const FString& Password, bool bCreate, FDone Done)
{
	if (!PlanetUser::IsLoggedIn())
	{
		FResult R; R.Error = TEXT("先登录游戏");
		if (Done) Done(R);
		return;
	}
	TSharedPtr<FJsonObject> B = MakeShared<FJsonObject>();
	B->SetStringField(TEXT("name"), PlanetUser::GetName());
	B->SetStringField(TEXT("password"), Password);
	B->SetBoolField(TEXT("create"), bCreate);
	St().Status = TEXT("正在联机……");
	Send(TEXT("POST"), TEXT("/login"), B, [Done](const FResult& R)
	{
		FState& S = St();
		if (R.bOk)
		{
			R.Json->TryGetStringField(TEXT("token"), S.Token);
			R.Json->TryGetStringField(TEXT("name"), S.Name);
			bool bCreated = false;
			R.Json->TryGetBoolField(TEXT("created"), bCreated);
			S.Status = FString::Printf(TEXT("%s：%s（%s）"), bCreated ? TEXT("联机账号建好了") : TEXT("已联机"), *S.Name, *S.Server);
			S.Uploaded.Reset();
			S.bRefreshed = false;
			S.NextPoll = S.NextUpload = 0.0;   // send the planets and look for requests right away
			Save(S);
		}
		else
		{
			S.Status = R.Error;
		}
		if (Done) Done(R);
	}, false);
}

void SignOut()
{
	FState& S = St();
	if (!S.Token.IsEmpty()) Send(TEXT("POST"), TEXT("/logout"), nullptr, nullptr);
	S.Token.Reset();
	S.In.Reset();
	S.Out.Reset();
	S.Status = TEXT("断开了联机");
	Save(S);
}

void Refresh(TFunction<void()> Done)
{
	if (!IsSignedIn()) { if (Done) Done(); return; }
	Send(TEXT("GET"), TEXT("/visits"), nullptr, [Done](const FResult& R)
	{
		if (R.bOk)
		{
			FState& S = St();
			ReadRequests(R.Json, TEXT("incoming"), TEXT("visitor"), S.In);
			ReadRequests(R.Json, TEXT("outgoing"), TEXT("owner"), S.Out);
		}
		if (Done) Done();
	});
}

void UploadPlanet(const PlanetUser::FPlanet& P, FDone Done)
{
	if (!IsSignedIn() || P.Id.IsEmpty()) { if (Done) Done(FResult()); return; }
	const FString Dir = PlanetUser::PlanetDir(P.Id);
	FString Edits, Places;
	FFileHelper::LoadFileToString(Edits, *(Dir / TEXT("GodEdits.json")));
	FFileHelper::LoadFileToString(Places, *(Dir / TEXT("Places.json")));
	TSharedPtr<FJsonObject> B = MakeShared<FJsonObject>();
	B->SetStringField(TEXT("name"), P.Name);
	B->SetNumberField(TEXT("seed"), P.Seed);
	B->SetStringField(TEXT("edits"), Edits);
	B->SetStringField(TEXT("places"), Places);
	const FString Mark = Stamp(P);
	const FString Id = P.Id;
	Send(TEXT("PUT"), TEXT("/planets/") + Enc(P.Id), B, [Done, Mark, Id](const FResult& R)
	{
		if (R.bOk) St().Uploaded.Add(Id, Mark);
		else UE_LOG(LogTemp, Warning, TEXT("[Online] upload of planet %s failed: %s"), *Id, *R.Error);
		if (Done) Done(R);
	});
}

void UploadAll()
{
	for (const PlanetUser::FPlanet& P : PlanetUser::GetPlanets()) UploadPlanet(P);
}

void FindPlayer(const FString& Name, TFunction<void(bool, const FString&, const FString&, const TArray<FTheirPlanet>&)> Done)
{
	const FString Who = Name.TrimStartAndEnd();
	if (!IsSignedIn()) { Done(false, TEXT("先联机"), FString(), {}); return; }
	if (Who.IsEmpty()) { Done(false, TEXT("先写要找的人的名字"), FString(), {}); return; }
	Send(TEXT("GET"), TEXT("/users/") + Enc(Who) + TEXT("/planets"), nullptr, [Done](const FResult& R)
	{
		TArray<FTheirPlanet> List;
		FString Owner;
		if (!R.bOk) { Done(false, R.Error, Owner, List); return; }
		R.Json->TryGetStringField(TEXT("owner"), Owner);
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (R.Json->TryGetArrayField(TEXT("planets"), Arr))
		{
			for (const TSharedPtr<FJsonValue>& V : *Arr)
			{
				const TSharedPtr<FJsonObject>* O = nullptr;
				if (!V.IsValid() || !V->TryGetObject(O)) continue;
				FTheirPlanet P;
				(*O)->TryGetStringField(TEXT("pid"), P.Pid);
				(*O)->TryGetStringField(TEXT("name"), P.Name);
				(*O)->TryGetStringField(TEXT("status"), P.Status);
				(*O)->TryGetNumberField(TEXT("visit_id"), P.VisitId);
				List.Add(P);
			}
		}
		Done(true, FString(), Owner, List);
	});
}

void RequestVisit(const FString& Owner, const FString& Pid, const FString& Message, FDone Done)
{
	TSharedPtr<FJsonObject> B = MakeShared<FJsonObject>();
	B->SetStringField(TEXT("owner"), Owner);
	B->SetStringField(TEXT("pid"), Pid);
	B->SetStringField(TEXT("message"), Message.TrimStartAndEnd().Left(300));
	Send(TEXT("POST"), TEXT("/visits"), B, [Done](const FResult& R) { Refresh(); if (Done) Done(R); });
}

void Decide(int32 VisitId, const FString& Action, FDone Done)
{
	TSharedPtr<FJsonObject> B = MakeShared<FJsonObject>();
	B->SetStringField(TEXT("action"), Action);
	Send(TEXT("POST"), FString::Printf(TEXT("/visits/%d"), VisitId), B, [Done](const FResult& R) { Refresh(); if (Done) Done(R); });
}

void Download(const FString& Owner, const FString& Pid, TFunction<void(bool, const FString&, const PlanetUser::FVisit&)> Done)
{
	if (!IsSignedIn()) { Done(false, TEXT("先联机"), PlanetUser::FVisit()); return; }
	Send(TEXT("GET"), TEXT("/users/") + Enc(Owner) + TEXT("/planets/") + Enc(Pid), nullptr, [Done, Pid](const FResult& R)
	{
		PlanetUser::FVisit V;
		if (!R.bOk) { Done(false, R.Error, V); return; }
		R.Json->TryGetStringField(TEXT("owner"), V.Owner);
		R.Json->TryGetStringField(TEXT("name"), V.Name);
		R.Json->TryGetNumberField(TEXT("seed"), V.Seed);
		V.Pid = Pid;
		FString Edits, Places;
		R.Json->TryGetStringField(TEXT("edits"), Edits);
		R.Json->TryGetStringField(TEXT("places"), Places);
		if (V.Seed == 0 || V.Owner.IsEmpty()) { Done(false, TEXT("服务器给的星球不完整"), V); return; }
		// The visited planet's own folder: only what the server sent (a fresh copy each time)
		const FString Dir = PlanetUser::VisitDir(V.Owner, Pid);
		IFileManager::Get().DeleteDirectory(*Dir, false, true);
		IFileManager::Get().MakeDirectory(*Dir, true);
		bool bOk = true;
		if (!Edits.IsEmpty()) bOk &= FFileHelper::SaveStringToFile(Edits, *(Dir / TEXT("GodEdits.json")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		if (!Places.IsEmpty()) bOk &= FFileHelper::SaveStringToFile(Places, *(Dir / TEXT("Places.json")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		Done(bOk, bOk ? FString() : FString(TEXT("存不下下载的星球")), V);
	});
}

void GetNotes(const FString& Owner, const FString& Pid, TFunction<void(bool, const FString&, const TArray<FNote>&)> Done)
{
	if (!IsSignedIn()) { Done(false, TEXT("先联机"), {}); return; }
	Send(TEXT("GET"), TEXT("/users/") + Enc(Owner) + TEXT("/planets/") + Enc(Pid) + TEXT("/notes"), nullptr, [Done](const FResult& R)
	{
		TArray<FNote> List;
		if (!R.bOk) { Done(false, R.Error, List); return; }
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (R.Json->TryGetArrayField(TEXT("notes"), Arr))
		{
			for (const TSharedPtr<FJsonValue>& V : *Arr)
			{
				const TSharedPtr<FJsonObject>* O = nullptr;
				if (!V.IsValid() || !V->TryGetObject(O)) continue;
				FNote N;
				(*O)->TryGetStringField(TEXT("author"), N.Author);
				(*O)->TryGetStringField(TEXT("text"), N.Text);
				(*O)->TryGetNumberField(TEXT("created"), N.Created);
				List.Add(N);
			}
		}
		Done(true, FString(), List);
	});
}

void AddNote(const FString& Owner, const FString& Pid, const FString& Text, FDone Done)
{
	TSharedPtr<FJsonObject> B = MakeShared<FJsonObject>();
	B->SetStringField(TEXT("text"), Text.TrimStartAndEnd().Left(300));
	Send(TEXT("POST"), TEXT("/users/") + Enc(Owner) + TEXT("/planets/") + Enc(Pid) + TEXT("/notes"), B, Done);
}

void Tick(float DeltaSeconds, TFunction<void(const FString&)> Notify)
{
	if (!IsSignedIn()) return;
	FState& S = St();
	const double Now = FPlatformTime::Seconds();

	// Their planets: whatever changed since the last upload goes up (one at a time)
	if (Now >= S.NextUpload && !S.bUploading)
	{
		S.NextUpload = Now + 15.0;
		for (const PlanetUser::FPlanet& P : PlanetUser::GetPlanets())
		{
			const FString* Last = S.Uploaded.Find(P.Id);
			if (Last && *Last == Stamp(P)) continue;
			S.bUploading = true;
			UploadPlanet(P, [](const FResult& R) { St().bUploading = false; St().NextUpload = R.bOk ? 0.0 : FPlatformTime::Seconds() + 30.0; });
			break;
		}
	}

	// New requests, answers and guestbook lines
	if (Now < S.NextPoll) return;
	S.NextPoll = Now + 30.0;
	Refresh([Notify]()
	{
		FState& St2 = St();
		const bool bFirst = !St2.bRefreshed;
		St2.bRefreshed = true;
		int32 NewPending = 0;
		for (const FRequest& R : St2.In)
		{
			if (R.Status != TEXT("pending") || St2.SeenPending.Contains(R.Id)) continue;
			St2.SeenPending.Add(R.Id);
			++NewPending;
			if (!bFirst && Notify)
			{
				Notify(FString::Printf(TEXT("%s 想来你的「%s」看看%s（I / 菜单 → 星球 → 申请）"), *R.Who, *R.Planet,
					R.Message.IsEmpty() ? TEXT("") : *FString::Printf(TEXT("：%s"), *R.Message)));
			}
		}
		if (bFirst && NewPending > 0 && Notify) Notify(FString::Printf(TEXT("有 %d 个拜访申请等你回复（I / 菜单 → 星球 → 申请）"), NewPending));
		for (const FRequest& R : St2.Out)
		{
			if (R.Status != TEXT("approved") || St2.SeenApproved.Contains(R.Id)) continue;
			St2.SeenApproved.Add(R.Id);
			if (!bFirst && Notify) Notify(FString::Printf(TEXT("%s 同意你去「%s」了（星球 → 拜访）"), *R.Who, *R.Planet));
		}
	});
	Send(TEXT("GET"), TEXT("/me"), nullptr, [Notify](const FResult& R)
	{
		if (!R.bOk) return;
		int32 Notes = 0;
		R.Json->TryGetNumberField(TEXT("notes"), Notes);
		FState& St2 = St();
		if (St2.Notes >= 0 && Notes > St2.Notes && Notify) Notify(FString::Printf(TEXT("你的星球有 %d 条新留言（星球 → 留言簿）"), Notes - St2.Notes));
		if (Notes != St2.Notes)
		{
			St2.Notes = Notes;
			Save(St2);   // so lines written while they were away are news next time too
		}
	});
}

// ---- Live room ----

void LiveUpdate(const FString& Owner, const FString& Pid, const TSharedPtr<FJsonObject>& State, int64 ChatAfter, FDone Done)
{
	if (!IsSignedIn()) { if (Done) Done(FResult()); return; }
	TSharedPtr<FJsonObject> B = MakeShared<FJsonObject>();
	B->SetStringField(TEXT("owner"), Owner);
	B->SetStringField(TEXT("pid"), Pid);
	B->SetObjectField(TEXT("state"), State);
	B->SetNumberField(TEXT("chat_after"), double(ChatAfter));
	Send(TEXT("POST"), TEXT("/live"), B, MoveTemp(Done), true, 4.f, true);
}

void LiveSay(const FString& Owner, const FString& Pid, const FString& Text, FDone Done)
{
	if (!IsSignedIn()) { FResult R; R.Error = TEXT("先联机"); if (Done) Done(R); return; }
	TSharedPtr<FJsonObject> B = MakeShared<FJsonObject>();
	B->SetStringField(TEXT("owner"), Owner);
	B->SetStringField(TEXT("pid"), Pid);
	B->SetStringField(TEXT("text"), Text);
	Send(TEXT("POST"), TEXT("/live/chat"), B, MoveTemp(Done), true, 8.f, true);
}

void LiveLeave()
{
	if (!IsSignedIn()) return;
	Send(TEXT("POST"), TEXT("/live/leave"), MakeShared<FJsonObject>(), nullptr, true, 4.f, true);
}

void UploadSoon()
{
	St().NextUpload = 0.0;
}
}
