#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "PlanetVehicle.generated.h"

class APlanetWorld;

/**
 * Something the player can get into with E and drive: the car, the boat or the plane.
 * The character only talks to this interface (input, entering, getting out).
 */
UCLASS(Abstract)
class TINYPLANET_API APlanetVehicle : public AActor
{
	GENERATED_BODY()

public:
	virtual void SetDriver(AActor* InDriver)
	{
		Driver = InDriver;
		if (!Driver)
		{
			Throttle = Steer = Lift = 0.f;
			bHandbrake = bBoost = false;
		}
	}
	AActor* GetDriver() const { return Driver; }
	void SetDriveInput(float InThrottle, float InSteer) { Throttle = InThrottle; Steer = InSteer; }
	void SetHandbrake(bool bOn) { bHandbrake = bOn; }
	void SetBoost(bool bOn) { bBoost = bOn; }
	/** Climb (+1) / dive (-1): only the plane uses it (Space / Ctrl). */
	void SetLift(float InLift) { Lift = FMath::Clamp(InLift, -1.f, 1.f); }
	float GetLift() const { return Lift; }
	float GetSpeedKmh() const { return FMath::Abs(Speed) * 0.036f; }
	float GetThrottle() const { return Throttle; }
	float GetSteer() const { return Steer; }
	bool IsHandbrakeOn() const { return bHandbrake; }

	/** A free spot for the driver to get out. */
	virtual FVector FindExitSpot(float CapsuleRadius, float CapsuleHalfHeight) const { return GetActorLocation(); }
	/** Where the driver's capsule centre goes, relative to GetSeatParent(). */
	virtual FVector GetSeatOffset() const { return FVector::ZeroVector; }
	/** Component the driver is attached to (the boat's bobbing hull, the car's body). */
	virtual USceneComponent* GetSeatParent() const { return GetRootComponent(); }
	/** Open vehicles keep the driver visible (sitting); the car hides them. */
	virtual bool ShowsDriver() const { return false; }
	/** First person in a vehicle that hides its driver: the driver's eyes, relative to GetSeatParent(). */
	virtual FVector GetDriverEyeOffset() const { return GetSeatOffset() + FVector(0.f, 0.f, 75.f); }
	/** How close the player has to be to get in. */
	virtual float GetEnterRadius() const { return 380.f; }
	/** How far back the chase camera sits while driving it. */
	virtual float GetChaseDistance() const { return 950.f; }
	/** Off the ground (the plane in flight). */
	virtual bool IsAirborne() const { return false; }
	/** Height above sea level, for the HUD (only the plane reports one). */
	virtual float GetAltitudeMeters() const { return 0.f; }
	/** "car" / "boat" / "plane" for the HUD. */
	virtual const TCHAR* GetNoun() const { return TEXT("vehicle"); }

	/** Puts it back where it started (the garage, the dock), standing still. The driver, if any, comes along. */
	void ReturnToStart()
	{
		if (!bHasStart) return;
		Throttle = Steer = Speed = Lift = 0.f;
		bHandbrake = bBoost = false;
		SetActorTransform(StartAt, false, nullptr, ETeleportType::TeleportPhysics);
		OnPlaced();
	}
	/** Puts it down somewhere else, standing still. The driver, if any, comes along. */
	void PlaceAt(const FTransform& At)
	{
		Throttle = Steer = Speed = Lift = 0.f;
		bHandbrake = bBoost = false;
		SetActorTransform(At, false, nullptr, ETeleportType::TeleportPhysics);
		OnPlaced();
	}
	float GetDistanceFromStart() const { return bHasStart ? FVector::Dist(StartAt.GetLocation(), GetActorLocation()) : 0.f; }

protected:
	/** The engine's sound: a loop (Name in /Game/Audio) that idles while someone is at the wheel and rises with
	 *  speed (TopSpeed, cm/s) and throttle. Call every tick. */
	void TickEngineSound(float DeltaSeconds, const TCHAR* Name, float TopSpeed, float Volume = 0.55f);
	UPROPERTY(Transient) TObjectPtr<class UAudioComponent> EngineLoop;

	/** Call once the vehicle stands where it belongs. */
	void RememberStart() { StartAt = GetActorTransform(); bHasStart = true; }
	/** The actor was moved from outside: bring the driving state in line with it. */
	virtual void OnPlaced() {}

	FTransform StartAt = FTransform::Identity;
	bool bHasStart = false;
	TWeakObjectPtr<APlanetWorld> Planet;
	UPROPERTY(Transient) TObjectPtr<AActor> Driver;
	float Throttle = 0.f;
	float Steer = 0.f;
	float Speed = 0.f;        // cm/s along the heading (negative = reversing)
	float Lift = 0.f;
	bool bHandbrake = false;
	bool bBoost = false;
};
