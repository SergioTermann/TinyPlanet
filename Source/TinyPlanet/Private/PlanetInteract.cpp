// Things in and around the villa the explorer can use: loose physics props, doors, wall switches,
// the TV / lamps / kitchen tap, seats and beds, and boards to write on.

#include "PlanetInteract.h"
#include "PlanetUser.h"
#include "PlanetAudio.h"
#include "Components/AudioComponent.h"
#include "PlanetWorld.h"
#include "PlanetCharacter.h"
#include "PlanetClock.h"
#include "LowPolyMeshBuilder.h"

#include "Components/BoxComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Camera/CameraComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Canvas.h"
#include "Engine/CollisionProfile.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Engine/OverlapResult.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "ImageUtils.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "CanvasItem.h"
#include "Styling/CoreStyle.h"
#include "Fonts/SlateFontInfo.h"
#include "PlanetFont.h"
#include "Misc/FileHelper.h"
#include "Framework/Application/SlateApplication.h"
#include "Fonts/FontMeasure.h"
#include "Rendering/SlateRenderer.h"

namespace PlanetInteractDetail
{
	static USceneComponent* MakeRoot(AActor* Owner, const FTransform& Xf)
	{
		USceneComponent* R = NewObject<USceneComponent>(Owner, TEXT("Root"));
		R->SetMobility(EComponentMobility::Movable);
		Owner->SetRootComponent(R);
		R->RegisterComponent();
		Owner->SetActorTransform(Xf);
		return R;
	}

	/** Flat quad in the YZ plane facing +X; texture U runs to the viewer's right (-Y), V downwards. */
	static UStaticMesh* MakeQuad(UObject* Outer, float W, float H, UMaterialInterface* Mat)
	{
		FLowPolyMeshBuilder B;
		B.AddQuadUV(FVector(0.f, W * 0.5f, H * 0.5f), FVector(0.f, -W * 0.5f, H * 0.5f), FVector(0.f, -W * 0.5f, -H * 0.5f), FVector(0.f, W * 0.5f, -H * 0.5f),
			FVector2f(0.f, 0.f), FVector2f(1.f, 0.f), FVector2f(1.f, 1.f), FVector2f(0.f, 1.f), FVector::ForwardVector, FLinearColor::White);
		return B.Build(Outer, MakeUniqueObjectName(Outer, UStaticMesh::StaticClass(), TEXT("SM_Quad")), Mat, false);
	}

	static FSlateFontInfo Font(float Size, bool bBold = false)
	{
		return PlanetFont::Get(Size, bBold);
	}

	static void Fill(UCanvas* C, const FVector2D& Pos, const FVector2D& Size, const FLinearColor& Col)
	{
		FCanvasTileItem Tile(Pos, Size, Col);
		Tile.BlendMode = SE_BLEND_Translucent;
		C->DrawItem(Tile);
	}

	static void Text(UCanvas* C, const FVector2D& Pos, const FString& S, const FSlateFontInfo& F, const FLinearColor& Col, bool bCentre = false)
	{
		FCanvasTextItem Item(Pos, FText::FromString(S), F, Col);
		Item.bCentreX = bCentre;
		Item.EnableShadow(FLinearColor(0.f, 0.f, 0.f, 0.5f));
		C->DrawItem(Item);
	}

	static UPointLightComponent* MakeLight(AActor* Owner, USceneComponent* Parent, const FVector& Rel, float Lumens, float Radius, const FLinearColor& Col)
	{
		UPointLightComponent* L = NewObject<UPointLightComponent>(Owner);
		L->SetupAttachment(Parent);
		L->SetMobility(EComponentMobility::Movable);
		L->SetRelativeLocation(Rel);
		L->SetIntensityUnits(ELightUnits::Lumens);
		L->SetIntensity(Lumens);
		L->SetAttenuationRadius(Radius);
		L->SetLightColor(Col);
		L->SetSourceRadius(4.f);
		L->SetCastShadows(false);
		L->SetLightingChannels(true, true, false);
		L->RegisterComponent();
		return L;
	}
}
using namespace PlanetInteractDetail;

// ==========================================================================================
// Base
// ==========================================================================================

APlanetInteractable::APlanetInteractable()
{
	PrimaryActorTick.bCanEverTick = false;
}

void APlanetInteractable::InitIdentity(const FString& Name, const FTransform& Spawn)
{
	DisplayName = Name;
	const FVector P = Spawn.GetLocation();
	const FString Key = FString::Printf(TEXT("%s/%s/%.1f/%.1f/%.1f"), *GetClass()->GetName(), *Name, P.X, P.Y, P.Z);
	PersistentId = TEXT("obj_") + FGuid::NewDeterministicGuid(Key).ToString(EGuidFormats::DigitsLower);
}

FVector APlanetInteractable::UpAt(const FVector& WorldPos) const
{
	return Planet ? Planet->GetPropUp(WorldPos) : FVector::UpVector;
}

UBoxComponent* APlanetInteractable::AddFocusBox(USceneComponent* Parent, const FVector& Center, const FVector& Half)
{
	UBoxComponent* B = NewObject<UBoxComponent>(this);
	B->SetupAttachment(Parent);
	B->SetMobility(EComponentMobility::Movable);
	B->SetRelativeLocation(Center);
	B->InitBoxExtent(Half);
	B->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	B->SetCollisionResponseToAllChannels(ECR_Ignore);
	B->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	B->SetGenerateOverlapEvents(false);
	B->SetCanEverAffectNavigation(false);
	B->RegisterComponent();
	return B;
}

UStaticMeshComponent* APlanetInteractable::AddMesh(USceneComponent* Parent, UStaticMesh* Mesh, UMaterialInterface* Mat, bool bCollide)
{
	UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
	if (Parent) C->SetupAttachment(Parent);
	C->SetMobility(EComponentMobility::Movable);
	C->SetStaticMesh(Mesh);
	if (Mat) C->SetMaterial(0, Mat);
	C->SetCanEverAffectNavigation(false);
	C->SetLightingChannels(true, true, false);
	C->CanCharacterStepUpOn = ECB_No;
	if (bCollide)
	{
		C->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
		C->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	}
	else
	{
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
	C->RegisterComponent();
	return C;
}

// ==========================================================================================
// Loose props
// ==========================================================================================

APlanetProp::APlanetProp()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PrePhysics;
}

void APlanetProp::Init(APlanetWorld* InPlanet, const FSpec& InSpec, const FTransform& Xf)
{
	Planet = InPlanet;
	Spec = InSpec;
	InitIdentity(Spec.Name, Xf);
	HomeXf = Xf;

	UShapeComponent* Shape = nullptr;
	if (Spec.bSphere)
	{
		USphereComponent* S = NewObject<USphereComponent>(this, TEXT("Body"));
		S->InitSphereRadius(Spec.Radius);
		Shape = S;
	}
	else
	{
		UBoxComponent* B = NewObject<UBoxComponent>(this, TEXT("Body"));
		B->InitBoxExtent(Spec.Half);
		Shape = B;
	}
	Shape->SetMobility(EComponentMobility::Movable);
	Shape->SetCollisionProfileName(UCollisionProfile::PhysicsActor_ProfileName);
	Shape->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	Shape->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	Shape->SetCanEverAffectNavigation(false);
	Shape->SetGenerateOverlapEvents(false);
	Shape->CanCharacterStepUpOn = ECB_No;
	Shape->BodyInstance.bUseCCD = true;   // thrown or knocked things never tunnel through a floor
	Shape->BodyInstance.SetMaxDepenetrationVelocity(100.f);   // overlaps are pushed apart gently, never launched
	Shape->SetNotifyRigidBodyCollision(true);                   // to notice hitting the explorer
	Shape->OnComponentHit.AddDynamic(this, &APlanetProp::OnBodyHit);
	Shape->BodyInstance.COMNudge = Spec.ComNudge;
	UPhysicalMaterial* PM = NewObject<UPhysicalMaterial>(this);
	PM->Friction = Spec.Friction;
	PM->Restitution = Spec.Bounce;
	PM->bOverrideRestitutionCombineMode = true;
	PM->RestitutionCombineMode = EFrictionCombineMode::Max;
	Shape->SetPhysMaterialOverride(PM);
	SetRootComponent(Shape);
	Shape->SetWorldTransform(FTransform(Xf.GetRotation(), Xf.TransformPosition(Spec.Offset)));
	Shape->RegisterComponent();
	Shape->SetEnableGravity(false);   // gravity points at the planet centre: added in Tick
	Shape->SetMassOverrideInKg(NAME_None, Spec.Mass, true);
	Shape->SetLinearDamping(0.2f);
	Shape->SetAngularDamping(Spec.bSphere ? 1.1f : 0.9f);   // balls slow down and stop instead of rolling on and on
	Shape->SetSimulatePhysics(true);
	Body = Shape;

	// A dynamic instance cannot be the parent of another: copy one (a tinted, glowing look) from its own parent
	if (UMaterialInstanceDynamic* Src = Cast<UMaterialInstanceDynamic>(Spec.Material))
	{
		MID = UMaterialInstanceDynamic::Create(Src->Parent, this);
		MID->CopyParameterOverrides(Src);
	}
	else MID = UMaterialInstanceDynamic::Create(Spec.Material, this);
	Visual = AddMesh(Shape, Spec.Mesh, MID, false);
	Visual->SetRelativeLocation(-Spec.Offset);
	for (const FPart& P : Spec.Parts)
	{
		PartComps.Add(P.Mesh ? AddMesh(Visual, P.Mesh, MID, false) : nullptr);
	}
	ApplyOpen();

	// A torch's beam, a candle flame's glow, a kettle's power light: off until it is switched on
	if (Spec.LightIntensity > 0.f)
	{
		ULocalLightComponent* L = nullptr;
		if (Spec.bSpotLight)
		{
			USpotLightComponent* Spot = NewObject<USpotLightComponent>(this, TEXT("Lamp"));
			Spot->SetInnerConeAngle(12.f);
			Spot->SetOuterConeAngle(26.f);
			L = Spot;
		}
		else
		{
			L = NewObject<UPointLightComponent>(this, TEXT("Lamp"));
		}
		L->SetupAttachment(Visual);
		L->SetRelativeLocation(Spec.LightOffset);
		L->SetIntensityUnits(ELightUnits::Candelas);
		L->SetIntensity(Spec.LightIntensity);
		L->SetLightColor(Spec.LightColor);
		L->SetAttenuationRadius(Spec.LightRadius);
		L->SetCastShadows(Spec.bSpotLight);
		L->SetVisibility(false);
		L->RegisterComponent();
		Lamp = L;
	}
}

