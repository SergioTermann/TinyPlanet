#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "PlanetWaypoint.generated.h"

class APlanetWorld;
class UStaticMeshComponent;
class UPointLightComponent;
class UMaterialInstanceDynamic;

/**
 * A teleport tower: a stepped hexagonal stone plinth, a tapered pillar with glowing seams and a crystal floating
 * above it inside a slowly turning ring. Walk up to one to light it up; lit towers can be picked on the star
 * map (M) to travel there instantly. Which towers are lit is saved between sessions.
 */
UCLASS()
class TINYPLANET_API APlanetWaypoint : public AActor
{
	GENERATED_BODY()

public:
	APlanetWaypoint();
	virtual void Tick(float DeltaSeconds) override;

	/** Places the towers on the planet: one by the villa, one by the dock, and a handful spread over the rest. */
	static void SpawnAll(APlanetWorld* Planet, TArray<APlanetWaypoint*>& Out);
	/** Where the towers already lit in the save stand (unit directions), so terrain changes can keep clear of them. */
	static void LitSiteDirs(TArray<FVector>& Out);
	/** Saves which towers are lit. */
	static void SaveUnlocked(const TArray<APlanetWaypoint*>& All);

	void Init(APlanetWorld* InPlanet, const FString& InId, const FString& InName, const FString& InKind, const FVector& Front);
	void SetActive(bool bOn, bool bCelebrate);
	bool IsActive() const { return bActive; }
	const FString& GetId() const { return Id; }
	const FString& GetPlaceName() const { return PlaceName; }
	/** What kind of place it is (villa, dock, coast, forest, ...), for the map's info panel. */
	const FString& GetKind() const { return Kind; }
	FVector GetUp() const { return GetActorUpVector(); }
	/** Where a traveller appears (feet on the ground in front of the plinth) and which way they face. */
	FVector GetArrivalFeet(FVector& OutFacing) const;
	/** The crystal's world position (map icons sit here). */
	FVector GetBeacon() const;

private:
	void Build();

	UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> Root;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Tier1;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Tier2;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Pillar;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Seams;
	UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> Float;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Crystal;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Ring;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Shards;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UPointLightComponent> Light;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> GlowMID;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> CrystalMID;

	TWeakObjectPtr<APlanetWorld> Planet;
	FString Id, PlaceName, Kind;
	bool bActive = false;
	bool bElevated = false;   // stands on the sky deck: arriving does not drop you to the ground below
	float Glow = 0.f;       // 0 dormant .. 1 lit (eased)
	float Burst = 0.f;      // flash when it lights up
	float Time = 0.f;
};
