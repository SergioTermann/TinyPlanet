#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "PlanetVehicle.generated.h"

class APlanetWorld;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UStaticMeshComponent;
struct FLowPolyMeshBuilder;

/** How the driver's body is posed while aboard. */
enum class ERiderPose : uint8
{
	Hidden,   // inside (the car)
	Sit,      // at a helm or wheel, legs forward
	Pedal,    // on the bike: feet follow the pedals, hands on the bars (GetRiderTargets)
	Stand,    // in the balloon's basket, hands on the rim (GetRiderTargets)
};

/**
 * Something the player can get into with E and drive: the car, the boat, the plane, the bike, the balloon, the submarine.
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
	/** "car" / "boat" / "plane" / "bike" / "balloon" / "sub": the API's id. */
	virtual const TCHAR* GetNoun() const { return TEXT("vehicle"); }

	// ---- Words and buttons for the HUD and the touch screen ----
	/** 汽车 / 小船 / 飞机 ... */
	virtual const TCHAR* GetDisplayName() const { return TEXT("汽车"); }
	/** What E does next to it: 驾驶 / 开船 / 骑车 ... */
	virtual const TCHAR* GetEnterVerb() const { return TEXT("驾驶"); }
	/** What E does aboard: 下车 / 下船 ... */
	virtual const TCHAR* GetExitVerb() const { return TEXT("下车"); }
	/** The HUD's first line while driving it. */
	virtual FString GetStatusLine(bool bSprinting) const;
	/** The key help under it (touch: the on-screen controls). */
	virtual const TCHAR* GetHelpLine(bool bTouch) const;
	/** Touch buttons: Space, Shift, and Ctrl (null = no Ctrl button). */
	virtual const TCHAR* GetJumpLabel() const { return TEXT("手刹"); }
	virtual const TCHAR* GetBoostLabel() const { return TEXT("加速"); }
	virtual const TCHAR* GetDownLabel() const { return nullptr; }
	/** Space / Ctrl move it up and down (the API reports lift, altitude or depth). */
	virtual bool UsesLift() const { return false; }
	/** Below the sea surface (cm), for the submarine. */
	virtual float GetDepthMeters() const { return 0.f; }
	/** High above such a small planet the chase camera tilts down towards it while the mouse is left alone. */
	virtual bool TiltsCameraWithAltitude() const { return false; }
	/** Getting in and out slams a door. */
	virtual bool HasDoors() const { return true; }
	/** Lives on the water (teleporting to it puts you in the water beside it). */
	virtual bool IsWaterCraft() const { return false; }
	/** How far beside it to stand when teleporting there. */
	virtual float GetStandOff() const { return 240.f; }

	// ---- The driver's pose ----
	virtual ERiderPose GetRiderPose() const { return ShowsDriver() ? ERiderPose::Sit : ERiderPose::Hidden; }
	/** World targets for the ankles and hands, and how far the body leans forward (degrees), for Pedal / Stand. */
	virtual bool GetRiderTargets(FVector& AnkleL, FVector& AnkleR, FVector& HandL, FVector& HandR, float& Lean) const { return false; }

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
	/** A lit material (M_Lit, or M_Glass when Opacity < 1) owned by this vehicle. */
	UMaterialInstanceDynamic* MakeMat(const FLinearColor& Color, float Roughness, float Metallic,
		const FLinearColor& Emissive = FLinearColor::Black, float Opacity = 1.f);
	/** One mesh component per non-empty builder (Mats[i] goes with Builders[i]), attached to Parent. NoShadow: bit i = no shadow. */
	void AddMeshParts(const TArray<FLowPolyMeshBuilder>& Builders, const TArray<UMaterialInterface*>& Mats, USceneComponent* Parent, uint32 NoShadow = 0);
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> MeshParts;
	/** Ground / sea checks shared by the new vehicles: the point on the ground under Pos and its normal (traced, terrain if nothing hit). */
	bool TraceDown(const FVector& Pos, const FVector& Up, float Above, float Below, FHitResult& Hit) const;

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