void APlanetProp::UpdateLamp(float DeltaSeconds)
{
	if (!Lamp) return;
	const bool bOn = IsActive() && !bBroken && !bEaten && !bStashed;
	if (Lamp->IsVisible() != bOn) Lamp->SetVisibility(bOn);
	if (bOn && Spec.bFlicker)
	{
		LampPhase += DeltaSeconds;
		const float F = 0.82f + 0.1f * FMath::Sin(LampPhase * 13.f) + 0.08f * FMath::Sin(LampPhase * 31.f + 1.3f);
		Lamp->SetIntensity(Spec.LightIntensity * F);
	}
}

void APlanetProp::SetActive(bool bOn, APlanetCharacter* By)
{
	if (!CanSwitch() || bBroken || bEaten || bStashed) return;
	if (Spec.bUseOpens)
	{
		if (bOpen == bOn) return;
		SetOpen(bOn);
	}
	else
	{
		if (bActive == bOn) return;
		bActive = bOn;
	}
	if (By && Spec.UseLines.Num() > 0) By->Toast(FormatUseLine(Spec.UseLines[bOn ? 0 : FMath::Min(1, Spec.UseLines.Num() - 1)]));
	UpdateLamp(0.f);
	PlanetAudio::Play(this, Spec.bUseOpens ? (bOn ? TEXT("DoorOpen") : TEXT("Drop")) : TEXT("Switch"), GetActorLocation(), Spec.bUseOpens ? 0.3f : 0.5f, Spec.bUseOpens ? 1.6f : 1.f, 1200.f);
	UpdateSoundLoop();
}

void APlanetProp::UpdateSoundLoop()
{
	// things that keep sounding while they are on
	const TCHAR* Loop = DisplayName == TEXT("收音机") ? TEXT("Radio") : DisplayName == TEXT("电水壶") ? TEXT("Tap") : nullptr;
	if (!Loop) return;
	const bool bOn = IsActive() && !bBroken && !bEaten && !bStashed;
	if (!SoundLoop && bOn && Body) SoundLoop = PlanetAudio::MakeLoop(Body, Loop, 1800.f);
	if (SoundLoop) PlanetAudio::DriveLoop(SoundLoop, bOn ? (Loop[0] == TEXT('R') ? 0.55f : 0.12f) : 0.f, Loop[0] == TEXT('R') ? 1.f : 0.6f, 1.f, 100.f);
}

FString APlanetProp::FormatUseLine(const FString& Line) const
{
	FString Out = Line;
	if (Planet)
	{
		const FDateTime T = Planet->GetClockLocalTime();
		static const TCHAR* Week[] = { TEXT("一"), TEXT("二"), TEXT("三"), TEXT("四"), TEXT("五"), TEXT("六"), TEXT("日") };
		Out.ReplaceInline(TEXT("{time}"), *FString::Printf(TEXT("%02d:%02d"), T.GetHour(), T.GetMinute()));
		Out.ReplaceInline(TEXT("{date}"), *FString::Printf(TEXT("%d 月 %d 日 星期%s"), T.GetMonth(), T.GetDay(), Week[int32(T.GetDayOfWeek())]));
		Out.ReplaceInline(TEXT("{place}"), *Planet->GetClockPlaceName());
	}
	Out.ReplaceInline(TEXT("{n}"), *FString::FromInt(UseCount));
	Out.ReplaceInline(TEXT("{name}"), *DisplayName);
	return Out;
}

void APlanetProp::ApplyOpen()
{
	for (int32 i = 0; i < PartComps.Num() && i < Spec.Parts.Num(); ++i)
	{
		UStaticMeshComponent* C = PartComps[i];
		if (!C) continue;
		const FPart& P = Spec.Parts[i];
		const float t = FMath::SmoothStep(0.f, 1.f, FMath::Clamp((OpenAlpha - P.T0) / FMath::Max(P.T1 - P.T0, 0.001f), 0.f, 1.f));
		const FQuat Q(P.Axis.GetSafeNormal(), FMath::DegreesToRadians(P.Angle * t));
		const float S = FMath::Lerp(P.Scale0, P.Scale1, t);
		// p' = Pivot + Q * S * (p - Pivot) + Slide * t
		C->SetRelativeTransform(FTransform(Q, P.Pivot + P.Slide * t - Q.RotateVector(P.Pivot * S), FVector(FMath::Max(S, 0.01f))));
		C->SetVisibility(S > 0.02f && !bBroken);
	}
}

FString APlanetProp::GetOpenRefusal() const
{
	if (Spec.Parts.Num() == 0) return FString::Printf(TEXT("%s打不开。"), *DisplayName);
	if (!CanOpen()) return FString::Printf(TEXT("%s现在打不开。"), *DisplayName);
	if (Spec.bLidOnTop && !bOpen && Body)
	{
		// Anything resting on the lid?
		const FQuat Q = Body->GetComponentQuat();
		const FVector Above = Body->GetComponentLocation() + Q.GetUpVector() * (Spec.Half.Z * 1.5f + 3.f);
		TArray<FOverlapResult> Hits;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(PlanetLid), false, this);
		GetWorld()->OverlapMultiByObjectType(Hits, Above, Q, FCollisionObjectQueryParams(ECC_PhysicsBody),
			FCollisionShape::MakeBox(FVector(Spec.Half.X * 0.75f, Spec.Half.Y * 0.75f, Spec.Half.Z * 0.5f)), Params);
		for (const FOverlapResult& H : Hits)
		{
			const APlanetProp* Other = Cast<APlanetProp>(H.GetActor());
			if (Other && !Other->IsHeld() && !Other->IsStashed()) return FString::Printf(TEXT("%s上面压着%s，先把它搬开。"), *DisplayName, *Other->DisplayName);
		}
	}
	return FString();
}

void APlanetProp::SetOpen(bool bOn, APlanetCharacter* By, bool bInstant)
{
	if (Spec.Parts.Num() == 0) return;
	if (bOn && !CanOpen()) return;
	const bool bChanged = bOpen != bOn;
	bOpen = bOn;
	if (bInstant)
	{
		OpenAlpha = bOn ? 1.f : 0.f;
		ApplyOpen();
	}
	if (bChanged && bOn && By && !Spec.Inside.IsEmpty()) By->Toast(Spec.Inside);
}

float APlanetProp::GetHoldRadius() const
{
	return Spec.bSphere ? Spec.Radius : FMath::Sqrt(Spec.Half.X * Spec.Half.X + Spec.Half.Y * Spec.Half.Y);
}

bool APlanetProp::IsTipped() const
{
	if (Spec.UseKind != EPlanetPropUse::Sit || !Visual) return false;
	return FVector::DotProduct(Visual->GetUpVector(), UpAt(Visual->GetComponentLocation())) < 0.85f;
}

void APlanetProp::Upright()
{
	const FVector P = Visual->GetComponentLocation();
	const FVector Up = UpAt(P);
	FVector Fwd = FVector::VectorPlaneProject(Visual->GetForwardVector(), Up);
	if (!Fwd.Normalize()) Fwd = FVector::VectorPlaneProject(Visual->GetUpVector(), Up).GetSafeNormal();
	const FTransform Xf(FRotationMatrix::MakeFromXZ(Fwd, Up).ToQuat(), P + Up * 4.f);
	Body->SetWorldTransform(FTransform(Xf.GetRotation(), Xf.TransformPosition(Spec.Offset)), false, nullptr, ETeleportType::ResetPhysics);
	Body->SetPhysicsLinearVelocity(FVector::ZeroVector);
	Body->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
	Body->WakeRigidBody();
}

void APlanetProp::RespawnAtHome()
{
	if (bIsHeld) return;
	SetOpen(false, nullptr, true);
	bActive = false;
	SetActorHiddenInGame(false);
	SetActorEnableCollision(true);
	Body->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	LastVelocity = FVector::ZeroVector;
	Body->SetSimulatePhysics(false);
	Body->SetWorldTransform(FTransform(HomeXf.GetRotation(), HomeXf.TransformPosition(Spec.Offset)), false, nullptr, ETeleportType::ResetPhysics);
	Body->SetSimulatePhysics(true);
	Body->SetPhysicsLinearVelocity(FVector::ZeroVector);
	Body->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
}

void APlanetProp::SetHeld(bool bHeld)
{
	bIsHeld = bHeld;
	if (bHeld)
	{
		Body->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
		bIgnoringPawn = true;
		// What you carry slips past other loose things instead of sweeping them off tables (walls and furniture
		// still stop it)
		Body->SetCollisionResponseToChannel(ECC_PhysicsBody, ECR_Overlap);
	}
	else
	{
		IgnorePawnTimer = 0.4f;
		Body->SetCollisionResponseToChannel(ECC_PhysicsBody, ECR_Block);
	}
	StillTime = 0.f;
	Body->WakeRigidBody();
}

void APlanetProp::SetStashed(bool bIn, const FTransform& Xf)
{
	if (!Body || bStashed == bIn) return;
	bStashed = bIn;
	if (bIn)
	{
		SetOpen(false, nullptr, true);   // closed before it goes in the bag
		Body->SetSimulatePhysics(false);
		SetActorHiddenInGame(true);
		SetActorEnableCollision(false);
	}
	else
	{
		Body->SetWorldLocationAndRotation(Xf.GetLocation(), Xf.GetRotation(), false, nullptr, ETeleportType::TeleportPhysics);
		SetActorHiddenInGame(false);
		SetActorEnableCollision(true);
		Body->SetSimulatePhysics(true);
		Body->SetPhysicsLinearVelocity(FVector::ZeroVector);
		Body->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
		Body->WakeRigidBody();
	}
}

