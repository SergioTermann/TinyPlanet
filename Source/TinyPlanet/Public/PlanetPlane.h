#pragma once

#include "CoreMinimal.h"
#include "PlanetVehicle.h"
#include "PlanetPlane.generated.h"

class UBoxComponent;
class UStaticMeshComponent;
class USpotLightComponent;
class UMaterialInstanceDynamic;

/**
 * A small high-wing bush plane on amphibious floats (wheels in the floats), parked on open ground
 * near the villa. Arcade flight on the sphere: it moves along great circles at its altitude, so you
 * can fly all the way round the planet. Taxi on land or water, lift off at speed with Space,
 * Ctrl dives, A/D bank into turns. Slow it right down and it settles onto the ground or the sea.
 * The airframe is sculpted in code (SmoothMesh).
 */
UCLASS()
class TINYPLANET_API APlanetPlane : public APlanetVehicle
{
	GENERATED_BODY()

public:
	APlanetPlane();

	virtual void Tick(float DeltaSeconds) override;

	/** Builds the meshes and parks the plane on the ground at GroundPoint facing Forward. */
	void Init(APlanetWorld* InPlanet, const FVector& GroundPoint, const FVector& Forward);

	virtual FVector FindExitSpot(float CapsuleRadius, float CapsuleHalfHeight) const override;
	virtual FVector GetSeatOffset() const override { return FVector(40.f, -22.f, 150.f); }
	virtual USceneComponent* GetSeatParent() const override;
	/** Pilot's eyes in the cockpit, relative to the airframe. */
	virtual FVector GetDriverEyeOffset() const override { return FVector(52.f, -22.f, 200.f); }
	virtual float GetEnterRadius() const override { return 560.f; }
	virtual float GetChaseDistance() const override { return 1600.f; }
	virtual const TCHAR* GetNoun() const override { return TEXT("plane"); }
	virtual bool IsAirborne() const override { return bAirborne; }
	virtual float GetAltitudeMeters() const override { return Altitude * 0.01f; }

	/** Collision box: centre above the ground contact, half extents. */
	static constexpr float RootZ = 130.f;
	static constexpr float HalfLength = 330.f;
	static constexpr float HalfWidth = 140.f;
	static constexpr float HalfHeight = 112.f;
	/** Wing half span (the wings are outside the collision box). */
	static constexpr float HalfSpan = 480.f;
	/** Highest it climbs (cm above sea level). */
	static constexpr float Ceiling = 12000.f;

protected:
	UPROPERTY(VisibleAnywhere, Category = "Plane") TObjectPtr<UBoxComponent> Box;
	/** Everything visible hangs from here: it pitches and banks without tilting the collision. */
	UPROPERTY(VisibleAnywhere, Category = "Plane") TObjectPtr<USceneComponent> Airframe;
	UPROPERTY(VisibleAnywhere, Category = "Plane") TObjectPtr<USceneComponent> PropPivot;
	UPROPERTY(VisibleAnywhere, Category = "Plane") TObjectPtr<USpotLightComponent> LandingLight;
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> Parts;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> PropDisc;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> Strobe;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> DiscMID;

	virtual void OnPlaced() override;

private:
	void BuildMeshes();
	/** Height (cm above sea level) of whatever is under a point: terrain, a roof, the dock, or the sea surface. */
	float FloorAt(const FVector& WorldPos, FVector* OutNormal = nullptr) const;

	FVector Heading = FVector::ZeroVector;
	FVector SmoothUp = FVector::ZeroVector;
	float Altitude = 0.f;     // ground contact above sea level (cm)
	float VSpeed = 0.f;       // cm/s, up positive
	bool bAirborne = false;
	float Pitch = 0.f, Bank = 0.f;
	float PropSpin = 0.f, Rpm = 0.f;
	float Clock = 0.f;
};
