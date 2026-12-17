// Things to do on the other planets: a survey beacon on each, samples to pick up and carry home, and one thing of
// each planet's own: dust devils on 赤砂星, skating on 冰霜星's frozen lakes, bouncy mushrooms on 翠菇星 and lava
// vents on 熔岩星.

#include "PlanetSatFeatures.h"
#include "PlanetAudio.h"
#include "Components/AudioComponent.h"
#include "PlanetWorld.h"
#include "PlanetCharacter.h"
#include "PlanetMovementComponent.h"
#include "PlanetRocket.h"
#include "LowPolyMeshBuilder.h"
#include "PlanetMeshShapes.h"
#include "PlanetFlora.h"

#include "Components/StaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "ProceduralMeshComponent.h"

namespace PlanetSatFeatureDetail
{
	USceneComponent* MakeSatRoot(AActor* Owner, const FTransform& Xf)
	{
		USceneComponent* R = NewObject<USceneComponent>(Owner, TEXT("Root"));
		R->SetMobility(EComponentMobility::Movable);
		Owner->SetRootComponent(R);
		R->RegisterComponent();
		Owner->SetActorTransform(Xf);
		return R;
	}

	UPointLightComponent* MakeLight(AActor* Owner, USceneComponent* Parent, const FVector& At, const FLinearColor& Col, float Radius)
	{
		UPointLightComponent* L = NewObject<UPointLightComponent>(Owner);
		L->SetupAttachment(Parent);
		L->SetRelativeLocation(At);
		L->SetLightColor(Col);
		L->SetAttenuationRadius(Radius);
		L->SetCastShadows(false);
		L->SetIntensity(0.f);
		L->RegisterComponent();
		return L;
	}

	/** An invisible copy of a shape to stand on (its triangles are the collision): cones and caps a box would not fit. */
	void AddSolid(AActor* Owner, USceneComponent* Parent, const FLowPolyMeshBuilder& M)
	{
		UProceduralMeshComponent* PM = NewObject<UProceduralMeshComponent>(Owner, NAME_None, RF_Transient);
		PM->SetupAttachment(Parent);
		PM->SetCanEverAffectNavigation(false);
		PM->bUseComplexAsSimpleCollision = true;
		PM->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
		PM->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
		PM->RegisterComponent();
		TArray<FVector> V;
		TArray<int32> I;
		for (const FLowPolyMeshBuilder::FTri& T : M.Tris)
		{
			for (int32 k = 0; k < 3; ++k) { I.Add(V.Num()); V.Add(FVector(T.P[k])); }
		}
		PM->CreateMeshSection(0, V, I, TArray<FVector>(), TArray<FVector2D>(), TArray<FColor>(), TArray<FProcMeshTangent>(), true);
		PM->SetVisibility(false);
	}

	/** Its own copy of a tinted material (a dynamic instance cannot be the parent of another). */
	UMaterialInstanceDynamic* CloneMID(UMaterialInstanceDynamic* Src, UObject* Outer)
	{
		if (!Src) return nullptr;
		UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(Src->Parent, Outer);
		M->CopyParameterOverrides(Src);
		return M;
	}

	APlanetCharacter* Player(const UObject* Ctx)
	{
		APlanetCharacter* C = Cast<APlanetCharacter>(UGameplayStatics::GetPlayerCharacter(Ctx, 0));
		return C && !C->IsOnRocket() ? C : nullptr;
	}

	/** The player's feet relative to a spot: height along Up and distance across. */
	bool FeetNear(const APlanetCharacter* C, const FVector& Spot, const FVector& Up, float& OutH, float& OutAcross)
	{
		if (!C) return false;
		const float Half = C->GetCapsuleComponent() ? C->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 90.f;
		const FVector Rel = C->GetActorLocation() - Up * Half - Spot;
		OutH = FVector::DotProduct(Rel, Up);
		OutAcross = (Rel - Up * OutH).Size();
		return true;
	}
}
using namespace PlanetSatFeatureDetail;

// ==========================================================================================
// Survey beacon
// ==========================================================================================

APlanetBeacon::APlanetBeacon() { PrimaryActorTick.bCanEverTick = true; }

void APlanetBeacon::Init(APlanetWorld* InPlanet, const FTransform& Xf, UStaticMesh* Frame, UStaticMesh* Flag, UMaterialInterface* FrameMat, UMaterialInstanceDynamic* LampMID)
{
	Planet = InPlanet;
	InitIdentity(TEXT("探测旗"), Xf);
	USceneComponent* R = MakeSatRoot(this, Xf);
	AddMesh(R, Frame, nullptr, true)->SetMaterial(1, LampMID);
	FlagMesh = AddMesh(R, Flag, FrameMat, false);
	Lamp = LampMID;
	Light = MakeLight(this, R, FVector(0.f, 0.f, MastTop + 18.f), FLinearColor(1.f, 0.7f, 0.35f), 1400.f);
	AddFocusBox(R, FVector(0.f, 0.f, 130.f), FVector(70.f, 70.f, 140.f));
	Raise = 0.f;
	Tick(0.f);
}

void APlanetBeacon::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Time += DeltaSeconds;
	Raise = FMath::FInterpConstantTo(Raise, bRaised ? 1.f : 0.f, DeltaSeconds, 0.7f);
	const float E = FMath::InterpEaseInOut(0.f, 1.f, Raise, 2.f);
	if (FlagMesh)
	{
		// Folded small at the foot of the mast, then run up and unfurled, fluttering a little
		const float Flutter = bRaised ? 1.f + 0.04f * FMath::Sin(Time * 5.f) : 1.f;
		FlagMesh->SetRelativeLocation(FVector(0.f, 0.f, FMath::Lerp(70.f, MastTop - 10.f, E)));
		FlagMesh->SetRelativeScale3D(FVector(FMath::Lerp(0.12f, 1.f, E) * Flutter, 1.f, FMath::Lerp(0.35f, 1.f, E)));
	}
	const float Night = Planet ? Planet->GetNightAt(GetActorLocation()) : 0.f;
	const float Blink = bRaised ? 0.6f + 0.4f * FMath::Sin(Time * 2.2f) : 0.f;
	if (Lamp) Lamp->SetVectorParameterValue(TEXT("Emissive"), FLinearColor(1.f, 0.55f, 0.2f) * (bRaised ? FMath::Lerp(2.f, 6.f, Night) * Blink : 0.05f));
	if (Light) Light->SetIntensity(Blink * Raise * FMath::Lerp(40.f, 400.f, Night));
}

FString APlanetBeacon::GetUsePrompt(const APlanetCharacter* By) const
{
	return bRaised ? FString() : FString(TEXT("插上探测旗"));
}

void APlanetBeacon::Use(APlanetCharacter* By)
{
	if (bRaised) return;
	bRaised = true;
	PlanetAudio::Play(this, TEXT("Chime"), GetActorLocation(), 0.8f, 1.f, 4000.f);
	if (Planet) Planet->bSurveyed = true;
	int32 Done = 0, All = 0;
	for (const APlanetWorld* P : APlanetWorld::AllPlanets(this))
	{
		if (!P || !P->IsSatellite()) continue;
		++All;
		if (P->bSurveyed) ++Done;
	}
	if (By)
	{
		By->Toast(Done >= All ? FString::Printf(TEXT("探测旗升起来了！%d 颗星球全都插上了旗"), All)
			: FString::Printf(TEXT("探测旗升起来了：已探索 %d / %d 颗星球"), Done, All));
	}
}

// ==========================================================================================
// Bouncy mushroom
// ==========================================================================================

APlanetBouncer::APlanetBouncer() { PrimaryActorTick.bCanEverTick = true; }