void APlanetProp::Shatter(float ImpactSpeed)
{
	PlanetAudio::Play(this, TEXT("Shatter"), Body->GetComponentLocation(), FMath::Clamp(ImpactSpeed / 800.f, 0.5f, 1.f), FMath::FRandRange(0.9f, 1.15f), 2500.f);
	bBroken = true;
	RespawnTimer = 60.f;
	const FVector P = Body->GetComponentLocation();
	const FVector Up = UpAt(P);
	const FVector V = LastVelocity;
	Body->SetSimulatePhysics(false);
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	bOpen = false;
	OpenAlpha = 0.f;
	if (Visual) Visual->SetVisibility(false, true);

	// Pieces fly apart and settle on whatever is below
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	UMaterialInterface* Lit = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Lit.M_Lit"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	FRandomStream R(GetUniqueID() + int32(ImpactSpeed));
	const int32 N = 9;
	if (ShardComps.Num() == 0 && Cube && Lit)
	{
		UMaterialInstanceDynamic* SM = UMaterialInstanceDynamic::Create(Lit, this);
		SM->SetVectorParameterValue(TEXT("Color"), Spec.ShardColor);
		SM->SetScalarParameterValue(TEXT("Roughness"), 0.25f);
		SM->SetScalarParameterValue(TEXT("Metallic"), 0.f);
		for (int32 i = 0; i < N; ++i)
		{
			UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
			C->SetStaticMesh(Cube);
			C->SetMaterial(0, SM);
			C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			C->SetUsingAbsoluteLocation(true);
			C->SetUsingAbsoluteRotation(true);
			C->SetUsingAbsoluteScale(true);
			C->SetupAttachment(Body);
			C->RegisterComponent();
			ShardComps.Add(C);
		}
	}
	const float Size = FMath::Clamp(GetHoldRadius() * 0.45f, 1.5f, 5.f);
	Shards.SetNum(ShardComps.Num());
	for (int32 i = 0; i < Shards.Num(); ++i)
	{
		FShard& S = Shards[i];
		S.Pos = P + FMath::VRand() * GetHoldRadius() * 0.4f + Up * 1.f;
		S.Vel = FVector::VectorPlaneProject(V, Up) * 0.3f + FMath::VRand() * R.FRandRange(60.f, 180.f) + Up * R.FRandRange(80.f, 220.f);
		S.Rot = FMath::VRand().ToOrientationQuat();
		S.Spin = FMath::VRand() * R.FRandRange(4.f, 14.f);
		S.bRest = false;
		const float k = Size * R.FRandRange(0.5f, 1.1f);
		ShardComps[i]->SetWorldScale3D(FVector(k, k * R.FRandRange(0.5f, 0.9f), FMath::Max(0.25f, k * 0.15f)) / 100.f);
		ShardComps[i]->SetVisibility(true);
	}
	TickShards(0.f);
	if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		if (APlanetCharacter* Ch = Cast<APlanetCharacter>(PC->GetPawn())) Ch->Toast(FString::Printf(TEXT("%s摔碎了！（一分钟后会在原处出现一个新的）"), *DisplayName));
	}
}

void APlanetProp::TickShards(float DeltaSeconds)
{
	FCollisionQueryParams Q(SCENE_QUERY_STAT(PlanetShard), false, this);
	for (int32 i = 0; i < Shards.Num() && i < ShardComps.Num(); ++i)
	{
		FShard& S = Shards[i];
		if (!S.bRest && DeltaSeconds > 0.f)
		{
			const FVector Up = UpAt(S.Pos);
			S.Vel -= Up * 980.f * DeltaSeconds;
			const FVector Next = S.Pos + S.Vel * DeltaSeconds;
			FHitResult Hit;
			if (GetWorld()->LineTraceSingleByChannel(Hit, S.Pos, Next, ECC_Visibility, Q))
			{
				S.Pos = Hit.ImpactPoint + Hit.ImpactNormal * 0.3f;
				S.Vel = FMath::GetReflectionVector(S.Vel, Hit.ImpactNormal) * 0.25f;
				S.Spin *= 0.4f;
				if (S.Vel.Size() < 40.f)
				{
					S.bRest = true;
					// Lie flat on the surface
					S.Rot = FRotationMatrix::MakeFromZX(Hit.ImpactNormal, S.Rot.GetForwardVector()).ToQuat();
				}
			}
			else
			{
				S.Pos = Next;
			}
			if (!S.bRest) S.Rot = FQuat(S.Spin.GetSafeNormal(), S.Spin.Size() * DeltaSeconds) * S.Rot;
			if ((S.Pos - Planet->GetPlanetCenter()).Size() < Planet->GetRadius() - 500.f) S.bRest = true;
		}
		ShardComps[i]->SetWorldLocationAndRotation(S.Pos, S.Rot);
	}
}

void APlanetProp::RestorePawnCollision()
{
	const APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	if (const APawn* Pawn = PC ? PC->GetPawn() : nullptr)
	{
		// Still inside the explorer: wait until it has moved clear, so it doesn't get shoved away
		const FVector D = Body->GetComponentLocation() - Pawn->GetActorLocation();
		const FVector Up = UpAt(Pawn->GetActorLocation());
		const float Along = FVector::DotProduct(D, Up);
		const float Across = FVector::VectorPlaneProject(D, Up).Size();
		if (FMath::Abs(Along) < 90.f + GetHoldRadius() && Across < 40.f + GetHoldRadius())
		{
			IgnorePawnTimer = 0.15f;
			return;
		}
	}
	Body->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
	bIgnoringPawn = false;
}

void APlanetProp::SetOccupied(bool bOn)
{
	Super::SetOccupied(bOn);
	Body->SetSimulatePhysics(!bOn);
	if (!bOn) Body->WakeRigidBody();
}

void APlanetProp::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	// Things brought back from another planet fall towards whichever one they are on now
	PlanetCheck -= DeltaSeconds;
	if (PlanetCheck <= 0.f && !bStashed)
	{
		PlanetCheck = 0.5f;
		if (APlanetWorld* Near = APlanetWorld::FindNearest(this, GetActorLocation())) Planet = Near;
	}
	if (!Planet || !Body || bStashed) return;
	UpdateLamp(DeltaSeconds);

	// Lids and covers swing open and shut
	const float OpenTarget = bOpen ? 1.f : 0.f;
	if (OpenAlpha != OpenTarget && PartComps.Num() > 0 && !bBroken)
	{
		OpenAlpha = FMath::FInterpConstantTo(OpenAlpha, OpenTarget, DeltaSeconds, 1.f / FMath::Max(Spec.OpenSeconds, 0.05f));
		ApplyOpen();
	}

	if (bBroken)
	{
		TickShards(DeltaSeconds);
		RespawnTimer -= DeltaSeconds;
		if (RespawnTimer <= 0.f)
		{
			bBroken = false;
			for (UStaticMeshComponent* C : ShardComps) if (C) C->SetVisibility(false);
			if (Visual) Visual->SetVisibility(true, true);
			ApplyOpen();
			RespawnAtHome();
		}
		return;
	}

	// The fastest velocity of the last few ticks: an impact is often split over two physics steps. Used for knocks
	// (fragile things) and for how hard something hit the explorer.
	if (Body->IsSimulatingPhysics())
	{
		const FVector V = Body->GetPhysicsLinearVelocity();
		HeldGrace = bIsHeld ? 0.06f : FMath::Max(0.f, HeldGrace - DeltaSeconds);
		if (++PeakFrames > 4 || V.SizeSquared() >= LastVelocity.SizeSquared()) { LastVelocity = V; PeakFrames = 0; }
		// Fragile things break on a hard knock: a sudden change of velocity while nobody holds them. Not on a person,
		// though: bouncing off the explorer's body is soft (only the landing afterwards can break it).
		const float Knock = (V - LastVelocity).Size();
		const float NowT = GetWorld()->GetTimeSeconds();
		if (!bIsHeld && Knock > 160.f && LastVelocity.Size() > 140.f && NowT - LastKnockSound > 0.15f)
		{
			// a knock: louder the harder, higher the lighter
			LastKnockSound = NowT;
			const float Mass = FMath::Max(GetMass(), 0.05f);
			PlanetAudio::Play(this, TEXT("Drop"), Body->GetComponentLocation(), FMath::Clamp(Knock / 700.f, 0.12f, 0.9f) * FMath::Clamp(0.4f + Mass / 4.f, 0.4f, 1.f),
				FMath::Clamp(1.9f - FMath::Loge(1.f + Mass) * 0.4f, 0.6f, 2.f), 1800.f);
		}
		if (IsFragile() && !bIsHeld && HeldGrace <= 0.f && LastVelocity.Size() > Spec.BreakSpeed * 0.8f && Knock > Spec.BreakSpeed)
		{
			if (TouchingExplorer()) { LastVelocity = V; PeakFrames = 0; }
			else Shatter(Knock);
		}
		if (bBroken) return;
	}

	if (bEaten)
	{
		RespawnTimer -= DeltaSeconds;
		if (RespawnTimer <= 0.f)
		{
			bEaten = false;
			RespawnAtHome();
		}
		return;
	}

	const FVector P = Body->GetComponentLocation();
	const FVector Up = UpAt(P);
	if (Body->IsSimulatingPhysics() && Body->RigidBodyIsAwake())
	{
		if (!bIsHeld) Body->AddForce(-Up * 980.f, NAME_None, true);

		// Come to rest properly: something that has (almost) stopped goes to sleep instead of creeping and
		// trembling on a table
		if (!bIsHeld && Body->GetPhysicsLinearVelocity().SizeSquared() < 6.f * 6.f && Body->GetPhysicsAngularVelocityInDegrees().SizeSquared() < 20.f * 20.f)
		{
			StillTime += DeltaSeconds;
			if (StillTime > 0.35f)
			{
				Body->SetPhysicsLinearVelocity(FVector::ZeroVector);
				Body->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
				Body->PutRigidBodyToSleep();
				StillTime = 0.f;
			}
		}
		else
		{
			StillTime = 0.f;
		}

		// Sea and pool: buoyancy and water drag
		const float Depth = Planet->GetWaterDepthAt(P);
		const float Size = Spec.bSphere ? Spec.Radius : FMath::Max(Spec.Half.Z, 3.f);
		if (Depth > -Size)
		{
			const float Sub = FMath::Clamp((Depth + Size) / (2.f * Size), 0.f, 1.f);
			if (Spec.Buoyancy > 0.f && !bIsHeld) Body->AddForce(Up * 980.f * Spec.Buoyancy * Sub, NAME_None, true);
			Body->AddForce(-Body->GetPhysicsLinearVelocity() * 2.5f * Sub, NAME_None, true);
			Body->SetPhysicsAngularVelocityInDegrees(Body->GetPhysicsAngularVelocityInDegrees() * FMath::Max(0.f, 1.f - 2.f * Sub * DeltaSeconds));
		}
	}

	// Fell through the world or flew off into space: put it back where it belongs
	const float Dist = (P - Planet->GetPlanetCenter()).Size();
	if (!bIsHeld && (Dist < Planet->GetRadius() - 2500.f || Dist > Planet->GetRadius() + 30000.f))
	{
		RespawnAtHome();
	}

	if (bIgnoringPawn && !bIsHeld)
	{
		IgnorePawnTimer -= DeltaSeconds;
		if (IgnorePawnTimer <= 0.f) RestorePawnCollision();
	}

	// Indoors the sky light is damped like the rest of the interior (there is no GI)
	OcclusionTimer -= DeltaSeconds;
	if (OcclusionTimer <= 0.f && MID)
	{
		OcclusionTimer = 0.35f + FMath::FRand() * 0.2f;
		const float Occ = Planet->GetIndoorSkyOcclusion(P);
		if (!FMath::IsNearlyEqual(Occ, LastOcclusion, 0.01f))
		{
			MID->SetScalarParameterValue(TEXT("SkyOcclusion"), Occ);
			LastOcclusion = Occ;
		}
	}
}

