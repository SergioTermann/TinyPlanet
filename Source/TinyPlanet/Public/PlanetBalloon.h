#pragma once

#include "CoreMinimal.h"
#include "PlanetVehicle.h"
#include "PlanetBalloon.generated.h"

class UBoxComponent;
class UPointLightComponent;
class UStaticMeshComponent;
class UMaterialInstanceDynamic;

/**
 * A hot-air balloon waiting on an open meadow. Space fires the burner (it climbs), Ctrl opens the vent
 * (it sinks), with neither it holds its height; W/S let it drift forward / back, A/D turn the basket.
 * It only drifts while off the ground. The pilot stands in the basket. Built in code.
 */
UCLASS()
class TINYPLANET_API APlanetBalloon : public APlanetVehicle
{
	GENERATED_BODY()

public:
	APlanetBalloon();

	virtual void Tick(float DeltaSeconds) override;

	/** Builds the meshes and stands the basket on the ground at GroundPoint facing Forward. */
	void Init(APlanetWorld* InPlanet, const FVector& GroundPoint, const FVector& Forward);

	virtual FVector FindExitSpot(float CapsuleRadius, float CapsuleHalfHeight) const override;
	virtual FVector GetSeatOffset() const override { return FVector(28.f, 0.f, 97.f); }
	virtual USceneComponent* GetSeatParent() const override;
	virtual bool ShowsDriver() const override { return true; }
	virtual float GetEnterRadius() const override { return 330.f; }
	virtual float GetChaseDistance() const override { return 1900.f; }
	virtual bool IsAirborne() const override { return bAirborne; }
	virtual float GetAltitudeMeters() const override { return Altitude * 0.01f; }
	virtual const TCHAR* GetNoun() const override { return TEXT("balloon"); }
	virtual const TCHAR* GetDisplayName() const override { return TEXT("热气球"); }
	virtual const TCHAR* GetEnterVerb() const override { return TEXT("坐热气球"); }
	virtual const TCHAR* GetExitVerb() const override { return TEXT("下来"); }
	virtual const TCHAR* GetJumpLabel() const override { return TEXT("点火"); }
	virtual const TCHAR* GetBoostLabel() const override { return TEXT("快飘"); }
	virtual const TCHAR* GetDownLabel() const override { return TEXT("放气"); }
	virtual FString GetStatusLine(bool bSprinting) const override;
	virtual const TCHAR* GetHelpLine(bool bTouch) const override
	{
		return bTouch ? TEXT("点火 上升 · 放气 下降 · 摇杆 往前 / 往后飘、左右转 · 快飘 · 落了地再下来")
		              : TEXT("空格 点火上升 · Ctrl 放气下降 · 都不按就保持高度 · W/S 往前 / 往后飘 · A/D 转向 · Shift 快飘 · E 下来（在天上会跳下去）");
	}
	virtual bool UsesLift() const override { return true; }
	virtual bool TiltsCameraWithAltitude() const override { return true; }
	virtual bool HasDoors() const override { return false; }
	virtual float GetStandOff() const override { return 260.f; }
	virtual ERiderPose GetRiderPose() const override { return ERiderPose::Stand; }
	virtual bool GetRiderTargets(FVector& AnkleL, FVector& AnkleR, FVector& HandL, FVector& HandR, float& Lean) const override;

	/** Basket collision: half extents, and the box centre above the ground. */
	static constexpr float HalfBasket = 78.f;
	static constexpr float HalfZ = 58.f;
	static constexpr float RootZ = 60.f;
	/** The envelope: radius at its widest and the height of that widest ring above the ground. */
	static constexpr float EnvelopeR = 400.f;
	static constexpr float EnvelopeZ = 900.f;
	/** Highest it goes (cm above sea level). */
	static constexpr float Ceiling = 10000.f;

protected:
	UPROPERTY(VisibleAnywhere, Category = "Balloon") TObjectPtr<UBoxComponent> Box;
	/** Everything visible (and the pilot) hangs from here; it sways a little. */
	UPROPERTY(VisibleAnywhere, Category = "Balloon") TObjectPtr<USceneComponent> Rig;
	UPROPERTY(VisibleAnywhere, Category = "Balloon") TObjectPtr<UPointLightComponent> FlameLight;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> Flame;
	UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInstanceDynamic>> EnvelopeMats;
	UPROPERTY(Transient) TArray<FLinearColor> EnvelopeColors;
	UPROPERTY(Transient) TObjectPtr<class UAudioComponent> BurnerLoop;

	virtual void OnPlaced() override;

private:
	void BuildMeshes();
	/** Height (cm above sea level) of whatever is under the basket: terrain, a roof, or the sea surface. */
	float FloorAt(const FVector& WorldPos) const;

	FVector Heading = FVector::ZeroVector;
	float Altitude = 0.f;     // basket bottom above sea level (cm)
	float VSpeed = 0.f;       // cm/s, up positive
	float Burner = 0.f;       // 0..1, the flame
	float Clock = 0.f;
	float LastLift = 0.f;
	bool bAirborne = false;
};