void APlanetBouncer::Init(APlanetWorld* InPlanet, const FTransform& Xf, UStaticMesh* Stem, UStaticMesh* Cap, UMaterialInterface* StemMat, UMaterialInstanceDynamic* CapMID, float InCapTop, float InCapRadius)
{
	Planet = InPlanet;
	InitIdentity(TEXT("弹跳蘑菇"), Xf);
	USceneComponent* R = MakeSatRoot(this, Xf);
	AddMesh(R, Stem, StemMat, true);
	CapMesh = AddMesh(R, Cap, CapMID, false);   // stood on through the solid copy added by the spawner
	CapMesh->SetRelativeLocation(FVector(0.f, 0.f, InCapTop / FMath::Max(Xf.GetScale3D().Z, 0.01f) - 50.f));
	Glow = CapMID;
	CapTop = InCapTop;
	CapRadius = InCapRadius;
}

void APlanetBouncer::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Time += DeltaSeconds;
	Cooldown -= DeltaSeconds;
	// The cap wobbles after a bounce, like a jelly
	Squash *= FMath::Exp(-DeltaSeconds * 3.5f);
	const float W = Squash * FMath::Cos(Time * 18.f);
	if (CapMesh) CapMesh->SetRelativeScale3D(FVector(1.f + 0.18f * W, 1.f + 0.18f * W, 1.f - 0.3f * W));
	const float Night = Planet ? Planet->GetNightAt(GetActorLocation()) : 0.f;
	if (Glow) Glow->SetVectorParameterValue(TEXT("Emissive"), FLinearColor(0.15f, 0.55f, 1.2f) * (FMath::Lerp(0.6f, 2.2f, Night) + 3.f * FMath::Abs(W)));

	APlanetCharacter* C = Player(this);
	const FVector Up = GetActorUpVector();
	float H = 0.f, Across = 0.f;
	if (Cooldown > 0.f || !FeetNear(C, GetActorLocation() + Up * CapTop, Up, H, Across)) return;
	if (Across > CapRadius * 0.9f || H < -25.f || H > 30.f) return;
	const UCharacterMovementComponent* Move = C->GetCharacterMovement();
	if (!Move || (!Move->IsMovingOnGround() && FVector::DotProduct(Move->Velocity, Up) > 60.f)) return;
	// Keep a little of the way you were going, and throw you up high
	const FVector Along = FVector::VectorPlaneProject(Move->Velocity, Up).GetClampedToMaxSize(500.f);
	C->LaunchCharacter(Up * 2300.f + Along, true, true);
	PlanetAudio::Play(this, TEXT("Boing"), GetActorLocation() + Up * CapTop, 0.8f, FMath::FRandRange(0.95f, 1.05f), 3000.f);
	Squash = 1.f;
	Cooldown = 0.5f;
}

FString APlanetBouncer::GetUsePrompt(const APlanetCharacter* By) const
{
	return TEXT("跳上去（会被弹得很高）");
}

void APlanetBouncer::Use(APlanetCharacter* By)
{
	if (!By) return;
	// From beside it: a hop timed to come down on the middle of the cap
	const FVector Up = GetActorUpVector();
	const FVector To = FVector::VectorPlaneProject(GetActorLocation() - By->GetActorLocation(), Up);
	const UCharacterMovementComponent* Move = By->GetCharacterMovement();
	const float G = FMath::Max(Move ? FMath::Abs(Move->GetGravityZ()) : 1666.f, 100.f);
	const float Feet = By->GetCapsuleComponent() ? By->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 90.f;
	const float Rise = FMath::Max(CapTop - FVector::DotProduct(By->GetActorLocation() - Up * Feet - GetActorLocation(), Up), 0.f);
	constexpr float V = 1150.f;
	const float T = (V + FMath::Sqrt(FMath::Max(V * V - 2.f * G * Rise, 0.f))) / G;
	By->LaunchCharacter(Up * V + To.GetSafeNormal() * FMath::Min(To.Size() / FMath::Max(T, 0.3f), 900.f), true, true);
}

// ==========================================================================================
// Lava vent
// ==========================================================================================

APlanetVent::APlanetVent() { PrimaryActorTick.bCanEverTick = true; }

void APlanetVent::Init(APlanetWorld* InPlanet, const FTransform& Xf, UStaticMesh* Cone, UStaticMesh* Blob, UMaterialInterface* ConeMat, UMaterialInstanceDynamic* HotMID, float Phase)
{
	Planet = InPlanet;
	InitIdentity(TEXT("熔岩喷口"), Xf);
	USceneComponent* R = MakeSatRoot(this, Xf);
	AddMesh(R, Cone, ConeMat, false)->SetMaterial(1, HotMID);   // stood on through the solid copy added by the spawner
	Hot = HotMID;
	Blobs = NewObject<UInstancedStaticMeshComponent>(this);
	Blobs->SetupAttachment(R);
	Blobs->SetStaticMesh(Blob);
	Blobs->SetMaterial(0, HotMID);
	Blobs->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Blobs->SetCastShadow(false);
	Blobs->RegisterComponent();   // stays on the actor (its bounds with it); instances are given in world space
	Light = MakeLight(this, R, FVector(0.f, 0.f, RimTop + 60.f), FLinearColor(1.f, 0.42f, 0.1f), 2400.f);
	AddFocusBox(R, FVector(0.f, 0.f, 60.f), FVector(260.f, 260.f, 80.f));
	Wait = 6.f + Phase;
}

void APlanetVent::Start()
{
	const APlanetCharacter* Me = Player(this);
	if (Me && FVector::DistSquared(Me->GetActorLocation(), GetActorLocation()) < FMath::Square(6000.f))
	{
		PlanetAudio::Play(this, TEXT("Hiss"), GetActorLocation() + GetActorUpVector() * RimTop, 0.9f, FMath::FRandRange(0.9f, 1.05f), 4500.f);
	}
	Erupt = 3.4f;
	Fuse = -1.f;
	bLaunched = false;
	Wait = FMath::FRandRange(13.f, 22.f);
}

void APlanetVent::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Time += DeltaSeconds;
	if (Erupt > 0.f) Erupt -= DeltaSeconds;
	else if (Fuse > 0.f) { Fuse -= DeltaSeconds; if (Fuse <= 0.f) Start(); }
	else { Wait -= DeltaSeconds; if (Wait <= 0.f) Start(); }

	const FVector Up = GetActorUpVector();
	const FVector Throat = GetActorLocation() + Up * (RimTop - 30.f);
	const float Strength = Erupt > 0.f ? FMath::Min(1.f, Erupt / 0.6f) * FMath::Min(1.f, (3.4f - Erupt) / 0.25f + 0.2f) : 0.f;
	// Spit glowing blobs that arc up and fall back
	if (Erupt > 0.6f)
	{
		SpawnAcc += DeltaSeconds * 34.f;
		while (SpawnAcc >= 1.f && Live.Num() < 90)
		{
			SpawnAcc -= 1.f;
			FVector T1, T2;
			Up.FindBestAxisVectors(T1, T2);
			const float A = FMath::FRandRange(0.f, 2.f * PI);
			FBlob B;
			B.Pos = Throat + (T1 * FMath::Cos(A) + T2 * FMath::Sin(A)) * FMath::FRandRange(0.f, 60.f);
			B.Vel = Up * FMath::FRandRange(900.f, 2000.f) + (T1 * FMath::Cos(A) + T2 * FMath::Sin(A)) * FMath::FRandRange(80.f, 420.f);
			B.Life = FMath::FRandRange(1.6f, 3.f);
			B.Size = FMath::FRandRange(0.5f, 1.4f);
			Live.Add(B);
		}
	}
	const FVector Center = Planet ? Planet->GetPlanetCenter() : GetActorLocation() - Up * 10000.f;
	TArray<FTransform> Xf;
	for (int32 i = Live.Num() - 1; i >= 0; --i)
	{
		FBlob& B = Live[i];
		B.Age += DeltaSeconds;
		B.Vel += (Center - B.Pos).GetSafeNormal() * 1300.f * DeltaSeconds;
		B.Pos += B.Vel * DeltaSeconds;
		const bool bLanded = FVector::DotProduct(B.Pos - GetActorLocation(), Up) < 0.f && B.Age > 0.3f;
		if (B.Age > B.Life || bLanded) { Live.RemoveAtSwap(i); continue; }
		const float S = B.Size * (1.f - FMath::SmoothStep(B.Life * 0.7f, B.Life, B.Age));
		Xf.Add(FTransform(FQuat::Identity, B.Pos, FVector(S)));
	}
	if (Blobs)
	{
		if (Xf.Num() != Blobs->GetInstanceCount())
		{
			Blobs->ClearInstances();
			Blobs->AddInstances(Xf, false, true);
		}
		else if (Xf.Num() > 0) Blobs->BatchUpdateInstancesTransforms(0, Xf, true, true, true);
	}

	const float Night = Planet ? Planet->GetNightAt(GetActorLocation()) : 0.f;
	const float Glow = 0.8f + 0.2f * FMath::Sin(Time * 3.1f) + (Fuse > 0.f ? 0.8f : 0.f) + Strength * 3.f;
	if (Hot) Hot->SetVectorParameterValue(TEXT("Emissive"), FLinearColor(2.4f, 0.75f, 0.12f) * Glow);
	if (Light) Light->SetIntensity((300.f + Strength * 6000.f * (0.85f + 0.15f * FMath::Sin(Time * 37.f))) * FMath::Lerp(0.5f, 1.f, Night));

	// Standing over the throat when it goes: the blast throws you up
	if (Erupt > 0.8f && !bLaunched)
	{
		APlanetCharacter* C = Player(this);
		float H = 0.f, Across = 0.f;
		if (FeetNear(C, GetActorLocation(), Up, H, Across) && Across < 300.f && H > -40.f && H < 260.f)
		{
			C->LaunchCharacter(Up * 2600.f + FVector::VectorPlaneProject(C->GetActorLocation() - GetActorLocation(), Up).GetSafeNormal() * 350.f, true, true);
			C->Toast(TEXT("被喷口的热浪顶上了天！"));
			bLaunched = true;
		}
	}
}

