#pragma once

#include "CoreMinimal.h"
#include "PlanetVehicle.h"
#include "PlanetCar.generated.h"

class UBoxComponent;
class UStaticMeshComponent;
class USpotLightComponent;
class UStaticMesh;
class APlanetWorld;

/**
 * The villa's car, drivable on the curved planet. Arcade model: speed along the heading,
 * bicycle-model steering, box sweep against the world, and a ground trace that keeps it on
 * the terrain / driveway / garage floor and tilts it with the ground. It can't drive into the sea.
 */
UCLASS()
class TINYPLANET_API APlanetCar : public APlanetVehicle
{
	GENERATED_BODY()

public:
	APlanetCar();

	virtual void Tick(float DeltaSeconds) override;

	/** Takes the meshes built with the villa; GroundTransform is the point on the ground under the car. */
	void Init(APlanetWorld* InPlanet, UStaticMesh* BodyMesh, UStaticMesh* WheelMesh, const FTransform& GroundTransform);

	/** A free spot next to the car for the driver to get out (driver's door first). */
	virtual FVector FindExitSpot(float CapsuleRadius, float CapsuleHalfHeight) const override;
	virtual FVector GetSeatOffset() const override { return FVector(-20.f, -40.f, 0.f); }
	/** Driver's eyes (left seat, ~1.2 m above the ground), relative to the collision box centre. */
	virtual FVector GetDriverEyeOffset() const override { return FVector(-34.f, -40.f, 34.f); }
	virtual const TCHAR* GetNoun() const override { return TEXT("car"); }
	virtual const TCHAR* GetEnterVerb() const override { return TEXT("开车"); }

	/** Wheel centre relative to the ground point under the car (FL, FR, RL, RR). */
	static FVector WheelOffset(int32 Index);

	/** Height of the collision box centre above the ground. */
	static constexpr float RideHeight = 88.f;

protected:
	UPROPERTY(VisibleAnywhere, Category = "Car") TObjectPtr<UBoxComponent> Box;
	UPROPERTY(VisibleAnywhere, Category = "Car") TObjectPtr<UStaticMeshComponent> Body;
	UPROPERTY(VisibleAnywhere, Category = "Car") TArray<TObjectPtr<USceneComponent>> WheelPivots;
	UPROPERTY(VisibleAnywhere, Category = "Car") TArray<TObjectPtr<UStaticMeshComponent>> Wheels;
	UPROPERTY(VisibleAnywhere, Category = "Car") TArray<TObjectPtr<USpotLightComponent>> Headlights;
	/** Inside the cockpit (seen in first person): turns with the front wheels, about 1.5 turns lock to lock. */
	UPROPERTY(VisibleAnywhere, Category = "Car") TObjectPtr<UStaticMeshComponent> SteeringWheel;

	virtual void OnPlaced() override { SmoothUp = GetActorUpVector(); SteerAngle = 0.f; }

private:
	bool TraceGround(const FVector& From, const FVector& Up, FHitResult& Hit) const;

	FVector SmoothUp = FVector::ZeroVector;
	float SteerAngle = 0.f;   // degrees, front wheels
	float WheelSpin = 0.f;    // degrees
};
