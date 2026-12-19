#pragma once

#include "CoreMinimal.h"
#include "PlanetInteract.h"
#include "PlanetSatFeatures.generated.h"

class APlanetWorld;
class APlanetCharacter;
class UStaticMesh;
class UStaticMeshComponent;
class UInstancedStaticMeshComponent;
class UPointLightComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;

// Things to do on the other planets (built by APlanetWorld::SpawnSatelliteFeatures in PlanetSatFeatures.cpp).

/**
 * A survey beacon: a tripod with a folded flag and a lamp, one on each of the other planets. E raises the flag and
 * lights the lamp; the rocket's destination list then ticks that planet off.
 */
UCLASS()
class TINYPLANET_API APlanetBeacon : public APlanetInteractable
{
	GENERATED_BODY()

public:
	APlanetBeacon();
	void Init(APlanetWorld* InPlanet, const FTransform& Xf, UStaticMesh* Frame, UStaticMesh* Flag, UMaterialInterface* FrameMat, UMaterialInstanceDynamic* LampMID);
	virtual void Tick(float DeltaSeconds) override;
	virtual FString GetUsePrompt(const APlanetCharacter* By) const override;
	virtual void Use(APlanetCharacter* By) override;
	bool IsRaised() const { return bRaised; }

	static constexpr float MastTop = 260.f;

private:
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> FlagMesh;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> Lamp;
	UPROPERTY(Transient) TObjectPtr<UPointLightComponent> Light;
	bool bRaised = false;
	float Raise = 0.f, Time = 0.f;
};

/** A giant mushroom with a springy blue cap (翠菇星), or a jelly trampoline (糖果星): jump onto it and it throws you high into the air. */
UCLASS()
class TINYPLANET_API APlanetBouncer : public APlanetInteractable
{
	GENERATED_BODY()

public:
	APlanetBouncer();
	void Init(APlanetWorld* InPlanet, const FTransform& Xf, UStaticMesh* Stem, UStaticMesh* Cap, UMaterialInterface* StemMat, UMaterialInstanceDynamic* CapMID, float InCapTop, float InCapRadius,
		const TCHAR* InName = TEXT("弹跳蘑菇"), const FLinearColor& InEmissive = FLinearColor(0.15f, 0.55f, 1.2f), float InCapHeight = 50.f);
	virtual void Tick(float DeltaSeconds) override;
	virtual FString GetUsePrompt(const APlanetCharacter* By) const override;
	virtual void Use(APlanetCharacter* By) override;

private:
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> CapMesh;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> Glow;
	FLinearColor Emissive = FLinearColor(0.15f, 0.55f, 1.2f);
	float CapTop = 150.f, CapRadius = 160.f;
	float Squash = 0.f, Cooldown = 0.f, Time = 0.f;
};

/**
 * A lava vent (熔岩星): a black cone with a glowing throat that erupts every so often, throwing up glowing blobs.
 * E drops a rock in to set it off at once. Standing on it when it goes, the hot blast throws you up.
 */
UCLASS()
class TINYPLANET_API APlanetVent : public APlanetInteractable
{
	GENERATED_BODY()

public:
	APlanetVent();
	void Init(APlanetWorld* InPlanet, const FTransform& Xf, UStaticMesh* Cone, UStaticMesh* Blob, UMaterialInterface* ConeMat, UMaterialInstanceDynamic* HotMID, float Phase);
	virtual void Tick(float DeltaSeconds) override;
	virtual FString GetUsePrompt(const APlanetCharacter* By) const override;
	virtual void Use(APlanetCharacter* By) override;
	bool IsErupting() const { return Erupt > 0.f; }

	static constexpr float ThroatRadius = 120.f;
	static constexpr float RimTop = 90.f;

private:
	void Start();
	UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> Blobs;
	UPROPERTY(Transient) TObjectPtr<UPointLightComponent> Light;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> Hot;
	struct FBlob { FVector Pos, Vel; float Age = 0.f, Life = 2.f, Size = 1.f; };
	TArray<FBlob> Live;
	float Wait = 10.f, Erupt = 0.f, Fuse = -1.f, Time = 0.f, SpawnAcc = 0.f;
	bool bLaunched = false;
};

/**
 * A dust devil (赤砂星): a spinning funnel of red dust that wanders the desert near the pad and throws you up if you walk
 * into it. The same whirl, made of petals, is 樱花星's petal whirlwind.
 */
UCLASS()
class TINYPLANET_API APlanetDustDevil : public APlanetInteractable
{
	GENERATED_BODY()

public:
	APlanetDustDevil();
	void Init(APlanetWorld* InPlanet, const FVector& InHomeDir, UStaticMesh* Puff, UMaterialInterface* DustMat, int32 InSeed,
		const TCHAR* InName = TEXT("沙尘旋风"), const TCHAR* InToast = TEXT("被沙尘旋风卷起来了！"));
	virtual void Tick(float DeltaSeconds) override;
	static constexpr int32 NumPuffs = 72;

private:
	UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> Puffs;
	FString Toast;
	FVector HomeDir = FVector::UpVector, Dir = FVector::UpVector;
	float Heading = 0.f, Time = 0.f, Cooldown = 0.f;
	int32 Seed = 0;
	UPROPERTY(Transient) TObjectPtr<class UAudioComponent> WhirlLoop;
};

/**
 * A jellyfish (珊瑚星): a glowing bell trailing tentacles that drifts in the air over the lagoon, pulsing as it swims.
 * Walk underneath and it gently lifts you up; E strokes it and it flashes.
 */
UCLASS()
class TINYPLANET_API APlanetJelly : public APlanetInteractable
{
	GENERATED_BODY()

public:
	APlanetJelly();
	void Init(APlanetWorld* InPlanet, const FVector& InHomeDir, UStaticMesh* Bell, UStaticMesh* Tails, UMaterialInstanceDynamic* BellMID, UMaterialInstanceDynamic* TailMID, const FLinearColor& InEmissive, int32 InSeed);
	virtual void Tick(float DeltaSeconds) override;
	virtual FString GetUsePrompt(const APlanetCharacter* By) const override;
	virtual void Use(APlanetCharacter* By) override;

	static constexpr float Hover = 330.f;   // bell bottom above the ground or the water

private:
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> BellMesh;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> TailMesh;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> BellGlow;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> TailGlow;
	UPROPERTY(Transient) TObjectPtr<UPointLightComponent> Light;
	FVector HomeDir = FVector::UpVector, Dir = FVector::UpVector;
	FLinearColor Emissive = FLinearColor::White;
	float Heading = 0.f, Time = 0.f, Cooldown = 0.f, Flash = 0.f;
	int32 Seed = 0;
};

/** Frozen lakes (冰霜星): walking on the ice you skate and slide instead of stopping dead. */
UCLASS()
class TINYPLANET_API APlanetIceRink : public APlanetInteractable
{
	GENERATED_BODY()

public:
	APlanetIceRink();
	void Init(APlanetWorld* InPlanet, float InIceLevel);
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	void SetSlippery(class UCharacterMovementComponent* Move, bool bOn);
	float IceLevel = 0.f;
	bool bOnIce = false, bTold = false;
	float SavedFriction = 8.f, SavedBraking = 4000.f, SavedAccel = 4000.f;
	TWeakObjectPtr<class UCharacterMovementComponent> Slid;
};
