#pragma once

#include "CoreMinimal.h"
#include "PlanetInteract.h"
#include "PlanetRocket.generated.h"

class APlanetWorld;
class APlanetCharacter;
class APlanetRocket;
class ACameraActor;
class UStaticMeshComponent;
class UInstancedStaticMeshComponent;
class UPointLightComponent;
class UMaterialInstanceDynamic;
class UTextureRenderTarget2D;

/**
 * A rocket station: a concrete landing pad with a hazard ring and edge lights, a red launch tower with a crew
 * arm, floodlights, and a console with a little status screen. There is one on each planet. At the console (or
 * aiming at the pad) E opens the list of destinations when the rocket is parked here, or calls it over when it is
 * parked somewhere else.
 * The actor stands at the pad's centre, +Z up, +X towards the console.
 */
UCLASS()
class TINYPLANET_API APlanetRocketStation : public APlanetInteractable
{
	GENERATED_BODY()

public:
	APlanetRocketStation();
	virtual void Tick(float DeltaSeconds) override;
	virtual FString GetUsePrompt(const APlanetCharacter* By) const override;
	virtual void Use(APlanetCharacter* By) override;

	void Init(APlanetWorld* InPlanet, const FTransform& Xf);

	static constexpr float PadRadius = 560.f;
	static constexpr float PadTop = 36.f;        // the pad's surface above the ground at its centre
	static constexpr float ConsoleX = 780.f;
	static constexpr float TowerX = -820.f;

	/** Where the rocket's feet stand. */
	FVector GetPadPoint() const { return GetActorLocation() + GetActorUpVector() * PadTop; }
	FVector GetUp() const { return GetActorUpVector(); }
	/** Where you stand when you arrive or press L: beside the console, facing the pad. */
	FVector GetVisitorFeet(FVector& OutFacing) const;
	APlanetWorld* GetPlanet() const { return Planet; }
	FString GetStationName() const;
	/** The stations on every planet, home first (the order of APlanetWorld::AllPlanets). */
	static TArray<APlanetRocketStation*> AllStations(const UObject* Context);
	/** Where you can fly from here: every other station. */
	TArray<APlanetRocketStation*> Destinations() const { TArray<APlanetRocketStation*> All = AllStations(this); All.Remove(const_cast<APlanetRocketStation*>(this)); return All; }
	/** About how long the ride from here to there takes (seconds). */
	float RideSecondsTo(const APlanetRocketStation* To) const;

	TWeakObjectPtr<APlanetRocket> Rocket;

private:
	void Build();
	void DrawScreen();

	UPROPERTY(Transient) TObjectPtr<USceneComponent> Root;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> LampMID;     // pad studs, beacon
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> ScreenMID;
	UPROPERTY(Transient) TObjectPtr<UTextureRenderTarget2D> ScreenRT;
	UPROPERTY(Transient) TObjectPtr<UPointLightComponent> Flood;
	UPROPERTY(Transient) TObjectPtr<UPointLightComponent> Beacon;
	float Time = 0.f, ScreenTimer = 0.f;
};

/**
 * The reusable rocket: about 13 m tall, white with a sooty tail, a black interstage with grid fins, a passenger
 * cabin with a ring of windows, and four landing legs. A ride takes about half a minute: countdown, liftoff on a
 * column of flame and smoke, the legs fold, it arcs out through space, flips over, falls tail-first and lights its
 * engine again to land, legs out, on the chosen planet's pad. With nobody aboard it flies the same way to wherever
 * it was called. While you ride, its camera shows the flight. Farther planets take a little longer.
 */
UCLASS()
class TINYPLANET_API APlanetRocket : public AActor
{
	GENERATED_BODY()

public:
	APlanetRocket();
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	void Init(APlanetRocketStation* At);

	enum class EState : uint8 { Parked, Countdown, Flight, Settle };
	bool IsParkedAt(const APlanetRocketStation* S) const { return State == EState::Parked && Station.Get() == S; }
	bool IsBusy() const { return State != EState::Parked; }
	APlanetRocketStation* GetStation() const { return Station.Get(); }
	APlanetRocketStation* GetDestination() const { return Target.Get(); }
	bool HasRider() const { return Rider.IsValid(); }
	/** 0..1 through the whole trip (countdown included), -1 when parked. */
	float GetTripProgress() const;
	/** What it is doing, in words (for the console screen and the API). */
	FString Describe() const;

	/** Fly to station To; Rider (may be null) rides along inside. */
	bool Launch(APlanetCharacter* InRider, APlanetRocketStation* To);

	static constexpr float CountdownTime = 4.f;
	static constexpr float SettleTime = 1.8f;
	/** Flight seconds for a path this long (cm). */
	static float FlightSecondsFor(float PathLength) { return FMath::Clamp(12.f + PathLength / 100000.f * 2.6f, 20.f, 36.f); }

private:
	void Build();
	void Park(APlanetRocketStation* At);
	FVector PathAt(float S) const;            // S = 0..1 along the path's length
	FVector TangentAt(float S) const;
	void TickFlight(float DeltaSeconds);
	void TickCamera(float DeltaSeconds, float Tau);
	void TickSmoke(float DeltaSeconds);
	void Puff(const FVector& At, const FVector& Vel, float Size, float Life);
	void SetLegs(float Deploy);               // 0 folded .. 1 standing
	void SetFlame(float Thrust);
	void SetSmokeColor(const FLinearColor& Col);
	void Arrive();

	UPROPERTY(Transient) TObjectPtr<USceneComponent> Root;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> Body;
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> Legs;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> Windows;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> Flame;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> FlameCore;
	UPROPERTY(Transient) TObjectPtr<UPointLightComponent> FlameLight;
	UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> Smoke;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> FlameMID;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> CoreMID;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> WindowMID;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> SmokeMID;
	FLinearColor SmokeCol = FLinearColor::Transparent;
	UPROPERTY(Transient) TObjectPtr<ACameraActor> RideCam;

	EState State = EState::Parked;
	float T = 0.f;                    // seconds into the current state
	float FlightTime = 24.f;          // this trip's flight
	float LegDeploy = 1.f;
	TWeakObjectPtr<APlanetRocketStation> Station, Target;
	TWeakObjectPtr<APlanetCharacter> Rider;

	// The flight path: a cubic Bezier from pad to pad, with a length table so it is flown at an even pace
	FVector P0, P1, P2, P3, PlaneN;
	TArray<float> LenTable;          // cumulative length at 0..N samples of the curve parameter
	FQuat ParkQ = FQuat::Identity, EndQ = FQuat::Identity;
	FVector CamPos = FVector::ZeroVector;

	struct FPuff { FVector Pos, Vel; float Age = 0.f, Life = 1.f, Size = 1.f; };
	TArray<FPuff> Puffs;
	float PuffTimer = 0.f;
	int32 SaidCount = -1;
	float FlameNow = 0.f;   // the last thrust shown (drives the engine's roar)
	UPROPERTY(Transient) TObjectPtr<class UAudioComponent> RoarLoop;
};
