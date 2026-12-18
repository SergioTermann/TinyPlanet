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

	/** The API key: the one saved in the game settings ([TinyPlanet.God] ApiKey, per player), else ANTHROPIC_API_KEY,
	 *  else SILICONFLOW_API_KEY. An sk-ant- key talks to Claude; any other talks to SiliconFlow (硅基流动) through the
	 *  OpenAI-style chat/completions API (or whatever SiliconFlowUrl points at). */
	FString GetApiKey();
	void SetApiKey(const FString& Key);
	bool HasApiKey();
	/** Does this look like an API key someone pasted (sk-..., no spaces)? */
	bool LooksLikeKey(const FString& Text);
	/** "Claude" or "硅基流动": who the current key talks to. */
	FString GetProviderName();
	/** The model for the current key: [TinyPlanet.God] Model (Claude) or SiliconFlowModel. */
	FString GetModel();

	/** "#rrggbb" or a colour word -> linear colour; false if neither. */
	bool ParseColor(const FString& In, FLinearColor& Out);
}
