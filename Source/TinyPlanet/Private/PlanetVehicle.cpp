#include "PlanetVehicle.h"
#include "PlanetAudio.h"
#include "Components/AudioComponent.h"

void APlanetVehicle::TickEngineSound(float DeltaSeconds, const TCHAR* Name, float TopSpeed, float Volume)
{
	if (!EngineLoop && Driver) EngineLoop = PlanetAudio::MakeLoop(GetRootComponent(), Name, 4500.f);
	if (!EngineLoop) return;
	// idle when someone is in it; louder and higher with speed and when the pedal is down
	const float Rev = FMath::Clamp(FMath::Abs(Speed) / FMath::Max(TopSpeed, 1.f), 0.f, 1.3f);
	const float Pedal = FMath::Abs(Throttle);
	const float V = Driver ? Volume * (0.45f + 0.35f * Rev + 0.2f * Pedal) : 0.f;
	const float Pitch = 0.75f + 0.9f * Rev + 0.12f * Pedal + (bBoost ? 0.08f : 0.f);
	PlanetAudio::DriveLoop(EngineLoop, V, Pitch, DeltaSeconds, Driver ? 2.5f : 0.8f);
}
