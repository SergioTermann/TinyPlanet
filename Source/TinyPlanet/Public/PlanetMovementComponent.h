#pragma once

#include "CoreMinimal.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "PlanetMovementComponent.generated.h"

class APlanetWorld;

/** Character movement whose gravity always points at the nearest planet's center. */
UCLASS()
class TINYPLANET_API UPlanetMovementComponent : public UCharacterMovementComponent
{
	GENERATED_BODY()

public:
	UPlanetMovementComponent();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void BeginPlay() override;
	virtual bool ShouldRemainVertical() const override { return true; }

	/**
	 * Walking into a loose object pushes it like a person would: a limited shove (about 300 N) along the ground, never
	 * faster than you are walking. Light things go along at your pace, heavy ones barely budge. Replaces the engine's
	 * mass-blind push, which sent a 6 kg chair off at 20 m/s and flipped it from the contact point.
	 */
	virtual void ApplyImpactPhysicsForces(const FHitResult& Impact, const FVector& ImpactAcceleration, const FVector& ImpactVelocity) override;

	/** Loose objects lighter than this are never ground: you push them aside instead of climbing onto them and flipping them. */
	virtual bool IsWalkable(const FHitResult& Hit) const override;
	static constexpr float MinStandMass = 10.f;    // kg

	static constexpr float PushForce = 30000.f;     // kg·cm/s², about 300 N
	/** How fast walking into something can move it (cm/s): a slipper or a ball gets nudged along at a stroll, a chair
	 *  creeps; never at your own walking or sprinting speed, which kicked things across the room. */
	static float PushSpeedFor(float Mass) { return FMath::Lerp(170.f, 55.f, FMath::Clamp((Mass - 0.5f) / 7.5f, 0.f, 1.f)); }

	void UpdatePlanetGravity();
	/** The planet you are on (the nearer one). */
	APlanetWorld* GetPlanet() const { return Planet.Get(); }
	/** The home planet, whichever one you stand on: home, vehicles, the map, the clock and the look live there. */
	APlanetWorld* GetHomePlanet() const;
	bool IsOnSatellite() const;

private:
	TWeakObjectPtr<APlanetWorld> Planet;
	float PushDt = 1.f / 60.f;
	TArray<TWeakObjectPtr<UPrimitiveComponent>> PushedThisFrame;   // one shove per object per frame
};
