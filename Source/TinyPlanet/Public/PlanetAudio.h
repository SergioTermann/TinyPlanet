#pragma once

#include "CoreMinimal.h"

class UAudioComponent;
class USceneComponent;

/**
 * Sound effects. Every sound is one of the synthesized waves in /Game/Audio (S_<Name>, made by
 * Tools/Sounds/make_sounds.py) and is played by that name. Sounds in the world fade out with distance;
 * looping sounds (engines, the jetpack, wind, waves) are components that are faded in and out as needed.
 * Everything played is also noted in a short log (the API's "sounds" command reads it), so the hooks can be
 * checked even when the game runs without an audio device.
 */
namespace PlanetAudio
{
	/** A one-shot at a place in the world, gone at Range cm. */
	TINYPLANET_API void Play(const UObject* Context, const TCHAR* Name, const FVector& At, float Volume = 1.f, float Pitch = 1.f, float Range = 2500.f);
	/** A one-shot heard as it is, wherever you are (the interface, your own body). */
	TINYPLANET_API void Play2D(const UObject* Context, const TCHAR* Name, float Volume = 1.f, float Pitch = 1.f);
	/** One of Base1..BaseCount at random, with the pitch shaken a little (footsteps, keys, birds). */
	TINYPLANET_API void PlayVariant(const UObject* Context, const TCHAR* Base, int32 Count, const FVector& At, float Volume = 1.f, float PitchJitter = 0.06f, float Range = 1500.f);

	/** A looping sound attached to Parent, silent until driven. b2D = not placed in the world (ambience). */
	TINYPLANET_API UAudioComponent* MakeLoop(USceneComponent* Parent, const TCHAR* Name, float Range = 3000.f, bool b2D = false);
	/** Changes what a loop plays (keeps playing if it was). */
	TINYPLANET_API void SetLoopSound(UAudioComponent* Loop, const TCHAR* Name);
	/** Eases a loop toward a volume and pitch (Rate = how fast, per second); starts it when it becomes audible and
	 *  stops it once it has faded out. */
	TINYPLANET_API void DriveLoop(UAudioComponent* Loop, float Volume, float Pitch, float DeltaSeconds, float Rate = 4.f);

	/** Master volume 0..1 (saved in GameUserSettings) and mute. */
	TINYPLANET_API float GetVolume(const UObject* Context);
	TINYPLANET_API void SetVolume(const UObject* Context, float Volume, bool bSave = true);
	TINYPLANET_API bool IsMuted(const UObject* Context);
	TINYPLANET_API void SetMuted(const UObject* Context, bool bMuted, bool bSave = true);
	/** Applies the saved volume to the audio device (once the world is up). */
	TINYPLANET_API void ApplySettings(const UObject* Context);
	/** Whether a real audio device is playing the sounds (false with -nosound). */
	TINYPLANET_API bool HasDevice(const UObject* Context);

	struct FRecent
	{
		double Time = 0.0;     // world seconds
		FString Name;
		FVector At = FVector::ZeroVector;
		bool b2D = false;
		float Volume = 1.f;
	};
	/** The sounds played lately (oldest first, up to 64). */
	TINYPLANET_API const TArray<FRecent>& GetRecent();
	/** The loops currently audible: name and volume. */
	TINYPLANET_API void GetActiveLoops(TArray<TPair<FString, float>>& Out);
}
