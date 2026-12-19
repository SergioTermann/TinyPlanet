// "Talk to the world": what you say is turned into a short list of edits (plant, remove, raise or dig the
// ground, change the hour or the look, name a place), either by a large language model (硅基流动, Claude or any
// OpenAI-compatible service) or, without one, by a small keyword reader. The model works as a small agent: before
// answering it may look things up on the planet (search for a place or thing by name, look at what is at a spot),
// through a plain JSON step protocol that any chat model can follow. PlanetGod.cpp = understanding and the agent
// loop, PlanetGodWorld.cpp = the edits, PlanetGodPanel.cpp = the talk box, the lookups and carrying the edits out
// where you meant.
#pragma once

#include "CoreMinimal.h"

/** One thing the world is asked to do (the fields Claude fills in; unused ones keep their defaults). */
struct FGodAction
{
	FString Op;      // place / remove / terrain / time / style / undo / mark (name a place) / unmark
	FString Kind;    // what (see PlanetGod.cpp: tree, pine, rock, lamp, hill, lake, toon ...); for mark/unmark the name
	FString Where = TEXT("look");   // look / here / offset / place / latlon
	FString Place;   // a named place when Where == place
	FString Color;   // #rrggbb or empty
	double ForwardM = 0.0, RightM = 0.0, Lat = 0.0, Lon = 0.0;
	double NorthM = 0.0, EastM = 0.0;   // then this far north / east of that spot (negative = south / west)
	int32 Count = 1;
	double RadiusM = 0.0, Size = 1.0, HeightM = 0.0, Hour = -1.0;
};

/** Who understands the wishes: chosen in the user settings, kept per player. */
enum class EGodProvider : uint8 { SiliconFlow, Claude, Offline, Custom /* any OpenAI-compatible chat/completions service */ };

namespace PlanetGod
{
	/** What came back: the world's answer and the edits, or an error (bOk false, Reply says why). */
	struct FAnswer
	{
		bool bOk = false;
		FString Reply;
		TArray<FGodAction> Actions;
		FString Source;   // "claude" / "offline"
	};

	/** A lookup the agent asked for (Tool = search / look, Args = its JSON arguments); returns what was found, in
	 *  words. Runs on the game thread. */
	using FToolFn = TFunction<FString(const FString& Tool, const TSharedPtr<class FJsonObject>& Args)>;

	/** Understands Say (Context = where you are and what is around, History = the last exchanges, Places = the names
	 *  the keyword reader may match). With a model this is a short agent loop: Tool answers its lookups and OnStep
	 *  hears about each one ("查了查「码头」"). Calls Done on the game thread, right away for the offline reader. */
	void Interpret(const FString& Say, const FString& Context, const TArray<TPair<FString, FString>>& History, bool bForceOffline,
		TFunction<void(const FAnswer&)> Done, FToolFn Tool = nullptr, TFunction<void(const FString&)> OnStep = nullptr,
		const TArray<FString>& Places = TArray<FString>());

	/** The keyword reader (no network): common requests in Chinese. False = it didn't understand. */
	bool ParseOffline(const FString& Say, FAnswer& Out, const TArray<FString>& Places = TArray<FString>());

	/** The location fields of an action or a lookup ("where", "place", "forward_m", ... "north_m", "east_m"). */
	void ReadWhere(const TSharedPtr<class FJsonObject>& O, FGodAction& A);

	// ---- Places this player has named ("记住这里叫秘密花园"): Saved/Users/<id>/Places.json, on the home planet ----
	struct FSavedPlace { FString Name; double Lat = 0.0, Lon = 0.0; };
	const TArray<FSavedPlace>& GetPlaces();
	/** Adds or moves the place called Name. */
	void SetPlace(const FString& Name, double Lat, double Lon);
	/** False if there was no such place. */
	bool RemovePlace(const FString& Name);
	/** The saved place Name means (exact, else one name containing the other), or null. */
	const FSavedPlace* FindPlace(const FString& Name);

	// ---- The user settings (Saved/Users/<id>/AiSettings.json: this player's own, on this device only) ----
	EGodProvider GetProvider();
	void SetProvider(EGodProvider P);
	/** 硅基流动 / Claude / 不用大模型 */
	FString ProviderLabel(EGodProvider P);
	/** The saved key, else SILICONFLOW_API_KEY / ANTHROPIC_API_KEY from the environment. */
	FString GetKeyFor(EGodProvider P);
	/** Saves (empty = removes) this player's key for P. */
	void SetKeyFor(EGodProvider P, const FString& Key);
	/** "已存：sk-…abcd", "用的是环境变量里的钥匙" or "还没有钥匙" — never the key itself. */
	FString KeyHint(EGodProvider P);
	FString DefaultModel(EGodProvider P);
	FString GetModelFor(EGodProvider P);
	/** Saves this player's model for P (empty or the default = the default). */
	void SetModelFor(EGodProvider P, const FString& Model);
	// ---- 其他 AI: any service speaking the OpenAI chat/completions protocol ----
	struct FPreset { const TCHAR* Name; const TCHAR* Url; const TCHAR* Model; };
	/** DeepSeek, 通义千问, Kimi, 智谱, 豆包, OpenAI, Gemini, OpenRouter, Ollama (本机): the address filled in, and a model
	 *  where the name is a lasting one (else the player types the model they have). */
	const TArray<FPreset>& Presets();
	/** Picks preset i: its address, its model (if it has one) and its name, and makes 其他 AI the chosen provider. */
	void ApplyPreset(int32 Index);
	FString GetCustomUrl();
	/** Saves the address (".../v1" gets "/chat/completions" added). False + Error when it is not https (plain http only
	 *  for this machine or the home network, e.g. Ollama). */
	bool SetCustomUrl(const FString& Url, FString& OutError);
	/** The name shown for 其他 AI (the preset's, or the address's host). */
	FString CustomName();

	/** One tiny request with the chosen provider, key and model; Done(ok, what happened) on the game thread. */
	void TestConnection(TFunction<void(bool bOk, const FString& Message)> Done);

	/** The key for the chosen provider. SetApiKey: a pasted key (sk-ant- = Claude, other sk- = SiliconFlow),
	 *  saved for that provider and made the chosen one; empty = removes the chosen provider's key. */
	FString GetApiKey();
	void SetApiKey(const FString& Key);
	bool HasApiKey();
	/** Does this look like an API key someone pasted (sk-..., no spaces)? */
	bool LooksLikeKey(const FString& Text);
	/** ProviderLabel(GetProvider()). */
	FString GetProviderName();
	/** The chosen provider's model. */
	FString GetModel();

	/** "#rrggbb" or a colour word -> linear colour; false if neither. */
	bool ParseColor(const FString& In, FLinearColor& Out);
}
