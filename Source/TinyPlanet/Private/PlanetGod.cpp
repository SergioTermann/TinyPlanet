// Understanding what you say to the world (see PlanetGod.h). A large language model works as a small agent: each
// turn it answers with one JSON object, either a lookup ({"tool": "search" / "look", "args": {...}}, answered by the
// game and sent back) or the final answer ({"reply": ..., "actions": [...]}). Plain JSON in the text rather than a
// vendor's tool-calling feature, so the same loop runs on Claude (Messages API), 硅基流动 and any other
// OpenAI-compatible chat/completions service (DeepSeek, 通义千问, Kimi, 智谱, 豆包, OpenAI, Gemini, OpenRouter, a local
// Ollama...). Without a key or a network, a small keyword reader understands the common requests.

#include "PlanetGod.h"
#include "PlanetUser.h"
#include "Dom/JsonObject.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Internationalization/Regex.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "HAL/PlatformMisc.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace PlanetGodDetail
{
	static const TCHAR* Section = TEXT("TinyPlanet.God");

	// What the world can do: kept in step with PlanetGodWorld.cpp / PlanetGodPanel.cpp
	static const TCHAR* SystemPrompt = TEXT(
		"你是一颗小星球本身——玩家可以像对上帝一样对你说话，你按他的意思改变这个世界。\n"
		"你只能通过 actions 改变世界，每个 action 是下面一种 op：\n"
		"- place：放东西。kind = tree（阔叶树，随机橡树/桉树）、oak（橡树）、pine（松树）、palm（棕榈）、eucalyptus（桉树）、bush（灌木）、"
		"rock（大石头）、flower（花）、block（方块，1.5 米）、ball（球，1.5 米）、pillar（柱子，4 米高）、cone（圆锥）、lamp（会亮的路灯）、hut（圆顶小屋）。"
		"count = 数量（1–40）；radius_m = 撒开的范围（0 = 自动，按数量定）；size = 大小倍数（1 = 正常，0.3–4）；color = 颜色 #rrggbb（只对 block/ball/pillar/cone/hut/lamp 有用，不需要就空字符串）。"
		"水里、别墅门口、码头和建筑旁边放不下，会自动挪到附近空地上。\n"
		"- remove：清掉一片范围里的东西。kind = tree / bush / rock / flower / made（之前让你造出来的东西）/ all；radius_m = 范围（默认 10）。\n"
		"- terrain：改地形。kind = hill（隆起，height_m > 0）、lake 或 pit（往下挖，height_m < 0，挖到海平面以下就会积水成湖）；"
		"height_m = 中心抬高或挖深多少米（-20 到 25）；radius_m = 影响范围（3–80，山一般 15–30，湖 12–30）。别墅、码头、传送塔这些建筑附近地形不会动。\n"
		"- time：改时间。hour = 0–24（例如 6.5 = 清晨，18.5 = 傍晚，22 = 夜里）。会把时钟切到当前正好是那个钟点的城市。\n"
		"- style：画风。kind = toon（卡通）或 real（写实）。\n"
		"- undo：撤销上一次的改动（玩家说“撤销/不要了/恢复原样”时用）。\n"
		"- mark：给一个地方起名字，以后玩家（和你）就能用这个名字指那里。kind = 名字（例如“秘密花园”），地点照常写。玩家说“记住这里叫…/把那里叫做…”时用。\n"
		"- unmark：忘掉一个起过的名字。kind = 名字。\n"
		"地点（每个 action 都要写）：where = look（玩家视线/准星对着的那块地，默认）、here（玩家脚下）、offset（相对玩家：forward_m 往前、right_m 往右，负数 = 往后/往左）、"
		"place（place 填一个地名：场景里列出的地名、玩家起过名字的地方，或者 search 找到的东西的名字，原样照抄）、latlon（lat/lon 度）。"
		"然后还可以再挪一段：north_m 往北、east_m 往东（负数 = 往南/往西），对任何 where 都有效，比如“码头往北 10 米”= where=place、place=码头、north_m=10。只说了方向没说从哪儿算（“往北 20 米放…”）就是从玩家自己算：where=here。"
		"用不到的字段填 0 或空字符串，count 至少 1，size 默认 1，hour 不用时填 -1。\n"
		"规则：\n"
		"1. 按玩家的语义来：“这里/脚下”= here，“那里/前面/对面”= look，提到地名、东西的名字就用 place。“种一片树林”= 一个 place，count 15–25，radius_m 20 左右；"
		"“一排路灯”可以拆成几个地点不同的 place。复杂的要求拆成几个 action（最多 12 个）。\n"
		"2. 做不到的（比如下雨、动物、改天空颜色），actions 留空或只做能做的部分，在 reply 里简短说明。\n"
		"3. reply 用中文、以星球的口吻、一两句话，说清你做了什么、在哪里（例如“好，码头北边长出了一片松林。”）。不要列清单，不要用 Markdown。\n"
		"你是一个会先查再做的助手。每一步只回答一个 JSON 对象（不要代码块、不要别的文字），二选一：\n"
		"A) 先查一查：{\"tool\": \"search\" 或 \"look\", \"args\": {...}}\n"
		"   - search：args = {\"query\": \"地名或东西的名字\"}。在玩家的星球上找叫这个名字（或名字里有这个词）的地方和东西：地名、起过名字的地方、秋千、长椅、备忘屏、火箭站、之前许愿造的东西……"
		"返回它们的名字、离玩家多远、在哪个方向。找到后用 where=place、place=返回的名字指它。\n"
		"   - look：args = 一个地点（字段和 action 的一样：where、place、forward_m、right_m、north_m、east_m、lat、lon）再加 radius_m。"
		"返回那里是陆地还是水、海拔、坡度、附近有什么（建筑、树、石头、之前造的东西、叫得出名字的东西）。用来确认一个地方放不放得下。\n"
		"B) 做完了：{\"reply\": \"...\", \"actions\": [...]}。\n"
		"玩家说的地点在场景里已经写清楚的（这里、前面、家门口、码头、列出的地名），直接回答 B，不要多查。"
		"玩家提到场景里没有的名字（“秋千旁边”“我那块备忘屏前面”“之前种的松林”），先 search；不确定那里能不能放，就 look。最多查 4 次，查完一定给出 B。");

	static const TCHAR* SchemaJson = TEXT(R"JSON({
  "type": "object",
  "required": ["reply", "actions"],
  "properties": {
    "reply": { "type": "string" },
    "actions": {
      "type": "array",
      "items": {
        "type": "object",
        "required": ["op", "kind", "where"],
        "properties": {
          "op": { "type": "string", "enum": ["place", "remove", "terrain", "time", "style", "undo", "mark", "unmark"] },
          "kind": { "type": "string" },
          "where": { "type": "string", "enum": ["look", "here", "offset", "place", "latlon"] },
          "place": { "type": "string" },
          "forward_m": { "type": "number" },
          "right_m": { "type": "number" },
          "north_m": { "type": "number" },
          "east_m": { "type": "number" },
          "lat": { "type": "number" },
          "lon": { "type": "number" },
          "count": { "type": "integer" },
          "radius_m": { "type": "number" },
          "size": { "type": "number" },
          "height_m": { "type": "number" },
          "color": { "type": "string" },
          "hour": { "type": "number" }
        }
      }
    }
  }
})JSON");

	static FString ToJson(const TSharedRef<FJsonObject>& O)
	{
		FString S;
		TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> W = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&S);
		FJsonSerializer::Serialize(O, W);
		return S;
	}

	static TSharedPtr<FJsonObject> FromJson(const FString& S)
	{
		TSharedPtr<FJsonObject> O;
		TSharedRef<TJsonReader<TCHAR>> R = TJsonReaderFactory<TCHAR>::Create(S);
		if (!FJsonSerializer::Deserialize(R, O)) return nullptr;
		return O;
	}

	static const TCHAR* ClaudeUrl = TEXT("https://api.anthropic.com/v1/messages");
	static const TCHAR* ClaudeModel = TEXT("claude-opus-5-5");
	static const TCHAR* SiliconFlowUrl = TEXT("https://api.siliconflow.cn/v1/chat/completions");
	static const TCHAR* SiliconFlowModel = TEXT("deepseek-ai/DeepSeek-V3.2");

	static bool IsClaudeKey(const FString& Key) { return Key.StartsWith(TEXT("sk-ant-")); }

	/** A setting from [TinyPlanet.God], or Default when it is missing or empty. */
	static FString Setting(const TCHAR* Name, const TCHAR* Default)
	{
		FString V;
		if (GConfig) GConfig->GetString(Section, Name, V, GGameUserSettingsIni);
		V.TrimStartAndEndInline();
		return V.IsEmpty() ? FString(Default) : V;
	}

	/** The JSON object out of a chat answer: past any <think> part, without ```json fences or words around it. */
	static FString JsonPart(FString S)
	{
		const int32 Think = S.Find(TEXT("</think>"));
		if (Think != INDEX_NONE) S.RightChopInline(Think + 8);
		const int32 A = S.Find(TEXT("{"));
		const int32 B = S.Find(TEXT("}"), ESearchCase::CaseSensitive, ESearchDir::FromEnd);
		return A != INDEX_NONE && B > A ? S.Mid(A, B - A + 1) : S;
	}

	static bool ActionsFromJson(const TSharedPtr<FJsonObject>& Root, PlanetGod::FAnswer& Out)
	{
		if (!Root.IsValid()) return false;
		Root->TryGetStringField(TEXT("reply"), Out.Reply);
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (!Root->TryGetArrayField(TEXT("actions"), Arr)) return !Out.Reply.IsEmpty();
		for (const TSharedPtr<FJsonValue>& V : *Arr)
		{
			const TSharedPtr<FJsonObject>* O = nullptr;
			if (!V.IsValid() || !V->TryGetObject(O)) continue;
			FGodAction A;
			(*O)->TryGetStringField(TEXT("op"), A.Op);
			(*O)->TryGetStringField(TEXT("kind"), A.Kind);
			PlanetGod::ReadWhere(*O, A);
			(*O)->TryGetStringField(TEXT("color"), A.Color);
			(*O)->TryGetNumberField(TEXT("count"), A.Count);
			(*O)->TryGetNumberField(TEXT("radius_m"), A.RadiusM);
			(*O)->TryGetNumberField(TEXT("size"), A.Size);
			(*O)->TryGetNumberField(TEXT("height_m"), A.HeightM);
			(*O)->TryGetNumberField(TEXT("hour"), A.Hour);
			A.Op = A.Op.ToLower();
			if (A.Op != TEXT("mark") && A.Op != TEXT("unmark")) A.Kind = A.Kind.ToLower();   // a place's name stays as said
			if (A.Op.IsEmpty()) continue;
			Out.Actions.Add(A);
			if (Out.Actions.Num() >= 12) break;
		}
		return true;
	}

	// ---------------- The keyword reader ----------------

	static bool Has(const FString& S, std::initializer_list<const TCHAR*> Words)
	{
		for (const TCHAR* W : Words) if (S.Contains(W)) return true;
		return false;
	}

	/** Chinese numerals to digits ("二十五棵" -> "25棵", "两盏" -> "2盏"). */
	static FString NormalizeNumbers(const FString& In)
	{
		auto Digit = [](TCHAR C) -> int32
		{
			switch (C)
			{
			case TEXT('零'): return 0; case TEXT('一'): return 1; case TEXT('二'): case TEXT('两'): return 2; case TEXT('三'): return 3;
			case TEXT('四'): return 4; case TEXT('五'): return 5; case TEXT('六'): return 6; case TEXT('七'): return 7;
			case TEXT('八'): return 8; case TEXT('九'): return 9; default: return -1;
			}
		};
		FString Out;
		for (int32 i = 0; i < In.Len();)
		{
			const TCHAR C = In[i];
			if (Digit(C) >= 0 || C == TEXT('十') || C == TEXT('百'))
			{
				int32 Total = 0, Cur = -1, j = i;
				bool bAny = false;
				for (; j < In.Len(); ++j)
				{
					const TCHAR D = In[j];
					if (Digit(D) >= 0) { Cur = Digit(D); bAny = true; }
					else if (D == TEXT('十')) { Total += (Cur < 0 ? 1 : Cur) * 10; Cur = -1; bAny = true; }
					else if (D == TEXT('百')) { Total += (Cur < 0 ? 1 : Cur) * 100; Cur = -1; bAny = true; }
					else break;
				}
				if (Cur > 0) Total += Cur;
				if (bAny) { Out += FString::FromInt(Total); i = j; continue; }
			}
			Out.AppendChar(C);
			++i;
		}
		return Out;
	}

	/** The first number before one of the units ("5棵", "20米"), or -1. */
	static double NumberBefore(const FString& S, const FString& UnitsAlt)
	{
		FRegexPattern P(FString::Printf(TEXT("(\\d+(?:\\.\\d+)?)\\s*(?:%s)"), *UnitsAlt));
		FRegexMatcher M(P, S);
		return M.FindNext() ? FCString::Atod(*M.GetCaptureGroup(1)) : -1.0;
	}
	static double NumberAfter(const FString& S, const FString& WordsAlt)
	{
		FRegexPattern P(FString::Printf(TEXT("(?:%s)\\s*(\\d+(?:\\.\\d+)?)"), *WordsAlt));
		FRegexMatcher M(P, S);
		return M.FindNext() ? FCString::Atod(*M.GetCaptureGroup(1)) : -1.0;
	}

	static FString ColorWord(const FString& S)
	{
		struct FC { const TCHAR* Word; const TCHAR* Hex; };
		static const FC Colors[] = {
			{ TEXT("粉"), TEXT("#f2a0c0") }, { TEXT("红"), TEXT("#d94a3d") }, { TEXT("橙"), TEXT("#f0913a") }, { TEXT("金"), TEXT("#e8c25a") },
			{ TEXT("黄"), TEXT("#f2d14b") }, { TEXT("绿"), TEXT("#5cb85c") }, { TEXT("青"), TEXT("#4cc2c4") }, { TEXT("蓝"), TEXT("#4a7fd9") },
			{ TEXT("紫"), TEXT("#9a6cd9") }, { TEXT("白"), TEXT("#f2f2ee") }, { TEXT("黑"), TEXT("#2a2a2e") }, { TEXT("灰"), TEXT("#8c8c90") },
			{ TEXT("棕"), TEXT("#8a5a3a") }, { TEXT("木"), TEXT("#a8794e") },
		};
		for (const FC& C : Colors) if (S.Contains(FString(C.Word) + TEXT("色")) || S.Contains(FString(C.Word) + TEXT("的"))) return C.Hex;
		for (const FC& C : Colors) if (S.Contains(C.Word) && FCString::Strcmp(C.Word, TEXT("木")) != 0 && FCString::Strcmp(C.Word, TEXT("金")) != 0) return C.Hex;
		return FString();
	}

	static void Locate(const FString& S, FGodAction& A, bool bThing, const TArray<FString>& Places)
	{
		// "往北 10 米 / 东边 5 米": from wherever the rest says
		const double North = NumberAfter(S, TEXT("往北|向北|北边|北面")), South = NumberAfter(S, TEXT("往南|向南|南边|南面"));
		const double East = NumberAfter(S, TEXT("往东|向东|东边|东面")), West = NumberAfter(S, TEXT("往西|向西|西边|西面"));
		A.NorthM = (North >= 0 ? North : 0.0) - (South >= 0 ? South : 0.0);
		A.EastM = (East >= 0 ? East : 0.0) - (West >= 0 ? West : 0.0);
		// A place the player named before, or one of the planet's: the longest name that appears wins
		FString Best;
		for (const FString& N : Places) if (N.Len() >= 2 && S.Contains(N) && N.Len() > Best.Len()) Best = N;
		if (!Best.IsEmpty())
		{
			A.Where = TEXT("place"); A.Place = Best;
			return;
		}
		const double Fwd = NumberAfter(S, TEXT("往前|向前|前面|前方"));
		const double Back = NumberAfter(S, TEXT("往后|向后|后面|身后"));
		const double Left = NumberAfter(S, TEXT("往左|向左|左边|左侧"));
		const double Right = NumberAfter(S, TEXT("往右|向右|右边|右侧"));
		if (Fwd >= 0 || Back >= 0 || Left >= 0 || Right >= 0)
		{
			A.Where = TEXT("offset");
			A.ForwardM = (Fwd >= 0 ? Fwd : 0.0) - (Back >= 0 ? Back : 0.0);
			A.RightM = (Right >= 0 ? Right : 0.0) - (Left >= 0 ? Left : 0.0);
		}
		else if (Has(S, { TEXT("家门口"), TEXT("家旁边"), TEXT("家附近"), TEXT("别墅"), TEXT("家里"), TEXT("家边") }) || (S.Contains(TEXT("家")) && !S.Contains(TEXT("大家"))))
		{
			A.Where = TEXT("place"); A.Place = TEXT("家门口");
		}
		else if (S.Contains(TEXT("码头")))
		{
			A.Where = TEXT("place"); A.Place = TEXT("码头");
		}
		else if (S.Contains(TEXT("火箭")))
		{
			A.Where = TEXT("place"); A.Place = TEXT("火箭站");
		}
		else if (Has(S, { TEXT("这里"), TEXT("这儿"), TEXT("脚下"), TEXT("身边"), TEXT("我旁边"), TEXT("周围"), TEXT("我这") }))
		{
			A.Where = TEXT("here");
			// right on top of you would be inside you: a few steps ahead
			if (bThing) { A.Where = TEXT("offset"); A.ForwardM = 4.0; }
		}
		else if (Has(S, { TEXT("左边"), TEXT("左侧") })) { A.Where = TEXT("offset"); A.RightM = -8.0; }
		else if (Has(S, { TEXT("右边"), TEXT("右侧") })) { A.Where = TEXT("offset"); A.RightM = 8.0; }
		else if (Has(S, { TEXT("后面"), TEXT("身后") })) { A.Where = TEXT("offset"); A.ForwardM = -8.0; }
		// "往北 20 米放…" with nothing else: twenty metres north of the player, not of the spot in view
		else A.Where = (A.NorthM != 0.0 || A.EastM != 0.0) ? TEXT("here") : TEXT("look");
	}
}

