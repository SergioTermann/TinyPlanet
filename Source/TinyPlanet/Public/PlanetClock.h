#pragma once

#include "CoreMinimal.h"

/** Daylight-saving rule of a city (computed from the UTC date, no tz database needed). */
enum class EPlanetDst : uint8 { None, US, EU, AU, NZ, Chile, Egypt };

struct FPlanetCity
{
	const TCHAR* Key;        // stable English name (saved in the config)
	const TCHAR* Name;       // shown in the UI
	const TCHAR* Region;
	float Lat, Lon;          // degrees, north / east positive
	float StdOffset;         // standard UTC offset in hours
	EPlanetDst Dst;
};

/**
 * World clock: local time of real cities (with their daylight-saving rules) and the real position of
 * the sun there (azimuth / elevation), so the planet's sky can match any place on Earth right now.
 */
namespace PlanetClock
{
	const TArray<FPlanetCity>& Cities();
	int32 FindCity(const FString& Key);

	/** UTC offset in hours at that UTC instant, including daylight saving. */
	float UtcOffset(const FPlanetCity& City, const FDateTime& Utc);
	bool IsDst(const FPlanetCity& City, const FDateTime& Utc);
	FDateTime LocalTime(const FPlanetCity& City, const FDateTime& Utc);

	/** Sun elevation and azimuth (degrees; azimuth from north towards east) at a place and UTC instant. */
	void SunPosition(const FDateTime& Utc, float LatDeg, float LonDeg, float& OutElevation, float& OutAzimuth);

	/** The city whose current offset matches this computer's clock (for "local time"); INDEX_NONE if none. */
	int32 GuessComputerCity();
	/** This computer's current UTC offset in hours. */
	float ComputerUtcOffset();
}
