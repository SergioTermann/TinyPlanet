#pragma once

#include "CoreMinimal.h"

class USkyLightComponent;
class UWorld;

// Phones (mobile renderer): the sky light's capture of the sky comes out empty there, so shaded sides got no sky
// light at all (near-black character backs, dark grey cloud undersides). There the sky light is fed a painted
// sky instead: blue overhead, bright at the horizon, the ground's green below, turned to the player's "up".
namespace PlanetMobileSky
{
	/** Switches the sky light to the painted sky where it is wanted (and back), and keeps its zenith on Up. */
	void Update(USkyLightComponent* SkyLight, const FVector& Up);

	/** What to multiply the sky light's intensity by: the real sky follows the sun's strength and the time of
	 *  day by itself, the painted one does not. 1 where the real sky is captured. */
	float IntensityScale(float SunLux, float Day);
}