FString APlanetProp::GetUsePrompt(const APlanetCharacter* By) const
{
	if (bEaten) return FString();
	switch (Spec.UseKind)
	{
	case EPlanetPropUse::Sit:    return IsTipped() ? TEXT("扶正") : (bOccupied || bIsHeld ? FString() : TEXT("坐下"));
	case EPlanetPropUse::Eat:    return TEXT("吃掉");
	case EPlanetPropUse::Drink:  return TEXT("喝一口");
	case EPlanetPropUse::Remote: return TEXT("按遥控器 (换台)");
	case EPlanetPropUse::Read:   return bOpen ? TEXT("翻到下一页") : TEXT("翻开看看");
	case EPlanetPropUse::Action:
		if (bBroken) return FString();
		if (CanSwitch() && IsActive() && !Spec.UseVerbOff.IsEmpty()) return Spec.UseVerbOff;
		return Spec.UseVerb;
	default: return FString();
	}
}

void APlanetProp::Use(APlanetCharacter* By)
{
	switch (Spec.UseKind)
	{
	case EPlanetPropUse::Sit:
		if (IsTipped()) Upright();
		else if (By && !bIsHeld) By->SitOn(this);
		break;
	case EPlanetPropUse::Eat:
		PlanetAudio::Play(this, TEXT("Eat"), GetActorLocation(), 0.6f, FMath::FRandRange(0.95f, 1.1f), 1000.f);
		if (By) By->Toast(FString::Printf(TEXT("吃掉了%s，真甜！（一会儿厨房会再有）"), *DisplayName));
		SetOpen(false, nullptr, true);
		bEaten = true;
		RespawnTimer = 90.f;
		Body->SetSimulatePhysics(false);
		SetActorHiddenInGame(true);
		SetActorEnableCollision(false);
		break;
	case EPlanetPropUse::Drink:
		SetOpen(true);   // the cap comes off first
		PlanetAudio::Play(this, TEXT("Pour"), GetActorLocation(), 0.35f, 1.3f, 1000.f);
		if (By) By->Toast(FString::Printf(TEXT("喝了一口%s，好清爽。"), *DisplayName));
		break;
	case EPlanetPropUse::Remote:
		PlanetAudio::Play(this, TEXT("Click"), GetActorLocation(), 0.6f, 1.2f, 800.f);
		if (APlanetAppliance* TV = RemoteTarget.Get())
		{
			if (!TV->IsOn()) TV->Toggle();
			else TV->NextChannel();
		}
		break;
	case EPlanetPropUse::Action:
		if (bBroken) break;
		++UseCount;
		if (CanSwitch())
		{
			SetActive(!IsActive(), By);
		}
		else if (By && Spec.UseLines.Num() > 0)
		{
			By->Toast(FormatUseLine(Spec.UseLines[(UseCount - 1) % Spec.UseLines.Num()]));
			if (DisplayName == TEXT("吉他")) PlanetAudio::Play(this, TEXT("Strum"), GetActorLocation(), 0.7f, 1.f, 2500.f);
			else if (DisplayName.Contains(TEXT("相机"))) PlanetAudio::Play(this, TEXT("Camera"), GetActorLocation(), 0.6f, 1.f, 1200.f);
		}
		break;
	case EPlanetPropUse::Read:
		// The first press opens the book where it was left; after that each press turns a page
		if (HasOpenParts() && !bOpen) SetOpen(true);
		else if (Pages.Num() > 0) PageIndex = (PageIndex + 1) % Pages.Num();
		PlanetAudio::Play(this, TEXT("Page"), GetActorLocation(), 0.45f, FMath::FRandRange(0.9f, 1.1f), 1000.f);
		if (By && Pages.Num() > 0)
		{
			By->Toast(FString::Printf(TEXT("《%s》第 %d 页：%s"), *DisplayName, GetPageIndex() + 1, *GetPageText()));
		}
		break;
	default:
		break;
	}
}

bool APlanetProp::GetSeat(FTransform& OutHip, EPlanetSeatPose& OutPose, FVector& OutExit) const
{
	if (Spec.UseKind != EPlanetPropUse::Sit || !Visual) return false;
	const FTransform VX = Visual->GetComponentTransform();
	const FVector Up = UpAt(VX.GetLocation());
	FVector Fwd = FVector::VectorPlaneProject(VX.GetUnitAxis(EAxis::X), Up);
	if (!Fwd.Normalize()) return false;
	OutHip = FTransform(FRotationMatrix::MakeFromXZ(Fwd, Up).ToQuat(), VX.GetLocation() + Up * (Spec.SeatHeight + 8.f) + Fwd * 2.f);
	OutPose = EPlanetSeatPose::Sit;
	OutExit = VX.GetLocation() + Fwd * 60.f;
	return true;
}

// ==========================================================================================
// Doors and other moving panels
// ==========================================================================================

APlanetMover::APlanetMover()
{
	PrimaryActorTick.bCanEverTick = true;
}

void APlanetMover::Init(APlanetWorld* InPlanet, const FTransform& Pivot, UStaticMesh* Panel, UMaterialInterface* Mat,
	const FTransform& ClosedRel, const FTransform& OpenRel, const FVector& BoxCenter, const FVector& BoxHalf,
	const FString& Name, bool bStartOpen, float Seconds, bool bDirectUse)
{
	Planet = InPlanet;
	InitIdentity(Name, Pivot);
	Closed = ClosedRel;
	Opened = OpenRel;
	Duration = FMath::Max(0.1f, Seconds);
	bDirect = bDirectUse;
	bOpen = bStartOpen;
	bSoundOpen = bOpen;
	Alpha = bOpen ? 1.f : 0.f;
	USceneComponent* R = MakeRoot(this, Pivot);
	PanelRoot = AddMesh(R, Panel, Mat, true);
	if (!BoxHalf.IsNearlyZero()) AddFocusBox(PanelRoot, BoxCenter, BoxHalf);
	FTransform T;
	T.Blend(Closed, Opened, Alpha);
	PanelRoot->SetRelativeTransform(T);
}

void APlanetMover::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const float Target = bOpen ? 1.f : 0.f;
	if (bOpen != bSoundOpen)
	{
		// it starts moving: the garage door hums, doors open with a latch and swing, close with a thump
		bSoundOpen = bOpen;
		const FVector At = PanelRoot ? PanelRoot->GetComponentLocation() : GetActorLocation();
		if (Duration > 2.f) PlanetAudio::Play(this, TEXT("GarageDoor"), At, 0.8f, 3.2f / Duration, 3500.f);
		else PlanetAudio::Play(this, bOpen ? TEXT("DoorOpen") : TEXT("DoorClose"), At, 0.7f, FMath::FRandRange(0.95f, 1.05f) * (DisplayName.Contains(TEXT("冰箱")) ? 1.3f : 1.f), 2500.f);
	}
	if (Alpha == Target || !PanelRoot) return;
	Alpha = FMath::FInterpConstantTo(Alpha, Target, DeltaSeconds, 1.f / Duration);
	FTransform T;
	T.Blend(Closed, Opened, FMath::SmoothStep(0.f, 1.f, Alpha));
	PanelRoot->SetRelativeTransform(T);
}

FString APlanetMover::GetUsePrompt(const APlanetCharacter* By) const
{
	return bDirect ? (bOpen ? CloseVerb : OpenVerb) : FString();
}

// ==========================================================================================
// Wall switches
// ==========================================================================================

APlanetSwitch::APlanetSwitch()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 0.03f;
}

void APlanetSwitch::Init(APlanetWorld* InPlanet, const FTransform& Xf, UStaticMesh* Plate, UStaticMesh* Rocker, UMaterialInterface* Mat,
	const TArray<int32>& InLights, APlanetMover* InDoor, const FString& Name)
{
	Planet = InPlanet;
	InitIdentity(Name, Xf);
	Lights = InLights;
	Door = InDoor;
	USceneComponent* R = MakeRoot(this, Xf);
	AddMesh(R, Plate, Mat, false);
	RockerComp = AddMesh(R, Rocker, Mat, false);
	RockerComp->SetRelativeLocation(FVector(1.2f, 0.f, 0.f));
	AddFocusBox(R, FVector(2.f, 0.f, 0.f), FVector(4.f, 8.f, 10.f));
}

bool APlanetSwitch::IsOn() const
{
	if (const APlanetMover* D = Door.Get()) return D->IsOpen();
	return Planet && Lights.Num() > 0 && Planet->IsHomeLightOn(Lights[0]);
}

void APlanetSwitch::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!RockerComp) return;
	const float Target = IsOn() ? -9.f : 9.f;
	const FRotator Cur = RockerComp->GetRelativeRotation();
	RockerComp->SetRelativeRotation(FRotator(FMath::FInterpTo(Cur.Pitch, Target, DeltaSeconds, 25.f), 0.f, 0.f));
}

