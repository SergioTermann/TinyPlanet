#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "PlanetSkyDeck.generated.h"

class APlanetWorld;
class APlanetCharacter;
class UStaticMeshComponent;
class UProceduralMeshComponent;
class UPointLightComponent;
class UMaterialInstanceDynamic;

/**
 * The sky deck: a rock island floating about 35 m up near the villa, with a round wooden deck on top, a railing
 * (open on the side facing home), loungers, lanterns and a potted tree. A column of light rings stands on the
 * ground beside it: step into the glowing circle and it carries you up onto the deck; the circle on the deck by
 * the opening takes you back down. A teleport tower on the deck makes it a stop on the star map too.
 */
UCLASS()
class TINYPLANET_API APlanetSkyDeck : public AActor
{
	GENERATED_BODY()

public:
	APlanetSkyDeck();
	virtual void Tick(float DeltaSeconds) override;

	static constexpr float DeckRadius = 900.f;
	static constexpr float Altitude = 3500.f;   // deck floor above the highest ground underneath

	/** Builds it. The actor stands at the floor's centre with +Z = up and +X = towards the opening (home side). */
	void Init(APlanetWorld* InPlanet);

	FVector GetUp() const { return GetActorUpVector(); }
	/** Where a teleport to the deck puts your feet, and which way you then look. */
	FVector GetArrivalFeet(FVector& OutFacing) const;
	/** Where the teleport tower stands on the deck and which way its front faces. */
	void GetTowerSpot(FVector& OutPos, FVector& OutFront) const;
	/** The glowing circle on the ground that lifts you up. */
	FVector GetPadGround() const { return PadGround; }
	bool IsLifting() const { return LiftT >= 0.f; }

	/** Deck floor height at a distance from the centre (local Z): a cap of a sphere around the planet's centre,
	 *  so the floor is level under the planet's gravity everywhere on it. */
	float FloorZ(float R) const;

private:
	void Build();
	void TickLift(float DeltaSeconds);
	FVector LocalToWorld(const FVector& L) const { return GetActorTransform().TransformPosition(L); }

	UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> Root;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> Body;       // rock, deck, railing, furniture (looks)
	UPROPERTY(Transient) TObjectPtr<UProceduralMeshComponent> Solid;  // the same triangles, hidden: what you stand on
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> Glow;       // lantern panes and the deck's lift circle
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> PadBody;    // the stone disc on the ground
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> PadGlow;    // its glowing circle
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> Rings;   // rising up the light column
	UPROPERTY(Transient) TArray<TObjectPtr<UPointLightComponent>> Lamps;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> LampMID;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> LiftMID;
	UPROPERTY(Transient) TArray<TObjectPtr<AActor>> Seats;

	TWeakObjectPtr<APlanetWorld> Planet;
	float SphereR = 0.f;          // distance from the planet's centre to the floor's centre
	FVector PadGround = FVector::ZeroVector;
	float Time = 0.f;

	// The lift: a path of feet positions, eased along; -1 = idle
	TArray<FVector> LiftPath;
	float LiftT = -1.f, LiftLen = 0.f;
	TWeakObjectPtr<APlanetCharacter> Rider;
	bool bGroundArmed = true, bDeckArmed = true;   // a circle works again once you have stepped off it
};
