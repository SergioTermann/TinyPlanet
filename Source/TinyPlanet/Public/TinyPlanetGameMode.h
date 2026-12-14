#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "TinyPlanetGameMode.generated.h"

class APlanetWorld;

UCLASS()
class TINYPLANET_API ATinyPlanetGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ATinyPlanetGameMode();
	virtual void RestartPlayer(AController* NewPlayer) override;

private:
	APlanetWorld* GetOrSpawnPlanet();
};
