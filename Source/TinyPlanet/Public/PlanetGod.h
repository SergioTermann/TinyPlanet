// "Talk to the world": what you say is turned into a short list of edits (plant, remove, raise or dig the
// ground, change the hour or the look), either by Claude (with your API key) or, without one, by a small
// keyword reader. PlanetGod.cpp = understanding, PlanetGodWorld.cpp = the edits, PlanetGodPanel.cpp = the
// talk box and carrying the edits out where you meant.
#pragma once

#include "CoreMinimal.h"

/** One thing the world is asked to do (the fields Claude fills in; unused ones keep their defaults). */
struct FGodAction
{
	FString Op;      // place / remove / terrain / time / style / undo
	FString Kind;    // what (see PlanetGod.cpp: tree, pine, rock, lamp, hill, lake, toon ...)
	FString Where = TEXT("look");   // look / here / offset / place / latlon
	FString Place;   // a named place when Where == place
	FString Color;   // #rrggbb or empty
	double ForwardM = 0.0, RightM = 0.0, Lat = 0.0, Lon = 0.0;
	int32 Count = 1;
	double RadiusM = 0.0, Size = 1.0, HeightM = 0.0, Hour = -1.0;
};

/** Who understands the wishes: chosen in the user settings, kept per player. */
enum class EGodProvider : uint8 { SiliconFlow, Claude, Offline };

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

	/** Understands Say (Context = where you are and what is around, History = the last exchanges). Calls Done on the
	 *  game thread, right away for the offline reader. */
	void Interpret(const FString& Say, const FString& Context, const TArray<TPair<FString, FString>>& History, bool bForceOffline,
		TFunction<void(const FAnswer&)> Done);

	/** The keyword reader (no network): common requests in Chinese. False = it didn't understand. */
	bool ParseOffline(const FString& Say, FAnswer& Out);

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
