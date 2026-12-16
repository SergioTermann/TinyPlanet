#include "TinyPlanetGameMode.h"
#include "PlanetWorld.h"
#include "PlanetCharacter.h"
#include "PlanetPlayerController.h"
#include "PlanetHUD.h"
#include "EngineUtils.h"

ATinyPlanetGameMode::ATinyPlanetGameMode()
{
	DefaultPawnClass = APlanetCharacter::StaticClass();
	PlayerControllerClass = APlanetPlayerController::StaticClass();
	HUDClass = APlanetHUD::StaticClass();
}

APlanetWorld* ATinyPlanetGameMode::GetOrSpawnPlanet()
{
	for (TActorIterator<APlanetWorld> It(GetWorld()); It; ++It)
	{
		if (!It->IsSatellite()) return *It;   // you start on the home planet
	}
	// Works on any empty map: spawn the planet if the level doesn't contain one.
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	return GetWorld()->SpawnActor<APlanetWorld>(APlanetWorld::StaticClass(), FTransform::Identity, Params);
}

void ATinyPlanetGameMode::RestartPlayer(AController* NewPlayer)
{
	APlanetWorld* Planet = GetOrSpawnPlanet();
	if (!Planet || !NewPlayer)
	{
		Super::RestartPlayer(NewPlayer);
		return;
	}

	FVector Up = Planet->FindSpawnDirection();
	FVector Pos = Planet->GetSurfacePoint(Up) + Up * 250.f;
	if (Planet->HasHome())
	{
		Pos = Planet->GetPlayerStart();
		Up = (Pos - Planet->GetPlanetCenter()).GetSafeNormal();
	}
	// Face the house if there is one.
	const FVector Facing = Planet->HasHome() ? Planet->GetHomeViewTarget() - Pos : FVector::ForwardVector;
	const FRotator Rot = FRotationMatrix::MakeFromZX(Up, Facing).Rotator();
	RestartPlayerAtTransform(NewPlayer, FTransform(Rot, Pos));
}
