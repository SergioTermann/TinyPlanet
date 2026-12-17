#pragma once

#include "CoreMinimal.h"
#include "PlanetVehicle.h"
#include "PlanetBoat.generated.h"

class UBoxComponent;
class UStaticMeshComponent;
class UPointLightComponent;
class UMaterialInstanceDynamic;

/**
 * A small open motorboat (~4.4 m runabout) moored at the dock. It floats on the sea,
 * bobs and banks, steers with its outboard motor and can't run aground: it stops where
 * the water gets too shallow. The driver stays visible, sitting at the helm.
 * The hull and fittings are sculpted in code (SmoothMesh).
 */
UCLASS()
class TINYPLANET_API APlanetBoat : public APlanetVehicle
{
	GENERATED_BODY()

public:
	APlanetBoat();

	virtual void Tick(float DeltaSeconds) override;

	/** Builds the meshes and floats the boat at WaterPoint (on the sea surface) facing Forward. */
	void Init(APlanetWorld* InPlanet, const FVector& WaterPoint, const FVector& Forward);

	virtual FVector FindExitSpot(float CapsuleRadius, float CapsuleHalfHeight) const override;
	virtual FVector GetSeatOffset() const override;
	virtual USceneComponent* GetSeatParent() const override;
	virtual bool ShowsDriver() const override { return true; }
	virtual float GetEnterRadius() const override { return 480.f; }
	virtual const TCHAR* GetNoun() const override { return TEXT("boat"); }
	virtual const TCHAR* GetDisplayName() const override { return TEXT("小船"); }
	virtual const TCHAR* GetEnterVerb() const override { return TEXT("开船"); }
	virtual const TCHAR* GetExitVerb() const override { return TEXT("下船"); }
	virtual const TCHAR* GetJumpLabel() const override { return TEXT("熄火"); }
	virtual const TCHAR* GetHelpLine(bool bTouch) const override
	{
		return bTouch ? TEXT("摇杆 油门 / 倒车、左右转舵 · 加速 全速 · 下船（在码头或岸边）")
		              : TEXT("W/S 油门 / 倒车 · A/D 舵 · Shift 全速 · 空格 熄火 · E 下船（在码头或岸边）");
	}
	virtual bool IsWaterCraft() const override { return true; }

	static constexpr float HalfLength = 225.f;
	static constexpr float HalfBeam = 90.f;
	/** Minimum water depth (cm) the boat can go into. */
	static constexpr float MinDepth = 55.f;

protected:
	UPROPERTY(VisibleAnywhere, Category = "Boat") TObjectPtr<UBoxComponent> Box;
	/** Everything visible hangs from here: it bobs, pitches and rolls without moving the collision. */
	UPROPERTY(VisibleAnywhere, Category = "Boat") TObjectPtr<USceneComponent> Hull;
	UPROPERTY(VisibleAnywhere, Category = "Boat") TObjectPtr<USceneComponent> MotorPivot;
	UPROPERTY(VisibleAnywhere, Category = "Boat") TObjectPtr<USceneComponent> PropPivot;
	UPROPERTY(VisibleAnywhere, Category = "Boat") TObjectPtr<UPointLightComponent> SternLight;
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> Parts;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> Wake;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> WakeMID;

	virtual void OnPlaced() override { Heading = GetActorForwardVector(); SteerAngle = Bank = Trim = 0.f; }

private:
	void BuildMeshes();
	float DepthAt(const FVector& WorldPos) const;

	FVector Heading = FVector::ZeroVector;
	float SteerAngle = 0.f;
	float PropSpin = 0.f;
	float Bank = 0.f;
	float Trim = 0.f;
	float Clock = 0.f;
};
