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
	static constexpr float MaxPushSpeed = 600.f;    // cm/s, even when sprinting or dashing into something

	void UpdatePlanetGravity();
	APlanetWorld* GetPlanet() const { return Planet.Get(); }

private:
	TWeakObjectPtr<APlanetWorld> Planet;
	float PushDt = 1.f / 60.f;
	TArray<TWeakObjectPtr<UPrimitiveComponent>> PushedThisFrame;   // one shove per object per frame
};