FString APlanetVent::GetUsePrompt(const APlanetCharacter* By) const
{
	if (Erupt > 0.f) return FString();
	return Fuse > 0.f ? FString(TEXT("快躲开！")) : FString(TEXT("往喷口里扔块石头"));
}

void APlanetVent::Use(APlanetCharacter* By)
{
	if (Erupt > 0.f || Fuse > 0.f) return;
	Fuse = 1.4f;
	if (By) By->Toast(TEXT("石头掉进去了……喷口开始咕嘟咕嘟地冒泡"));
}

// ==========================================================================================
// Dust devil
// ==========================================================================================

APlanetDustDevil::APlanetDustDevil() { PrimaryActorTick.bCanEverTick = true; }

void APlanetDustDevil::Init(APlanetWorld* InPlanet, const FVector& InHomeDir, UStaticMesh* Puff, UMaterialInstanceDynamic* DustMID, int32 InSeed)
{
	Planet = InPlanet;
	HomeDir = InHomeDir.GetSafeNormal();
	Seed = InSeed;
	FRandomStream R(Seed);
	Heading = R.FRandRange(0.f, 2.f * PI);
	// Start a little way out from the pad
	FVector T1, T2;
	HomeDir.FindBestAxisVectors(T1, T2);
	const FVector Way = T1 * FMath::Cos(Heading) + T2 * FMath::Sin(Heading);
	Dir = FQuat(FVector::CrossProduct(HomeDir, Way).GetSafeNormal(), 3000.f / FMath::Max(Planet->GetRadius(), 1.f)).RotateVector(HomeDir).GetSafeNormal();

	const FTransform At(Planet->GetSurfacePoint(Dir));
	InitIdentity(TEXT("沙尘旋风"), At);
	USceneComponent* Root = MakeSatRoot(this, At);
	Puffs = NewObject<UInstancedStaticMeshComponent>(this);
	Puffs->SetupAttachment(Root);
	Puffs->SetStaticMesh(Puff);
	Puffs->SetMaterial(0, DustMID);
	Puffs->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Puffs->SetCastShadow(false);
	Puffs->RegisterComponent();   // stays on the actor (its bounds with it); instances are given in world space
	TArray<FTransform> Xf;
	Xf.Init(FTransform::Identity, NumPuffs);
	Puffs->AddInstances(Xf, false, true);
}

void APlanetDustDevil::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!Planet) return;
	{
		// a whirring rush of wind, heard when you are near
		const APlanetCharacter* Me = Player(this);
		const bool bNear = Me && FVector::DistSquared(Me->GetActorLocation(), GetActorLocation()) < FMath::Square(6000.f);
		if (!WhirlLoop && bNear) WhirlLoop = PlanetAudio::MakeLoop(GetRootComponent(), TEXT("Wind"), 3500.f);
		PlanetAudio::DriveLoop(WhirlLoop, bNear ? 0.7f : 0.f, 1.35f, DeltaSeconds, 1.f);
	}
	Time += DeltaSeconds;
	Cooldown -= DeltaSeconds;
	const float Rad = FMath::Max(Planet->GetRadius(), 1.f);

	// Wander: the heading drifts, and turns back towards the pad when it strays too far
	FVector T1 = FVector::VectorPlaneProject(FVector::CrossProduct(Dir, FVector::UpVector), Dir).GetSafeNormal();
	if (T1.IsNearlyZero()) T1 = FVector::VectorPlaneProject(FVector::ForwardVector, Dir).GetSafeNormal();
	const FVector T2 = FVector::CrossProduct(Dir, T1);
	Heading += (FMath::PerlinNoise1D(Time * 0.13f + Seed) * 1.6f) * DeltaSeconds;
	FVector Way = T1 * FMath::Cos(Heading) + T2 * FMath::Sin(Heading);
	const float FromPad = FMath::Acos(FMath::Clamp(float(FVector::DotProduct(Dir, HomeDir)), -1.f, 1.f)) * Rad;
	if (FromPad > 4500.f || FromPad < 1600.f)
	{
		const FVector Back = FVector::VectorPlaneProject(FromPad > 4500.f ? HomeDir - Dir : Dir - HomeDir, Dir).GetSafeNormal();
		Way = (Way + Back * DeltaSeconds * 1.5f).GetSafeNormal();
		Heading = FMath::Atan2(float(FVector::DotProduct(Way, T2)), float(FVector::DotProduct(Way, T1)));
	}
	Dir = FQuat(FVector::CrossProduct(Dir, Way).GetSafeNormal(), 230.f * DeltaSeconds / Rad).RotateVector(Dir).GetSafeNormal();
	const FVector Base = Planet->GetSurfacePoint(Dir);
	const FVector Up = Dir;
	SetActorLocation(Base);

	// The funnel: a spiral of puffs, thin at the ground and wide on top, spinning fast
	FVector U1, U2;
	Up.FindBestAxisVectors(U1, U2);
	constexpr int32 N = APlanetDustDevil::NumPuffs;
	TArray<FTransform> Xf;
	Xf.Reserve(N);
	for (int32 i = 0; i < N; ++i)
	{
		const float F = float(i) / (N - 1);
		const float Hgt = F * 1000.f;
		const float R = FMath::Lerp(35.f, 300.f, FMath::Pow(F, 1.4f)) * (0.85f + 0.15f * FMath::Sin(Time * 2.f + i));
		// Golden-angle spread round the funnel, all spinning together (a spin that varied with height would wind the
		// puffs up into a single twisted strand over time)
		const float A = Time * 6.f + i * 2.39996f + 0.5f * FMath::Sin(Time * 0.9f + F * 4.f);
		const FVector Lean = (U1 * FMath::Sin(Time * 0.7f) + U2 * FMath::Cos(Time * 0.5f)) * F * F * 120.f;
		const FVector P = Base + Up * Hgt + (U1 * FMath::Cos(A) + U2 * FMath::Sin(A)) * R + Lean;
		const float S = FMath::Lerp(0.35f, 1.25f, F) * (0.75f + 0.25f * FMath::Sin(Time * 3.f + i * 1.7f));
		Xf.Add(FTransform(FQuat::Identity, P, FVector(S)));
	}
	if (Puffs) Puffs->BatchUpdateInstancesTransforms(0, Xf, true, true, true);

	// Walk into it and it takes you up and spins you out
	APlanetCharacter* C = Player(this);
	float H = 0.f, Across = 0.f;
	if (Cooldown <= 0.f && FeetNear(C, Base, Up, H, Across) && Across < 260.f && H > -60.f && H < 700.f)
	{
		const FVector Out = FVector::VectorPlaneProject(C->GetActorLocation() - Base, Up).GetSafeNormal();
		const FVector Spin = FVector::CrossProduct(Up, Out.IsNearlyZero() ? U1 : Out);
		C->LaunchCharacter(Up * 1900.f + Spin * 900.f + Out * 300.f, true, true);
		C->Toast(TEXT("被沙尘旋风卷起来了！"));
		Cooldown = 5.f;
	}
}