FString APlanetSwitch::GetUsePrompt(const APlanetCharacter* By) const
{
	if (Door.IsValid()) return IsOn() ? TEXT("按按钮关门") : TEXT("按按钮开门");
	return IsOn() ? TEXT("关灯") : TEXT("开灯");
}

void APlanetSwitch::Use(APlanetCharacter* By)
{
	PlanetAudio::Play(this, TEXT("Switch"), GetActorLocation(), 0.6f, 1.f, 1200.f);
	if (APlanetMover* D = Door.Get())
	{
		D->Toggle();
		return;
	}
	if (!Planet) return;
	const bool bOn = !IsOn();
	for (const int32 L : Lights) Planet->SetHomeLight(L, bOn);
}

// ==========================================================================================
// TV, lamps, tap
// ==========================================================================================

APlanetAppliance::APlanetAppliance()
{
	PrimaryActorTick.bCanEverTick = true;
}

void APlanetAppliance::Init(APlanetWorld* InPlanet, EPlanetApplianceKind InKind, const FTransform& Xf, const FVector2D& Size,
	const FString& Name, const FVector& FocusCenter, const FVector& FocusHalf, bool bStartOn)
{
	Planet = InPlanet;
	Kind = InKind;
	InitIdentity(Name, Xf);
	ScreenSize = Size;
	bOn = bStartOn;
	if (bOn) GetWorldTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this]() { UpdateSound(); }));
	USceneComponent* R = MakeRoot(this, Xf);

	if (Kind == EPlanetApplianceKind::TV)
	{
		UMaterialInterface* BoardMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Board.M_Board"));
		ScreenRT = UKismetRenderingLibrary::CreateRenderTarget2D(this, 640, 352, RTF_RGBA8_SRGB, FLinearColor::Black, false);
		ScreenMID = UMaterialInstanceDynamic::Create(BoardMat, this);
		ScreenMID->SetTextureParameterValue(TEXT("Tex"), ScreenRT);
		ScreenMID->SetScalarParameterValue(TEXT("Roughness"), 0.12f);
		ScreenMID->SetScalarParameterValue(TEXT("Specular"), 0.6f);
		ScreenMID->SetScalarParameterValue(TEXT("SkyOcclusion"), Planet ? Planet->GetIndoorSkyOcclusion(Xf.GetLocation()) : 1.f);
		Screen = AddMesh(R, MakeQuad(this, Size.X, Size.Y, BoardMat), ScreenMID, false);
		Screen->SetRelativeLocation(FVector(0.4f, 0.f, 0.f));
		Light = MakeLight(this, R, FVector(70.f, 0.f, 0.f), 260.f, 520.f, FLinearColor(0.6f, 0.7f, 1.f));
	}
	else if (Kind == EPlanetApplianceKind::Lamp)
	{
		UMaterialInterface* GlowMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Glow.M_Glow"));
		GlowMID = UMaterialInstanceDynamic::Create(GlowMat, this);
		GlowMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(1.f, 0.72f, 0.4f));
		Glow = AddMesh(R, LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere")), GlowMID, false);
		Glow->SetRelativeScale3D(FVector(Size.X / 100.f));
		Glow->SetCastShadow(false);
		Light = MakeLight(this, R, FVector(0.f, 0.f, -2.f), Size.Y, 600.f, FLinearColor(1.f, 0.74f, 0.46f));
	}
	else // Faucet: a thin water column from the spout down into the sink
	{
		UMaterialInterface* GlassMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Glass.M_Glass"));
		GlowMID = UMaterialInstanceDynamic::Create(GlassMat, this);
		GlowMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.75f, 0.88f, 1.f));
		GlowMID->SetScalarParameterValue(TEXT("Opacity"), 0.55f);
		GlowMID->SetScalarParameterValue(TEXT("Roughness"), 0.05f);
		GlowMID->SetVectorParameterValue(TEXT("Emissive"), FLinearColor(0.05f, 0.07f, 0.09f));
		Glow = AddMesh(R, LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder")), GlowMID, false);
		Glow->SetRelativeLocation(FVector(0.f, 0.f, -Size.X * 0.5f));
		Glow->SetRelativeScale3D(FVector(0.013f, 0.013f, Size.X / 100.f));
		Glow->SetCastShadow(false);
	}
	AddFocusBox(R, FocusCenter, FocusHalf);
	Refresh();
	if (Kind == EPlanetApplianceKind::TV) DrawScreen();
}

FString APlanetAppliance::GetUsePrompt(const APlanetCharacter* By) const
{
	switch (Kind)
	{
	case EPlanetApplianceKind::TV:     return bOn ? TEXT("关电视 (遥控器可换台)") : TEXT("开电视");
	case EPlanetApplianceKind::Faucet: return bOn ? TEXT("关水") : TEXT("拧开水龙头");
	default:                           return bOn ? TEXT("关灯") : TEXT("开灯");
	}
}

void APlanetAppliance::Toggle()
{
	bOn = !bOn;
	Refresh();
	if (bOn && Kind == EPlanetApplianceKind::TV) DrawScreen();
	PlanetAudio::Play(this, Kind == EPlanetApplianceKind::TV ? TEXT("Click") : TEXT("Switch"), GetActorLocation(), 0.55f, Kind == EPlanetApplianceKind::Faucet ? 0.7f : 1.f, 1200.f);
	UpdateSound();
}

void APlanetAppliance::NextChannel()
{
	Channel = (Channel + 1) % 3;
	Time = 0.f;
	DrawScreen();
	UpdateSound();
}

void APlanetAppliance::UpdateSound()
{
	// the running tap; the TV's sound: music under the world clock, the sea for the undersea channel, the test
	// card's beep
	const TCHAR* Name = nullptr;
	float Volume = 0.f;
	if (Kind == EPlanetApplianceKind::Faucet) { Name = TEXT("Tap"); Volume = 0.3f; }
	else if (Kind == EPlanetApplianceKind::TV)
	{
		static const TCHAR* ByChannel[] = { TEXT("Radio"), TEXT("Underwater"), TEXT("TestTone") };
		static const float VolumeByChannel[] = { 0.35f, 0.45f, 0.08f };
		Name = ByChannel[FMath::Clamp(Channel, 0, 2)];
		Volume = VolumeByChannel[FMath::Clamp(Channel, 0, 2)];
	}
	if (!Name) return;
	if (!SoundLoop && bOn) SoundLoop = PlanetAudio::MakeLoop(GetRootComponent(), Name, 1800.f);
	if (!SoundLoop) return;
	PlanetAudio::SetLoopSound(SoundLoop, Name);
	PlanetAudio::DriveLoop(SoundLoop, bOn ? Volume : 0.f, 1.f, 1.f, 100.f);
}

void APlanetAppliance::Refresh()
{
	switch (Kind)
	{
	case EPlanetApplianceKind::TV:
		ScreenMID->SetVectorParameterValue(TEXT("Tint"), bOn ? FLinearColor(0.04f, 0.04f, 0.04f) : FLinearColor(0.012f, 0.012f, 0.014f));
		ScreenMID->SetScalarParameterValue(TEXT("EmissiveStrength"), bOn ? 1.6f : 0.f);
		Light->SetVisibility(bOn);
		break;
	case EPlanetApplianceKind::Lamp:
		GlowMID->SetScalarParameterValue(TEXT("Intensity"), bOn ? 14.f : 0.15f);
		Light->SetVisibility(bOn);
		break;
	case EPlanetApplianceKind::Faucet:
		Glow->SetVisibility(bOn);
		break;
	}
}

void APlanetAppliance::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bOn) return;
	Time += DeltaSeconds;
	if (Kind == EPlanetApplianceKind::TV)
	{
		RedrawTimer -= DeltaSeconds;
		if (RedrawTimer <= 0.f)
		{
			RedrawTimer = Channel == 0 ? 0.5f : 1.f / 20.f;
			DrawScreen();
		}
		// The room picks up the colour of the picture
		static const FLinearColor ChannelLight[3] = { FLinearColor(0.45f, 0.6f, 1.f), FLinearColor(0.3f, 0.75f, 1.f), FLinearColor(1.f, 0.85f, 0.7f) };
		Light->SetLightColor(ChannelLight[Channel]);
		Light->SetIntensity(240.f + 50.f * FMath::Sin(Time * 2.3f) * (Channel == 1 ? 1.f : 0.2f));
	}
	else if (Kind == EPlanetApplianceKind::Faucet)
	{
		const float W = 0.013f * (1.f + 0.12f * FMath::Sin(Time * 37.f) + 0.06f * FMath::Sin(Time * 61.f));
		Glow->SetRelativeScale3D(FVector(W, W, ScreenSize.X / 100.f));
	}
}