namespace PlanetGod
{
	using namespace PlanetGodDetail;

	// ---- This player's own model settings: Saved/Users/<id>/AiSettings.json (a file of their own, so it
	// lasts on a phone too, and no other name can see it) ----
	struct FAiSettings
	{
		FString Dir;            // whose (the user folder they were read from)
		FString Provider;       // siliconflow / claude / offline / custom, empty = pick by the keys
		FString SfKey, ClKey, SfModel, ClModel;
		FString CuUrl, CuKey, CuModel, CuName;   // 其他 AI (OpenAI-compatible)
	};

	static FAiSettings& Ai()
	{
		static FAiSettings S;
		const FString Dir = PlanetUser::Dir();
		if (S.Dir == Dir) return S;
		S = FAiSettings();
		S.Dir = Dir;
		FString Text;
		const FString File = Dir / TEXT("AiSettings.json");
		if (FFileHelper::LoadFileToString(Text, *File))
		{
			if (const TSharedPtr<FJsonObject> O = FromJson(Text))
			{
				O->TryGetStringField(TEXT("provider"), S.Provider);
				O->TryGetStringField(TEXT("siliconflow_key"), S.SfKey);
				O->TryGetStringField(TEXT("claude_key"), S.ClKey);
				O->TryGetStringField(TEXT("siliconflow_model"), S.SfModel);
				O->TryGetStringField(TEXT("claude_model"), S.ClModel);
				O->TryGetStringField(TEXT("custom_url"), S.CuUrl);
				O->TryGetStringField(TEXT("custom_key"), S.CuKey);
				O->TryGetStringField(TEXT("custom_model"), S.CuModel);
				O->TryGetStringField(TEXT("custom_name"), S.CuName);
			}
		}
		else if (GConfig)
		{
			// A key pasted before there were user settings lived in the settings file: move it here
			FString Old;
			GConfig->GetString(*PlanetUser::Section(Section), TEXT("ApiKey"), Old, GGameUserSettingsIni);
			Old.TrimStartAndEndInline();
			if (!Old.IsEmpty())
			{
				(IsClaudeKey(Old) ? S.ClKey : S.SfKey) = Old;
				S.Provider = IsClaudeKey(Old) ? TEXT("claude") : TEXT("siliconflow");
				TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
				O->SetStringField(TEXT("provider"), S.Provider);
				O->SetStringField(IsClaudeKey(Old) ? TEXT("claude_key") : TEXT("siliconflow_key"), Old);
				if (FFileHelper::SaveStringToFile(ToJson(O), *File, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
				{
					GConfig->RemoveKey(*PlanetUser::Section(Section), TEXT("ApiKey"), GGameUserSettingsIni);
					GConfig->Flush(false, GGameUserSettingsIni);
				}
			}
		}
		return S;
	}

	static void SaveAi()
	{
		const FAiSettings& S = Ai();
		TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetStringField(TEXT("provider"), S.Provider);
		O->SetStringField(TEXT("siliconflow_key"), S.SfKey);
		O->SetStringField(TEXT("claude_key"), S.ClKey);
		O->SetStringField(TEXT("siliconflow_model"), S.SfModel);
		O->SetStringField(TEXT("claude_model"), S.ClModel);
		O->SetStringField(TEXT("custom_url"), S.CuUrl);
		O->SetStringField(TEXT("custom_key"), S.CuKey);
		O->SetStringField(TEXT("custom_model"), S.CuModel);
		O->SetStringField(TEXT("custom_name"), S.CuName);
		if (!FFileHelper::SaveStringToFile(ToJson(O), *(S.Dir / TEXT("AiSettings.json")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
		{
			UE_LOG(LogTemp, Warning, TEXT("[God] could not save the model settings in %s"), *S.Dir);
		}
	}

	static FString EnvKey(EGodProvider P)
	{
		if (P == EGodProvider::Custom || P == EGodProvider::Offline) return FString();
		return FPlatformMisc::GetEnvironmentVariable(P == EGodProvider::Claude ? TEXT("ANTHROPIC_API_KEY") : TEXT("SILICONFLOW_API_KEY")).TrimStartAndEnd();
	}

	/** The key (or model) slot for P in the settings. */
	static FString& KeySlot(EGodProvider P) { FAiSettings& S = Ai(); return P == EGodProvider::Claude ? S.ClKey : P == EGodProvider::Custom ? S.CuKey : S.SfKey; }
	static FString& ModelSlot(EGodProvider P) { FAiSettings& S = Ai(); return P == EGodProvider::Claude ? S.ClModel : P == EGodProvider::Custom ? S.CuModel : S.SfModel; }

	// ---- 其他 AI ----
	const TArray<FPreset>& Presets()
	{
		// Addresses from each service's OpenAI-compatible endpoint. A model only where the name is a lasting alias;
		// elsewhere the player types the model their account has.
		static const TArray<FPreset> List = {
			{ TEXT("DeepSeek"), TEXT("https://api.deepseek.com/chat/completions"), TEXT("deepseek-chat") },
			{ TEXT("通义千问"), TEXT("https://dashscope.aliyuncs.com/compatible-mode/v1/chat/completions"), TEXT("qwen-plus") },
			{ TEXT("Kimi"), TEXT("https://api.moonshot.cn/v1/chat/completions"), TEXT("") },
			{ TEXT("智谱"), TEXT("https://open.bigmodel.cn/api/paas/v4/chat/completions"), TEXT("") },
			{ TEXT("豆包"), TEXT("https://ark.cn-beijing.volces.com/api/v3/chat/completions"), TEXT("") },
			{ TEXT("OpenAI"), TEXT("https://api.openai.com/v1/chat/completions"), TEXT("") },
			{ TEXT("Gemini"), TEXT("https://generativelanguage.googleapis.com/v1beta/openai/chat/completions"), TEXT("") },
			{ TEXT("OpenRouter"), TEXT("https://openrouter.ai/api/v1/chat/completions"), TEXT("") },
			{ TEXT("Ollama（本机）"), TEXT("http://localhost:11434/v1/chat/completions"), TEXT("") },
		};
		return List;
	}

	/** https anywhere; plain http only to this machine or the home network (a key must not cross the internet in the clear). */
	static bool UrlAllowed(const FString& Url, FString& OutError)
	{
		if (Url.StartsWith(TEXT("https://"))) return true;
		if (!Url.StartsWith(TEXT("http://"))) { OutError = TEXT("地址要以 https:// 开头。"); return false; }
		FString Host = Url.Mid(7);
		int32 Cut = INDEX_NONE;
		if (Host.FindChar(TEXT('/'), Cut)) Host.LeftInline(Cut);
		if (Host.StartsWith(TEXT("["))) { if (Host.FindChar(TEXT(']'), Cut)) Host = Host.Mid(1, Cut - 1); }
		else if (Host.FindChar(TEXT(':'), Cut)) Host.LeftInline(Cut);
		Host.ToLowerInline();
		bool bLocal = Host == TEXT("localhost") || Host == TEXT("127.0.0.1") || Host == TEXT("::1") || Host.EndsWith(TEXT(".local"))
			|| Host.StartsWith(TEXT("192.168.")) || Host.StartsWith(TEXT("10."));
		if (Host.StartsWith(TEXT("172.")))
		{
			const int32 Second = FCString::Atoi(*Host.Mid(4));
			bLocal |= Second >= 16 && Second <= 31;
		}
		if (!bLocal) OutError = TEXT("网上的服务要用 https:// 地址（http:// 只给本机或家里局域网的服务用，比如 Ollama）。");
		return bLocal;
	}

	static FString NormalizeUrl(FString Url)
	{
		Url.TrimStartAndEndInline();
		while (Url.EndsWith(TEXT("/"))) Url.LeftChopInline(1);
		if (!Url.IsEmpty() && !Url.EndsWith(TEXT("/chat/completions"))) Url += TEXT("/chat/completions");
		return Url;
	}

	FString GetCustomUrl() { return Ai().CuUrl; }

	bool SetCustomUrl(const FString& InUrl, FString& OutError)
	{
		const FString Url = NormalizeUrl(InUrl);
		if (Url.IsEmpty()) { OutError = TEXT("先填地址。"); return false; }
		if (!UrlAllowed(Url, OutError)) return false;
		FAiSettings& S = Ai();
		if (S.CuUrl != Url)
		{
			S.CuUrl = Url;
			S.CuName.Reset();
			for (const FPreset& P : Presets()) if (Url == P.Url) S.CuName = P.Name;
		}
		SaveAi();
		return true;
	}

	void ApplyPreset(int32 Index)
	{
		if (!Presets().IsValidIndex(Index)) return;
		const FPreset& P = Presets()[Index];
		FAiSettings& S = Ai();
		if (S.CuUrl != P.Url) S.CuKey.Reset();   // another service's key would be refused (and should not be sent there)
		S.CuUrl = P.Url;
		S.CuName = P.Name;
		S.CuModel = P.Model;
		S.Provider = TEXT("custom");
		SaveAi();
	}

	FString CustomName()
	{
		const FAiSettings& S = Ai();
		if (!S.CuName.IsEmpty()) return S.CuName;
		FString Host = S.CuUrl;
		int32 Cut = Host.Find(TEXT("://"));
		if (Cut != INDEX_NONE) Host.RightChopInline(Cut + 3);
		if (Host.FindChar(TEXT('/'), Cut)) Host.LeftInline(Cut);
		return Host.IsEmpty() ? FString(TEXT("其他 AI")) : Host;
	}

	// ---- Named places ----
	struct FPlaceFile { FString Dir; TArray<FSavedPlace> List; };
	static FPlaceFile& PlaceFile()
	{
		static FPlaceFile F;
		const FString Dir = PlanetUser::WorldDir();   // the names belong to the planet being played
		if (F.Dir == Dir) return F;
		F = FPlaceFile();
		F.Dir = Dir;
		FString Text;
		if (FFileHelper::LoadFileToString(Text, *(Dir / TEXT("Places.json"))))
		{
			const TSharedPtr<FJsonObject> O = FromJson(Text);
			const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
			if (O.IsValid() && O->TryGetArrayField(TEXT("places"), Arr))
			{
				for (const TSharedPtr<FJsonValue>& V : *Arr)
				{
					const TSharedPtr<FJsonObject>* P = nullptr;
					if (!V.IsValid() || !V->TryGetObject(P)) continue;
					FSavedPlace Sp;
					(*P)->TryGetStringField(TEXT("name"), Sp.Name);
					(*P)->TryGetNumberField(TEXT("lat"), Sp.Lat);
					(*P)->TryGetNumberField(TEXT("lon"), Sp.Lon);
					if (!Sp.Name.IsEmpty()) F.List.Add(Sp);
				}
			}
		}
		return F;
	}

	static void SavePlaces()
	{
		const FPlaceFile& F = PlaceFile();
		TArray<TSharedPtr<FJsonValue>> Arr;
		for (const FSavedPlace& Sp : F.List)
		{
			TSharedRef<FJsonObject> P = MakeShared<FJsonObject>();
			P->SetStringField(TEXT("name"), Sp.Name);
			P->SetNumberField(TEXT("lat"), Sp.Lat);
			P->SetNumberField(TEXT("lon"), Sp.Lon);
			Arr.Add(MakeShared<FJsonValueObject>(P));
		}
		TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetArrayField(TEXT("places"), Arr);
		if (!FFileHelper::SaveStringToFile(ToJson(O), *(F.Dir / TEXT("Places.json")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
		{
			UE_LOG(LogTemp, Warning, TEXT("[God] could not save the named places in %s"), *F.Dir);
		}
	}

	const TArray<FSavedPlace>& GetPlaces() { return PlaceFile().List; }

	void SetPlace(const FString& InName, double Lat, double Lon)
	{
		const FString Name = InName.TrimStartAndEnd().Left(24);
		if (Name.IsEmpty()) return;
		TArray<FSavedPlace>& L = PlaceFile().List;
		FSavedPlace* Old = L.FindByPredicate([&](const FSavedPlace& P) { return P.Name == Name; });
		if (Old) { Old->Lat = Lat; Old->Lon = Lon; }
		else if (L.Num() < 60) L.Add({ Name, Lat, Lon });
		SavePlaces();
	}

	bool RemovePlace(const FString& Name)
	{
		const FSavedPlace* P = FindPlace(Name);
		if (!P) return false;
		const FString Exact = P->Name;
		PlaceFile().List.RemoveAll([&](const FSavedPlace& X) { return X.Name == Exact; });
		SavePlaces();
		return true;
	}

	const FSavedPlace* FindPlace(const FString& InName)
	{
		const FString N = InName.TrimStartAndEnd();
		if (N.IsEmpty()) return nullptr;
		const TArray<FSavedPlace>& L = PlaceFile().List;
		for (const FSavedPlace& P : L) if (P.Name == N) return &P;
		const FSavedPlace* Best = nullptr;
		for (const FSavedPlace& P : L)
		{
			if (P.Name.Len() >= 2 && (N.Contains(P.Name) || P.Name.Contains(N)) && (!Best || P.Name.Len() > Best->Name.Len())) Best = &P;
		}
		return Best;
	}

	void ReadWhere(const TSharedPtr<FJsonObject>& O, FGodAction& A)
	{
		if (!O.IsValid()) return;
		O->TryGetStringField(TEXT("where"), A.Where);
		O->TryGetStringField(TEXT("place"), A.Place);
		O->TryGetNumberField(TEXT("forward_m"), A.ForwardM);
		O->TryGetNumberField(TEXT("right_m"), A.RightM);
		O->TryGetNumberField(TEXT("north_m"), A.NorthM);
		O->TryGetNumberField(TEXT("east_m"), A.EastM);
		O->TryGetNumberField(TEXT("lat"), A.Lat);
		O->TryGetNumberField(TEXT("lon"), A.Lon);
		A.Where = A.Where.IsEmpty() ? FString(TEXT("look")) : A.Where.ToLower();
		// A name without "where": that place
		if (A.Where == TEXT("look") && !A.Place.IsEmpty() && !O->HasField(TEXT("where"))) A.Where = TEXT("place");
	}

	EGodProvider GetProvider()
	{
		const FAiSettings& S = Ai();
		if (S.Provider == TEXT("offline")) return EGodProvider::Offline;
		if (S.Provider == TEXT("claude")) return EGodProvider::Claude;
		if (S.Provider == TEXT("custom")) return EGodProvider::Custom;
		if (S.Provider == TEXT("siliconflow")) return EGodProvider::SiliconFlow;
		// Not chosen yet: whichever has a key
		if (!S.SfKey.IsEmpty()) return EGodProvider::SiliconFlow;
		if (!S.ClKey.IsEmpty()) return EGodProvider::Claude;
		if (!EnvKey(EGodProvider::Claude).IsEmpty() && EnvKey(EGodProvider::SiliconFlow).IsEmpty()) return EGodProvider::Claude;
		return EGodProvider::SiliconFlow;
	}

	void SetProvider(EGodProvider P)
	{
		Ai().Provider = P == EGodProvider::Offline ? TEXT("offline") : P == EGodProvider::Claude ? TEXT("claude") : P == EGodProvider::Custom ? TEXT("custom") : TEXT("siliconflow");
		SaveAi();
	}

	FString ProviderLabel(EGodProvider P)
	{
		return P == EGodProvider::Offline ? TEXT("不用大模型") : P == EGodProvider::Claude ? TEXT("Claude") : P == EGodProvider::Custom ? CustomName() : TEXT("硅基流动");
	}

	FString GetKeyFor(EGodProvider P)
	{
		if (P == EGodProvider::Offline) return FString();
		const FString& Saved = KeySlot(P);
		return Saved.IsEmpty() ? EnvKey(P) : Saved;
	}

	void SetKeyFor(EGodProvider P, const FString& Key)
	{
		if (P == EGodProvider::Offline) return;
		KeySlot(P) = Key.TrimStartAndEnd();
		SaveAi();
	}

	FString KeyHint(EGodProvider P)
	{
		if (P == EGodProvider::Offline) return FString();
		const FString& Saved = KeySlot(P);
		if (!Saved.IsEmpty()) return FString::Printf(TEXT("已存：%s…%s"), *Saved.Left(3), *Saved.Right(4));
		if (!EnvKey(P).IsEmpty()) return TEXT("用的是环境变量里的钥匙");
		return P == EGodProvider::Custom ? TEXT("还没有钥匙（本机的服务，比如 Ollama，可以不要）") : TEXT("还没有钥匙");
	}

	FString DefaultModel(EGodProvider P)
	{
		if (P == EGodProvider::Custom || P == EGodProvider::Offline) return FString();   // 其他 AI: the player says which
		return P == EGodProvider::Claude ? Setting(TEXT("Model"), ClaudeModel) : Setting(TEXT("SiliconFlowModel"), SiliconFlowModel);
	}

	FString GetModelFor(EGodProvider P)
	{
		if (P == EGodProvider::Offline) return FString();
		const FString& M = ModelSlot(P);
		return M.IsEmpty() ? DefaultModel(P) : M;
	}

	void SetModelFor(EGodProvider P, const FString& Model)
	{
		if (P == EGodProvider::Offline) return;
		FString M = Model.TrimStartAndEnd();
		if (M == DefaultModel(P)) M.Reset();
		ModelSlot(P) = M;
		SaveAi();
	}

	FString GetApiKey() { return GetKeyFor(GetProvider()); }

	bool LooksLikeKey(const FString& Text)
	{
		const FString T = Text.TrimStartAndEnd();
		if (!T.StartsWith(TEXT("sk-")) || T.Len() < 20) return false;
		for (const TCHAR C : T) if (FChar::IsWhitespace(C) || C > 127) return false;
		return true;
	}

	FString GetProviderName() { return ProviderLabel(GetProvider()); }

	void SetApiKey(const FString& Key)
	{
		const FString K = Key.TrimStartAndEnd();
		if (K.IsEmpty())
		{
			SetKeyFor(GetProvider(), FString());
			return;
		}
		// The key says whose it is: sk-ant- = Claude, any other = SiliconFlow
		const EGodProvider P = IsClaudeKey(K) ? EGodProvider::Claude : EGodProvider::SiliconFlow;
		(P == EGodProvider::Claude ? Ai().ClKey : Ai().SfKey) = K;
		Ai().Provider = P == EGodProvider::Claude ? TEXT("claude") : TEXT("siliconflow");
		SaveAi();
	}

	/** Is P set up enough to ask: a key, or for 其他 AI an address and a model (a local service may need no key). */
	static bool Ready(EGodProvider P)
	{
		if (P == EGodProvider::Offline) return false;
		if (P == EGodProvider::Custom) return !Ai().CuUrl.IsEmpty() && !GetModelFor(P).IsEmpty();
		return !GetKeyFor(P).IsEmpty();
	}

	bool HasApiKey() { return Ready(GetProvider()); }

	FString GetModel() { return GetModelFor(GetProvider()); }

	static FString UrlFor(EGodProvider P)
	{
		if (P == EGodProvider::Custom) return Ai().CuUrl;
		return P == EGodProvider::Claude ? Setting(TEXT("ApiUrl"), ClaudeUrl) : Setting(TEXT("SiliconFlowUrl"), SiliconFlowUrl);
	}

	static FString GetUrl() { return UrlFor(GetProvider()); }

	/** What a refused request means, in a sentence (Who = 硅基流动 / Claude). */
	static FString ErrorText(const FString& Who, int32 Code, const TSharedPtr<FJsonObject>& Root)
	{
		// {"error": {"message": ...}} (Anthropic / OpenAI style) or {"code": 20015, "message": ...} (SiliconFlow)
		FString Msg;
		const TSharedPtr<FJsonObject>* Err = nullptr;
		if (Root.IsValid() && Root->TryGetObjectField(TEXT("error"), Err)) (*Err)->TryGetStringField(TEXT("message"), Msg);
		if (Msg.IsEmpty() && Root.IsValid()) Root->TryGetStringField(TEXT("message"), Msg);
		const FString Tail = Msg.IsEmpty() ? FString() : TEXT("：") + Msg.Left(140);
		if (Code == 401) return FString::Printf(TEXT("钥匙不对（%s拒绝了这把 API key）。"), *Who);
		if (Code == 402 || Code == 403) return FString::Printf(TEXT("%s不让用（HTTP %d%s）——看看账户余额，或者这个模型要不要实名 / 开通。"), *Who, Code, *Tail);
		if (Code == 404) return FString::Printf(TEXT("%s找不到这个地址或模型（HTTP 404%s）。"), *Who, *Tail);
		if (Code == 429) return FString::Printf(TEXT("说得太快了（%s限流），等几秒再说。"), *Who);
		return FString::Printf(TEXT("%s回了 HTTP %d%s"), *Who, Code, *Tail);
	}

	struct FChatMsg { FString Role, Text; };
	/** Done(ok, the answer's text, what went wrong, why it stopped). bConnected false in Error = no network. */
	using FChatDone = TFunction<void(bool bOk, bool bConnected, const FString& Text, const FString& Error, const FString& Finish)>;

	/** One request to P: Claude's Messages API, or an OpenAI-style chat/completions call for everyone else.
	 *  bJson asks for a JSON answer where the service can promise one; bExtras also sends the optional fields
	 *  (JSON mode, 硅基流动's enable_thinking) — a service that refuses one of them (HTTP 400) is asked again without. */
	static void SendChat(EGodProvider P, const FString& System, const TArray<FChatMsg>& Msgs, int32 MaxTokens, bool bJson, bool bExtras, FChatDone Done)
	{
		const FString Key = GetKeyFor(P);
		const FString Model = GetModelFor(P);
		const FString Who = ProviderLabel(P);
		const bool bClaude = P == EGodProvider::Claude;
		TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
		Body->SetStringField(TEXT("model"), Model);
		Body->SetNumberField(TEXT("max_tokens"), MaxTokens);
		TArray<TSharedPtr<FJsonValue>> Arr;
		auto Add = [&Arr](const FString& Role, const FString& Text)
		{
			TSharedRef<FJsonObject> M = MakeShared<FJsonObject>();
			M->SetStringField(TEXT("role"), Role);
			M->SetStringField(TEXT("content"), Text);
			Arr.Add(MakeShared<FJsonValueObject>(M));
		};
		if (bClaude)
		{
			if (!System.IsEmpty()) Body->SetStringField(TEXT("system"), System);
			Body->SetStringField(TEXT("fallbacks"), TEXT("default"));   // a refused request gets another model's answer (beta header below)
			TSharedRef<FJsonObject> Cfg = MakeShared<FJsonObject>();
			Cfg->SetStringField(TEXT("effort"), TEXT("low"));          // short requests: answer quickly
			Body->SetObjectField(TEXT("output_config"), Cfg);
		}
		else
		{
			if (!System.IsEmpty()) Add(TEXT("system"), System);
			Body->SetNumberField(TEXT("temperature"), 0.3);
			Body->SetBoolField(TEXT("stream"), false);
			if (bExtras && bJson)
			{
				TSharedRef<FJsonObject> Fmt = MakeShared<FJsonObject>();
				Fmt->SetStringField(TEXT("type"), TEXT("json_object"));
				Body->SetObjectField(TEXT("response_format"), Fmt);
			}
			if (bExtras && P == EGodProvider::SiliconFlow) Body->SetBoolField(TEXT("enable_thinking"), false);
		}
		for (const FChatMsg& M : Msgs) Add(M.Role, M.Text);
		Body->SetArrayField(TEXT("messages"), Arr);

		TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Req = FHttpModule::Get().CreateRequest();
		Req->SetURL(UrlFor(P));
		Req->SetVerb(TEXT("POST"));
		Req->SetHeader(TEXT("content-type"), TEXT("application/json"));
		if (bClaude)
		{
			Req->SetHeader(TEXT("x-api-key"), Key);
			Req->SetHeader(TEXT("anthropic-version"), TEXT("2026-10-21"));
			Req->SetHeader(TEXT("anthropic-beta"), TEXT("server-side-fallback-2026-07-01"));
		}
		else if (!Key.IsEmpty()) Req->SetHeader(TEXT("authorization"), TEXT("Bearer ") + Key);
		Req->SetContentAsString(ToJson(Body));
		Req->SetTimeout(90.f);
		Req->OnProcessRequestComplete().BindLambda([P, System, Msgs, MaxTokens, bJson, bExtras, bClaude, Who, Done](FHttpRequestPtr, FHttpResponsePtr Resp, bool bConnected)
		{
			if (!bConnected || !Resp.IsValid())
			{
				Done(false, false, FString(), FString::Printf(TEXT("连不上%s（检查一下网络和地址）。"), *Who), FString());
				return;
			}
			const int32 Code = Resp->GetResponseCode();
			const TSharedPtr<FJsonObject> Root = FromJson(Resp->GetContentAsString());
			if (Code == 400 && bExtras && !bClaude)
			{
				UE_LOG(LogTemp, Log, TEXT("[God] %s refused the optional fields, asking again without: %s"), *Who, *Resp->GetContentAsString().Left(300));
				SendChat(P, System, Msgs, MaxTokens, bJson, false, Done);
				return;
			}
			if (Code != 200 || !Root.IsValid())
			{
				UE_LOG(LogTemp, Warning, TEXT("[God] %s HTTP %d: %s"), *Who, Code, *Resp->GetContentAsString().Left(600));
				Done(false, true, FString(), ErrorText(Who, Code, Root), FString());
				return;
			}
			FString Text, Finish;
			const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
			if (Root->TryGetArrayField(TEXT("choices"), Arr) && Arr->Num() > 0)
			{
				const TSharedPtr<FJsonObject>* C = nullptr;
				const TSharedPtr<FJsonObject>* M = nullptr;
				if ((*Arr)[0].IsValid() && (*Arr)[0]->TryGetObject(C))
				{
					(*C)->TryGetStringField(TEXT("finish_reason"), Finish);
					if ((*C)->TryGetObjectField(TEXT("message"), M)) (*M)->TryGetStringField(TEXT("content"), Text);
				}
			}
			else if (Root->TryGetArrayField(TEXT("content"), Arr))
			{
				Root->TryGetStringField(TEXT("stop_reason"), Finish);
				for (const TSharedPtr<FJsonValue>& B : *Arr)
				{
					const TSharedPtr<FJsonObject>* O = nullptr;
					FString Type;
					if (B.IsValid() && B->TryGetObject(O) && (*O)->TryGetStringField(TEXT("type"), Type) && Type == TEXT("text")) (*O)->TryGetStringField(TEXT("text"), Text);
				}
			}
			if (Finish == TEXT("refusal"))
			{
				Done(false, true, FString(), TEXT("这个我不能做。"), Finish);
				return;
			}
			Done(true, true, Text, FString(), Finish);
		});
		Req->ProcessRequest();
	}

	void TestConnection(TFunction<void(bool bOk, const FString& Message)> Done)
	{
		const EGodProvider P = GetProvider();
		if (P == EGodProvider::Offline) { Done(false, TEXT("现在选的是「不用大模型」：许愿只认简单的说法。")); return; }
		if (P == EGodProvider::Custom)
		{
			if (Ai().CuUrl.IsEmpty()) { Done(false, TEXT("还没填地址：选一家，或者把那家的 OpenAI 兼容地址填进来。")); return; }
			if (GetModelFor(P).IsEmpty()) { Done(false, TEXT("还没填模型名：照那家的文档填一个你开通了的模型。")); return; }
		}
		else if (GetKeyFor(P).IsEmpty()) { Done(false, FString::Printf(TEXT("还没有%s的钥匙：先粘贴进来保存。"), *ProviderLabel(P))); return; }
		const FString Who = ProviderLabel(P), Model = GetModelFor(P);
		SendChat(P, FString(), { { TEXT("user"), TEXT("只回复两个字：你好") } }, 32, false, true,
			[Done, Who, Model](bool bOk, bool, const FString& Text, const FString& Error, const FString&)
			{
				if (!bOk) { Done(false, Error); return; }
				FString T = Text;
				const int32 Think = T.Find(TEXT("</think>"));
				if (Think != INDEX_NONE) T.RightChopInline(Think + 8);
				T = T.TrimStartAndEnd().Left(30);
				UE_LOG(LogTemp, Log, TEXT("[God] test ok: %s %s"), *Who, *Model);
				Done(true, FString::Printf(TEXT("连上了：%s 的 %s 回答「%s」。"), *Who, *Model, T.IsEmpty() ? TEXT("……") : *T));
			});
	}

	bool ParseColor(const FString& In, FLinearColor& Out)
	{
		FString S = In.TrimStartAndEnd();
		if (S.IsEmpty()) return false;
		if (!S.StartsWith(TEXT("#"))) S = ColorWord(S);
		if (S.Len() != 7 || !S.StartsWith(TEXT("#"))) return false;
		const FColor C = FColor::FromHex(S);
		Out = FLinearColor::FromSRGBColor(C);
		return true;
	}

	bool ParseOffline(const FString& Raw, FAnswer& Out, const TArray<FString>& Places)
	{
		Out = FAnswer();
		Out.Source = TEXT("offline");
		const FString S = NormalizeNumbers(Raw.TrimStartAndEnd());
		if (S.IsEmpty()) return false;
		FGodAction A;

		// "记住这里叫秘密花园" / "把那里叫做小广场" / "忘掉秘密花园"
		{
			FRegexMatcher M(FRegexPattern(TEXT("(?:记住|记下|标记)?(这里|这儿|脚下|那里|那儿|前面)(?:就)?(?:叫做|叫作|叫|命名为|起名叫)[「“\"]?([^」”\"，。！!,.\\s]{1,12})")), S);
			if (M.FindNext() && !Has(M.GetCaptureGroup(2), { TEXT("什么"), TEXT("啥"), TEXT("哪") }))
			{
				const FString Spot = M.GetCaptureGroup(1);
				A.Op = TEXT("mark");
				A.Kind = M.GetCaptureGroup(2);
				A.Where = Has(Spot, { TEXT("那"), TEXT("前面") }) ? TEXT("look") : TEXT("here");
				Out.Actions.Add(A);
				Out.Reply = FString::Printf(TEXT("好，我记住了，这里叫「%s」。"), *A.Kind);
				return Out.bOk = true;
			}
			FRegexMatcher F(FRegexPattern(TEXT("(?:忘掉|忘记|删掉|不要)(?:地名)?[「“\"]?([^」”\"，。！!,.\\s]{2,12})[」”\"]?(?:这个(?:名字|地名))?$")), S);
			if (F.FindNext() && FindPlace(F.GetCaptureGroup(1)))
			{
				A.Op = TEXT("unmark");
				A.Kind = F.GetCaptureGroup(1);
				Out.Actions.Add(A);
				Out.Reply = FString::Printf(TEXT("好，忘掉「%s」了。"), *A.Kind);
				return Out.bOk = true;
			}
		}

		if (Has(S, { TEXT("撤销"), TEXT("撤回"), TEXT("恢复原样"), TEXT("还原"), TEXT("不要了") }))
		{
			A.Op = TEXT("undo");
			Out.Actions.Add(A);
			Out.Reply = TEXT("好，收回刚才的改动。");
			return Out.bOk = true;
		}
		if (Has(S, { TEXT("卡通") }) || (Has(S, { TEXT("写实"), TEXT("真实") }) && Has(S, { TEXT("画风"), TEXT("风格"), TEXT("变"), TEXT("换") })))
		{
			A.Op = TEXT("style");
			A.Kind = S.Contains(TEXT("卡通")) ? TEXT("toon") : TEXT("real");
			Out.Actions.Add(A);
			Out.Reply = A.Kind == TEXT("toon") ? TEXT("好，世界换成卡通的样子。") : TEXT("好，世界回到写实的样子。");
			return Out.bOk = true;
		}
		{
			double Hour = NumberBefore(S, TEXT("点|时"));
			// "暗一点 / 快一点" = a little, not one o'clock
			if (FMath::IsNearlyEqual(Hour, 1.0) && Raw.Contains(TEXT("一点")) && !Has(Raw, { TEXT("一点钟"), TEXT("凌晨"), TEXT("半夜"), TEXT("下午一点"), TEXT("中午一点") })) Hour = -1.0;
			if (Hour >= 0 && Hour <= 24 && Has(S, { TEXT("下午"), TEXT("晚上") }) && Hour < 12) Hour += 12;
			if (Hour < 0)
			{
				if (Has(S, { TEXT("半夜"), TEXT("深夜"), TEXT("午夜") })) Hour = 0.5;
				else if (Has(S, { TEXT("日出"), TEXT("清晨"), TEXT("早上"), TEXT("早晨"), TEXT("天亮"), TEXT("白天") })) Hour = S.Contains(TEXT("白天")) ? 11.0 : 6.8;
				else if (Has(S, { TEXT("中午"), TEXT("正午") })) Hour = 12.5;
				else if (Has(S, { TEXT("下午") })) Hour = 15.5;
				else if (Has(S, { TEXT("傍晚"), TEXT("黄昏"), TEXT("日落"), TEXT("夕阳") })) Hour = 18.6;
				else if (Has(S, { TEXT("晚上"), TEXT("夜晚"), TEXT("天黑"), TEXT("夜里"), TEXT("黑夜") })) Hour = 21.5;
				else if (Has(S, { TEXT("暗") })) Hour = 19.0;
				else if (Has(S, { TEXT("亮") })) Hour = 11.0;
			}
			const bool bTimeTalk = Has(S, { TEXT("变成"), TEXT("调到"), TEXT("切到"), TEXT("换成"), TEXT("让天"), TEXT("天"), TEXT("时间"), TEXT("现在是") });
			if (Hour >= 0 && bTimeTalk && !Has(S, { TEXT("种"), TEXT("放"), TEXT("山"), TEXT("湖"), TEXT("灯") }))
			{
				A.Op = TEXT("time");
				A.Hour = Hour;
				Out.Actions.Add(A);
				Out.Reply = TEXT("好，时间流到你要的时候。");
				return Out.bOk = true;
			}
		}

		const bool bRemove = Has(S, { TEXT("砍"), TEXT("删"), TEXT("移除"), TEXT("清除"), TEXT("清掉"), TEXT("去掉"), TEXT("拔"), TEXT("拿走"), TEXT("搬走"), TEXT("清理"), TEXT("消失") });
		if (bRemove)
		{
			A.Op = TEXT("remove");
			A.Kind = Has(S, { TEXT("树") }) ? TEXT("tree") : Has(S, { TEXT("灌木"), TEXT("草丛") }) ? TEXT("bush") : Has(S, { TEXT("石") }) ? TEXT("rock")
				: Has(S, { TEXT("花") }) ? TEXT("flower") : Has(S, { TEXT("造的"), TEXT("放的"), TEXT("变出来"), TEXT("方块"), TEXT("球"), TEXT("柱"), TEXT("灯"), TEXT("小屋") }) ? TEXT("made") : TEXT("all");
			const double R = NumberBefore(S, TEXT("米"));
			A.RadiusM = R > 0 ? R : 12.0;
			Locate(S, A, false, Places);
			Out.Actions.Add(A);
			Out.Reply = TEXT("好，清掉了。");
			return Out.bOk = true;
		}

		const bool bDig = Has(S, { TEXT("挖"), TEXT("湖"), TEXT("池塘"), TEXT("水塘"), TEXT("坑"), TEXT("凹") });
		const bool bRaise = !bDig && Has(S, { TEXT("山"), TEXT("垫高"), TEXT("隆起"), TEXT("土丘"), TEXT("抬高"), TEXT("升高"), TEXT("小坡"), TEXT("高地") });
		if (bDig || bRaise)
		{
			A.Op = TEXT("terrain");
			const bool bBig = Has(S, { TEXT("大"), TEXT("高高"), TEXT("巨") }), bSmall = Has(S, { TEXT("小") });
			if (bRaise)
			{
				A.Kind = TEXT("hill");
				A.HeightM = bBig ? 16.0 : bSmall ? 4.0 : 8.0;
				A.RadiusM = bBig ? 32.0 : bSmall ? 10.0 : 18.0;
			}
			else
			{
				const bool bLake = Has(S, { TEXT("湖"), TEXT("池塘"), TEXT("水塘") });
				A.Kind = bLake ? TEXT("lake") : TEXT("pit");
				A.HeightM = bLake ? -(bBig ? 9.0 : 6.0) : -(bBig ? 6.0 : 3.0);
				A.RadiusM = bLake ? (bBig ? 30.0 : bSmall ? 10.0 : 18.0) : (bBig ? 12.0 : 6.0);
			}
			const double H = FMath::Max(NumberBefore(S, TEXT("米高|米深")), NumberAfter(S, TEXT("高|深")));
			if (H > 0) A.HeightM = bRaise ? H : -H;
			Locate(S, A, false, Places);
			Out.Actions.Add(A);
			Out.Reply = bRaise ? TEXT("好，地面慢慢隆了起来。") : TEXT("好，地面陷了下去。");
			return Out.bOk = true;
		}

		struct FK { const TCHAR* Word; const TCHAR* Kind; int32 Default; };
		static const FK Kinds[] = {
			{ TEXT("松"), TEXT("pine"), 1 }, { TEXT("棕榈"), TEXT("palm"), 1 }, { TEXT("椰子"), TEXT("palm"), 1 }, { TEXT("桉"), TEXT("eucalyptus"), 1 },
			{ TEXT("橡"), TEXT("oak"), 1 }, { TEXT("灌木"), TEXT("bush"), 3 }, { TEXT("草丛"), TEXT("bush"), 3 }, { TEXT("森林"), TEXT("tree"), 20 },
			{ TEXT("树"), TEXT("tree"), 1 }, { TEXT("石"), TEXT("rock"), 1 }, { TEXT("花"), TEXT("flower"), 12 }, { TEXT("路灯"), TEXT("lamp"), 1 },
			{ TEXT("灯"), TEXT("lamp"), 1 }, { TEXT("小屋"), TEXT("hut"), 1 }, { TEXT("房子"), TEXT("hut"), 1 }, { TEXT("屋"), TEXT("hut"), 1 },
			{ TEXT("方块"), TEXT("block"), 1 }, { TEXT("箱子"), TEXT("block"), 1 }, { TEXT("立方体"), TEXT("block"), 1 }, { TEXT("柱"), TEXT("pillar"), 1 },
			{ TEXT("锥"), TEXT("cone"), 1 }, { TEXT("球"), TEXT("ball"), 1 },
		};
		for (const FK& K : Kinds)
		{
			if (!S.Contains(K.Word)) continue;
			A.Op = TEXT("place");
			A.Kind = K.Kind;
			A.Count = K.Default;
			// "一片 / 一排 / 一群" mean many, not one (read before the numbers are turned into digits)
			const bool bMany = Has(Raw, { TEXT("一片"), TEXT("一排"), TEXT("一群"), TEXT("一堆"), TEXT("一些"), TEXT("很多"), TEXT("好多"), TEXT("一大片") });
			const double N = bMany ? -1.0 : NumberBefore(S, TEXT("棵|株|块|颗|朵|盏|座|个|根|间|栋"));
			if (N > 0) A.Count = FMath::Clamp(int32(N), 1, 40);
			else if (bMany || Has(S, { TEXT("一片"), TEXT("很多"), TEXT("一群"), TEXT("一堆"), TEXT("好多"), TEXT("一些"), TEXT("几") })) A.Count = FMath::Max(A.Count, S.Contains(TEXT("几")) ? 4 : 12);
			if (S.Contains(TEXT("森林")) || S.Contains(TEXT("树林"))) { A.Count = FMath::Max(A.Count, 18); A.RadiusM = 22.0; }
			if (S.Contains(TEXT("花海")) || S.Contains(TEXT("花田"))) { A.Count = 40; A.RadiusM = 12.0; }
			if (Has(S, { TEXT("巨大"), TEXT("超大"), TEXT("很大") })) A.Size = 2.5;
			else if (S.Contains(TEXT("大"))) A.Size = 1.6;
			else if (S.Contains(TEXT("小")) && A.Kind != TEXT("hut")) A.Size = 0.6;
			A.Color = ColorWord(S);
			Locate(S, A, true, Places);
			Out.Actions.Add(A);
			Out.Reply = TEXT("好。");
			return Out.bOk = true;
		}
		return false;
	}

	// ---------------- The agent ----------------

	static constexpr int32 MaxLookups = 4;
	static constexpr int32 MaxCalls = MaxLookups + 2;   // the lookups, the answer, and one "that wasn't JSON" retry

	struct FAgentRun
	{
		EGodProvider P = EGodProvider::SiliconFlow;
		FString Say, System, Source;
		TArray<FString> Places;
		TArray<FChatMsg> Msgs;
		FToolFn Tool;
		TFunction<void(const FString&)> OnStep;
		TFunction<void(const FAnswer&)> Done;
		int32 Calls = 0, Lookups = 0;
		bool bFixed = false;
	};

	static void AgentFail(const TSharedRef<FAgentRun>& R, const FString& Reply)
	{
		FAnswer A;
		A.Source = R->Source;
		A.Reply = Reply;
		R->Done(A);
	}

	static void AgentStep(TSharedRef<FAgentRun> R)
	{
		++R->Calls;
		SendChat(R->P, R->System, R->Msgs, 4096, true, true, [R](bool bOk, bool bConnected, const FString& Text, const FString& Error, const FString& Finish)
		{
			if (!bOk)
			{
				// No network: the keyword reader still knows the common requests
				FAnswer A;
				if (!bConnected && ParseOffline(R->Say, A, R->Places))
				{
					A.Reply = FString::Printf(TEXT("（连不上%s，用简单的方式理解了你的话）"), *ProviderLabel(R->P)) + A.Reply;
					R->Done(A);
					return;
				}
				AgentFail(R, bConnected ? Error + (Error.EndsWith(TEXT("不能做。")) ? TEXT("") : TEXT("（用户设置里可以换钥匙、换模型，按「测试连接」看看）"))
					: FString::Printf(TEXT("我听不见远方的声音（%s）"), *Error));
				return;
			}
			const FString Json = JsonPart(Text);
			const TSharedPtr<FJsonObject> O = FromJson(Json);
			if (!O.IsValid())
			{
				if (!R->bFixed && R->Calls < MaxCalls && Finish != TEXT("length") && Finish != TEXT("max_tokens"))
				{
					R->bFixed = true;
					R->Msgs.Add({ TEXT("assistant"), Text.Left(2000) });
					R->Msgs.Add({ TEXT("user"), TEXT("上一条不是一个合法的 JSON 对象。请只回答一个 JSON 对象，不要别的文字。") });
					AgentStep(R);
					return;
				}
				UE_LOG(LogTemp, Warning, TEXT("[God] unreadable answer (%s): %s"), *Finish, *Text.Left(600));
				AgentFail(R, Finish == TEXT("length") || Finish == TEXT("max_tokens") ? TEXT("我想得太久，没想完。换个简单点的说法？") : TEXT("我没想明白，再说一次？"));
				return;
			}

			// A lookup: answer it and go on
			FString ToolName;
			if (O->TryGetStringField(TEXT("tool"), ToolName) && !ToolName.IsEmpty() && !O->HasField(TEXT("actions")))
			{
				R->Msgs.Add({ TEXT("assistant"), Json });
				if (R->Lookups >= MaxLookups || R->Calls >= MaxCalls - 1 || !R->Tool)
				{
					if (R->Calls >= MaxCalls) { AgentFail(R, TEXT("我查来查去没想好，换个说法试试？")); return; }
					R->Msgs.Add({ TEXT("user"), TEXT("不能再查了。现在就给出最终答案：{\"reply\": ..., \"actions\": [...]}") });
					AgentStep(R);
					return;
				}
				++R->Lookups;
				TSharedPtr<FJsonObject> Args;
				const TSharedPtr<FJsonObject>* ArgsObj = nullptr;
				Args = O->TryGetObjectField(TEXT("args"), ArgsObj) ? *ArgsObj : O;
				ToolName.ToLowerInline();
				const FString Result = R->Tool(ToolName, Args);
				if (R->OnStep)
				{
					FString Q;
					if (ToolName == TEXT("search")) { Args->TryGetStringField(TEXT("query"), Q); R->OnStep(FString::Printf(TEXT("找了找「%s」"), *Q.Left(20))); }
					else
					{
						Args->TryGetStringField(TEXT("place"), Q);
						R->OnStep(Q.IsEmpty() ? FString(TEXT("看了看那里")) : FString::Printf(TEXT("看了看「%s」那边"), *Q.Left(20)));
					}
				}
				UE_LOG(LogTemp, Log, TEXT("[God] lookup %d: %s -> %s"), R->Lookups, *Json.Left(300), *Result.Left(300));
				R->Msgs.Add({ TEXT("user"), FString::Printf(TEXT("[%s 的结果]\n%s%s"), *ToolName, *Result,
					R->Lookups >= MaxLookups ? TEXT("\n（查询次数用完了，下一步必须给出最终答案）") : TEXT("")) });
				AgentStep(R);
				return;
			}

			FAnswer A;
			A.Source = R->Source;
			if (!ActionsFromJson(O, A))
			{
				UE_LOG(LogTemp, Warning, TEXT("[God] answer without reply/actions: %s"), *Json.Left(600));
				AgentFail(R, TEXT("我没想明白，再说一次？"));
				return;
			}
			UE_LOG(LogTemp, Log, TEXT("[God] %s answered after %d lookup(s), %d action(s)"), *R->Source, R->Lookups, A.Actions.Num());
			A.bOk = true;
			R->Done(A);
		});
	}

	void Interpret(const FString& Say, const FString& Context, const TArray<TPair<FString, FString>>& History, bool bForceOffline,
		TFunction<void(const FAnswer&)> Done, FToolFn Tool, TFunction<void(const FString&)> OnStep, const TArray<FString>& Places)
	{
		const EGodProvider P = GetProvider();
		if (bForceOffline || !Ready(P))
		{
			FAnswer A;
			if (!ParseOffline(Say, A, Places))
			{
				A.bOk = false;
				A.Reply = !Ready(P)
					? TEXT("我没听懂。（还没设置好大模型，现在只认得简单的说法：种树、放石头、堆座山、挖个湖、清掉这里的树、变成傍晚、记住这里叫…、撤销……）")
					: TEXT("我没听懂，换个说法试试？");
			}
			Done(A);
			return;
		}

		TSharedRef<FAgentRun> R = MakeShared<FAgentRun>();
		R->P = P;
		R->Say = Say;
		R->Places = Places;
		R->Tool = Tool;
		R->OnStep = OnStep;
		R->Done = Done;
		R->Source = P == EGodProvider::Claude ? TEXT("claude") : P == EGodProvider::Custom ? TEXT("custom") : TEXT("siliconflow");
		R->System = FString(SystemPrompt) + TEXT("\n最终答案 B 的格式（JSON Schema）：\n") + SchemaJson;
		// Earlier exchanges go in as text, so every turn of the conversation itself stays JSON
		FString Past;
		for (const TPair<FString, FString>& H : History) Past += FString::Printf(TEXT("玩家：%s\n你：%s\n"), *H.Key, *H.Value);
		R->Msgs.Add({ TEXT("user"), FString::Printf(TEXT("%s[场景]\n%s\n[玩家说]\n%s"),
			Past.IsEmpty() ? TEXT("") : *FString::Printf(TEXT("[之前的对话]\n%s"), *Past), *Context, *Say) });
		AgentStep(R);
	}
}