// ==========================================================================================
// Frozen lakes
// ==========================================================================================

APlanetIceRink::APlanetIceRink() { PrimaryActorTick.bCanEverTick = true; }

void APlanetIceRink::Init(APlanetWorld* InPlanet, float InIceLevel)
{
	Planet = InPlanet;
	IceLevel = InIceLevel;
	// Stands in the middle of the pond by the pad (where the API's "teleport 结冰的池塘" takes you)
	const FVector D = InPlanet->SatPondDir.IsNearlyZero() ? InPlanet->SatSiteDir : InPlanet->SatPondDir;
	const FTransform At(FRotationMatrix::MakeFromZ(D).ToQuat(), InPlanet->GetSurfacePoint(D));
	InitIdentity(TEXT("结冰的池塘"), At);
	MakeSatRoot(this, At);
}

void APlanetIceRink::SetSlippery(UCharacterMovementComponent* Move, bool bOn)
{
	if (!Move || bOn == bOnIce) return;
	bOnIce = bOn;
	if (bOn)
	{
		SavedFriction = Move->GroundFriction;
		SavedBraking = Move->BrakingDecelerationWalking;
		SavedAccel = Move->MaxAcceleration;
		Move->GroundFriction = 0.12f;
		Move->BrakingDecelerationWalking = 70.f;
		Move->MaxAcceleration = 1100.f;
		Slid = Move;
	}
	else
	{
		Move->GroundFriction = SavedFriction;
		Move->BrakingDecelerationWalking = SavedBraking;
		Move->MaxAcceleration = SavedAccel;
		Slid = nullptr;
	}
}

void APlanetIceRink::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	APlanetCharacter* C = Cast<APlanetCharacter>(UGameplayStatics::GetPlayerCharacter(this, 0));
	UCharacterMovementComponent* Move = C ? C->GetCharacterMovement() : nullptr;
	if (!Move || !Planet) return;
	const UPlanetMovementComponent* PM = Cast<UPlanetMovementComponent>(Move);
	bool bIce = PM && PM->GetPlanet() == Planet && !C->IsOnRocket();
	if (bIce)
	{
		const float Half = C->GetCapsuleComponent() ? C->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 90.f;
		const FVector Feet = C->GetActorLocation() + Move->GetGravityDirection() * Half;
		bIce = Planet->GetGroundHeight(Feet) <= IceLevel + 3.f && (Feet - Planet->GetPlanetCenter()).Size() < Planet->GetRadius() + IceLevel + 60.f;
	}
	// Keep sliding in the air over the ice; only firm ground or leaving the planet restores the grip
	if (bIce || !Move->IsFalling()) SetSlippery(Move, bIce);
	if (bIce && !bTold)
	{
		bTold = true;
		C->Toast(TEXT("冰面很滑：可以滑冰，松开方向键会一直滑下去"));
	}
}

void APlanetIceRink::EndPlay(const EEndPlayReason::Type Reason)
{
	if (UCharacterMovementComponent* M = Slid.Get()) SetSlippery(M, false);
	Super::EndPlay(Reason);
}

// ==========================================================================================
// Building and placing them
// ==========================================================================================