void APlanetAppliance::DrawScreen()
{
	if (!ScreenRT || !bOn) return;
	UCanvas* C = nullptr;
	FVector2D Size;
	FDrawToRenderTargetContext Ctx;
	UKismetRenderingLibrary::BeginDrawCanvasToRenderTarget(this, ScreenRT, C, Size, Ctx);
	if (!C) return;
	const float W = Size.X, H = Size.Y;

	if (Channel == 0)
	{
		// World clock
		for (int32 i = 0; i < 16; ++i)
		{
			const float t = i / 15.f;
			Fill(C, FVector2D(0.f, H * i / 16.f), FVector2D(W, H / 16.f + 1.f), FMath::Lerp(FLinearColor(0.02f, 0.05f, 0.14f), FLinearColor(0.01f, 0.02f, 0.05f), t));
		}
		const FDateTime Utc = FDateTime::UtcNow();
		FString Place = TEXT("本机时间");
		FDateTime Local = FDateTime::Now();
		if (Planet)
		{
			Place = Planet->GetClockPlaceName();
			Local = Planet->GetClockLocalTime();
		}
		Text(C, FVector2D(W * 0.5f, 18.f), FString::Printf(TEXT("世界时钟 · %s"), *Place), Font(20.f, true), FLinearColor(0.7f, 0.85f, 1.f), true);
		Text(C, FVector2D(W * 0.5f, 52.f), Local.ToString(TEXT("%H:%M")), Font(64.f, true), FLinearColor::White, true);
		static const TCHAR* Keys[6] = { TEXT("Beijing"), TEXT("Tokyo"), TEXT("London"), TEXT("Paris"), TEXT("NewYork"), TEXT("Sydney") };
		const TArray<FPlanetCity>& Cities = PlanetClock::Cities();
		for (int32 k = 0; k < 6; ++k)
		{
			const int32 Idx = PlanetClock::FindCity(Keys[k]);
			if (!Cities.IsValidIndex(Idx)) continue;
			const FPlanetCity& City = Cities[Idx];
			float Elev = 0.f, Az = 0.f;
			PlanetClock::SunPosition(Utc, City.Lat, City.Lon, Elev, Az);
			const FDateTime T = PlanetClock::LocalTime(City, Utc);
			const float X = (k % 3 + 0.5f) * W / 3.f;
			const float Y = 190.f + (k / 3) * 76.f;
			const bool bDay = Elev > -0.8f;
			C->K2_DrawPolygon(nullptr, FVector2D(X - 70.f, Y + 22.f), FVector2D(9.f, 9.f), 16, bDay ? FLinearColor(1.f, 0.8f, 0.2f) : FLinearColor(0.6f, 0.65f, 0.9f));
			if (!bDay) C->K2_DrawPolygon(nullptr, FVector2D(X - 66.f, Y + 19.f), FVector2D(8.f, 8.f), 16, FLinearColor(0.02f, 0.04f, 0.1f));
			Text(C, FVector2D(X - 52.f, Y), City.Name, Font(16.f), FLinearColor(0.8f, 0.85f, 0.95f));
			Text(C, FVector2D(X - 52.f, Y + 24.f), T.ToString(TEXT("%H:%M")), Font(22.f, true), bDay ? FLinearColor(1.f, 0.95f, 0.8f) : FLinearColor(0.7f, 0.75f, 1.f));
		}
	}
	else if (Channel == 1)
	{
		// Aquarium
		for (int32 i = 0; i < 16; ++i)
		{
			const float t = i / 15.f;
			Fill(C, FVector2D(0.f, H * i / 16.f), FVector2D(W, H / 16.f + 1.f), FMath::Lerp(FLinearColor(0.05f, 0.4f, 0.6f), FLinearColor(0.01f, 0.08f, 0.2f), t));
		}
		Fill(C, FVector2D(0.f, H - 30.f), FVector2D(W, 30.f), FLinearColor(0.75f, 0.65f, 0.45f));
		for (int32 s = 0; s < 9; ++s)
		{
			const float X0 = 30.f + s * 70.f;
			FVector2D Prev(X0, H - 28.f);
			for (int32 j = 1; j <= 8; ++j)
			{
				const FVector2D P(X0 + FMath::Sin(Time * 1.3f + s + j * 0.5f) * j * 1.6f, H - 28.f - j * (12.f + (s % 3) * 4.f));
				C->K2_DrawLine(Prev, P, 5.f - j * 0.4f, FLinearColor(0.1f, 0.55f, 0.2f));
				Prev = P;
			}
		}
		const FLinearColor FishCols[5] = { FLinearColor(1.f, 0.45f, 0.1f), FLinearColor(1.f, 0.85f, 0.15f), FLinearColor(0.9f, 0.2f, 0.3f), FLinearColor(0.3f, 0.9f, 1.f), FLinearColor(1.f, 1.f, 1.f) };
		for (int32 f = 0; f < 7; ++f)
		{
			const float Speed = 40.f + f * 9.f;
			const float Dir = (f % 2) ? 1.f : -1.f;
			float X = FMath::Fmod(Time * Speed + f * 157.f, W + 120.f) - 60.f;
			if (Dir < 0.f) X = W - X;
			const float Y = 50.f + f * 37.f + FMath::Sin(Time * 1.7f + f) * 10.f;
			const float Sz = 12.f + (f % 3) * 5.f;
			const FLinearColor Col = FishCols[f % 5];
			C->K2_DrawPolygon(nullptr, FVector2D(X, Y), FVector2D(Sz * 1.6f, Sz), 18, Col);
			const float Wag = FMath::Sin(Time * 9.f + f) * 3.f;
			const FVector2D Tail(X - Dir * Sz * 1.7f, Y);
			C->K2_DrawLine(Tail + FVector2D(-Dir * Sz * 0.6f, -Sz * 0.7f + Wag), Tail + FVector2D(-Dir * Sz * 0.6f, Sz * 0.7f + Wag), Sz * 0.5f, Col);
			C->K2_DrawLine(Tail, Tail + FVector2D(-Dir * Sz * 0.6f, Wag), Sz * 0.6f, Col);
			C->K2_DrawPolygon(nullptr, FVector2D(X + Dir * Sz * 0.9f, Y - Sz * 0.25f), FVector2D(2.5f, 2.5f), 8, FLinearColor::Black);
		}
		for (int32 b = 0; b < 12; ++b)
		{
			const float X = 40.f + FMath::Fmod(b * 97.f, W - 80.f) + FMath::Sin(Time * 2.f + b) * 6.f;
			const float Y = H - FMath::Fmod(Time * (30.f + b * 3.f) + b * 53.f, H);
			C->K2_DrawPolygon(nullptr, FVector2D(X, Y), FVector2D(3.f + b % 3, 3.f + b % 3), 10, FLinearColor(0.8f, 0.95f, 1.f, 0.6f));
		}
		Text(C, FVector2D(18.f, 12.f), TEXT("海底世界"), Font(18.f, true), FLinearColor(0.9f, 1.f, 1.f));
	}
	else
	{
		// Colour bars and the station logo
		const FLinearColor Bars[7] = { FLinearColor(0.75f, 0.75f, 0.75f), FLinearColor(0.75f, 0.75f, 0.f), FLinearColor(0.f, 0.75f, 0.75f), FLinearColor(0.f, 0.75f, 0.f),
			FLinearColor(0.75f, 0.f, 0.75f), FLinearColor(0.75f, 0.f, 0.f), FLinearColor(0.f, 0.f, 0.75f) };
		for (int32 b = 0; b < 7; ++b) Fill(C, FVector2D(W * b / 7.f, 0.f), FVector2D(W / 7.f + 1.f, H * 0.7f), Bars[b]);
		for (int32 b = 0; b < 8; ++b) Fill(C, FVector2D(W * b / 8.f, H * 0.7f), FVector2D(W / 8.f + 1.f, H * 0.3f), FLinearColor(b / 7.f, b / 7.f, b / 7.f));
		const float ScanY = FMath::Fmod(Time * 60.f, H);
		Fill(C, FVector2D(0.f, ScanY), FVector2D(W, 3.f), FLinearColor(1.f, 1.f, 1.f, 0.25f));
		Fill(C, FVector2D(W * 0.5f - 150.f, H * 0.35f - 34.f), FVector2D(300.f, 68.f), FLinearColor(0.f, 0.f, 0.f, 0.75f));
		Text(C, FVector2D(W * 0.5f, H * 0.35f - 26.f), TEXT("小星球电视台"), Font(26.f, true), FLinearColor::White, true);
		const FDateTime Local = Planet ? Planet->GetClockLocalTime() : FDateTime::Now();
		Text(C, FVector2D(W - 90.f, H - 40.f), Local.ToString(TEXT("%H:%M:%S")), Font(14.f), FLinearColor::White, true);
	}
	// Channel number in the corner
	Text(C, FVector2D(W - 40.f, 10.f), FString::Printf(TEXT("%d"), Channel + 1), Font(20.f, true), FLinearColor(0.4f, 1.f, 0.4f), true);
	UKismetRenderingLibrary::EndDrawCanvasToRenderTarget(this, Ctx);
}

// ==========================================================================================
// Seats and beds
// ==========================================================================================

void APlanetSeat::Init(APlanetWorld* InPlanet, const FTransform& Hip, EPlanetSeatPose InPose, const FVector& InExit, const FString& Name,
	const FVector& FocusCenter, const FVector& FocusHalf)
{
	Planet = InPlanet;
	InitIdentity(Name, Hip);
	Pose = InPose;
	Exit = InExit;
	HipXf = Hip;
	USceneComponent* R = MakeRoot(this, Hip);
	AddFocusBox(R, FocusCenter, FocusHalf);
}

FString APlanetSeat::GetUsePrompt(const APlanetCharacter* By) const
{
	if (bOccupied) return FString();
	return Pose == EPlanetSeatPose::Sit ? TEXT("坐下") : TEXT("躺下");
}

void APlanetSeat::Use(APlanetCharacter* By)
{
	if (By && !bOccupied) By->SitOn(this);
}

bool APlanetSeat::GetSeat(FTransform& OutHip, EPlanetSeatPose& OutPose, FVector& OutExit) const
{
	OutHip = HipXf;
	OutPose = Pose;
	OutExit = Exit;
	return true;
}

// ==========================================================================================
// Boards to write on
// ==========================================================================================

APlanetBoard::APlanetBoard()
{
	PrimaryActorTick.bCanEverTick = false;
}

void APlanetBoard::UpdateTypedGlow()
{
	// A notice board outdoors faces one way: with the sun behind it the paper falls into shade and the words go
	// grey. A soft glow of its own keeps it readable by day; at night it fades back to a faint glow.
	if (!MID) return;
	const float Night = Planet ? Planet->GetNightAt(SurfaceXf.GetLocation()) : 0.f;
	// a display lights itself: a little dimmer at night so it doesn't glare, but never dark
	const float NightGlow = Spec.bScreen ? 1.4f : 0.3f;
	MID->SetScalarParameterValue(TEXT("EmissiveStrength"), FMath::Lerp(Spec.bScreen ? 2.6f : 3.f, NightGlow, FMath::SmoothStep(0.2f, 0.8f, Night)));
}

