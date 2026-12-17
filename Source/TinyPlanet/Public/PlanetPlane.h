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
	virtual const TCHAR* GetDisplayName() const override { return TEXT("飞机"); }
	virtual const TCHAR* GetEnterVerb() const override { return TEXT("开飞机"); }
	virtual const TCHAR* GetExitVerb() const override { return TEXT("下飞机"); }
	virtual const TCHAR* GetJumpLabel() const override { return TEXT("拉升"); }
	virtual const TCHAR* GetBoostLabel() const override { return TEXT("加力"); }
	virtual const TCHAR* GetDownLabel() const override { return TEXT("俯冲"); }
	virtual FString GetStatusLine(bool bSprinting) const override
	{
		return FString::Printf(TEXT("%s%s · 速度 %.0f km/h · 高度 %.0f m"), bAirborne ? TEXT("飞行中") : TEXT("开飞机（地面滑行）"),
			bSprinting ? TEXT(" +加力") : TEXT(""), GetSpeedKmh(), GetAltitudeMeters());
	}
	virtual const TCHAR* GetHelpLine(bool bTouch) const override
	{
		return bTouch ? TEXT("摇杆 上 / 下 加速·减速、左右转弯 · 拉升（54 km/h 以上离地）· 俯冲 · 加力")
		              : TEXT("W/S 加速 / 减速 · A/D 转弯 · 空格 拉升（54 km/h 以上离地）· Ctrl 俯冲 · Shift 加力 · 慢下来就降落 · E 下飞机（空中跳下去会开滑翔翼）");
	}
	virtual bool UsesLift() const override { return true; }
	virtual bool TiltsCameraWithAltitude() const override { return true; }
	virtual float GetStandOff() const override { return HalfWidth + 150.f; }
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