void APlanetWorld::SpawnSatelliteFeatures()
{
	using B = FLowPolyMeshBuilder;
	using namespace PlanetShapes;
	UWorld* World = GetWorld();
	if (!World || !World->IsGameWorld() || bSatellite || SatFeatures.Num() > 0) return;
	UMaterialInterface* VertexMat = LoadMat(TEXT("/Game/Materials/M_Terrain.M_Terrain"), TEXT("/Engine/EngineDebugMaterials/VertexColorMaterial.VertexColorMaterial"));
	UMaterialInterface* LitMat = LoadMat(TEXT("/Game/Materials/M_Lit.M_Lit"), TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	int32 MeshNo = 0;
	auto Build = [&](const B& M, UMaterialInterface* Mat, bool bBox) { return M.Build(this, MakeUniqueObjectName(this, UStaticMesh::StaticClass(), *FString::Printf(TEXT("SM_SatThing%d"), MeshNo++)), Mat, bBox); };
	auto Build2 = [&](const B& M, UMaterialInterface* M0, UMaterialInterface* M1, bool bBox) { return M.Build(this, MakeUniqueObjectName(this, UStaticMesh::StaticClass(), *FString::Printf(TEXT("SM_SatThing%d"), MeshNo++)), TArray<UMaterialInterface*>{ M0, M1 }, bBox); };
	FActorSpawnParameters SP;
	SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	SP.ObjectFlags |= RF_Transient;
	auto Spawn = [&](UClass* Cls) { AActor* A = World->SpawnActor<AActor>(Cls, FTransform::Identity, SP); if (A) SatFeatures.Add(A); return A; };

	// ---- Shared meshes ----
	// Beacon: a tripod mast with a little orange box and a lamp on top (section 1 = the lamp)
	UMaterialInstanceDynamic* BeaconLampBase = nullptr;
	UStaticMesh* BeaconFrame = nullptr;
	UStaticMesh* BeaconFlag = nullptr;
	{
		B M;
		const FLinearColor Steel = B::VC(200, 204, 210), Orange = B::VC(240, 120, 40), Dark = B::VC(50, 52, 58);
		for (int32 k = 0; k < 3; ++k)
		{
			const float A = 2.f * PI * k / 3.f;
			Tube(M, { FVector(FMath::Cos(A) * 70.f, FMath::Sin(A) * 70.f, 0.f), FVector(0.f, 0.f, 95.f) }, 2.2f, 6, Steel);
			Sphere(M, FVector(FMath::Cos(A) * 70.f, FMath::Sin(A) * 70.f, 2.f), FVector(4.f), 4, 6, Dark);
		}
		Tube(M, { FVector(0.f, 0.f, 0.f), FVector(0.f, 0.f, APlanetBeacon::MastTop) }, 2.8f, 8, Steel);
		SoftBox(M, FVector(0.f, 0.f, 60.f), FVector(16.f, 12.f, 14.f), 3.f, Orange);
		SoftBox(M, FVector(16.5f, 0.f, 64.f), FVector(0.6f, 8.f, 6.f), 0.5f, Dark);
		Lathe(M, FVector(0.f, 0.f, APlanetBeacon::MastTop), { {0.f, 0.f}, {6.f, 0.f}, {6.f, 4.f}, {4.f, 5.f} }, 12, Dark, false, false);
		M.SetSection(1);
		Lathe(M, FVector(0.f, 0.f, APlanetBeacon::MastTop + 4.f), { {4.6f, 0.f}, {5.f, 10.f}, {3.f, 16.f}, {0.f, 17.f} }, 12, FLinearColor::White, false, false);
		BeaconLampBase = MakeLitMID(LitMat, FLinearColor(1.f, 0.6f, 0.25f), 0.3f, 0.f, FLinearColor::Black);
		BeaconFrame = Build2(M, VertexMat, BeaconLampBase, true);

		// The flag: waved orange cloth with a white ring and a dot on both faces, hanging off the mast towards +X
		B F;
		for (int32 s = 0; s < 6; ++s)
		{
			const float X0 = 4.f + s * 15.f;
			const float Wv = FMath::Sin(s * 1.1f) * 3.f;
			SoftBox(F, FVector(X0 + 7.5f, Wv, -30.f), FVector(7.6f, 0.6f, 30.f), 0.4f, Orange);
		}
		for (const float Side : { 1.f, -1.f })
		{
			const float Y = FMath::Sin(3.f * 1.1f) * 3.f + Side * 0.7f;
			Tube(F, Arc(FVector(52.f, Y, -30.f), 13.f, FVector::ForwardVector, FVector::UpVector, 0.f, 360.f, 20), 1.6f, 5, B::VC(250, 250, 246), true);
			Sphere(F, FVector(52.f, Y, -30.f), FVector(4.5f, 0.8f, 4.5f), 4, 8, B::VC(250, 250, 246));
		}
		BeaconFlag = Build(F, VertexMat, false);
	}
	auto PlaceBeacon = [&](APlanetWorld* S, const FVector& D, const FVector& Fwd)
	{
		APlanetBeacon* Bc = Cast<APlanetBeacon>(Spawn(APlanetBeacon::StaticClass()));
		if (!Bc) return;
		// Each beacon's lamp has its own copy of the material so it blinks on its own
		UMaterialInstanceDynamic* Lamp = CloneMID(BeaconLampBase, this);
		Bc->Init(S, FTransform(FRotationMatrix::MakeFromZX(D, Fwd).ToQuat(), S->GetSurfacePoint(D) - D * 4.f), BeaconFrame, BeaconFlag, VertexMat, Lamp);
	};

	// ---- Per planet ----
	for (APlanetWorld* S : Satellites)
	{
		if (!S || !S->GetRocketStation()) continue;
		const FVector Site = S->SatSiteDir.IsNearlyZero() ? S->FindSpawnDirection() : S->SatSiteDir;
		const FVector Pad = S->GetRocketStation()->GetActorLocation();
		const FVector PadFwd = S->GetRocketStation()->GetActorForwardVector();
		const float Flat = S->GetFlatLevel();
		FVector T1 = FVector::VectorPlaneProject(PadFwd, Site).GetSafeNormal();
		if (T1.IsNearlyZero()) Site.FindBestAxisVectors(T1, T1);
		const FVector T2 = FVector::CrossProduct(Site, T1);
		FRandomStream R(S->Seed + 404);
		TArray<FVector> Taken;
		// A spot on the surface at a bearing (degrees from the console's side) and distance (cm) from the pad
		auto Around = [&](float BearingDeg, float Dist)
		{
			const float A = FMath::DegreesToRadians(BearingDeg);
			const FVector Way = T1 * FMath::Cos(A) + T2 * FMath::Sin(A);
			return FQuat(FVector::CrossProduct(Site, Way).GetSafeNormal(), Dist / S->Radius).RotateVector(Site).GetSafeNormal();
		};
		auto Good = [&](const FVector& D, float Clear, float MaxSlope, bool bWantIce = false)
		{
			if (S->SlopeAt(D) > MaxSlope) return false;
			const float H = S->HeightAt(D);
			if (Flat > 0.f && !bWantIce && H < Flat + 15.f) return false;
			if (bWantIce && H > Flat + 1.f) return false;
			const FVector P = S->GetSurfacePoint(D);
			if (FVector::Dist(P, Pad) < 1500.f + Clear) return false;
			for (const FVector& O : Taken) if (FVector::Dist(P, O) < Clear * 2.f) return false;
			return true;
		};
		auto Find = [&](float MinDist, float MaxDist, float Clear, float MaxSlope, FVector& Out, bool bWantIce = false)
		{
			for (int32 Try = 0; Try < 240; ++Try)
			{
				const FVector D = Around(R.FRandRange(0.f, 360.f), R.FRandRange(MinDist, MaxDist));
				if (!Good(D, Clear, MaxSlope, bWantIce)) continue;
				Out = D;
				Taken.Add(S->GetSurfacePoint(D));
				return true;
			}
			return false;
		};
		auto FwdAt = [&](const FVector& D) { return FVector::VectorPlaneProject(Pad - S->GetSurfacePoint(D), D).GetSafeNormal(); };

		// The survey beacon, in plain sight of the console
		{
			FVector D = Around(-35.f, 1700.f);
			if (!Good(D, 150.f, 0.5f)) Find(1600.f, 3200.f, 150.f, 0.5f, D);
			else Taken.Add(S->GetSurfacePoint(D));
			PlaceBeacon(S, D, FwdAt(D));
		}

		// Samples to pick up
		{
			struct FSample { const TCHAR* Name; const TCHAR* Made; const TCHAR* Desc; int32 Count; };
			auto Prop = [&](UStaticMesh* Mesh, UMaterialInterface* Mat, const TCHAR* Name, const TCHAR* Made, const TCHAR* Desc, const FVector& D, TFunctionRef<void(APlanetProp::FSpec&)> Setup)
			{
				APlanetProp::FSpec Sp;
				Sp.Mesh = Mesh;
				Sp.Material = Mat;
				Sp.Name = Name;
				Sp.Category = TEXT("标本");
				Sp.MaterialName = Made;
				Sp.Desc = Desc;
				Setup(Sp);
				APlanetProp* P = Cast<APlanetProp>(Spawn(APlanetProp::StaticClass()));
				if (!P) return;
				FVector A1, A2;
				D.FindBestAxisVectors(A1, A2);
				const FQuat Q = FQuat(D, R.FRandRange(0.f, 2.f * PI)) * FRotationMatrix::MakeFromZX(D, A1).ToQuat();
				P->Init(S, Sp, FTransform(Q, S->GetSurfacePoint(D) + D * 3.f));
			};
			auto Glowy = [&](const FLinearColor& Col, const FLinearColor& Em) { return MakeLitMID(LitMat, Col, 0.12f, 0.f, Em); };
			auto RockMesh = [&](const FVector& Radii, const FLinearColor& Dark, const FLinearColor& Light, int32 SeedOff)
			{
				B M;
				FRandomStream RR(S->Seed + SeedOff);
				const FVector Off(RR.FRandRange(-50.f, 50.f), RR.FRandRange(-50.f, 50.f), RR.FRandRange(-50.f, 50.f));
				PlanetFlora::Rock(M, FVector(0.f, 0.f, Radii.Z * 0.8f), Radii, 6, 9, [&](const FVector& Dd) { return FMath::PerlinNoise3D(Dd * 1.7f + Off) * 0.3f; }, Dark, Light, Light, 0.f);
				return Build(M, VertexMat, false);
			};
			auto Crystal = [&](float Scale)
			{
				B M;
				FRandomStream RR(S->Seed + 77);
				for (int32 i = 0; i < 4; ++i)
				{
					const float A = i * 2.1f;
					const FVector Lean = FVector(FMath::Cos(A) * 0.35f * (i > 0), FMath::Sin(A) * 0.35f * (i > 0), 1.f).GetSafeNormal();
					const FQuat Q = FRotationMatrix::MakeFromZ(Lean).ToQuat();
					const float Hh = (i == 0 ? 13.f : 8.f) * Scale, Rr = (i == 0 ? 2.6f : 1.8f) * Scale;
					const FVector Foot = FVector(FMath::Cos(A) * 2.f * (i > 0), FMath::Sin(A) * 2.f * (i > 0), 0.f) * Scale;
					M.AddFrustum(Foot, Rr, Rr * 0.85f, Hh, 6, FLinearColor::White, RR, 0.f, true, Q);
					M.AddFrustum(Foot + Lean * Hh, Rr * 0.85f, 0.f, Hh * 0.4f, 6, FLinearColor::White, RR, 0.f, false, Q);
				}
				return M;
			};
			auto Many = [&](int32 N, float MinD, float MaxD, TFunctionRef<void(const FVector&)> Put)
			{
				for (int32 i = 0; i < N; ++i)
				{
					FVector D;
					if (Find(MinD, MaxD, 90.f, 0.45f, D)) Put(D);
				}
			};

			switch (S->SatKind)
			{
			case 0:   // 赤砂星
			{
				B Cm = Crystal(1.f);
				UMaterialInstanceDynamic* Cyan = Glowy(FLinearColor(0.35f, 0.8f, 1.f), FLinearColor(0.2f, 0.7f, 1.1f));
				UStaticMesh* CrystalMesh = Build(Cm, Cyan, false);
				Many(3, 900.f, 2600.f, [&](const FVector& D) { Prop(CrystalMesh, Cyan, TEXT("发光水晶"), TEXT("石英质晶体"), TEXT("赤砂星上一簇会发光的小水晶，敲一下会亮起来"), D, [&](APlanetProp::FSpec& Sp)
				{
					Sp.Half = FVector(5.f, 5.f, 9.f); Sp.Offset = FVector(0.f, 0.f, 9.f); Sp.Mass = 0.6f;
					Sp.UseKind = EPlanetPropUse::Action; Sp.bUseToggles = true; Sp.UseVerb = TEXT("敲一下"); Sp.UseVerbOff = TEXT("让它暗下去");
					Sp.UseLines = { TEXT("叮——水晶亮起了青蓝色的光"), TEXT("光慢慢暗了下去") };
					Sp.LightIntensity = 60.f; Sp.LightColor = FLinearColor(0.35f, 0.8f, 1.f); Sp.LightRadius = 400.f; Sp.LightOffset = FVector(0.f, 0.f, 10.f);
				}); });
				B Sm;
				const FLinearColor Bands[4] = { B::VC(200, 110, 66), B::VC(236, 170, 110), B::VC(170, 82, 52), B::VC(224, 150, 96) };
				for (int32 b = 0; b < 4; ++b) SoftBox(Sm, FVector(0.f, 0.f, 2.f + b * 3.5f), FVector(11.f - b * 0.8f, 8.f - b * 0.5f, 1.9f), 1.2f, Bands[b]);
				UStaticMesh* Sandstone = Build(Sm, VertexMat, false);
				Many(2, 900.f, 2800.f, [&](const FVector& D) { Prop(Sandstone, VertexMat, TEXT("层状砂岩"), TEXT("砂岩"), TEXT("一层一层的红色砂岩，每一层都是很久以前的一次沙暴"), D, [&](APlanetProp::FSpec& Sp)
				{
					Sp.Half = FVector(11.f, 8.f, 7.5f); Sp.Offset = FVector(0.f, 0.f, 7.5f); Sp.Mass = 2.5f;
					Sp.UseKind = EPlanetPropUse::Action; Sp.UseVerb = TEXT("数数有几层");
					Sp.UseLines = { TEXT("一、二、三、四……四层，颜色一层深一层浅"), TEXT("用指甲一刮，掉下来一点红色的细沙") };
				}); });
				UStaticMesh* Meteor = RockMesh(FVector(12.f, 10.f, 8.f), B::VC(40, 36, 36), B::VC(110, 96, 88), 91);
				Many(2, 1200.f, 3200.f, [&](const FVector& D) { Prop(Meteor, VertexMat, TEXT("铁陨石"), TEXT("铁镍合金"), TEXT("从天上掉下来的一块铁，比看上去重得多"), D, [&](APlanetProp::FSpec& Sp)
				{
					Sp.Half = FVector(12.f, 10.f, 8.f); Sp.Offset = FVector(0.f, 0.f, 8.f); Sp.Mass = 9.f;
					Sp.UseKind = EPlanetPropUse::Action; Sp.UseVerb = TEXT("掂一掂");
					Sp.UseLines = { TEXT("好沉！这么小一块就有好几公斤"), TEXT("表面坑坑洼洼的，是穿过大气时烧熔的痕迹") };
				}); });
				break;
			}
			case 1:   // 冰霜星
			{
				B Bm;
				Sphere(Bm, FVector(0.f, 0.f, 9.f), FVector(9.f), 7, 10, [](const FVector& N) { return B::VC(240, 246, 255) * (0.92f + 0.08f * FMath::PerlinNoise3D(N * 4.f)); });
				UStaticMesh* Snowball = Build(Bm, VertexMat, false);
				Many(7, 700.f, 2200.f, [&](const FVector& D) { Prop(Snowball, VertexMat, TEXT("雪球"), TEXT("压实的雪"), TEXT("冰霜星上的雪很好捏，扔出去一碰就碎"), D, [&](APlanetProp::FSpec& Sp)
				{
					Sp.bSphere = true; Sp.Radius = 9.f; Sp.Offset = FVector(0.f, 0.f, 9.f); Sp.Mass = 0.4f; Sp.Bounce = 0.05f;
					Sp.BreakSpeed = 650.f; Sp.ShardColor = FLinearColor(0.95f, 0.97f, 1.f);
					Sp.Category = TEXT("玩具");
				}); });
				B Cm = Crystal(1.2f);
				UMaterialInstanceDynamic* Pale = Glowy(FLinearColor(0.75f, 0.9f, 1.f), FLinearColor(0.35f, 0.6f, 1.f) * 0.8f);
				UStaticMesh* IceCrystal = Build(Cm, Pale, false);
				Many(3, 900.f, 2600.f, [&](const FVector& D) { Prop(IceCrystal, Pale, TEXT("冰晶"), TEXT("冰"), TEXT("冰霜星上长出来的冰晶，在手里也不会化"), D, [&](APlanetProp::FSpec& Sp)
				{
					Sp.Half = FVector(6.f, 6.f, 11.f); Sp.Offset = FVector(0.f, 0.f, 11.f); Sp.Mass = 0.5f;
					Sp.UseKind = EPlanetPropUse::Action; Sp.bUseToggles = true; Sp.UseVerb = TEXT("哈一口气"); Sp.UseVerbOff = TEXT("等它暗下去");
					Sp.UseLines = { TEXT("冰晶被你的热气一哈，从里面透出淡蓝色的光"), TEXT("光一点点褪去，又变回透明的了") };
					Sp.LightIntensity = 45.f; Sp.LightColor = FLinearColor(0.6f, 0.82f, 1.f); Sp.LightRadius = 380.f; Sp.LightOffset = FVector(0.f, 0.f, 12.f);
				}); });
				B Km;
				SoftBox(Km, FVector(0.f, 0.f, 8.f), FVector(10.f, 9.f, 8.f), 2.f, B::VC(176, 214, 240));
				FRandomStream Bubbles(S->Seed + 5);
				for (int32 b = 0; b < 9; ++b)
				{
					const FVector P(Bubbles.FRandRange(-9.f, 9.f), Bubbles.FRandRange(-8.f, 8.f), Bubbles.FRandRange(2.f, 15.f));
					const FVector Face = P.GetAbs().X / 10.f > P.GetAbs().Y / 9.f ? FVector(FMath::Sign(P.X) * 10.1f, P.Y, P.Z) : FVector(P.X, FMath::Sign(P.Y) * 9.1f, P.Z);
					Sphere(Km, Face, FVector(Bubbles.FRandRange(0.6f, 1.4f)), 3, 6, B::VC(246, 250, 255));
				}
				UStaticMesh* Block = Build(Km, VertexMat, false);
				Many(2, 900.f, 2600.f, [&](const FVector& D) { Prop(Block, VertexMat, TEXT("气泡冰块"), TEXT("冰"), TEXT("冻着一串串小气泡的冰块，从结冰的湖边敲下来的"), D, [&](APlanetProp::FSpec& Sp)
				{
					Sp.Half = FVector(10.f, 9.f, 8.f); Sp.Offset = FVector(0.f, 0.f, 8.f); Sp.Mass = 1.6f; Sp.Friction = 0.05f;
					Sp.UseKind = EPlanetPropUse::Action; Sp.UseVerb = TEXT("对着天空看");
					Sp.UseLines = { TEXT("透过冰块，天空变成了更深的蓝色"), TEXT("里面的小气泡排成一串一串，像被冻住的汽水") };
				}); });
				break;
			}
			case 2:   // 翠菇星
			{
				B Mm;
				Lathe(Mm, FVector::ZeroVector, { {1.6f, 0.f}, {1.3f, 6.f}, {1.1f, 10.f} }, 10, FLinearColor::White, true, false);
				Lathe(Mm, FVector(0.f, 0.f, 9.f), { {0.f, 0.f}, {6.5f, 0.f}, {6.f, 2.5f}, {4.f, 5.f}, {0.f, 6.f} }, 14, FLinearColor::White, false, false);
				UMaterialInstanceDynamic* Pink = Glowy(FLinearColor(1.f, 0.5f, 0.85f), FLinearColor(1.1f, 0.3f, 0.85f) * 0.6f);
				UStaticMesh* Little = Build(Mm, Pink, false);
				Many(4, 800.f, 2600.f, [&](const FVector& D) { Prop(Little, Pink, TEXT("发光小蘑菇"), TEXT("菌类"), TEXT("翠菇星的小蘑菇，一捏菌盖就会亮"), D, [&](APlanetProp::FSpec& Sp)
				{
					Sp.Half = FVector(6.5f, 6.5f, 7.5f); Sp.Offset = FVector(0.f, 0.f, 7.5f); Sp.Mass = 0.1f;
					Sp.UseKind = EPlanetPropUse::Action; Sp.bUseToggles = true; Sp.UseVerb = TEXT("捏一下菌盖"); Sp.UseVerbOff = TEXT("让它歇一会");
					Sp.UseLines = { TEXT("菌盖一软，亮起了粉紫色的光，还飘出几粒发光的孢子"), TEXT("光慢慢熄了") };
					Sp.LightIntensity = 40.f; Sp.LightColor = FLinearColor(1.f, 0.45f, 0.85f); Sp.LightRadius = 360.f; Sp.LightOffset = FVector(0.f, 0.f, 12.f);
				}); });
				B Pm;
				Sphere(Pm, FVector(0.f, 0.f, 11.f), FVector(12.f, 12.f, 10.f), 7, 12, [](const FVector& N) { return N.Z > 0.6f ? B::VC(226, 214, 186) : B::VC(196, 178, 140) * (0.9f + 0.1f * FMath::PerlinNoise3D(N * 5.f)); });
				UStaticMesh* Puffball = Build(Pm, VertexMat, false);
				Many(3, 800.f, 2600.f, [&](const FVector& D) { Prop(Puffball, VertexMat, TEXT("马勃球"), TEXT("菌类"), TEXT("软软的圆蘑菇，弹性特别好，扔出去会蹦好远"), D, [&](APlanetProp::FSpec& Sp)
				{
					Sp.bSphere = true; Sp.Radius = 11.f; Sp.Offset = FVector(0.f, 0.f, 11.f); Sp.Mass = 0.15f; Sp.Bounce = 0.85f;
					Sp.Category = TEXT("玩具");
					Sp.UseKind = EPlanetPropUse::Action; Sp.UseVerb = TEXT("捏一下");
					Sp.UseLines = { TEXT("噗——喷出一小团绿色的孢子烟"), TEXT("噗！又是一团，像个会喘气的小球") };
				}); });
				UStaticMesh* Moss = RockMesh(FVector(13.f, 11.f, 8.f), B::VC(60, 70, 64), B::VC(110, 170, 90), 93);
				Many(2, 900.f, 2800.f, [&](const FVector& D) { Prop(Moss, VertexMat, TEXT("苔藓石"), TEXT("岩石和苔藓"), TEXT("长满软绒绒苔藓的石头，摸上去湿湿的"), D, [&](APlanetProp::FSpec& Sp)
				{
					Sp.Half = FVector(13.f, 11.f, 8.f); Sp.Offset = FVector(0.f, 0.f, 8.f); Sp.Mass = 3.f;
					Sp.UseKind = EPlanetPropUse::Action; Sp.UseVerb = TEXT("摸一摸苔藓");
					Sp.UseLines = { TEXT("软软的，像一块小地毯"), TEXT("苔藓里藏着几只比芝麻还小的发光虫") };
				}); });
				break;
			}
			case 3:   // 熔岩星
			{
				UMaterialInstanceDynamic* Glass = MakeLitMID(LitMat, FLinearColor(0.012f, 0.01f, 0.014f), 0.08f, 0.f, FLinearColor::Black);
				B Om;
				FRandomStream RR(S->Seed + 9);
				for (int32 i = 0; i < 3; ++i)
				{
					const FQuat Q = FRotationMatrix::MakeFromZ(FVector(RR.FRandRange(-0.5f, 0.5f), RR.FRandRange(-0.5f, 0.5f), 1.f)).ToQuat();
					Om.AddFrustum(FVector(RR.FRandRange(-4.f, 4.f), RR.FRandRange(-4.f, 4.f), 0.f), RR.FRandRange(4.f, 6.f), RR.FRandRange(1.f, 2.f), RR.FRandRange(10.f, 16.f), 5, FLinearColor::White, RR, 0.6f, true, Q);
				}
				UStaticMesh* Obsidian = Build(Om, Glass, false);
				Many(3, 800.f, 2600.f, [&](const FVector& D) { Prop(Obsidian, Glass, TEXT("黑曜石"), TEXT("火山玻璃"), TEXT("熔岩一下子冷下来变成的黑色玻璃，边缘很锋利"), D, [&](APlanetProp::FSpec& Sp)
				{
					Sp.Half = FVector(8.f, 8.f, 8.f); Sp.Offset = FVector(0.f, 0.f, 8.f); Sp.Mass = 1.2f;
					Sp.UseKind = EPlanetPropUse::Action; Sp.UseVerb = TEXT("照一照");
					Sp.UseLines = { TEXT("黑得发亮，能照出你自己的脸"), TEXT("断口像贝壳一样一圈一圈的") };
				}); });
				UStaticMesh* Pumice = RockMesh(FVector(11.f, 9.f, 8.f), B::VC(150, 144, 136), B::VC(206, 200, 190), 95);
				Many(2, 800.f, 2600.f, [&](const FVector& D) { Prop(Pumice, VertexMat, TEXT("浮岩"), TEXT("多孔火山岩"), TEXT("满是小孔的石头，轻得能浮在水上"), D, [&](APlanetProp::FSpec& Sp)
				{
					Sp.Half = FVector(11.f, 9.f, 8.f); Sp.Offset = FVector(0.f, 0.f, 8.f); Sp.Mass = 0.3f; Sp.Buoyancy = 3.f;
					Sp.UseKind = EPlanetPropUse::Action; Sp.UseVerb = TEXT("掂一掂");
					Sp.UseLines = { TEXT("轻飘飘的，像一块石头做的海绵"), TEXT("带回家扔进海里，它会浮起来") };
				}); });
				B Em;
				PlanetFlora::Rock(Em, FVector(0.f, 0.f, 6.f), FVector(9.f, 8.f, 7.f), 6, 9, [](const FVector& Dd) { return FMath::PerlinNoise3D(Dd * 2.f) * 0.3f; }, FLinearColor::White, FLinearColor::White, FLinearColor::White, 0.f);
				UMaterialInstanceDynamic* Ember = Glowy(FLinearColor(0.3f, 0.08f, 0.04f), FLinearColor(1.6f, 0.4f, 0.06f));
				UStaticMesh* EmberRock = Build(Em, Ember, false);
				Many(3, 800.f, 2600.f, [&](const FVector& D) { Prop(EmberRock, Ember, TEXT("余烬石"), TEXT("熔岩冷却的岩块"), TEXT("还没完全冷透的熔岩块，裂缝里透着红光"), D, [&](APlanetProp::FSpec& Sp)
				{
					Sp.Half = FVector(9.f, 8.f, 7.f); Sp.Offset = FVector(0.f, 0.f, 7.f); Sp.Mass = 1.5f;
					Sp.UseKind = EPlanetPropUse::Action; Sp.bUseToggles = true; Sp.UseVerb = TEXT("吹一吹"); Sp.UseVerbOff = TEXT("等它冷下来");
					Sp.UseLines = { TEXT("呼——裂缝里的红光一下子亮了起来，还有点烫手"), TEXT("红光暗下去了，摸上去只剩一点温热") };
					Sp.LightIntensity = 70.f; Sp.LightColor = FLinearColor(1.f, 0.42f, 0.12f); Sp.LightRadius = 420.f; Sp.LightOffset = FVector(0.f, 0.f, 10.f); Sp.bFlicker = true;
				}); });
				break;
			}
			default: break;
			}
		}

		// Each planet's own thing
		switch (S->SatKind)
		{
		case 0:   // 赤砂星: two dust devils roaming round the pad
		{
			B Pm;
			Sphere(Pm, FVector::ZeroVector, FVector(50.f), 5, 8, FLinearColor::White);
			UStaticMesh* Puff = Build(Pm, LitMat, false);
			for (int32 k = 0; k < 2; ++k)
			{
				UMaterialInstanceDynamic* Dust = MakeLitMID(LitMat, FLinearColor(0.72f, 0.38f, 0.22f), 1.f, 0.f, FLinearColor(0.72f, 0.38f, 0.22f) * 0.25f);
				APlanetDustDevil* Dd = Cast<APlanetDustDevil>(Spawn(APlanetDustDevil::StaticClass()));
				if (Dd) Dd->Init(S, Site, Puff, Dust, S->Seed + 600 + k * 31);
			}
			break;
		}
		case 1:   // 冰霜星: the frozen lakes are slippery
		{
			APlanetIceRink* Rk = Cast<APlanetIceRink>(Spawn(APlanetIceRink::StaticClass()));
			if (Rk) Rk->Init(S, Flat);
			break;
		}
		case 2:   // 翠菇星: bouncy blue mushrooms near the pad
		{
			B Stem, Cap;
			Lathe(Stem, FVector::ZeroVector, { {30.f, 0.f}, {24.f, 20.f}, {19.f, 50.f}, {18.f, 70.f}, {20.f, 82.f} }, 14, B::VC(236, 230, 214), false, false);
			Lathe(Cap, FVector::ZeroVector, { {0.f, 0.f}, {140.f, 0.f}, {150.f, 8.f}, {138.f, 24.f}, {104.f, 40.f}, {56.f, 48.f}, {0.f, 50.f} }, 24, FLinearColor::White, false, false);
			Cap.SetSection(1);
			FRandomStream Sr(S->Seed + 3);
			for (int32 k = 0; k < 9; ++k)
			{
				const float A = Sr.FRandRange(0.f, 2.f * PI), Rr = Sr.FRandRange(20.f, 115.f);
				const float Z = Rr < 56.f ? 48.f : Rr < 104.f ? FMath::Lerp(48.f, 40.f, (Rr - 56.f) / 48.f) : FMath::Lerp(40.f, 24.f, (Rr - 104.f) / 34.f);
				Sphere(Cap, FVector(FMath::Cos(A) * Rr, FMath::Sin(A) * Rr, Z + 1.f), FVector(Sr.FRandRange(7.f, 13.f), Sr.FRandRange(7.f, 13.f), 3.f), 3, 8, B::VC(246, 250, 255));
			}
			UStaticMesh* StemMesh = Build(Stem, VertexMat, true);
			UMaterialInstanceDynamic* CapBase = MakeLitMID(LitMat, FLinearColor(0.2f, 0.5f, 0.95f), 0.35f, 0.f, FLinearColor(0.15f, 0.55f, 1.2f));
			UStaticMesh* CapMesh = Build2(Cap, CapBase, VertexMat, false);
			B CapSolid;
			Lathe(CapSolid, FVector(0.f, 0.f, 82.f), { {0.f, 0.f}, {140.f, 0.f}, {150.f, 8.f}, {138.f, 24.f}, {104.f, 40.f}, {56.f, 48.f}, {0.f, 50.f} }, 12, FLinearColor::White, false, false);
			for (int32 k = 0; k < 6; ++k)
			{
				FVector D;
				if (!Find(k < 2 ? 1500.f : 1800.f, k < 2 ? 2400.f : 4200.f, 260.f, 0.3f, D)) continue;
				const float Sc = R.FRandRange(0.85f, 1.15f);
				APlanetBouncer* Bn = Cast<APlanetBouncer>(Spawn(APlanetBouncer::StaticClass()));
				if (!Bn) continue;
				UMaterialInstanceDynamic* Glow = CloneMID(CapBase, this);
				Bn->Init(S, FTransform(FRotationMatrix::MakeFromZX(D, FwdAt(D)).ToQuat(), S->GetSurfacePoint(D) - D * 6.f, FVector(Sc)), StemMesh, CapMesh, VertexMat, Glow,
					(82.f + 50.f) * Sc, 145.f * Sc);
				AddSolid(Bn, Bn->GetRootComponent(), CapSolid);
			}
			break;
		}
		case 3:   // 熔岩星: three vents
		{
			B Cone;
			const FLinearColor Basalt = B::VC(46, 40, 42), Rim = B::VC(84, 66, 60), Throat = B::VC(255, 130, 40);
			Lathe(Cone, FVector::ZeroVector, { {300.f, -20.f}, {240.f, 30.f}, {160.f, 72.f}, {136.f, APlanetVent::RimTop}, {120.f, APlanetVent::RimTop - 6.f}, {90.f, 40.f}, {0.f, 30.f} }, 20,
				[&](int32 i) { return i < 2 ? Basalt : i < 4 ? Rim : Throat; }, false, false);
			Cone.SetSection(1);
			Lathe(Cone, FVector(0.f, 0.f, 32.f), { {0.f, 0.f}, {96.f, 0.f}, {96.f, 2.f}, {0.f, 4.f} }, 20, FLinearColor::White, false, false);
			UMaterialInstanceDynamic* HotBase = MakeLitMID(LitMat, FLinearColor(1.f, 0.4f, 0.08f), 0.6f, 0.f, FLinearColor(2.4f, 0.75f, 0.12f));
			UStaticMesh* ConeMesh = Build2(Cone, VertexMat, HotBase, false);
			B ConeSolid;
			Lathe(ConeSolid, FVector::ZeroVector, { {300.f, -20.f}, {240.f, 30.f}, {160.f, 72.f}, {136.f, APlanetVent::RimTop}, {120.f, APlanetVent::RimTop - 6.f}, {90.f, 40.f}, {0.f, 30.f} }, 12, FLinearColor::White, false, false);
			B Bm;
			Sphere(Bm, FVector::ZeroVector, FVector(14.f), 4, 7, FLinearColor::White);
			UStaticMesh* BlobMesh = Build(Bm, HotBase, false);
			for (int32 k = 0; k < 3; ++k)
			{
				FVector D;
				if (!Find(k == 0 ? 1700.f : 2000.f, k == 0 ? 2600.f : 4200.f, 400.f, 0.3f, D)) continue;
				APlanetVent* V = Cast<APlanetVent>(Spawn(APlanetVent::StaticClass()));
				if (!V) continue;
				UMaterialInstanceDynamic* Hot = CloneMID(HotBase, this);
				V->Init(S, FTransform(FRotationMatrix::MakeFromZX(D, FwdAt(D)).ToQuat(), S->GetSurfacePoint(D) - D * 10.f), ConeMesh, BlobMesh, VertexMat, Hot, k * 5.f);
				AddSolid(V, V->GetRootComponent(), ConeSolid);
			}
			break;
		}
		default: break;
		}
	}
	UE_LOG(LogTemp, Log, TEXT("TinyPlanet: %d things placed on the other planets"), SatFeatures.Num());
}