void APlanetBoard::Init(APlanetWorld* InPlanet, const FSpec& InSpec, const FTransform& Surface, const FTransform& CameraXf,
	UStaticMesh* FrameMesh, UMaterialInterface* FrameMat, const FVector& BlockCenter, const FVector& BlockHalf)
{
	Planet = InPlanet;
	Spec = InSpec;
	InitIdentity(Spec.Name, Surface);
	SurfaceXf = FTransform(Surface.GetRotation(), Surface.GetLocation());
	USceneComponent* R = MakeRoot(this, SurfaceXf);

	if (FrameMesh)
	{
		UMaterialInstanceDynamic* FrameMID = UMaterialInstanceDynamic::Create(FrameMat, this);
		FrameMID->SetScalarParameterValue(TEXT("SkyOcclusion"), Planet ? Planet->GetIndoorSkyOcclusion(SurfaceXf.GetLocation()) : 1.f);
		AddMesh(R, FrameMesh, FrameMID, false);
	}
	if (!BlockHalf.IsNearlyZero())
	{
		UBoxComponent* B = AddFocusBox(R, BlockCenter, BlockHalf);
		B->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		B->SetCollisionResponseToAllChannels(ECR_Block);
		B->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	}
	AddFocusBox(R, FVector(0.5f, 0.f, 0.f), FVector(1.5f, Spec.Size.X * 0.5f, Spec.Size.Y * 0.5f));

	const int32 PW = FMath::Clamp(FMath::RoundToInt(Spec.Size.X * Spec.PixelsPerCm), 64, 2048);
	const int32 PH = FMath::Clamp(FMath::RoundToInt(Spec.Size.Y * Spec.PixelsPerCm), 64, 2048);
	RT = UKismetRenderingLibrary::CreateRenderTarget2D(this, PW, PH, RTF_RGBA8_SRGB, Spec.Paper, false);
	UMaterialInterface* BoardMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Board.M_Board"));
	MID = UMaterialInstanceDynamic::Create(BoardMat, this);
	MID->SetTextureParameterValue(TEXT("Tex"), RT);
	MID->SetVectorParameterValue(TEXT("Tint"), FLinearColor::White);
	MID->SetScalarParameterValue(TEXT("EmissiveStrength"), Spec.bChalk ? 0.1f : 0.16f);
	// a display is matte (an anti-glare panel): a glossy one turns into a grey mirror of the sky when seen at an angle
	MID->SetScalarParameterValue(TEXT("Roughness"), Spec.bChalk || Spec.bScreen ? 0.95f : (Spec.bRuled ? 0.8f : 0.3f));
	MID->SetScalarParameterValue(TEXT("Specular"), Spec.bScreen ? 0.05f : (Spec.bChalk ? 0.2f : 0.5f));
	MID->SetScalarParameterValue(TEXT("SkyOcclusion"), Planet ? Planet->GetIndoorSkyOcclusion(SurfaceXf.GetLocation()) : 1.f);
	SurfaceComp = AddMesh(R, MakeQuad(this, Spec.Size.X, Spec.Size.Y, BoardMat), MID, false);
	SurfaceComp->SetRelativeLocation(FVector(0.05f, 0.f, 0.f));
	SurfaceComp->SetCastShadow(false);
	if (Spec.bTyped && !Spec.bChalk)
	{
		UpdateTypedGlow();
		GetWorldTimerManager().SetTimer(GlowTimer, FTimerDelegate::CreateWeakLambda(this, [this]() { UpdateTypedGlow(); }), 2.f, true);
	}

	Camera = NewObject<UCameraComponent>(this, TEXT("WriteCamera"));
	Camera->SetupAttachment(R);
	Camera->SetFieldOfView(50.f);
	Camera->bConstrainAspectRatio = false;
	Camera->RegisterComponent();
	Camera->SetWorldTransform(CameraXf);

	if (Spec.bTyped)
	{
		// Typed board: the text file is the board
		if (!FFileHelper::LoadFileToString(TypedText, *SavePath())) TypedText = Spec.DefaultText;
		TypedText.ReplaceInline(TEXT("\r\n"), TEXT("\n"));
		RedrawTyped();
		return;
	}

	// Pick up where the last session left off
	UTexture2D* Saved = FPaths::FileExists(SavePath()) ? FImageUtils::ImportFileAsTexture2D(SavePath()) : nullptr;
	if (Saved)
	{
		Paint([Saved](UCanvas* C, const FVector2D& Size)
		{
			C->K2_DrawTexture(Saved, FVector2D::ZeroVector, Size, FVector2D::ZeroVector, FVector2D::UnitVector, FLinearColor::White, BLEND_Opaque);
		});
	}
	else
	{
		DrawBackground();
	}
}

void APlanetBoard::EndPlay(const EEndPlayReason::Type Reason)
{
	Save();
	Super::EndPlay(Reason);
}

FString APlanetBoard::GetUsePrompt(const APlanetCharacter* By) const
{
	if (Spec.bTyped) return TEXT("编辑文字");
	return Spec.bChalk ? TEXT("用粉笔写字") : (Spec.bRuled ? TEXT("坐下写字") : TEXT("写字 / 画画"));
}

void APlanetBoard::Use(APlanetCharacter* By)
{
	if (By) By->StartWriting(this);
}

bool APlanetBoard::RayToUV(const FVector& Origin, const FVector& Dir, FVector2D& OutUV) const
{
	const FVector LO = SurfaceXf.InverseTransformPosition(Origin);
	const FVector LD = SurfaceXf.InverseTransformVector(Dir);
	if (FMath::Abs(LD.X) < 1e-4f) return false;
	const float T = -LO.X / LD.X;
	if (T < 0.f) return false;
	const FVector P = LO + LD * T;
	OutUV = FVector2D(0.5f - P.Y / Spec.Size.X, 0.5f - P.Z / Spec.Size.Y);
	return OutUV.X >= -0.01f && OutUV.X <= 1.01f && OutUV.Y >= -0.01f && OutUV.Y <= 1.01f;
}

FVector APlanetBoard::UVToWorld(const FVector2D& UV) const
{
	return SurfaceXf.TransformPosition(FVector(0.f, (0.5f - UV.X) * Spec.Size.X, (0.5f - UV.Y) * Spec.Size.Y));
}

void APlanetBoard::Paint(TFunctionRef<void(UCanvas*, const FVector2D&)> Fn)
{
	if (!RT) return;
	UCanvas* C = nullptr;
	FVector2D Size;
	FDrawToRenderTargetContext Ctx;
	UKismetRenderingLibrary::BeginDrawCanvasToRenderTarget(this, RT, C, Size, Ctx);
	if (C) Fn(C, Size);
	UKismetRenderingLibrary::EndDrawCanvasToRenderTarget(this, Ctx);
}

void APlanetBoard::DrawBackground()
{
	if (!RT) return;
	UKismetRenderingLibrary::ClearRenderTarget2D(this, RT, Spec.Paper);
	const float Ppc = Spec.PixelsPerCm;
	const bool bRuled = Spec.bRuled;
	Paint([&](UCanvas* C, const FVector2D& Size)
	{
		if (bRuled)
		{
			// An open spiral notebook: two ruled pages, red margins, rings down the middle
			const FLinearColor Rule(0.55f, 0.7f, 0.92f), Margin(0.9f, 0.35f, 0.35f);
			for (float Y = 2.4f * Ppc; Y < Size.Y - 0.8f * Ppc; Y += 0.8f * Ppc) C->K2_DrawLine(FVector2D(0.f, Y), FVector2D(Size.X, Y), 1.2f, Rule);
			C->K2_DrawLine(FVector2D(2.6f * Ppc, 0.f), FVector2D(2.6f * Ppc, Size.Y), 1.4f, Margin);
			C->K2_DrawLine(FVector2D(Size.X * 0.5f + 2.6f * Ppc, 0.f), FVector2D(Size.X * 0.5f + 2.6f * Ppc, Size.Y), 1.4f, Margin);
			for (int32 i = 0; i < 10; ++i)
			{
				// Canvas lines ignore alpha in a render target, so pre-blend the gutter shading with the paper
				const float A = (1.f - i / 10.f) * 0.18f;
				FLinearColor Shade = Spec.Paper * (1.f - A); Shade.A = 1.f;
				C->K2_DrawLine(FVector2D(Size.X * 0.5f - i * 1.5f, 0.f), FVector2D(Size.X * 0.5f - i * 1.5f, Size.Y), 1.6f, Shade);
				C->K2_DrawLine(FVector2D(Size.X * 0.5f + i * 1.5f, 0.f), FVector2D(Size.X * 0.5f + i * 1.5f, Size.Y), 1.6f, Shade);
			}
			for (float Y = 1.2f * Ppc; Y < Size.Y; Y += 1.3f * Ppc)
			{
				C->K2_DrawPolygon(nullptr, FVector2D(Size.X * 0.5f, Y), FVector2D(0.45f * Ppc, 0.3f * Ppc), 12, FLinearColor(0.45f, 0.45f, 0.48f));
				C->K2_DrawPolygon(nullptr, FVector2D(Size.X * 0.5f, Y), FVector2D(0.25f * Ppc, 0.14f * Ppc), 12, FLinearColor(0.15f, 0.15f, 0.16f));
			}
		}
	});
}

void APlanetBoard::Stroke(const FVector2D& A, const FVector2D& B, bool bErase)
{
	const FLinearColor Col = bErase ? Spec.Paper : GetInkColor();
	const float Wd = GetPenPixels(bErase);
	const bool bChalk = Spec.bChalk && !bErase;
	Paint([&](UCanvas* C, const FVector2D& Size)
	{
		const FVector2D PA = A * Size, PB = B * Size;
		if (bChalk)
		{
			// Grainy chalk: a few thin, slightly offset strokes
			FRandomStream R(int32(PA.X * 13.f + PB.Y * 7.f));
			for (int32 i = 0; i < 4; ++i)
			{
				const FVector2D J(R.FRandRange(-Wd * 0.35f, Wd * 0.35f), R.FRandRange(-Wd * 0.35f, Wd * 0.35f));
				FLinearColor Grain = FMath::Lerp(Spec.Paper, Col, 0.55f + 0.1f * i); Grain.A = 1.f;
				C->K2_DrawLine(PA + J, PB + J, Wd * 0.45f, Grain);
			}
		}
		else
		{
			if (!PA.Equals(PB, 0.1f)) C->K2_DrawLine(PA, PB, Wd, Col);
			C->K2_DrawPolygon(nullptr, PB, FVector2D(Wd * 0.5f, Wd * 0.5f), 12, Col);
			C->K2_DrawPolygon(nullptr, PA, FVector2D(Wd * 0.5f, Wd * 0.5f), 12, Col);
		}
	});
	bDirty = true;
}

