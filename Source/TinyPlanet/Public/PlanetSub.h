#pragma once

#include "CoreMinimal.h"
#include "PlanetVehicle.h"
#include "PlanetSub.generated.h"

class UBoxComponent;
class USpotLightComponent;
class UPointLightComponent;

/**
 * A little yellow two-seat submarine moored on the far side of the dock. It cruises on the surface like
 * a boat, Ctrl dives and Space rises, down to just above the sea floor. The pilot sits under the glass
 * dome; headlights come on in the deep and at night. Built in code.
 */
UCLASS()
class TINYPLANET_API APlanetSub : public APlanetVehicle
{
	GENERATED_BODY()

public:
	APlanetSub();

	virtual void Tick(float DeltaSeconds) override;

	/** Builds the meshes and floats it at the surface above WaterPoint facing Forward. */
	void Init(APlanetWorld* InPlanet, const FVector& WaterPoint, const FVector& Forward);

	virtual FVector FindExitSpot(float CapsuleRadius, float CapsuleHalfHeight) const override;
	virtual FVector GetSeatOffset() const override { return FVector(30.f, 0.f, -20.f); }
	virtual USceneComponent* GetSeatParent() const override;
	virtual bool ShowsDriver() const override { return true; }
	virtual float GetEnterRadius() const override { return 430.f; }
	virtual float GetChaseDistance() const override { return 1000.f; }
	virtual const TCHAR* GetNoun() const override { return TEXT("sub"); }
	virtual const TCHAR* GetDisplayName() const override { return TEXT("潜水艇"); }
	virtual const TCHAR* GetEnterVerb() const override { return TEXT("开潜艇"); }
	virtual const TCHAR* GetExitVerb() const override { return TEXT("出舱"); }
	virtual const TCHAR* GetJumpLabel() const override { return TEXT("上浮"); }
	virtual const TCHAR* GetBoostLabel() const override { return TEXT("全速"); }
	virtual const TCHAR* GetDownLabel() const override { return TEXT("下潜"); }
	virtual FString GetStatusLine(bool bSprinting) const override;
	virtual const TCHAR* GetHelpLine(bool bTouch) const override
	{
		return bTouch ? TEXT("摇杆 前进 / 倒退、左右转 · 下潜 · 上浮 · 全速 · 出舱（在码头或岸边上岸）")
		              : TEXT("W/S 前进 / 倒退 · A/D 转向 · Ctrl 下潜 · 空格 上浮 · Shift 全速 · E 出舱（在码头或岸边上岸，水下出舱会游上水面）");
	}
	virtual bool UsesLift() const override { return true; }
	virtual float GetDepthMeters() const override { return Depth * 0.01f; }
	virtual bool IsWaterCraft() const override { return true; }
	virtual bool HasDoors() const override { return true; }
	virtual float GetStandOff() const override { return 180.f; }

	static constexpr float HalfLength = 175.f;
	static constexpr float HalfWidth = 72.f;
	static constexpr float HalfHeight = 68.f;
	/** Collision box centre relative to the sea surface when surfaced (riding low, the dome out of the water). */
	static constexpr float SurfaceZ = 2.f;
	/** Kept between the hull and the sea floor. */
	static constexpr float FloorGap = 30.f;
	/** Least water it can float in at the surface (cm). */
	static constexpr float MinDepth = HalfHeight - SurfaceZ + FloorGap;

protected:
	UPROPERTY(VisibleAnywhere, Category = "Sub") TObjectPtr<UBoxComponent> Box;
	/** Everything visible (and the pilot) hangs from here: it pitches, banks and bobs. */
	UPROPERTY(VisibleAnywhere, Category = "Sub") TObjectPtr<USceneComponent> Hull;
	UPROPERTY(VisibleAnywhere, Category = "Sub") TObjectPtr<USceneComponent> PropPivot;
	UPROPERTY(VisibleAnywhere, Category = "Sub") TObjectPtr<USceneComponent> RudderPivot;
	UPROPERTY(VisibleAnywhere, Category = "Sub") TArray<TObjectPtr<USpotLightComponent>> Headlights;
	UPROPERTY(VisibleAnywhere, Category = "Sub") TObjectPtr<UPointLightComponent> CabinLight;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> LampMID;

	virtual void OnPlaced() override;

private:
	void BuildMeshes();
	/** Lowest the box centre may go at a world position (radius from the planet centre), from the sea floor there. */
	float LowestR(const FVector& WorldPos) const;

	FVector Heading = FVector::ZeroVector;
	float Depth = 0.f;       // box centre below its surfaced height (cm)
	float VSpeed = 0.f;      // cm/s, up positive
	float SteerAngle = 0.f;
	float PropSpin = 0.f;
	float Bank = 0.f;
	float Pitch = 0.f;
	float Clock = 0.f;
};
