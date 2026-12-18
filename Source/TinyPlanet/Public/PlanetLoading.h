// The loading screen: while a level loads (the app starting, logging in, switching people) the game thread is busy
// building the planet, so the engine's movie player paints this on its own thread: a dotted little globe turning
// under a ring and a moon, twinkling stars, the name of the step being built and a progress bar.
// After it the character plays the way in (the camera diving from space down to you), see APlanetCharacter::TickIntro.
#pragma once

#include "CoreMinimal.h"

namespace PlanetLoading
{
	/** Sets the loading screen up for the next level load (the first one when the game starts, and every OpenLevel). */
	void ShowForNextLoad();

	/** What is being built now and how far along the load is (0..1). Called from the game thread while it builds. */
	void SetStage(const FString& Text, float Progress);

	/** Shows / hides the same picture over the running game (the API's loading_preview, to look at it and photograph it). */
	void Preview(bool bShow);

	/** The background's colours, top and bottom: the way in starts from the bottom one. */
	FLinearColor SkyTop();
	FLinearColor SkyBottom();
}