void APlanetBoard::DrawText(const FString& Text, const FVector2D& UV, float HeightCm)
{
	const FLinearColor Col = GetInkColor();
	const float Px = FMath::Max(6.f, HeightCm * Spec.PixelsPerCm);
	TArray<FString> Lines;
	Text.ParseIntoArray(Lines, TEXT("\n"), false);
	Paint([&](UCanvas* C, const FVector2D& Size)
	{
		FVector2D At = UV * Size;
		for (const FString& L : Lines)
		{
			// the font size is in points (72 per inch at 96 dpi): 0.75 pt per pixel of height
			FCanvasTextItem Item(At, FText::FromString(L), PlanetFont::Get(Px * 0.75f), Col);
			Item.BlendMode = SE_BLEND_Translucent;
			C->DrawItem(Item);
			At.Y += Px * 1.35f;
		}
	});
	bDirty = true;
}

void APlanetBoard::Clear()
{
	if (Spec.bTyped) { SetTypedText(FString()); return; }
	DrawBackground();
	bDirty = true;
}

namespace PlanetBoardText
{
	/** Characters that may break a line anywhere (CJK, kana, hangul, full-width forms). */
	bool IsWide(TCHAR Ch) { return Ch >= 0x2E80 && !(Ch >= 0xFF61 && Ch <= 0xFFDC); }
	/** Punctuation that must not start a line. */
	bool NoLineStart(TCHAR Ch)
	{
		static const FString Closers = TEXT("，。、；：！？）》」』】〕…—,.;:!?)]}%’”");
		int32 Idx;
		return Closers.FindChar(Ch, Idx);
	}

	/** Greedy word wrap: Latin words stay whole when they can, CJK breaks between any two characters. */
	void Wrap(const FString& Text, const FSlateFontInfo& Font, float MaxW, TArray<FString>& Out)
	{
		const TSharedRef<FSlateFontMeasure> M = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
		auto Width = [&](const FString& P, int32 Start, int32 Num) { return float(M->Measure(P.Mid(Start, Num), Font).X); };
		TArray<FString> Paras;
		Text.ParseIntoArray(Paras, TEXT("\n"), false);
		for (FString P : Paras)
		{
			P.ReplaceInline(TEXT("\r"), TEXT(""));
			P.ReplaceInline(TEXT("\t"), TEXT("    "));
			int32 Start = 0;
			if (P.IsEmpty()) { Out.Add(FString()); continue; }
			while (Start < P.Len())
			{
				const int32 Left = P.Len() - Start;
				if (Width(P, Start, Left) <= MaxW) { Out.Add(P.Mid(Start)); break; }
				// Longest prefix that fits (binary search on its length)
				int32 Lo = 1, Hi = Left;
				while (Lo < Hi)
				{
					const int32 Mid = (Lo + Hi + 1) / 2;
					if (Width(P, Start, Mid) <= MaxW) Lo = Mid; else Hi = Mid - 1;
				}
				int32 N = Lo;
				const int32 Next = Start + N;   // first character of the next line
				if (Next < P.Len())
				{
					const TCHAR A = P[Next - 1], Bc = P[Next];
					if (!IsWide(A) && !IsWide(Bc) && !FChar::IsWhitespace(A) && !FChar::IsWhitespace(Bc))
					{
						// In the middle of a word: go back to the last space, if the line has one
						for (int32 k = Next - 1; k > Start; --k)
						{
							if (FChar::IsWhitespace(P[k]) || IsWide(P[k])) { N = k + 1 - Start; break; }
						}
					}
					else if (NoLineStart(Bc) && N > 1)
					{
						--N;   // keep the comma with its sentence
					}
				}
				Out.Add(P.Mid(Start, N).TrimEnd());
				Start += N;
				while (Start < P.Len() && P[Start] == TEXT(' ')) ++Start;
			}
		}
	}
}

void APlanetBoard::SetTypedText(const FString& InText)
{
	FString T = InText.Left(MaxTypedChars);
	T.ReplaceInline(TEXT("\r\n"), TEXT("\n"));
	if (T == TypedText) return;
	PlanetAudio::PlayVariant(this, TEXT("Key"), 3, SurfaceXf.GetLocation(), 0.35f, 0.08f, 1200.f);
	TypedText = MoveTemp(T);
	RedrawTyped();
	bDirty = true;
}

void APlanetBoard::RedrawTyped()
{
	if (!RT) return;
	UKismetRenderingLibrary::ClearRenderTarget2D(this, RT, Spec.Paper);
	const float Ppc = Spec.PixelsPerCm;
	const FLinearColor InkCol = GetInkColor();
	const bool bMeasure = FSlateApplication::IsInitialized();
	Paint([&](UCanvas* C, const FVector2D& Size)
	{
		const float Margin = FMath::Clamp(Spec.Size.Y * 0.06f, 2.f, 9.f) * Ppc;
		float Top = Margin;
		if (!Spec.Heading.IsEmpty())
		{
			// Title strip across the top, in the board's own colours
			const float HH = FMath::Clamp(Spec.Size.Y * 0.13f, 4.f, 16.f) * Ppc;
			FCanvasTileItem Strip(FVector2D::ZeroVector, FVector2D(Size.X, HH), Spec.HeadingColor);
			Strip.BlendMode = SE_BLEND_Opaque;
			C->DrawItem(Strip);
			const FSlateFontInfo HF = PlanetFont::Get(HH * 0.55f * 0.75f, true);
			FCanvasTextItem Title(FVector2D(Size.X * 0.5f, HH * 0.5f), FText::FromString(Spec.Heading), HF, Spec.bChalk ? InkCol : Spec.Paper);
			Title.bCentreX = true;
			Title.bCentreY = true;
			Title.BlendMode = SE_BLEND_Translucent;
			C->DrawItem(Title);
			Top = HH + Margin * 0.7f;
		}
		const float MaxW = Size.X - Margin * 2.f;
		const float AvailH = Size.Y - Top - Margin * 0.8f;

		// Shrink the letters until the whole text fits (down to a quarter of the normal size)
		TArray<FString> Lines;
		float Cm = Spec.TextCm;
		const float MinCm = FMath::Max(1.2f, Spec.TextCm * 0.25f);
		for (int32 Pass = 0; Pass < 16; ++Pass)
		{
			Lines.Reset();
			const FSlateFontInfo F = PlanetFont::Get(Cm * Ppc * 0.75f);
			if (bMeasure) PlanetBoardText::Wrap(TypedText, F, MaxW, Lines);
			else TypedText.ParseIntoArray(Lines, TEXT("\n"), false);
			if (Lines.Num() * Cm * Ppc * 1.3f <= AvailH || Cm <= MinCm) break;
			Cm = FMath::Max(MinCm, Cm * 0.88f);
		}
		const float Px = Cm * Ppc, LineH = Px * 1.3f;
		const int32 Fit = FMath::Max(1, FMath::FloorToInt(AvailH / LineH));
		bOverflow = Lines.Num() > Fit;
		if (bOverflow)
		{
			Lines.SetNum(Fit);
			Lines.Last() += TEXT("…");
		}
		const FSlateFontInfo F = PlanetFont::Get(Px * 0.75f);
		for (int32 i = 0; i < Lines.Num(); ++i)
		{
			if (Lines[i].IsEmpty()) continue;
			FCanvasTextItem Item(FVector2D(Margin, Top + i * LineH), FText::FromString(Lines[i]), F, InkCol);
			Item.BlendMode = SE_BLEND_Translucent;
			C->DrawItem(Item);
		}
		FittedCm = Cm;
		DrawnLines = Lines.Num();
	});
}

FString APlanetBoard::SavePath() const
{
	// The player's own memos go with them to each of their planets; on someone else's planet the boards are blank
	// (the owner's memos never leave their device) and read-only
	return FPaths::Combine(PlanetUser::IsVisiting() ? PlanetUser::WorldDir() : PlanetUser::Dir(), TEXT("Boards"), Spec.SaveKey + (Spec.bTyped ? TEXT(".txt") : TEXT(".png")));
}

void APlanetBoard::Save()
{
	if (Spec.bTyped)
	{
		if (!bDirty) return;
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(SavePath()), true);
		FFileHelper::SaveStringToFile(TypedText, *SavePath(), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		bDirty = false;
		return;
	}
	if (!bDirty || !RT) return;
	const FString Path = SavePath();
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), true);
	TUniquePtr<FArchive> Ar(IFileManager::Get().CreateFileWriter(*Path));
	if (Ar)
	{
		FImageUtils::ExportRenderTarget2DAsPNG(RT, *Ar);
		Ar->Close();
	}
	bDirty = false;
}

void APlanetProp::OnBodyHit(UPrimitiveComponent* HitComp, AActor* Other, UPrimitiveComponent* OtherComp, FVector NormalImpulse, const FHitResult& Hit)
{
	APlanetCharacter* C = Cast<APlanetCharacter>(Other);
	if (!C || bIsHeld || bStashed || bBroken || !Body) return;
	// How fast it came at the body: the fastest velocity of the last few ticks, relative to the explorer
	const FVector Dir = (C->GetActorLocation() - Body->GetComponentLocation()).GetSafeNormal();
	const float Into = FVector::DotProduct(LastVelocity - C->GetVelocity(), Dir);
	// A body is soft: bouncing off someone doesn't count as a hard knock (a plate thrown at you won't shatter on
	// you, only when it lands); start the impact check again from the velocity after the bounce
	LastVelocity = Body->GetPhysicsLinearVelocity();
	PeakFrames = 0;
	const float Now = GetWorld()->GetTimeSeconds();
	if (Into < 120.f || Now - LastPersonHit < 0.4f) return;
	LastPersonHit = Now;
	C->OnHitByProp(this, Into, Dir);
}

bool APlanetProp::TouchingExplorer() const
{
	const APawn* Pawn = GetWorld()->GetFirstPlayerController() ? GetWorld()->GetFirstPlayerController()->GetPawn() : nullptr;
	if (!Pawn || !Body) return false;
	const FVector Up = Pawn->GetActorUpVector();
	const FVector D = Body->GetComponentLocation() - Pawn->GetActorLocation();
	const float Along = FVector::DotProduct(D, Up);
	const float Across = FVector::VectorPlaneProject(D, Up).Size();
	return FMath::Abs(Along) < 95.f + GetHoldRadius() && Across < 48.f + GetHoldRadius();
}
