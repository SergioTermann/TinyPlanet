#pragma once

#include "CoreMinimal.h"
#include "PlanetVehicle.h"
#include "PlanetBike.generated.h"

class UBoxComponent;
class USpotLightComponent;

/**
 * A town bike leaning on its stand by the house. You pedal it (the legs follow the cranks), it leans
 * into turns, rides over the terrain like the car and won't go into the sea. Built in code.
 */
UCLASS()
class TINYPLANET_API APlanetBike : public APlanetVehicle
{
	GENERATED_BODY()

public:
	APlanetBike();

	virtual void Tick(float DeltaSeconds) override;

	/** Builds the meshes and stands the bike on the ground at GroundPoint facing Forward. */
	void Init(APlanetWorld* InPlanet, const FVector& GroundPoint, const FVector& Forward);

	virtual FVector FindExitSpot(float CapsuleRadius, float CapsuleHalfHeight) const override;
	virtual FVector GetSeatOffset() const override { return FVector(-16.f, 0.f, 94.f); }
	virtual USceneComponent* GetSeatParent() const override;
	virtual bool ShowsDriver() const override { return true; }
	virtual float GetEnterRadius() const override { return 260.f; }
	virtual float GetChaseDistance() const override { return 620.f; }
	virtual const TCHAR* GetNoun() const override { return TEXT("bike"); }
	virtual const TCHAR* GetDisplayName() const override { return TEXT("自行车"); }
	virtual const TCHAR* GetEnterVerb() const override { return TEXT("骑车"); }
	virtual const TCHAR* GetExitVerb() const override { return TEXT("下车"); }
	virtual const TCHAR* GetJumpLabel() const override { return TEXT("刹车"); }
	virtual const TCHAR* GetBoostLabel() const override { return TEXT("猛蹬"); }
	virtual const TCHAR* GetHelpLine(bool bTouch) const override
	{
		return bTouch ? TEXT("摇杆 上 蹬车 / 下 刹车·倒推、左右拐弯 · 猛蹬 · 刹车")
		              : TEXT("W 蹬车 · S 刹车 / 往后推 · A/D 拐弯 · Shift 猛蹬 · 空格 刹车 · E 下车");
	}
	virtual bool HasDoors() const override { return false; }
	virtual float GetStandOff() const override { return 150.f; }
	virtual ERiderPose GetRiderPose() const override { return ERiderPose::Pedal; }
	virtual bool GetRiderTargets(FVector& AnkleL, FVector& AnkleR, FVector& HandL, FVector& HandR, float& Lean) const override;

	static constexpr float WheelRadius = 33.f;
	static constexpr float WheelBase = 106.f;
	static constexpr float HalfLength = 88.f, HalfWidth = 24.f, HalfHeight = 48.f;
	/** Height of the collision box centre above the ground. */
	static constexpr float RideHeight = 52.f;

protected:
	UPROPERTY(VisibleAnywhere, Category = "Bike") TObjectPtr<UBoxComponent> Box;
	/** Everything visible (and the rider) hangs from here: it leans into turns and onto the stand. */
	UPROPERTY(VisibleAnywhere, Category = "Bike") TObjectPtr<USceneComponent> Frame;
	UPROPERTY(VisibleAnywhere, Category = "Bike") TObjectPtr<USceneComponent> Fork;
	UPROPERTY(VisibleAnywhere, Category = "Bike") TObjectPtr<USceneComponent> FrontWheel;
	UPROPERTY(VisibleAnywhere, Category = "Bike") TObjectPtr<USceneComponent> RearWheel;
	UPROPERTY(VisibleAnywhere, Category = "Bike") TObjectPtr<USceneComponent> Crank;
	UPROPERTY(VisibleAnywhere, Category = "Bike") TObjectPtr<USceneComponent> Stand;
	UPROPERTY(VisibleAnywhere, Category = "Bike") TObjectPtr<USpotLightComponent> Lamp;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> LampMID;

	virtual void OnPlaced() override { SmoothUp = GetActorUpVector(); SteerAngle = LeanAngle = 0.f; }

private:
	void BuildMeshes();

	FVector SmoothUp = FVector::ZeroVector;
	float SteerAngle = 0.f;   // degrees, handlebar
	float LeanAngle = 0.f;    // degrees, + = to the right
	float StandAlpha = 1.f;   // 1 = on its stand
	float WheelSpin = 0.f;    // degrees
	float CrankAngle = 0.f;   // degrees
};
