#include "PlanetWorld.h"
#include "PlanetUser.h"
#include "PlanetLoading.h"
#include "PlanetHUD.h"
#include "PlanetClock.h"
#include "Misc/ConfigCacheIni.h"

#include "LowPolyMeshBuilder.h"
#include "PlanetFlora.h"
#include "PlanetTextures.h"
#include "ProceduralMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/PostProcessComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialParameterCollection.h"
#include "Kismet/KismetMaterialLibrary.h"
#include "Engine/StaticMesh.h"
#include "Engine/CollisionProfile.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Camera/PlayerCameraManager.h"
#include "Async/ParallelFor.h"
#include "Misc/Paths.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Character.h"
#include "UnrealClient.h"
#include "PlanetPlayerController.h"
#include "PlanetInteract.h"
#include "EngineUtils.h"
#include "HAL/PlatformApplicationMisc.h"
#include "PlanetMobileSky.h"
#include "HAL/IConsoleManager.h"

namespace
{
	TAutoConsoleVariable<float> CVarMoonLight(TEXT("tp.MoonLight"), 3.f,
		TEXT("How bright the moonlight is at night (lux; by day the moonlight is a 0.35 fill)."));
	TAutoConsoleVariable<float> CVarNightBright(TEXT("tp.NightBright"), 0.6f,
		TEXT("Extra exposure at night, in stops (both looks): lifts the moonlit night without touching the day."));
	TAutoConsoleVariable<float> CVarNightAmbient(TEXT("tp.NightAmbient"), 1.6f,
		TEXT("Scales the sky light at night (1 = as dark as the sky itself)."));
	TAutoConsoleVariable<float> CVarMoonGlow(TEXT("tp.MoonGlow"), 1.f, TEXT("How bright the moon in the night sky is drawn."));
}

namespace PlanetNoise
{
	static float Fbm(FVector P, int32 Octaves)
	{
		float Sum = 0.f, Amp = 0.5f, Norm = 0.f;
		for (int32 i = 0; i < Octaves; ++i)
		{
			Sum += Amp * FMath::PerlinNoise3D(P);
			Norm += Amp;
			P *= 2.03f;
			Amp *= 0.5f;
		}
		return Sum / Norm;
	}

	static float Ridged(FVector P, int32 Octaves)
	{
		float Sum = 0.f, Amp = 0.5f, Norm = 0.f;
		for (int32 i = 0; i < Octaves; ++i)
		{
			const float N = 1.f - FMath::Abs(FMath::PerlinNoise3D(P));
			Sum += Amp * N * N;
			Norm += Amp;
			P *= 2.1f;
			Amp *= 0.5f;
		}
		return Sum / Norm;
	}

	static FVector OffsetForSeed(int32 Seed)
	{
		FRandomStream R(Seed);
		return FVector(R.FRandRange(-500.f, 500.f), R.FRandRange(-500.f, 500.f), R.FRandRange(-500.f, 500.f));
	}

	static void TangentBasis(const FVector& D, FVector& T1, FVector& T2)
	{
		const FVector Ref = FMath::Abs(D.Z) < 0.99f ? FVector::UpVector : FVector::ForwardVector;
		T1 = FVector::CrossProduct(D, Ref).GetSafeNormal();
		T2 = FVector::CrossProduct(D, T1);
	}

	static const FVector FaceNormals[6] = { FVector(1,0,0), FVector(-1,0,0), FVector(0,1,0), FVector(0,-1,0), FVector(0,0,1), FVector(0,0,-1) };
	static void FaceBasis(int32 F, FVector& N, FVector& U, FVector& V)
	{
		N = FaceNormals[F];
		U = FVector(N.Y, N.Z, N.X);
		V = FVector::CrossProduct(N, U);
	}
}

static FLinearColor SRGB(uint8 R, uint8 G, uint8 B)
{
	return FLinearColor::FromSRGBColor(FColor(R, G, B));
}

// ==========================================================================================
// Construction
// ==========================================================================================

APlanetWorld::APlanetWorld()
{
	PrimaryActorTick.bCanEverTick = true;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;

	SunPivot = CreateDefaultSubobject<USceneComponent>(TEXT("SkyPivot"));
	SunPivot->SetupAttachment(Root);

	Sun = CreateDefaultSubobject<UDirectionalLightComponent>(TEXT("Sun"));
	Sun->SetupAttachment(SunPivot);
	Sun->SetMobility(EComponentMobility::Movable);
	Sun->SetRelativeRotation(FRotator(90.f, 0.f, 0.f)); // points +Z at TimeOfDay 0 = midnight at the north pole
	Sun->Intensity = 10.f;
	Sun->LightColor = FColor(255, 242, 225);
	Sun->bAtmosphereSunLight = true;
	Sun->AtmosphereSunLightIndex = 0;
	Sun->bCastShadowsOnAtmosphere = false;
	Sun->DynamicShadowDistanceMovableLight = 12000.f;
	Sun->ForwardShadingPriority = 1; // the sun, not the night fill, drives forward shading / water / fog

	// The moonlight: a faint cool fill by day, the moon's light (with soft shadows) at night. It comes from the
	// moon drawn in the night sky (PlanetSpaceSky.cpp) and turns with the sky.
	FillLight = CreateDefaultSubobject<UDirectionalLightComponent>(TEXT("NightFill"));
	FillLight->SetupAttachment(SunPivot);
	FillLight->SetMobility(EComponentMobility::Movable);
	FillLight->SetRelativeRotation((-MoonDir()).Rotation());
	FillLight->Intensity = 0.35f;
	FillLight->LightColor = FColor(165, 185, 255);
	FillLight->CastShadows = false;
	FillLight->LightSourceAngle = 2.5f;   // soft moon shadows
	FillLight->DynamicShadowDistanceMovableLight = 6000.f;
	FillLight->bAtmosphereSunLight = false;

	Atmosphere = CreateDefaultSubobject<USkyAtmosphereComponent>(TEXT("Atmosphere"));
	Atmosphere->SetupAttachment(Root);
	Atmosphere->TransformMode = ESkyAtmosphereTransformMode::PlanetCenterAtComponentTransform;

	SkyLight = CreateDefaultSubobject<USkyLightComponent>(TEXT("SkyLight"));
	SkyLight->SetupAttachment(Root);
	SkyLight->SetMobility(EComponentMobility::Movable);
	SkyLight->bRealTimeCapture = true;
	SkyLight->SourceType = ESkyLightSourceType::SLS_CapturedScene;
	SkyLight->Intensity = 1.0f;
	SkyLight->bLowerHemisphereIsBlack = false;
	SkyLight->LowerHemisphereColor = FLinearColor(0.06f, 0.07f, 0.06f);

	PostProcess = CreateDefaultSubobject<UPostProcessComponent>(TEXT("PostProcess"));
	PostProcess->SetupAttachment(Root);
	PostProcess->bUnbound = true;
	FPostProcessSettings& S = PostProcess->Settings;
	S.bOverride_AutoExposureMinBrightness = true;  S.AutoExposureMinBrightness = 0.0f;
	S.bOverride_AutoExposureMaxBrightness = true;  S.AutoExposureMaxBrightness = 9.0f;
	S.bOverride_AutoExposureSpeedUp = true;        S.AutoExposureSpeedUp = 2.0f;
	S.bOverride_AutoExposureSpeedDown = true;      S.AutoExposureSpeedDown = 1.5f;
	S.bOverride_AutoExposureBias = true;           S.AutoExposureBias = 0.f;
	S.bOverride_AmbientOcclusionIntensity = true;  S.AmbientOcclusionIntensity = 0.6f;
	S.bOverride_AmbientOcclusionRadius = true;     S.AmbientOcclusionRadius = 140.f;
	S.bOverride_BloomIntensity = true;             S.BloomIntensity = 0.7f;
	S.bOverride_VignetteIntensity = true;          S.VignetteIntensity = 0.3f;
	S.bOverride_ColorContrast = true;              S.ColorContrast = FVector4(1.08f, 1.08f, 1.08f, 1.f);
	S.bOverride_ColorSaturation = true;            S.ColorSaturation = FVector4(1.1f, 1.1f, 1.1f, 1.f);
	// A touch of warmth in the highlights and cool in the shadows, like graded footage
	S.bOverride_ColorGainHighlights = true;        S.ColorGainHighlights = FVector4(1.03f, 1.0f, 0.96f, 1.f);
	S.bOverride_ColorGainShadows = true;           S.ColorGainShadows = FVector4(0.97f, 1.0f, 1.05f, 1.f);
}

void APlanetWorld::EnsureGeneratedComponents()
{
	if (TerrainMesh) return;

	auto NewProc = [this](const TCHAR* Name, USceneComponent* Parent, bool bCollide)
	{
		UProceduralMeshComponent* C = NewObject<UProceduralMeshComponent>(this, MakeUniqueObjectName(this, UProceduralMeshComponent::StaticClass(), Name), RF_Transient);
		C->SetupAttachment(Parent);
		C->SetCanEverAffectNavigation(false);
		C->bUseComplexAsSimpleCollision = true;
		if (bCollide) C->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
		else C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->RegisterComponent();
		return C;
	};
	auto NewISM = [this](const TCHAR* Name, USceneComponent* Parent, bool bCollide, bool bHierarchical = false) -> UInstancedStaticMeshComponent*
	{
		UClass* Cls = bHierarchical ? UHierarchicalInstancedStaticMeshComponent::StaticClass() : UInstancedStaticMeshComponent::StaticClass();
		UInstancedStaticMeshComponent* C = NewObject<UInstancedStaticMeshComponent>(this, Cls, MakeUniqueObjectName(this, Cls, Name), RF_Transient);
		C->SetupAttachment(Parent);
		C->SetMobility(EComponentMobility::Movable);
		C->SetCanEverAffectNavigation(false);
		if (bCollide) C->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
		else C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->RegisterComponent();
		return C;
	};

	TerrainMesh = NewProc(TEXT("Terrain"), Root, true);
	OceanMesh = NewProc(TEXT("Ocean"), Root, false);
	OceanMesh->SetCastShadow(false);
	GasGiantMesh = NewProc(TEXT("GasGiant"), SunPivot, false);
	GasGiantMesh->SetCastShadow(false);

	for (int32 i = 0; i < 5; ++i) TreeISMs.Add(NewISM(TEXT("Trees"), Root, false));
	TreeCollision = NewISM(TEXT("TreeCollision"), Root, true);
	TreeCollision->SetVisibility(false);
	TreeCollision->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder")));
	Bushes = NewISM(TEXT("Bushes"), Root, false);

	Stars = NewProc(TEXT("Stars"), SunPivot, false);
	Stars->SetCastShadow(false);
	Stars->bAffectDynamicIndirectLighting = false;

	Grass = Cast<UHierarchicalInstancedStaticMeshComponent>(NewISM(TEXT("Grass"), Root, false, true));
	Grass->SetCastShadow(false);
	Grass->SetCullDistances(0, FMath::RoundToInt(GrassRadius * 1.2f));
	GrassShort = Cast<UHierarchicalInstancedStaticMeshComponent>(NewISM(TEXT("GrassShort"), Root, false, true));
	GrassShort->SetCastShadow(false);
	GrassShort->SetCullDistances(0, FMath::RoundToInt(GrassRadius * 1.2f));
	for (TObjectPtr<UHierarchicalInstancedStaticMeshComponent>* Dry : { &GrassDry, &GrassDryShort })
	{
		*Dry = Cast<UHierarchicalInstancedStaticMeshComponent>(NewISM(Dry == &GrassDry ? TEXT("GrassDry") : TEXT("GrassDryShort"), Root, false, true));
		(*Dry)->SetCastShadow(false);
		(*Dry)->SetCullDistances(0, FMath::RoundToInt(GrassRadius * 1.2f));
	}
	for (int32 i = 0; i < 3; ++i)
	{
		UHierarchicalInstancedStaticMeshComponent* F = Cast<UHierarchicalInstancedStaticMeshComponent>(NewISM(TEXT("Flowers"), Root, false, true));
		F->SetCastShadow(false);
		F->SetCullDistances(0, FMath::RoundToInt(GrassRadius * 1.2f));
		Flowers.Add(F);
	}
	Pebbles = NewISM(TEXT("Pebbles"), Root, false);
	Pebbles->SetCastShadow(false);

	CloudPivot = NewObject<USceneComponent>(this, MakeUniqueObjectName(this, USceneComponent::StaticClass(), TEXT("CloudPivot")), RF_Transient);
	CloudPivot->SetupAttachment(Root);
	CloudPivot->SetMobility(EComponentMobility::Movable);
	CloudPivot->RegisterComponent();
	Clouds = NewISM(TEXT("Clouds"), CloudPivot, false);
	Clouds->SetCastShadow(false); // a cloud 40 m up on a 150 m planet would throw a black blob

	CreateHomeComponents();
	CreateDockComponents();
}

// ==========================================================================================
// Terrain function
// ==========================================================================================

float APlanetWorld::HeightAt(const FVector& D) const
{
	if (bSatellite) return SatHeightAt(D);   // PlanetSatellite.cpp
	float H = RawHeightAt(D);
	if (WaterCells.Num() > 0)
	{
		const float W = WaterwayDistance(D);
		if (W < WaterwayHillReach)
		{
			// A flat bed deep enough for the boat, banks rising back to the plain, and where the channel
			// runs through a hill, a slope that keeps climbing at 0.4 instead of a cliff.
			constexpr float Bed = -175.f;
			const float Bank = FMath::Lerp(Bed, LandPlateau(), FMath::SmoothStep(WaterwayBedHalf, WaterwayCutHalf, W)) + FMath::Max(0.f, W - WaterwayCutHalf) * 0.4f;
			H = FMath::Min(H, Bank);
		}
	}
	// Flatten the full house approach, including any points outside the waterway cut.
	float X = 0.f, Y = 0.f;
	if (HomeLocal(D, X, Y))
	{
		const float Distance = FMath::Sqrt(X * X + Y * Y);
		if (Distance < 2200.f) return RawHeightAt(HomeDir);
		const float FlatBlend = 1.f - FMath::SmoothStep(2200.f, 3600.f, Distance);
		H = FMath::Lerp(H, RawHeightAt(HomeDir), FlatBlend);
	}
	// The noise leaves the seas and lakes very shallow (nowhere 2 m deep, and much of it too shallow for the boat
	// to cross). Scaling only what is under water keeps every shore where it was.
	if (bDeepSea && H < 0.f) H *= SeaDeepen;
	// Hills raised and lakes dug by talking to the world (PlanetGodWorld.cpp)
	if (GodBumps.Num() > 0) H += GodBumpAt(D);
	return H;
}

float APlanetWorld::RawHeightAt(const FVector& D) const
{
	const float H = NoiseHeightAt(D);
	return PitDirs.Num() > 0 ? FillPit(D, H) : H;
}

float APlanetWorld::FillPit(const FVector& D, float H) const
{
	const FVector P = D * Radius;
	const TArray<int32>* List = PitCells.Find(FIntVector(FMath::FloorToInt(P.X / 600.f), FMath::FloorToInt(P.Y / 600.f), FMath::FloorToInt(P.Z / 600.f)));
	if (!List) return H;
	// A smooth blend of the raised levels of the lattice points around (no terraces between them)
	float Nearest = BIG_NUMBER, WSum = 0.f, TSum = 0.f;
	const float Sp = FMath::Max(PitSpacing, 1.f);
	for (const int32 i : *List)
	{
		const float Dist = FVector::Dist(P, PitDirs[i] * Radius);
		if (Dist > Sp * 2.f) continue;
		Nearest = FMath::Min(Nearest, Dist);
		const float Wt = FMath::Exp(-2.f * FMath::Square(Dist / Sp));
		WSum += Wt;
		TSum += Wt * PitTarget[i];
	}
	if (WSum <= 0.f) return H;
	const float Cover = 1.f - FMath::SmoothStep(Sp * 0.6f, Sp * 1.8f, Nearest);
	return FMath::Lerp(H, FMath::Max(H, TSum / WSum), Cover);
}

float APlanetWorld::NoiseHeightAt(const FVector& D, float PlateauFrac) const
{
	using namespace PlanetNoise;
	const FVector Off = OffsetForSeed(Seed);

	const float C = Fbm(D * 1.7f + Off, 5) * 1.9f + 0.1f;
	const float Detail = Fbm(D * 12.f + Off * 0.31f, 2);

	// Broad, level plains with a few low undulations. Continental basins stay below
	// sea level, leaving water along the coasts and in shallow inland lowlands.
	const float Land = FMath::SmoothStep(-0.16f, 0.12f, C);
	const float SeaFloor = FMath::Min(C, 0.f) * 0.22f;
	const float Plain = FMath::Lerp(SeaFloor, PlateauFrac > 0.f ? PlateauFrac : LandPlateau() / TerrainHeight, Land);
	// (the villa's site is chosen on the old plain without hills, so it stays where it was)
	const float Hill = PlateauFrac > 0.f ? 0.f : HillAt(D, C) * HillFrac;
	return (Plain + Hill + Detail * 0.01f) * TerrainHeight;
}

float APlanetWorld::HillAt(const FVector& D, float C) const
{
	using namespace PlanetNoise;
	// only well inland: the coasts stay flat beaches
	const float Inland = FMath::SmoothStep(0.14f, 0.5f, C);
	if (Inland <= 0.f) return 0.f;
	const float N = Fbm(D * 3.1f + OffsetForSeed(Seed + 61), 3);
	return Inland * FMath::SmoothStep(-0.2f, 0.5f, N);
}

float APlanetWorld::SlopeAt(const FVector& D) const
{
	FVector T1, T2;
	PlanetNoise::TangentBasis(D, T1, T2);
	const float StepCm = 150.f;
	const float E = StepCm / Radius;
	const float H = HeightAt(D);
	return (FMath::Abs(HeightAt((D + T1 * E).GetSafeNormal()) - H) + FMath::Abs(HeightAt((D + T2 * E).GetSafeNormal()) - H)) / StepCm;
}

FLinearColor APlanetWorld::ColorAt(const FVector& D, float H, float Slope) const
{
	if (bSatellite) return SatColorAt(D, H, Slope);
	using namespace PlanetNoise;
	const FVector Off = OffsetForSeed(Seed + 7);
	const float V = Fbm(D * 9.f + Off, 2);           // patchiness
	const float V2 = Fbm(D * 40.f + Off, 2);         // small-scale

	const FLinearColor Deep   = SRGB(16, 50, 82);
	const FLinearColor Sea    = SRGB(74, 138, 157);
	const FLinearColor Sand   = SRGB(228, 206, 160);   // pale Pacific beach sand
	const FLinearColor Grass1 = SRGB(98, 138, 56);     // green: lawns, creeks, the low damp ground
	const FLinearColor Grass2 = SRGB(62, 102, 48);
	const FLinearColor Gold1  = SRGB(198, 164, 100);    // the golden hills: dry summer grass
	const FLinearColor Gold2  = SRGB(218, 188, 124);
	const FLinearColor Scrub  = SRGB(112, 110, 66);    // chaparral on the hillsides
	const FLinearColor Rock   = SRGB(176, 148, 112);   // sandstone
	const FLinearColor Rock2  = SRGB(132, 112, 90);
	const FLinearColor Snow   = SRGB(235, 243, 248);

	FLinearColor Col;
	const float Hm = NormH(H) / 100.f; // design-unit meters
	if (Hm < -1.5f)
	{
		Col = FMath::Lerp(Sea, Deep, FMath::Clamp((-Hm - 1.5f) / 5.f, 0.f, 1.f));
	}
	else if (Hm < 1.2f)
	{
		Col = FMath::Lerp(Sea, Sand, FMath::Clamp((Hm + 1.5f) / 2.f, 0.f, 1.f));
	}
	else
	{
		const float G = FMath::Clamp((Hm - 1.2f) / 1.5f, 0.f, 1.f);
		const FLinearColor Green = FMath::Lerp(Grass1, Grass2, FMath::Clamp(V * 2.5f + 0.5f + V2 * 0.6f, 0.f, 1.f));
		const FLinearColor Gold = FMath::Lerp(Gold1, Gold2, FMath::Clamp(V * 2.5f + 0.5f + V2 * 0.8f, 0.f, 1.f));
		FLinearColor Ground = FMath::Lerp(Green, Gold, DrynessAt(D, H));
		// scrub in patches up on the hills
		const float ScrubT = FMath::Clamp((Hm - 8.f) / 3.f, 0.f, 1.f) * FMath::Clamp(Fbm(D * 14.f + Off * 1.3f, 2) * 4.f - 0.2f, 0.f, 0.85f);
		Ground = FMath::Lerp(Ground, Scrub, ScrubT);
		Col = FMath::Lerp(Sand, Ground, G);

		const float RockT = FMath::Clamp((Slope - 0.3f) / 0.15f, 0.f, 1.f) + FMath::Clamp((Hm - 16.f) / 5.f, 0.f, 1.f);
		const FLinearColor RockCol = FMath::Lerp(Rock, Rock2, FMath::Clamp(V * 3.f + 0.5f + V2, 0.f, 1.f));
		Col = FMath::Lerp(Col, RockCol, FMath::Clamp(RockT, 0.f, 1.f));
	}

	// Snow on peaks and a southern polar cap (the spawn near the north pole stays green)
	const float SnowLine = 23.f - FMath::Clamp((-D.Z - 0.7f) * 80.f, 0.f, 30.f) + V * 4.f;
	if (Hm > SnowLine && Slope < 0.35f)
	{
		Col = FMath::Lerp(Col, Snow, FMath::Clamp((Hm - SnowLine) / 2.f, 0.f, 1.f));
	}
	return Col * (1.f + V2 * 0.12f);
}

float APlanetWorld::DrynessAt(const FVector& D, float H) const
{
	// golden almost everywhere, with greener swales, a green strip along the creeks and the low ground by the
	// water, and a watered lawn round the villa
	const float Patch = PlanetNoise::Fbm(D * 6.f + PlanetNoise::OffsetForSeed(Seed + 47), 2);
	float Dry = FMath::Clamp(0.95f + Patch * 1.8f, 0.f, 1.f);
	Dry *= FMath::SmoothStep(40.f, 200.f, H);
	if (WaterCells.Num() > 0) Dry *= FMath::Lerp(0.25f, 1.f, FMath::SmoothStep(1200.f, 2600.f, WaterwayDistance(D)));
	float X = 0.f, Y = 0.f;
	if (HomeLocal(D, X, Y)) Dry *= FMath::SmoothStep(2600.f, 4400.f, FMath::Sqrt(X * X + Y * Y));
	return Dry;
}

float APlanetWorld::GrassDensityAt(const FVector& D, float H, float Slope) const
{
	const float N = NormH(H);
	if (N < 170.f || N > 1700.f || Slope > 0.35f) return 0.f;
	const float Patches = PlanetNoise::Fbm(D * 22.f + PlanetNoise::OffsetForSeed(Seed + 21), 2);
	return FMath::Clamp(0.65f + Patches * 2.4f, 0.f, 1.f)
		* FMath::SmoothStep(170.f, 280.f, N) * (1.f - FMath::SmoothStep(1400.f, 1700.f, N))
		* (1.f - FMath::SmoothStep(0.2f, 0.35f, Slope));
}

FVector APlanetWorld::GetSurfacePoint(const FVector& Direction) const
{
	const FVector D = Direction.GetSafeNormal();
	return GetActorLocation() + D * (Radius + HeightAt(D));
}

FVector APlanetWorld::FindSpawnDirection() const
{
	if (bSatellite) return SatSiteDir.IsNearlyZero() ? FVector::UpVector : SatSiteDir;
	if (bSpawnCached) return SpawnCache;
	FRandomStream R(Seed + 99);
	FVector Best = FVector::UpVector;
	float BestScore = -BIG_NUMBER;
	for (int32 i = 0; i < 400; ++i)
	{
		const float Spread = 0.05f + i * 0.004f;
		const FVector D = (FVector::UpVector + R.GetUnitVector() * Spread).GetSafeNormal();
		// scored on the land as it was first laid out (higher), so the spot stays put
		const float H = NoiseHeightAt(D, SitePlateauFrac);
		FVector T1, T2;
		PlanetNoise::TangentBasis(D, T1, T2);
		const float E = 150.f / Radius;
		const float Slope = (FMath::Abs(NoiseHeightAt((D + T1 * E).GetSafeNormal(), SitePlateauFrac) - H) + FMath::Abs(NoiseHeightAt((D + T2 * E).GetSafeNormal(), SitePlateauFrac) - H)) / 150.f;
		const float N = NormH(H);
		const float Score = (N > 300.f && N < 1100.f ? 1000.f : -FMath::Abs(N - 600.f)) - Slope * 600.f - Spread * 200.f;
		if (Score > BestScore)
		{
			BestScore = Score;
			Best = D;
		}
	}
	return Best;
}

// ==========================================================================================
// Mesh building
// ==========================================================================================

void APlanetWorld::BuildCubeSphere(int32 N, TFunctionRef<FVector(const FVector&)> PositionFn,
	TArray<FVector>& OutVerts, TArray<int32>& OutTris, TArray<FVector>& OutDirs)
{
	const int32 Row = N + 1;
	OutVerts.Reset(6 * Row * Row);
	OutDirs.Reset(6 * Row * Row);
	OutTris.Reset(6 * N * N * 6);

	for (int32 F = 0; F < 6; ++F)
	{
		FVector Nrm, U, V;
		PlanetNoise::FaceBasis(F, Nrm, U, V);
		const int32 Base = OutDirs.Num();

		for (int32 j = 0; j <= N; ++j)
		{
			for (int32 i = 0; i <= N; ++i)
			{
				// tan warp gives a more uniform vertex distribution than a plain normalized cube
				const float A = FMath::Tan(((float)i / N * 2.f - 1.f) * PI * 0.25f);
				const float B = FMath::Tan(((float)j / N * 2.f - 1.f) * PI * 0.25f);
				OutDirs.Add((Nrm + U * A + V * B).GetSafeNormal());
			}
		}

		// UE treats a triangle as front-facing when (P2-P0)x(P1-P0) points outwards.
		const bool bFlip = FVector::DotProduct(FVector::CrossProduct(V, U), Nrm) < 0.f;
		for (int32 j = 0; j < N; ++j)
		{
			for (int32 i = 0; i < N; ++i)
			{
				const int32 I0 = Base + j * Row + i;
				const int32 I1 = I0 + 1;
				const int32 I2 = I0 + Row;
				const int32 I3 = I2 + 1;
				if (!bFlip) OutTris.Append({ I0, I1, I2, I1, I3, I2 });
				else        OutTris.Append({ I0, I2, I1, I1, I2, I3 });
			}
		}
	}

	OutVerts.SetNumUninitialized(OutDirs.Num());
	ParallelFor(OutDirs.Num(), [&](int32 Idx) { OutVerts[Idx] = PositionFn(OutDirs[Idx]); });
}

UMaterialInterface* APlanetWorld::LoadMat(const TCHAR* Path, const TCHAR* Fallback) const
{
	if (UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, Path, nullptr, LOAD_NoWarn | LOAD_Quiet))
	{
		return M;
	}
	return LoadObject<UMaterialInterface>(nullptr, Fallback);
}

UMaterialInstanceDynamic* APlanetWorld::MakeLitMID(UMaterialInterface* Base, const FLinearColor& Color, float Roughness, float Metallic, const FLinearColor& Emissive)
{
	UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Base, this);
	MID->SetVectorParameterValue(TEXT("Color"), Color);
	MID->SetScalarParameterValue(TEXT("Roughness"), Roughness);
	MID->SetScalarParameterValue(TEXT("Metallic"), Metallic);
	MID->SetVectorParameterValue(TEXT("Emissive"), Emissive);
	return MID;
}

void APlanetWorld::BuildMeshLibrary()
{
	using B = FLowPolyMeshBuilder;
	UMaterialInterface* VertexMat = LoadMat(TEXT("/Game/Materials/M_Terrain.M_Terrain"), TEXT("/Engine/EngineDebugMaterials/VertexColorMaterial.VertexColorMaterial"));
	UMaterialInterface* GrassMat = LoadMat(TEXT("/Game/Materials/M_Grass.M_Grass"), TEXT("/Game/Materials/M_Terrain.M_Terrain"));
	UMaterialInterface* LitMat = LoadMat(TEXT("/Game/Materials/M_Lit.M_Lit"), TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	FRandomStream R(Seed + 11);

	// Shading: darker underneath, lighter on top, slight random variation per face
	auto Shade = [&R](const FLinearColor& Dark, const FLinearColor& Light)
	{
		return [&R, Dark, Light](const FVector& N)
		{
			const float T = FMath::Clamp(0.5f + 0.5f * N.Z + R.FRandRange(-0.12f, 0.12f), 0.f, 1.f);
			return B::VC(FMath::Lerp(Dark, Light, T) * R.FRandRange(0.92f, 1.08f));
		};
	};
	const FLinearColor Bark = SRGB(104, 74, 52);

	// Foliage: leaf cards with the painted sprig atlas
	UMaterialInterface* FoliageBase = LoadMat(TEXT("/Game/Materials/M_Foliage.M_Foliage"), TEXT("/Game/Materials/M_Terrain.M_Terrain"));
	FoliageMID = UMaterialInstanceDynamic::Create(FoliageBase, this);
	UMaterialInterface* GroundMat = LoadMat(TEXT("/Game/Materials/M_Ground.M_Ground"), TEXT("/Game/Materials/M_Terrain.M_Terrain"));
	if (UTexture2D* Atlas = PlanetTextures::FoliageAtlas()) FoliageMID->SetTextureParameterValue(TEXT("LeafTex"), Atlas);
	const TArray<UMaterialInterface*> TreeMats = { VertexMat, FoliageMID };
	using PlanetFlora::FTreeStyle;

	TreeMeshes.Reset();
	// 0: coast live oak: a short stout trunk, long low limbs, a broad dome of dark olive leaves
	{
		B M;
		FTreeStyle St;
		St.TrunkH = 175.f; St.TrunkR = 25.f; St.Limbs = 7; St.LimbLen = 205.f; St.LimbRise = 0.34f; St.LimbFrom = 0.42f;
		St.BarkDark = SRGB(48, 42, 36); St.BarkLight = SRGB(104, 94, 82);
		St.LeafDark = SRGB(40, 58, 28); St.LeafLight = SRGB(104, 122, 54); St.LeafAccent = SRGB(138, 140, 70); St.AccentChance = 0.07f;
		St.CellA = 0; St.CellB = 1; St.CardLen = 60.f; St.Cards = 42; St.ClusterR = FVector(112.f, 112.f, 62.f);
		PlanetFlora::Broadleaf(M, St, R);
		TreeMeshes.Add(M.Build(this, TEXT("SM_TreeOak"), TreeMats, false));
	}
	// 1: pine
	{
		B M;
		FTreeStyle St;
		St.TrunkR = 15.f;
		St.BarkDark = SRGB(52, 36, 28); St.BarkLight = SRGB(104, 72, 52);
		St.LeafDark = SRGB(26, 64, 46); St.LeafLight = SRGB(84, 140, 82);
		St.CellA = 2;
		PlanetFlora::Pine(M, St, R, 520.f, 185.f);
		TreeMeshes.Add(M.Build(this, TEXT("SM_TreePine"), TreeMats, false));
	}
	// 2: fan palm (by the beaches)
	{
		B M;
		FTreeStyle St;
		St.TrunkR = 19.f;
		St.BarkDark = SRGB(92, 76, 58); St.BarkLight = SRGB(150, 130, 104);
		St.LeafDark = SRGB(52, 96, 40); St.LeafLight = SRGB(132, 170, 70);
		St.CellA = 1; St.CellB = 1;
		PlanetFlora::Palm(M, St, R, 760.f, 230.f);
		TreeMeshes.Add(M.Build(this, TEXT("SM_TreePalm"), TreeMats, false));
	}
	// 3: eucalyptus: tall, pale peeling trunk, airy grey-green crown
	{
		B M;
		FTreeStyle St;
		St.TrunkH = 500.f; St.TrunkR = 18.f; St.Limbs = 6; St.LimbLen = 135.f; St.LimbRise = 0.95f; St.LimbFrom = 0.55f;
		St.BarkDark = SRGB(150, 138, 118); St.BarkLight = SRGB(222, 212, 192);
		St.LeafDark = SRGB(66, 88, 68); St.LeafLight = SRGB(146, 166, 124); St.LeafAccent = SRGB(176, 170, 120); St.AccentChance = 0.08f;
		St.CellA = 3; St.CellB = 1; St.CardLen = 62.f; St.Cards = 30; St.ClusterR = FVector(72.f, 72.f, 92.f);
		PlanetFlora::Broadleaf(M, St, R);
		TreeMeshes.Add(M.Build(this, TEXT("SM_TreeEucalyptus"), TreeMats, false));
	}
	// Bush
	{
		B M;
		FTreeStyle St;
		// chaparral: dusty olive scrub (sage, manzanita, chamise)
		St.BarkDark = SRGB(70, 40, 30); St.BarkLight = SRGB(128, 70, 50);
		St.LeafDark = SRGB(62, 76, 46); St.LeafLight = SRGB(132, 140, 86); St.LeafAccent = SRGB(170, 152, 96); St.AccentChance = 0.12f;
		St.CellA = 1; St.CellB = 3; St.CardLen = 44.f; St.Cards = 26; St.ClusterR = FVector(50.f, 50.f, 34.f);
		PlanetFlora::Bush(M, St, R);
		BushMesh = M.Build(this, TEXT("SM_Bush"), TreeMats, false);
	}
	// Wind data for M_Grass on every triangle from Start on: UV = (the blade's own phase 0..1, its height in metres)
	// (phases from their own stream, so the shapes of everything built after stay as they were)
	FRandomStream WindR(Seed + 977);
	auto StampWind = [&WindR](B& M, int32 Start, float HeightCm)
	{
		const float Phase = WindR.FRand();
		for (int32 t = Start; t < M.Tris.Num(); ++t)
		{
			for (FVector2f& U : M.Tris[t].UV) U = FVector2f(Phase, HeightCm / 100.f);
		}
	};
	// A thin grass blade curving over at the tip: four cross-sections, single-faced (M_Grass is two-sided).
	// Vertex alpha = height along the blade (drives the wind in M_Grass). Normals lean towards "up" so a
	// meadow shades as one soft surface instead of thousands of glittering facets.
	auto AddBlade = [&R, &StampWind](B& M, const FVector& P, float H, float W, float Lean,
		const FLinearColor& Base, const FLinearColor& MidC, const FLinearColor& TipC)
	{
		const int32 Start = M.Tris.Num();
		const float FaceAng = R.FRandRange(0.f, 2.f * PI);
		const FVector Side(FMath::Cos(FaceAng), FMath::Sin(FaceAng), 0.f);
		const FVector Fwd = FVector::CrossProduct(Side, FVector::UpVector) * (R.FRand() < 0.5f ? 1.f : -1.f);
		const FVector LeanDir = (Fwd + Side * R.FRandRange(-0.35f, 0.35f)).GetSafeNormal();
		const float Ts[4] = { 0.f, 0.38f, 0.72f, 1.f };
		const float Ws[4] = { 1.f, 0.82f, 0.5f, 0.f };
		FVector C[4];
		FLinearColor Col[4];
		for (int32 i = 0; i < 4; ++i)
		{
			const float T = Ts[i];
			C[i] = P + FVector(0, 0, H * (T - 0.12f * T * T * (Lean / FMath::Max(H, 1.f)))) + LeanDir * Lean * T * T;
			const FLinearColor Lin = T < 0.5f ? FMath::Lerp(Base, MidC, T * 2.f) : FMath::Lerp(MidC, TipC, (T - 0.5f) * 2.f);
			Col[i] = B::VC(Lin);
			Col[i].A = T;
		}
		const FVector Nh = (FVector::UpVector * 1.0f - LeanDir * 0.55f).GetSafeNormal();
		for (int32 i = 0; i < 3; ++i)
		{
			const FVector L0 = C[i] - Side * W * Ws[i], R0 = C[i] + Side * W * Ws[i];
			const FVector L1 = C[i + 1] - Side * W * Ws[i + 1], R1 = C[i + 1] + Side * W * Ws[i + 1];
			M.AddTriSmooth(L0, R0, R1, Col[i], Col[i], Col[i + 1], Nh);
			if (i < 2) M.AddTriSmooth(L0, R1, L1, Col[i], Col[i + 1], Col[i + 1], Nh);
		}
		StampWind(M, Start, H);
	};
	auto GrassTuft = [&](int32 Blades, float Spread, float MinH, float MaxH, float Bright, bool bGolden)
	{
		B M;
		for (int32 k = 0; k < Blades; ++k)
		{
			const float A = R.FRandRange(0.f, 2.f * PI);
			const float Rr = FMath::Sqrt(R.FRand()) * Spread;
			const FVector P(FMath::Cos(A) * Rr, FMath::Sin(A) * Rr, -4.f);
			// mostly fresh green, some drier straw-coloured blades, a few bluish ones
			const float Dry = FMath::Max(R.FRandRange(-1.6f, 1.f), 0.f);
			const float Cool = FMath::Max(R.FRandRange(-2.5f, 1.f), 0.f);
			FLinearColor BaseC = SRGB(26, 48, 22), MidC = SRGB(58, 104, 38), TipC = SRGB(104, 150, 60);
			MidC = FMath::Lerp(MidC, SRGB(112, 118, 52), Dry); TipC = FMath::Lerp(TipC, SRGB(164, 160, 86), Dry);
			MidC = FMath::Lerp(MidC, SRGB(48, 100, 62), Cool); TipC = FMath::Lerp(TipC, SRGB(92, 146, 92), Cool);
			if (bGolden)
			{
				// summer-dry wild oats: straw and gold, a few blades still a little green
				const float Green = FMath::Max(R.FRandRange(-2.f, 1.f), 0.f);
				BaseC = SRGB(92, 74, 40);
				MidC = FMath::Lerp(SRGB(178, 142, 72), SRGB(130, 132, 64), Green);
				TipC = FMath::Lerp(SRGB(230, 200, 128), SRGB(176, 172, 96), Green);
			}
			const float H = FMath::Lerp(MinH, MaxH, FMath::Pow(R.FRand(), 1.4f));
			AddBlade(M, P, H, R.FRandRange(1.1f, 2.1f), H * R.FRandRange(0.12f, 0.5f), BaseC, MidC * Bright, TipC * Bright);
		}
		return M;
	};
	GrassMesh = GrassTuft(30, 26.f, 22.f, 62.f, 1.f, false).Build(this, TEXT("SM_GrassTall"), GrassMat, false);
	GrassShortMesh = GrassTuft(34, 24.f, 8.f, 26.f, 1.05f, false).Build(this, TEXT("SM_GrassShort"), GrassMat, false);
	GrassDryMesh = GrassTuft(30, 26.f, 26.f, 70.f, 1.f, true).Build(this, TEXT("SM_GrassDryTall"), GrassMat, false);
	GrassDryShortMesh = GrassTuft(34, 24.f, 8.f, 28.f, 1.f, true).Build(this, TEXT("SM_GrassDryShort"), GrassMat, false);

	// Cartoon grass, the way painted backgrounds and cel-shaded games draw it: a tuft is a handful of broad
	// leaves, each a smooth pointed sweep, all in nearly the same clean green that runs from the colour of the
	// ground at the root (so a meadow grows out of the terrain instead of sitting on it) to a bright
	// yellow-green tip. No straw, no dark slivers: the variety is in the silhouettes.
	auto AddLeaf = [&R, &StampWind](B& M, const FVector& P, float H, float W, float Lean, const FLinearColor& Root, const FLinearColor& MidC, const FLinearColor& TipC)
	{
		const int32 Start = M.Tris.Num();
		const float FaceAng = R.FRandRange(0.f, 2.f * PI);
		const FVector Side(FMath::Cos(FaceAng), FMath::Sin(FaceAng), 0.f);
		const FVector LeanDir = (FVector::CrossProduct(Side, FVector::UpVector) * (R.FRand() < 0.5f ? 1.f : -1.f) + Side * R.FRandRange(-0.3f, 0.3f)).GetSafeNormal();
		const int32 N = 6;
		const float Ts[N] = { 0.f, 0.22f, 0.46f, 0.68f, 0.86f, 1.f };
		const float Ws[N] = { 0.62f, 0.95f, 1.f, 0.78f, 0.42f, 0.f };   // narrow at the root, widest a third of the way up, then a point
		FVector C[N];
		FLinearColor Col[N];
		for (int32 i = 0; i < N; ++i)
		{
			const float T = Ts[i];
			C[i] = P + FVector(0, 0, H * (T - 0.16f * T * T * (Lean / FMath::Max(H, 1.f)))) + LeanDir * Lean * T * T;
			const FLinearColor Lin = T < 0.45f ? FMath::Lerp(Root, MidC, T / 0.45f) : FMath::Lerp(MidC, TipC, (T - 0.45f) / 0.55f);
			Col[i] = B::VC(Lin);
			Col[i].A = T;
		}
		for (int32 i = 0; i + 1 < N; ++i)
		{
			const FVector L0 = C[i] - Side * W * Ws[i], R0 = C[i] + Side * W * Ws[i];
			const FVector L1 = C[i + 1] - Side * W * Ws[i + 1], R1 = C[i + 1] + Side * W * Ws[i + 1];
			M.AddTriSmooth(L0, R0, R1, Col[i], Col[i], Col[i + 1], FVector::UpVector);
			if (i + 2 < N) M.AddTriSmooth(L0, R1, L1, Col[i], Col[i + 1], Col[i + 1], FVector::UpVector);
		}
		StampWind(M, Start, H);
	};
	auto ToonTuft = [&](int32 Leaves, float Spread, float MinH, float MaxH, bool bGolden)
	{
		B M;
		for (int32 k = 0; k < Leaves; ++k)
		{
			const float A = R.FRandRange(0.f, 2.f * PI);
			const float Rr = FMath::Sqrt(R.FRand()) * Spread;
			const FVector P(FMath::Cos(A) * Rr, FMath::Sin(A) * Rr, -3.f);
			const float Warm = R.FRandRange(0.f, 1.f);   // a little towards yellow or towards blue-green, never far
			const FLinearColor RootC = bGolden ? SRGB(172, 138, 76) : SRGB(54, 104, 40);
			const FLinearColor MidC = bGolden ? FMath::Lerp(SRGB(204, 166, 92), SRGB(212, 176, 100), Warm) : FMath::Lerp(SRGB(70, 140, 52), SRGB(84, 148, 48), Warm);
			const FLinearColor TipC = bGolden ? FMath::Lerp(SRGB(232, 206, 136), SRGB(240, 220, 156), Warm) : FMath::Lerp(SRGB(108, 178, 74), SRGB(142, 192, 74), Warm);
			const float H = FMath::Lerp(MinH, MaxH, FMath::Pow(R.FRand(), 1.2f));
			AddLeaf(M, P, H, R.FRandRange(1.9f, 3.2f) * FMath::Lerp(0.8f, 1.15f, H / MaxH), H * R.FRandRange(0.25f, 0.75f), RootC, MidC, TipC);
		}
		return M;
	};
	GrassToonMesh = ToonTuft(17, 24.f, 16.f, 38.f, false).Build(this, TEXT("SM_GrassToonTall"), GrassMat, false);
	GrassToonShortMesh = ToonTuft(19, 24.f, 7.f, 18.f, false).Build(this, TEXT("SM_GrassToonShort"), GrassMat, false);
	GrassToonDryMesh = ToonTuft(17, 24.f, 18.f, 42.f, true).Build(this, TEXT("SM_GrassToonDryTall"), GrassMat, false);
	GrassToonDryShortMesh = ToonTuft(19, 24.f, 7.f, 20.f, true).Build(this, TEXT("SM_GrassToonDryShort"), GrassMat, false);

	// Flower clusters: stems + small low-poly blossoms (orange poppies, yellow goldfields, blue lupines)
	FlowerMeshes.Reset();
	const FLinearColor Petals[3][2] = {
		{ SRGB(255, 124, 14),  SRGB(255, 200, 60) },   // California poppy: orange
		{ SRGB(255, 212, 40),  SRGB(240, 150, 30) },   // goldfields: yellow
		{ SRGB(112, 104, 232), SRGB(236, 236, 255) },  // lupine: blue-violet
	};
	for (int32 Kind = 0; Kind < 3; ++Kind)
	{
		B M;
		const int32 Count = R.RandRange(4, 7);
		for (int32 k = 0; k < Count; ++k)
		{
			const float A = R.FRandRange(0.f, 2.f * PI);
			const float Rr = FMath::Sqrt(R.FRand()) * 22.f;
			const FVector P(FMath::Cos(A) * Rr, FMath::Sin(A) * Rr, -3.f);
			const float H = R.FRandRange(18.f, 34.f);
			const int32 FlowerStart = M.Tris.Num();
			AddBlade(M, P, H, 1.2f, 3.f, SRGB(50, 96, 36), SRGB(80, 140, 50), SRGB(90, 150, 56));
			AddBlade(M, P + FVector(2, 1, 0), H * 0.5f, 3.5f, 6.f, SRGB(50, 96, 36), SRGB(96, 160, 58), SRGB(130, 190, 80)); // leaf
			const FVector Head = P + FVector(0, 0, H);
			const float Size = R.FRandRange(4.f, 6.5f);
			FLinearColor PetalC = B::VC(Petals[Kind][0] * R.FRandRange(0.92f, 1.05f)); PetalC.A = 1.f;
			FLinearColor HeartC = B::VC(Petals[Kind][1]); HeartC.A = 1.f;
			// 5 petals as flat triangles around the head, double-faced, upward normal
			for (int32 p = 0; p < 5; ++p)
			{
				const float Pa = 2.f * PI * p / 5.f + A;
				const FVector Dir(FMath::Cos(Pa), FMath::Sin(Pa), 0.25f);
				const FVector Side(-FMath::Sin(Pa), FMath::Cos(Pa), 0.f);
				const FVector Pt = Head + Dir * Size * 1.6f;
				for (const FVector& Nf : { FVector::UpVector, -FVector::UpVector })
				{
					M.AddTriSmooth(Head - Side * Size * 0.5f, Head + Side * Size * 0.5f, Pt, PetalC, PetalC, PetalC, Nf);
					for (int32 v = 0; v < 3; ++v) M.Tris.Last().N[v] = FVector3f(FVector::UpVector);
				}
			}
			M.AddBlob(Head + FVector(0, 0, 1.f), FVector(Size * 0.45f), 0, 0.f, R, [HeartC](const FVector&) { return HeartC; });
			StampWind(M, FlowerStart, H);   // the head nods with its stem
		}
		FlowerMeshes.Add(M.Build(this, *FString::Printf(TEXT("SM_Flowers%d"), Kind), GrassMat, false));
	}

	// 4: blue oak: smaller, rounder, blue-grey leaves (the foothill oak of the golden hills)
	{
		B M;
		FTreeStyle St;
		St.TrunkH = 200.f; St.TrunkR = 18.f; St.Limbs = 6; St.LimbLen = 140.f; St.LimbRise = 0.55f; St.LimbFrom = 0.48f;
		St.BarkDark = SRGB(96, 92, 86); St.BarkLight = SRGB(170, 164, 150);
		St.LeafDark = SRGB(64, 88, 76); St.LeafLight = SRGB(140, 160, 128); St.LeafAccent = SRGB(168, 170, 120); St.AccentChance = 0.06f;
		St.CellA = 0; St.CellB = 3; St.CardLen = 56.f; St.Cards = 34; St.ClusterR = FVector(82.f, 82.f, 64.f);
		PlanetFlora::Broadleaf(M, St, R);
		TreeMeshes.Add(M.Build(this, TEXT("SM_TreeBlueOak"), TreeMats, false));
	}

	// Pebble
	{
		B M;
		const FVector Off = PlanetNoise::OffsetForSeed(Seed + 203);
		PlanetFlora::Rock(M, FVector(0, 0, 3), FVector(11, 9, 6.5f), 6, 9, [&](const FVector& D) { return PlanetNoise::Fbm(D * 1.4f + Off, 2) * 0.35f; },
			SRGB(92, 88, 84), SRGB(182, 176, 166), SRGB(120, 124, 96), 0.f);
		PebbleMesh = M.Build(this, TEXT("SM_Pebble"), GroundMat, false);
	}

	// Cloud: a cumulus heap of smooth puffs, flat and grey underneath, bright on top
	{
		B M;
		auto CloudShade = [](const FVector& N)
		{
			const float T = FMath::Clamp(0.5f + 0.6f * N.Z, 0.f, 1.f);
			return B::VC(FMath::Lerp(SRGB(170, 180, 198), SRGB(255, 255, 255), T * T));
		};
		struct FP { FVector C, Rad; };
		TArray<FP> Puffs = {
			{ FVector(0, 0, 0), FVector(420, 320, 150) }, { FVector(330, 60, -20), FVector(290, 230, 120) }, { FVector(-330, -40, -15), FVector(310, 240, 125) },
			{ FVector(90, -170, 60), FVector(250, 210, 150) }, { FVector(-130, 150, 50), FVector(230, 190, 135) } };
		// cauliflower bumps over the top
		for (int32 k = 0; k < 16; ++k)
		{
			const float A = R.FRandRange(0.f, 2.f * PI), Rr = FMath::Sqrt(R.FRand());
			const float S = R.FRandRange(90.f, 170.f);
			Puffs.Add({ FVector(FMath::Cos(A) * Rr * 480.f, FMath::Sin(A) * Rr * 300.f, 70.f + (1.f - Rr) * 110.f + R.FRandRange(-20.f, 30.f)), FVector(S * 1.15f, S, S * 0.85f) });
		}
		for (const FP& Pf : Puffs) PlanetFlora::Puff(M, Pf.C, Pf.Rad, 10, 16, CloudShade);
		CloudMesh = M.Build(this, TEXT("SM_Cloud"), VertexMat, false);
	}

	for (int32 i = 0; i < TreeISMs.Num(); ++i) TreeISMs[i]->SetStaticMesh(TreeMeshes[i]);
	Bushes->SetStaticMesh(BushMesh);
	const bool bToonGrass = bToonStyle && GrassToonMesh;
	Grass->SetStaticMesh(bToonGrass ? GrassToonMesh : GrassMesh);
	GrassShort->SetStaticMesh(bToonGrass ? GrassToonShortMesh : GrassShortMesh);
	GrassDry->SetStaticMesh(bToonGrass ? GrassToonDryMesh : GrassDryMesh);
	GrassDryShort->SetStaticMesh(bToonGrass ? GrassToonDryShortMesh : GrassDryShortMesh);
	for (int32 i = 0; i < Flowers.Num(); ++i) Flowers[i]->SetStaticMesh(FlowerMeshes[i]);
	Pebbles->SetStaticMesh(PebbleMesh);
	Clouds->SetStaticMesh(CloudMesh);
	// Clouds glow softly so their undersides read as white, not dark rocks
	CloudMID = MakeLitMID(LitMat, FLinearColor(0.9f, 0.92f, 0.95f), 0.95f, 0.f, FLinearColor(0.55f, 0.58f, 0.66f));
	Clouds->SetMaterial(0, CloudMID);

}

void APlanetWorld::BuildTerrain()
{
	TArray<FVector> Verts, Dirs;
	TArray<int32> Tris;
	BuildCubeSphere(Resolution, [this](const FVector& D) { return D * (Radius + HeightAt(D)); }, Verts, Tris, Dirs);

	TArray<FVector> Normals;
	TArray<FLinearColor> Colors;
	Normals.SetNumUninitialized(Verts.Num());
	Colors.SetNumUninitialized(Verts.Num());

	const float Eps = 0.5f / Resolution;
	ParallelFor(Verts.Num(), [&](int32 Idx)
	{
		const FVector D = Dirs[Idx];
		FVector T1, T2;
		PlanetNoise::TangentBasis(D, T1, T2);
		const FVector D1 = (D + T1 * Eps).GetSafeNormal();
		const FVector D2 = (D + T2 * Eps).GetSafeNormal();
		const FVector P0 = Verts[Idx];
		const FVector P1 = D1 * (Radius + HeightAt(D1));
		const FVector P2 = D2 * (Radius + HeightAt(D2));
		FVector Nrm = FVector::CrossProduct(P1 - P0, P2 - P0).GetSafeNormal();
		if (FVector::DotProduct(Nrm, D) < 0.f) Nrm = -Nrm;
		Normals[Idx] = Nrm;

		const float H = (P0.Size() - Radius);
		const float Slope = 1.f - FVector::DotProduct(Nrm, D);
		Colors[Idx] = ColorAt(D, H, Slope);
	});

	TerrainMesh->bUseAsyncCooking = !(GetWorld() && GetWorld()->IsGameWorld());
	TerrainMesh->ClearAllMeshSections();
	TerrainMesh->CreateMeshSection_LinearColor(0, Verts, Tris, Normals, TArray<FVector2D>(), Colors, TArray<FProcMeshTangent>(), true);
	TerrainMesh->SetMaterial(0, LoadMat(TEXT("/Game/Materials/M_Ground.M_Ground"), TEXT("/Game/Materials/M_Terrain.M_Terrain")));
}

void APlanetWorld::BuildOcean()
{
	TArray<FVector> Verts, Dirs;
	TArray<int32> Tris;
	// Match the terrain resolution closely enough to render the narrow channels between seas.
	BuildCubeSphere(192, [this](const FVector& D) { return D * Radius; }, Verts, Tris, Dirs);

	// Vertex colour carries the seabed under each water vertex so the material can tell a shoreline
	// from a swimmer: R = shore mask (foam allowed), G = 0 shallow -> 1 deep (colour and clarity).
	TArray<FLinearColor> Colors;
	Colors.SetNumUninitialized(Dirs.Num());
	ParallelFor(Dirs.Num(), [&](int32 i)
	{
		const float Depth = -HeightAt(Dirs[i]);  // cm of water above the seabed
		const float Shore = 1.f - FMath::SmoothStep(30.f, 110.f, Depth);
		const float Deep = FMath::SmoothStep(20.f, 400.f, Depth);
		Colors[i] = FLinearColor(Shore, Deep, 0.f, 1.f);
	});

	OceanMesh->ClearAllMeshSections();
	OceanMesh->CreateMeshSection_LinearColor(0, Verts, Tris, Dirs, TArray<FVector2D>(), Colors, TArray<FProcMeshTangent>(), false);

	UMaterialInterface* Base = LoadMat(TEXT("/Game/Materials/M_Water.M_Water"), TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Base, this);
	OceanMesh->SetMaterial(0, MID);
}

void APlanetWorld::BuildGasGiant()
{
	const float GiantRadius = 900000.f;  // 9 km
	using namespace PlanetNoise;

	TArray<FVector> Verts, Dirs;
	TArray<int32> Tris;
	BuildCubeSphere(48, [GiantRadius](const FVector& D) { return D * GiantRadius; }, Verts, Tris, Dirs);

	const FLinearColor Bands[] = { SRGB(214, 176, 128), SRGB(176, 112, 74), SRGB(236, 214, 178), SRGB(150, 92, 64), SRGB(200, 150, 110) };
	TArray<FLinearColor> Colors;
	Colors.SetNum(Dirs.Num());
	for (int32 i = 0; i < Dirs.Num(); ++i)
	{
		const FVector D = Dirs[i];
		const float Warp = Fbm(D * 3.f + FVector(11.f), 3) * 0.35f;
		const float T = (D.Z + Warp) * 4.5f + 10.f;
		const int32 B0 = FMath::FloorToInt(T);
		const float Fr = FMath::SmoothStep(0.f, 1.f, T - B0);
		Colors[i] = FMath::Lerp(Bands[B0 % 5], Bands[(B0 + 1) % 5], Fr);
	}

	GasGiantMesh->ClearAllMeshSections();
	GasGiantMesh->CreateMeshSection_LinearColor(0, Verts, Tris, Dirs, TArray<FVector2D>(), Colors, TArray<FProcMeshTangent>(), false);
	GasGiantMesh->SetMaterial(0, LoadMat(TEXT("/Game/Materials/M_Terrain.M_Terrain"), TEXT("/Engine/EngineDebugMaterials/VertexColorMaterial.VertexColorMaterial")));
	GasGiantMesh->SetRelativeLocation(FVector(0.55f, -0.75f, 0.38f).GetSafeNormal() * 6500000.f);
	GasGiantMesh->SetRelativeRotation(FRotator(18.f, 0.f, 12.f));
}

void APlanetWorld::PlaceOnSurface(UInstancedStaticMeshComponent* ISM, const FVector& Dir, float Yaw, const FVector& Scale, float Sink, const FVector& Tilt)
{
	const FVector D = Dir.GetSafeNormal();
	const FVector P = D * (Radius + HeightAt(D));
	const FBoxSphereBounds B = ISM->GetStaticMesh() ? ISM->GetStaticMesh()->GetBounds() : FBoxSphereBounds(FVector::ZeroVector, FVector(50.f), 50.f);
	const float Bottom = B.Origin.Z - B.BoxExtent.Z;

	const FQuat Align = FRotationMatrix::MakeFromZ(D).ToQuat();
	const FQuat Rot = Align * FQuat(FRotator(Tilt.X, Yaw, Tilt.Z));
	const FVector Loc = P + Rot.GetUpVector() * (-Bottom * Scale.Z) - D * Sink;
	ISM->AddInstance(FTransform(Rot, Loc, Scale), false);
}

void APlanetWorld::ScatterProps()
{
	using namespace PlanetNoise;
	for (UInstancedStaticMeshComponent* ISM : TreeISMs) ISM->ClearInstances();
	for (UInstancedStaticMeshComponent* ISM : { TreeCollision.Get(), Bushes.Get() }) ISM->ClearInstances();

	FRandomStream R(Seed + 5);
	const FVector SpawnDir = FindSpawnDirection();
	FindDockSite();
	auto Meters = [this](float M) { return M * 100.f / Radius; };              // meters -> radians on the surface
	const float ClearCos = FMath::Cos(Meters(8.f));                            // clearing around the spawn point
	auto Forest = [this](const FVector& D) { return Fbm(D * 4.f + OffsetForSeed(Seed + 31), 3); };

	// Trees
	for (int32 Attempt = 0, Placed = 0; Attempt < TreeCount * 10 && Placed < TreeCount; ++Attempt)
	{
		const FVector D = R.GetUnitVector();
		if (FVector::DotProduct(D, SpawnDir) > ClearCos) continue;
		if (IsNearHome(D, 19.5f) || IsOnHomePath(D, 3.5f) || IsNearDock(D, 4.f)) continue;
		const float N = NormH(HeightAt(D));
		if (N < 200.f || N > 1900.f) continue;
		// oak savanna: groves here and there, single trees across open golden grass
		if (R.FRand() > FMath::Clamp(Forest(D) * 2.2f + 0.3f, 0.1f, 0.85f)) continue;
		if (SlopeAt(D) > 0.45f) continue;

		// palms along the low ground by the beaches, pines up on the hills, oaks and eucalyptus everywhere else
		const float Coast = 1.f - FMath::SmoothStep(220.f, 560.f, N);
		const float PineBias = FMath::Clamp((N - 900.f) / 700.f, 0.f, 1.f);
		const float Pick = R.FRand();
		int32 Type;
		if (Pick < Coast * 0.6f) Type = 2;                                  // fan palm
		else if (Pick < Coast * 0.6f + PineBias * 0.45f) Type = 1;          // pine
		else
		{
			const float Rest = R.FRand();
			Type = Rest < 0.55f ? 0 : Rest < 0.8f ? 4 : 3;                  // coast live oak, blue oak, eucalyptus
		}

		const float S = R.FRandRange(0.75f, 1.3f);
		const float Yaw = R.FRandRange(0.f, 360.f);
		const FVector Lean(R.FRandRange(-4.f, 4.f), 0.f, R.FRandRange(-4.f, 4.f));
		PlaceOnSurface(TreeISMs[Type], D, Yaw, FVector(S), 15.f, Lean);
		PlaceOnSurface(TreeCollision, D, Yaw, FVector(0.45f * S, 0.45f * S, 2.6f * S), 15.f, Lean);
		++Placed;
	}

	// Bushes (also like forest edges)
	for (int32 Attempt = 0, Placed = 0; Attempt < BushCount * 8 && Placed < BushCount; ++Attempt)
	{
		const FVector D = R.GetUnitVector();
		if (FVector::DotProduct(D, SpawnDir) > FMath::Cos(Meters(2.f))) continue;
		if (IsNearHome(D, 18.f) || IsOnHomePath(D, 2.f) || IsNearDock(D, 3.f)) continue;
		const float N = NormH(HeightAt(D));
		if (N < 160.f || N > 1700.f) continue;
		if (R.FRand() > FMath::Clamp(Forest(D) * 2.f + 0.6f, 0.15f, 1.f)) continue;
		if (SlopeAt(D) > 0.5f) continue;
		const float S = R.FRandRange(0.6f, 1.4f);
		PlaceOnSurface(Bushes, D, R.FRandRange(0.f, 360.f), FVector(S, S, S * R.FRandRange(0.8f, 1.2f)), 12.f);
		++Placed;
	}

	// Pebbles: little stones on beaches and meadows
	Pebbles->ClearInstances();
	for (int32 i = 0, Done = 0; i < PebbleCount * 3 && Done < PebbleCount; ++i)
	{
		const FVector D = R.GetUnitVector();
		if (IsNearHome(D, 18.f) || IsNearDock(D, 2.f)) continue;
		const float N = NormH(HeightAt(D));
		if (N < -80.f || N > 2200.f) continue;
		const float S = FMath::Pow(R.FRand(), 2.f) * 2.2f + 0.5f;
		PlaceOnSurface(Pebbles, D, R.FRandRange(0.f, 360.f), FVector(S, S * R.FRandRange(0.7f, 1.2f), S * R.FRandRange(0.6f, 1.f)), S * 3.f,
			FVector(R.FRandRange(-20.f, 20.f), 0.f, R.FRandRange(-20.f, 20.f)));
		++Done;
	}
}

// BuildStars() lives in PlanetSpaceSky.cpp

// ==========================================================================================
// Grass around the player
// ==========================================================================================

void APlanetWorld::UpdateGrass(bool bForce)
{
	if (!Grass || !GrassMesh) return;

	FVector Focus;
	const UWorld* World = GetWorld();
	if (World && World->IsGameWorld())
	{
		const APawn* Pawn = UGameplayStatics::GetPlayerPawn(this, 0);
		if (!Pawn) return;
		Focus = Pawn->GetActorLocation() - GetActorLocation();
	}
	else
	{
		Focus = FindSpawnDirection() * Radius; // editor preview: grass around the spawn point
	}

	const FVector PD = Focus.GetSafeNormal();
	const float Altitude = Focus.Size() - (Radius + HeightAt(PD));
	if (Altitude > 5000.f)
	{
		if (Grass->GetInstanceCount() > 0)
		{
			Grass->ClearInstances();
			GrassShort->ClearInstances();
			GrassDry->ClearInstances();
			GrassDryShort->ClearInstances();
			for (UHierarchicalInstancedStaticMeshComponent* F : Flowers) F->ClearInstances();
		}
		LastGrassCenter = FVector(BIG_NUMBER);
		return;
	}
	if (!bForce && FVector::Dist(PD * Radius, LastGrassCenter) < 350.f) return;
	LastGrassCenter = PD * Radius;

	// Candidate points on a fixed lattice in cube-face (gnomonic) coordinates, so tufts don't swim.
	const float Step = GrassSpacing / Radius;
	const float AngR = GrassRadius / Radius;
	struct FCand { FVector Dir; uint32 Hash; };
	TArray<FCand> Cands;
	for (int32 F = 0; F < 6; ++F)
	{
		FVector N, U, V;
		PlanetNoise::FaceBasis(F, N, U, V);
		const float Dn = FVector::DotProduct(PD, N);
		if (Dn < 0.3f) continue;
		const float A = FVector::DotProduct(PD, U) / Dn;
		const float Bc = FVector::DotProduct(PD, V) / Dn;
		const float Span = AngR * (1.f + A * A + Bc * Bc) * 1.3f;
		const int32 I0 = FMath::FloorToInt((A - Span) / Step), I1 = FMath::CeilToInt((A + Span) / Step);
		const int32 J0 = FMath::FloorToInt((Bc - Span) / Step), J1 = FMath::CeilToInt((Bc + Span) / Step);
		for (int32 j = J0; j <= J1; ++j)
		{
			for (int32 i = I0; i <= I1; ++i)
			{
				const uint32 H = HashCombine(HashCombine(GetTypeHash(i), GetTypeHash(j)), GetTypeHash(F * 7919 + Seed));
				FRandomStream Rng(int32(H & 0x7fffffff));
				const float a = (i + Rng.FRand()) * Step;
				const float b = (j + Rng.FRand()) * Step;
				if (FMath::Abs(a) > 1.f || FMath::Abs(b) > 1.f) continue;   // belongs to a neighbouring face
				const FVector Dir = (N + U * a + V * b).GetSafeNormal();
				if (FVector::DotProduct(Dir, PD) < FMath::Cos(AngR)) continue;
				Cands.Add({ Dir, H });
			}
		}
	}

	TArray<FTransform> Out;
	Out.SetNum(Cands.Num());
	TArray<uint8> Keep; // 0 = none, 1 = tall grass, 2 = short grass, 3..5 = flowers, 6 / 7 = tall / short golden grass
	Keep.SetNumZeroed(Cands.Num());
	ParallelFor(Cands.Num(), [&](int32 Idx)
	{
		const FCand& C = Cands[Idx];
		FRandomStream Rng(int32((C.Hash * 2654435761u) & 0x7fffffff));
		const float H = HeightAt(C.Dir);
		const float Pre = NormH(H);
		if (Pre < 170.f || Pre > 1700.f) return;
		if (IsHomeGround(C.Dir) || IsNearDock(C.Dir, 0.2f)) return;
		const float Density = GrassDensityAt(C.Dir, H, SlopeAt(C.Dir));
		// Short grass fills sparser ground; tall grass where it's lush; flowers in meadow patches
		const float Roll = Rng.FRand();
		if (Roll > FMath::Min(1.f, Density * 1.25f + 0.08f)) return;
		const float Meadow = PlanetNoise::Fbm(C.Dir * 30.f + PlanetNoise::OffsetForSeed(Seed + 77), 2);
		uint8 Type = (Roll < Density * 0.7f) ? 1 : 2;
		const float Dry = DrynessAt(C.Dir, H);
		if (Rng.FRand() < Dry) Type += 5;
		if (Rng.FRand() < FMath::Clamp(Meadow * 1.6f + 0.06f, 0.f, 0.35f) * FMath::Lerp(1.f, 0.45f, Dry))
		{
			const float FlowerPick = PlanetNoise::Fbm(C.Dir * 9.f + FVector(13.f), 1);
			Type = 3 + FMath::Clamp(FMath::FloorToInt((FlowerPick + 0.5f) * 3.f), 0, 2);
		}

		const float DistCm = FMath::Acos(FMath::Clamp(FVector::DotProduct(C.Dir, PD), -1.f, 1.f)) * Radius;
		const float Fade = 1.f - FMath::SmoothStep(GrassRadius * 0.7f, GrassRadius, DistCm);
		const float S = Rng.FRandRange(0.7f, 1.35f) * FMath::Max(Fade, 0.05f) * (0.75f + Density * 0.35f);
		const FQuat Rot = FRotationMatrix::MakeFromZ(C.Dir).ToQuat() * FQuat(FVector::UpVector, Rng.FRandRange(0.f, 2.f * PI));
		Out[Idx] = FTransform(Rot, C.Dir * (Radius + H), FVector(S, S, S * Rng.FRandRange(0.85f, 1.2f)));
		Keep[Idx] = Type;
	});

	TArray<FTransform> PerType[7];
	for (int32 i = 0; i < Out.Num(); ++i) if (Keep[i]) PerType[Keep[i] - 1].Add(Out[i]);

	UHierarchicalInstancedStaticMeshComponent* Targets[7] = { Grass, GrassShort, Flowers[0], Flowers[1], Flowers[2], GrassDry, GrassDryShort };
	for (int32 t = 0; t < 7; ++t)
	{
		Targets[t]->ClearInstances();
		Targets[t]->AddInstances(PerType[t], false, false, false);
	}
}

void APlanetWorld::BuildClouds()
{
	Clouds->ClearInstances();
	FRandomStream R(Seed + 41);
	for (int32 i = 0; i < CloudCount; ++i)
	{
		const FVector D = R.GetUnitVector();
		const float Alt = Radius + R.FRandRange(3200.f, 5200.f);
		const FQuat Rot = FRotationMatrix::MakeFromZ(D).ToQuat() * FQuat(FVector::UpVector, R.FRandRange(0.f, 2.f * PI));
		const float S = R.FRandRange(1.0f, 2.2f);
		Clouds->AddInstance(FTransform(Rot, D * Alt, FVector(S, S * R.FRandRange(0.8f, 1.2f), S * R.FRandRange(0.7f, 1.1f))), false);
	}
}

void APlanetWorld::UpdateExposure()
{
	// Pin exposure to the sun rather than to whatever fills the frame: a free auto exposure brightens
	// a view full of dark sea until the water turns pale turquoise. A little range is left for interiors.
	if (!PostProcess || !Sun) return;
	FVector Up = FindSpawnDirection();
	const APlanetWorld* Under = ViewerPlanet();   // two planets: the one you are on
	if (const APawn* Pawn = UGameplayStatics::GetPlayerPawn(this, 0))
	{
		Up = (Pawn->GetActorLocation() - Under->GetActorLocation()).GetSafeNormal();
	}
	const float Day = FMath::SmoothStep(-0.15f, 0.25f, (float)FVector::DotProduct(Up, -Sun->GetForwardVector()));
	DayFactor = Day;
	if (CloudMID)
	{
		// the clouds' soft self-glow stands in for sky bounce; at night it would make them shine
		CloudMID->SetVectorParameterValue(TEXT("Emissive"), FLinearColor(0.55f, 0.58f, 0.66f) * FMath::Lerp(0.02f, 1.f, Day));
	}
	if (FoliageMID)
	{
		// same idea for leaves: fills the shadows the leaf cards cast on each other
		FoliageMID->SetScalarParameterValue(TEXT("Ambient"), 0.28f * Day);
	}
	// The sky light captures the sky from where it stands. Left at the planet's centre it sees only the inside
	// of the ground (black), so it follows the player and looks at the sky they are under.
	if (SkyLight)
	{
		const APawn* Viewer = UGameplayStatics::GetPlayerPawn(this, 0);
		const FVector Want = Viewer ? Viewer->GetActorLocation() + Up * 300.f : GetActorLocation() + Up * (Radius + 600.f);
		if (FVector::DistSquared(SkyLight->GetComponentLocation(), Want) > FMath::Square(150.f)) SkyLight->SetWorldLocation(Want);
		PlanetMobileSky::Update(SkyLight, Up);   // phones: a painted sky instead (PlanetMobileSky.h)
	}
	ApplyStyleLight(Day);
	UpdateMoonLight(Day);
	FPostProcessSettings& S = PostProcess->Settings;
	S.AutoExposureMinBrightness = FMath::Lerp(0.f, 0.8f, Day);
	S.AutoExposureMaxBrightness = FMath::Lerp(1.f, 1.7f, Day);
}

void APlanetWorld::UpdateMoonLight(float Day)
{
	const UWorld* World = GetWorld();
	if (!World || bSatellite || !Sun || !FillLight) return;
	const bool bMobile = World->GetFeatureLevel() < ERHIFeatureLevel::SM5;
	const bool bNight = bMoonNight ? Day < 0.2f : Day < 0.1f;
	if (bNight != bMoonNight)
	{
		// Moon shadows only at night (by day the fill is faint and shines through the ground from below).
		// One change a frame: on phones a light that re-registers also gives up its place (see below).
		bMoonNight = bNight;
		FillLight->SetCastShadows(bNight);
		return;
	}
	if (bMobile) UpdateMobileLight(Day);
}

void APlanetWorld::UpdateMobileLight(float Day)
{
	// The mobile renderer shades with a single directional light: the first one registered, which is the sun. With
	// the sun below the horizon that left people, clouds and trees with no light at all (black cut-outs against the
	// sky) while the desktop has the night fill on top. A light that leaves the scene hands its place to the other one,
	// so re-registering the sun at dusk gives the fill the place for the night (the sun stays for the sky), and
	// re-registering the fill at dawn gives it back.
	const UWorld* World = GetWorld();
	if (!World || bSatellite || !Sun || !FillLight || World->GetFeatureLevel() >= ERHIFeatureLevel::SM5) return;
	if (!bMobileFillLight && Day < 0.1f)
	{
		bMobileFillLight = true;
		Sun->MarkRenderStateDirty();
	}
	else if (bMobileFillLight && Day > 0.2f)
	{
		bMobileFillLight = false;
		FillLight->MarkRenderStateDirty();
	}
}

// ---------- Look ----------

void APlanetWorld::SetupStyle()
{
	if (!bStyleLoaded)
	{
		bStyleLoaded = true;
		FString Saved;
		if (PlanetUser::GetSetting(TEXT("TinyPlanet.Look"), TEXT("Style"), Saved))
		{
			bToonStyle = !Saved.Equals(TEXT("Real"), ESearchCase::IgnoreCase);
		}
	}
	if (!ToonMID)
	{
		if (UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Toon.M_Toon"), nullptr, LOAD_NoWarn | LOAD_Quiet))
		{
			ToonMID = UMaterialInstanceDynamic::Create(M, this);
		}
	}
	if (!StyleParams)
	{
		StyleParams = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Materials/MPC_Style.MPC_Style"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	}
	ApplyStyle();
}

void APlanetWorld::ApplyStyle()
{
	if (!PostProcess) return;
	FPostProcessSettings& S = PostProcess->Settings;
	const bool bToon = bToonStyle && ToonMID;
	if (ToonMID)
	{
		if (S.WeightedBlendables.Array.Num() == 0) S.WeightedBlendables.Array.Add(FWeightedBlendable(0.f, ToonMID));
		S.WeightedBlendables.Array[0].Object = ToonMID;
		S.WeightedBlendables.Array[0].Weight = bToon ? 1.f : 0.f;
	}
	// Grass: broad cartoon leaves or thin realistic blades. The tufts are instanced around the player, so they
	// are cleared and laid out again with the other mesh.
	if (Grass && GrassShort && GrassMesh && GrassToonMesh)
	{
		UStaticMesh* Tall = bToon ? GrassToonMesh : GrassMesh;
		if (Grass->GetStaticMesh() != Tall)
		{
			Grass->ClearInstances();
			GrassShort->ClearInstances();
			GrassDry->ClearInstances();
			GrassDryShort->ClearInstances();
			Grass->SetStaticMesh(Tall);
			GrassShort->SetStaticMesh(bToon ? GrassToonShortMesh : GrassShortMesh);
			GrassDry->SetStaticMesh(bToon ? GrassToonDryMesh : GrassDryMesh);
			GrassDryShort->SetStaticMesh(bToon ? GrassToonDryShortMesh : GrassDryShortMesh);
			LastGrassCenter = FVector(BIG_NUMBER);
			UpdateGrass(true);
		}
	}
	// The materials read the same switch (grainy normals and pores are dropped in the cartoon look)
	if (StyleParams && GetWorld())
	{
		UKismetMaterialLibrary::SetScalarParameterValue(this, StyleParams, TEXT("Toon"), bToon ? 1.f : 0.f);
	}
	// Grading: the cartoon look is cleaner and more colourful (little contact shadow, soft glow, no dark frame);
	// the realistic one keeps a little contrast, warm highlights and cool shadows.
	const FToonGrade& G = ToonGrade;
	S.AmbientOcclusionIntensity = bToon ? G.Occlusion : 0.6f;
	S.AmbientOcclusionRadius = bToon ? 90.f : 140.f;
	S.BloomIntensity = bToon ? G.Bloom : 0.7f;
	S.VignetteIntensity = bToon ? G.Vignette : 0.3f;
	const float Con = bToon ? G.Contrast : 1.08f;
	const float Sat = bToon ? G.Saturation : 1.1f;
	S.ColorContrast = FVector4(Con, Con, Con, 1.f);
	S.ColorSaturation = FVector4(Sat, Sat, Sat, 1.f);
	S.bOverride_FilmToe = true;    S.FilmToe = bToon ? G.Toe : 0.55f;
	S.bOverride_FilmSlope = true;  S.FilmSlope = bToon ? G.Slope : 0.88f;
	ApplyStyleLight(DayFactor);
}

void APlanetWorld::ApplyStyleLight(float Day)
{
	if (!PostProcess) return;
	const bool bToon = bToonStyle && ToonMID;
	const FToonGrade& G = ToonGrade;
	// Cartoon shadows are light and tinted by the sky rather than dark. That comes from real light (the sky
	// light), not from lifting dark pixels afterwards, so lamps stay lamps and night can stay night: the
	// exposure is free to adapt in the dark, so at night the cartoon look is deliberately held darker, with a
	// deep sky, instead of being brightened into a grey day.
	const float SunLux = 10.f * (bToon ? G.Sun : 1.f);
	const float NightAmb = FMath::Lerp(FMath::Max(0.f, CVarNightAmbient.GetValueOnGameThread()), 1.f, Day);
	const float Ambient = (bToon ? FMath::Lerp(G.NightAmbient, G.Ambient, Day) : 1.f) * NightAmb * PlanetMobileSky::IntensityScale(SunLux, Day);
	if (SkyLight && !FMath::IsNearlyEqual(SkyLight->Intensity, Ambient, 0.01f)) SkyLight->SetIntensity(Ambient);
	if (Sun && !FMath::IsNearlyEqual(Sun->Intensity, SunLux, 0.01f)) Sun->SetIntensity(SunLux);
	const float MoonLux = FMath::Lerp(FMath::Max(0.f, CVarMoonLight.GetValueOnGameThread()), 0.35f, Day);
	if (FillLight && !FMath::IsNearlyEqual(FillLight->Intensity, MoonLux, 0.01f)) FillLight->SetIntensity(MoonLux);
	if (MoonMID) MoonMID->SetScalarParameterValue(TEXT("Intensity"), FMath::Max(0.f, CVarMoonGlow.GetValueOnGameThread()) * 1.1f * (1.f - Day));
	PostProcess->Settings.AutoExposureBias = (bToon ? FMath::Lerp(G.NightExposure, G.Exposure, Day) : 0.f)
		+ CVarNightBright.GetValueOnGameThread() * (1.f - Day);
	if (ToonMID) ToonMID->SetScalarParameterValue(TEXT("Night"), 1.f - Day);
}

float* APlanetWorld::FindToonGrade(FName Name)
{
	FToonGrade& G = ToonGrade;
	const TPair<const TCHAR*, float*> All[] = { { TEXT("Saturation"), &G.Saturation }, { TEXT("GradeContrast"), &G.Contrast }, { TEXT("Exposure"), &G.Exposure },
		{ TEXT("Occlusion"), &G.Occlusion }, { TEXT("Bloom"), &G.Bloom }, { TEXT("Vignette"), &G.Vignette }, { TEXT("Toe"), &G.Toe }, { TEXT("Slope"), &G.Slope },
		{ TEXT("Ambient"), &G.Ambient }, { TEXT("Sun"), &G.Sun }, { TEXT("NightExposure"), &G.NightExposure }, { TEXT("NightAmbient"), &G.NightAmbient } };
	for (const TPair<const TCHAR*, float*>& P : All)
	{
		if (Name == P.Key) return P.Value;
	}
	return nullptr;
}

void APlanetWorld::SetToonStyle(bool bOn, bool bSave)
{
	bStyleLoaded = true;
	bToonStyle = bOn;
	ApplyStyle();
	if (bSave) PlanetUser::SetSetting(TEXT("TinyPlanet.Look"), TEXT("Style"), bOn ? TEXT("Toon") : TEXT("Real"));
}

bool APlanetWorld::GetToonParam(FName Name, float& OutValue) const
{
	if (const float* G = const_cast<APlanetWorld*>(this)->FindToonGrade(Name)) { OutValue = *G; return true; }
	return ToonMID && ToonMID->GetScalarParameterValue(FHashedMaterialParameterInfo(Name), OutValue);
}

bool APlanetWorld::SetToonParam(FName Name, float Value)
{
	float Old = 0.f;
	if (!GetToonParam(Name, Old)) return false;
	if (float* G = FindToonGrade(Name)) { *G = Value; ApplyStyle(); }
	else ToonMID->SetScalarParameterValue(Name, Value);
	return true;
}

void APlanetWorld::UpdateStarBrightness()
{
	if (!StarMID) return;
	FVector Up = FindSpawnDirection();
	const APlanetWorld* Under = ViewerPlanet();
	float Altitude = 0.f;
	if (const APlayerCameraManager* Cam = UGameplayStatics::GetPlayerCameraManager(this, 0))
	{
		const FVector Rel = Cam->GetCameraLocation() - Under->GetActorLocation();
		Up = Rel.GetSafeNormal();
		Altitude = Rel.Size() - Under->Radius;
	}
	else if (const APawn* Pawn = UGameplayStatics::GetPlayerPawn(this, 0))
	{
		Up = (Pawn->GetActorLocation() - Under->GetActorLocation()).GetSafeNormal();
	}
	const FVector ToSun = -Sun->GetForwardVector();
	const float Elev = FVector::DotProduct(Up, ToSun);
	// Out in space (the rocket ride) the stars are out by day too
	const float Space = FMath::SmoothStep(60000.f, 130000.f, Altitude);
	const float Intensity = FMath::Max(FMath::Lerp(30.f, 0.f, FMath::SmoothStep(-0.2f, 0.12f, Elev)), 30.f * Space);
	SetSkyGlow(Intensity / 30.f);
}

// ==========================================================================================

void APlanetWorld::Generate()
{
	if (bSatellite) { GenerateSatellite(); return; }   // PlanetSatellite.cpp
	// Whose planet: the name someone logged in with picks it (before that, the last one in). The level builds
	// it while loading (OnConstruction), before BeginPlay.
	if (GetWorld() && GetWorld()->IsGameWorld() && !bSurveying) Seed = PlanetUser::GetSeed();
	WaitForGroundReaders();
	SeedStats = FSeedStats();
	SeedStats.Seed = Seed;
	EnsureGeneratedComponents();
	bHasHome = false;
	bHasDock = false;
	bSpawnCached = false;
	bDeepSea = false;   // planned on the old sea floor, so the villa, dock and waterways stay put
	GodClearMade();     // edits made by talking to the world come back at the end, on top of the new planet
	GodEdits.Reset();
	GodProtected.Reset();

	SkyOn = nullptr;
	TuneAtmosphere(this);

	BuildMeshLibrary();
	PlanetLoading::SetStage(TEXT("挖湖、引水"), 0.12f); 
	PlanWaterways();
	FindHomeSite(FindSpawnDirection());
	FillPuddles();   // after the villa's ground is levelled, which can leave a dip of its own
	bDeepSea = true;
	PlanetLoading::SetStage(TEXT("捏出山和地"), 0.3f); 
	BuildTerrain();
	PlanetLoading::SetStage(TEXT("灌满海水"), 0.45f); 
	BuildOcean();
	BuildGasGiant();
	PlanetLoading::SetStage(TEXT("种树、种花"), 0.52f); 
	ScatterProps();
	PlanetLoading::SetStage(TEXT("盖房子"), 0.68f); 
	BuildHome();
	PlanetLoading::SetStage(TEXT("修码头"), 0.72f); 
	BuildDock();
	PlanetLoading::SetStage(TEXT("铺满星星和云"), 0.76f); 
	BuildStars();
	BuildSkyDome();   // phones only
	BuildClouds();
	{
		// How rolling the land is: share of dry ground steeper than a few slopes
		const int32 NS = 20000;
		const float Golden = PI * (3.f - FMath::Sqrt(5.f));
		TArray<float> Sl;
		Sl.SetNumZeroed(NS);
		ParallelFor(NS, [&](int32 i)
		{
			const float Z = 1.f - 2.f * (i + 0.5f) / NS, Rr = FMath::Sqrt(1.f - Z * Z);
			const FVector D(FMath::Cos(Golden * i) * Rr, FMath::Sin(Golden * i) * Rr, Z);
			Sl[i] = HeightAt(D) > 0.f ? SlopeAt(D) : -1.f;
		});
		int32 Land = 0, Over[3] = { 0, 0, 0 };
		for (const float S : Sl)
		{
			if (S < 0.f) continue;
			++Land;
			Over[0] += S > 0.36f; Over[1] += S > 0.70f; Over[2] += S > 1.19f;   // 20°, 35°, 50°
		}
		SeedStats.Land = float(Land) / NS;
		SeedStats.Steep20 = float(Over[0]) / FMath::Max(Land, 1);
		SeedStats.Steep35 = float(Over[1]) / FMath::Max(Land, 1);
		UE_LOG(LogTemp, Log, TEXT("TinyPlanet: planet %d: land %.0f%% of the surface; steeper than 20° %.1f%%, 35° %.1f%%, 50° %.1f%% of it"),
			Seed, 100.f * Land / NS, 100.f * Over[0] / FMath::Max(Land, 1), 100.f * Over[1] / FMath::Max(Land, 1), 100.f * Over[2] / FMath::Max(Land, 1));
	}
	{
		// Separate bits of water on a fine latitude/longitude grid (~1.3 m at the equator): puddles show up here
		constexpr int32 NX = 720, NY = 360;
		TArray<int32> Comp, Sizes;
		ScanWater(NX, NY, Comp, Sizes);
		TArray<FVector> Where;
		Where.SetNumZeroed(Sizes.Num());
		for (int32 i = 0; i < NX * NY; ++i) if (Comp[i] != INDEX_NONE) Where[Comp[i]] = LatLonCellDir(i % NX, i / NX, NX, NY);
		const int32 Biggest = Sizes.Num() ? FMath::Max(Sizes) : 0;
		FString Small;
		for (int32 c = 0; c < Sizes.Num(); ++c)
		{
			if (Sizes[c] == Biggest) continue;
			const float HomeM = bHasHome ? FMath::Acos(FMath::Clamp(float(FVector::DotProduct(Where[c], HomeDir)), -1.f, 1.f)) * Radius / 100.f : -1.f;
			Small += FString::Printf(TEXT(" [%d cells, %.0f m from home, lat %.2f lon %.2f]"), Sizes[c], HomeM, FMath::RadiansToDegrees(FMath::Asin(Where[c].Z)), FMath::RadiansToDegrees(FMath::Atan2(Where[c].Y, Where[c].X)));
		}
		SeedStats.WaterBits = Sizes.Num() - 1;
		UE_LOG(LogTemp, Log, TEXT("TinyPlanet: fine check: %d separate bits of water besides the main one:%s"), Sizes.Num() - 1, *Small);
	}
	// Phase of the sun's orbit at which it passes closest to overhead at home, so TimeOfDay 0.5 is local noon.
	{
		const FVector Axis = FVector(0.25f, 1.f, 0.f).GetSafeNormal();
		const FVector Home = FindSpawnDirection();
		const FVector V0 = -FVector::UpVector;  // direction to the sun at orbit angle 0
		const FVector V0Perp = V0 - Axis * FVector::DotProduct(V0, Axis);
		SunPhase = FMath::Atan2(FVector::DotProduct(FVector::CrossProduct(Axis, V0Perp), Home), FVector::DotProduct(V0Perp, Home));
	}
	if (bSyncRealTime) UpdateClock(0.f);
	else UpdateSun();
	SetupStyle();
	UpdateStarBrightness();
	UpdateExposure();
	UpdateHomeLights();
	UpdateGrass(true);

	bHasGenerated = true;
	bGeneratedThisSession = GetWorld() && GetWorld()->IsGameWorld();
	SeedStats.bHome = bHasHome;
	SeedStats.bDock = bHasDock;
	if (bGeneratedThisSession && !bSurveying) GodLoadAndReplay();
}

void APlanetWorld::WaitForGroundReaders() const
{
	const UWorld* W = GetWorld();
	if (!W || !W->IsGameWorld()) return;
	for (FConstPlayerControllerIterator It = W->GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* PC = It->Get();
		if (APlanetHUD* H = PC ? Cast<APlanetHUD>(PC->GetHUD()) : nullptr) H->WaitMiniMap();
	}
}

APlanetWorld::FSeedStats APlanetWorld::SurveySeed(int32 InSeed)
{
	TGuardValue<bool> Surveying(bSurveying, true);
	Seed = InSeed;
	Generate();
	return SeedStats;
}

void APlanetWorld::LoadClockCity()
{
	if (bClockLoaded) return;
	bClockLoaded = true;
	// Beijing time unless another city (or "Local" = this device's own clock) was picked in the clock panel
	FString Key = TEXT("Beijing");
	PlanetUser::GetSetting(TEXT("TinyPlanet.Clock"), TEXT("City"), Key);
	ClockCity = PlanetClock::FindCity(Key);
}

void APlanetWorld::SetClockCity(int32 CityIndex)
{
	ClockCity = PlanetClock::Cities().IsValidIndex(CityIndex) ? CityIndex : INDEX_NONE;
	PreviewOffsetSec = 0.0;
	PlanetUser::SetSetting(TEXT("TinyPlanet.Clock"), TEXT("City"), ClockCity == INDEX_NONE ? TEXT("Local") : PlanetClock::Cities()[ClockCity].Key);
	UpdateClock(0.f);
}

FString APlanetWorld::GetClockPlaceName() const
{
	if (PlanetClock::Cities().IsValidIndex(ClockCity)) return PlanetClock::Cities()[ClockCity].Name;
	const int32 Guess = PlanetClock::GuessComputerCity();
	return Guess == INDEX_NONE ? FString(TEXT("本机时间")) : FString::Printf(TEXT("本机时间 (≈%s)"), PlanetClock::Cities()[Guess].Name);
}

float APlanetWorld::GetClockUtcOffset() const
{
	if (PlanetClock::Cities().IsValidIndex(ClockCity)) return PlanetClock::UtcOffset(PlanetClock::Cities()[ClockCity], ClockUtc);
	return PlanetClock::ComputerUtcOffset();
}

FDateTime APlanetWorld::GetClockLocalTime() const
{
	return ClockUtc + FTimespan::FromHours(GetClockUtcOffset());
}

void APlanetWorld::GetClockLatLon(float& OutLat, float& OutLon) const
{
	int32 C = ClockCity;
	if (!PlanetClock::Cities().IsValidIndex(C)) C = PlanetClock::GuessComputerCity();
	if (PlanetClock::Cities().IsValidIndex(C))
	{
		OutLat = PlanetClock::Cities()[C].Lat;
		OutLon = PlanetClock::Cities()[C].Lon;
	}
	else
	{
		OutLat = 35.f;
		OutLon = PlanetClock::ComputerUtcOffset() * 15.f;
	}
}

void APlanetWorld::UpdateClock(float DeltaSeconds)
{
	LoadClockCity();
	// Holding T previews a whole day in 20 s; afterwards time glides back (the short way round) to now.
	const double Rate = DeltaSeconds * 86400.0 / 20.0;
	if (bFastForward)
	{
		PreviewOffsetSec += Rate;
	}
	else if (PreviewOffsetSec != 0.0)
	{
		double W = FMath::Fmod(PreviewOffsetSec, 86400.0);
		if (W > 43200.0) W -= 86400.0;
		if (W < -43200.0) W += 86400.0;
		PreviewOffsetSec = FMath::Abs(W) <= Rate ? 0.0 : W - FMath::Sign(W) * Rate;
	}
	ClockUtc = FDateTime::UtcNow() + FTimespan::FromSeconds(PreviewOffsetSec);
	const FDateTime Local = GetClockLocalTime();
	TimeOfDay = float(Local.GetTimeOfDay().GetTotalDays());

	// The sun where it really is at that place: elevation and azimuth in the home's local frame,
	// with north behind the villa so the noon sun of the northern hemisphere lights its front.
	float Lat, Lon, El, Az;
	GetClockLatLon(Lat, Lon);
	PlanetClock::SunPosition(ClockUtc, Lat, Lon, El, Az);
	ClockSunElevation = El;
	const FVector U = bHasHome ? HomeDir : FindSpawnDirection();
	FVector N = bHasHome ? -HomeF : FVector::VectorPlaneProject(FVector::ForwardVector, U);
	N = FVector::VectorPlaneProject(N, U).GetSafeNormal();
	const FVector E = FVector::CrossProduct(N, U);
	const float Ce = FMath::Cos(FMath::DegreesToRadians(El));
	const FVector ToSun = (E * Ce * FMath::Sin(FMath::DegreesToRadians(Az)) + N * Ce * FMath::Cos(FMath::DegreesToRadians(Az))
		+ U * FMath::Sin(FMath::DegreesToRadians(El))).GetSafeNormal();
	// The Sun light's forward is the pivot's +Z (see the constructor), so turn +Z onto the sunlight direction.
	SunPivot->SetWorldRotation(FQuat::FindBetweenNormals(FVector::UpVector, -ToSun));
}

void APlanetWorld::UpdateSun()
{
	const FVector Axis = FVector(0.25f, 1.f, 0.f).GetSafeNormal();
	SunPivot->SetRelativeRotation(FQuat(Axis, SunPhase + (TimeOfDay - 0.5f) * 2.f * PI));
}

void APlanetWorld::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	Generate();
}

void APlanetWorld::PostRegisterAllComponents()
{
	Super::PostRegisterAllComponents();
	// Level loaded in the editor: generated geometry isn't saved, so rebuild it once.
	const UWorld* World = GetWorld();
	if (!bHasGenerated && World && World->WorldType == EWorldType::Editor && !IsTemplate())
	{
		Generate();
	}
}

void APlanetWorld::BeginPlay()
{
	Super::BeginPlay();
	// Always build at runtime so collision is cooked synchronously before the player starts walking.
	if (!bGeneratedThisSession)
	{
		Generate();
	}
	if (bSatellite)
	{
		SetActorTickEnabled(false);   // nothing moves on it by itself; the home planet runs the sky
		return;
	}
	PlanetLoading::SetStage(TEXT("停好车、船和飞机"), 0.8f); 
	SpawnCar();
	SpawnBoat();
	SpawnPlane();
	SpawnBike();
	SpawnBalloon();
	SpawnSub();
	SpawnSkyDeck();
	SpawnHomeInteractables();
	SpawnInfoScreen();
	SpawnSatellite();        // PlanetSatellite.cpp
	SpawnRocketStations();   // PlanetRocket.cpp
	SpawnSatelliteFeatures();   // PlanetSatFeatures.cpp
}

#if !UE_BUILD_SHIPPING
void APlanetWorld::TickAutoShot()
{
	static float At = -2.f;
	static int32 Step = 0;
	if (At == -2.f)
	{
		At = -1.f;
		FParse::Value(FCommandLine::Get(), TEXT("TPAutoShot="), At);
		// nobody touches the phone during the run: keep it from locking itself (and sending the game to the background)
		if (At >= 0.f) FPlatformApplicationMisc::ControlScreensaver(FGenericPlatformApplicationMisc::Disable);
	}
	UWorld* World = GetWorld();
	if (At < 0.f || !World || Step > 6) return;
	const float T = World->GetTimeSeconds();
	auto Shot = [](const TCHAR* Name)
	{
		FScreenshotRequest::RequestScreenshot(FPaths::ScreenShotDir() / Name, false, false);
		UE_LOG(LogTemp, Log, TEXT("AutoShot: %s"), Name);
	};
	if (Step == 0 && T >= At) { Shot(TEXT("autoshot_view.png")); ++Step; }
	else if (Step == 1 && T >= At + 1.f)
	{
		// Look up at the sky
		APlayerController* PC = World->GetFirstPlayerController();
		const ACharacter* Ch = PC ? Cast<ACharacter>(PC->GetPawn()) : nullptr;
		if (PC && Ch && Ch->GetCharacterMovement())
		{
			const FVector Grav = Ch->GetCharacterMovement()->GetGravityDirection();
			FRotator Rel = APlanetPlayerController::GetGravityRelativeRotation(PC->GetControlRotation(), Grav);
			Rel.Pitch = 35.f;
			Rel.Roll = 0.f;
			PC->SetControlRotation(APlanetPlayerController::GetGravityWorldRotation(Rel, Grav));
		}
		++Step;
	}
	else if (Step == 2 && T >= At + 3.f) { Shot(TEXT("autoshot_sky.png")); ++Step; }
	// The same view in the other style (to see what the cartoon pass does on this device), then back
	else if (Step == 3 && T >= At + 4.f) { bToonStyle = !bToonStyle; ApplyStyle(); ++Step; }
	else if (Step == 4 && T >= At + 7.f) { Shot(TEXT("autoshot_style.png")); ++Step; }
	// (back to the saved style a second later: the screenshot is taken when the next frame is drawn); then the
	// yard notice board as seen from its writing camera
	else if (Step == 5 && T >= At + 8.f)
	{
		bToonStyle = !bToonStyle;
		ApplyStyle();
		APlayerController* PC = World->GetFirstPlayerController();
		// -TPAutoBoard=<board name> picks another board (e.g. "备忘屏 2")
		FString Want = TEXT("院子公告栏");
		FParse::Value(FCommandLine::Get(), TEXT("TPAutoBoard="), Want);
		for (TActorIterator<APlanetBoard> It(World); It && PC; ++It)
		{
			if (It->GetSpec().Name == Want) { PC->SetViewTarget(*It); break; }
		}
		++Step;
	}
	else if (Step == 6 && T >= At + 11.f)
	{
		Shot(TEXT("autoshot_board.png"));
		++Step;
		FTimerHandle Back;
		World->GetTimerManager().SetTimer(Back, FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
			if (PC && PC->GetPawn()) PC->SetViewTarget(PC->GetPawn());
		}), 1.f, false);
	}
}
#endif

void APlanetWorld::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
#if !UE_BUILD_SHIPPING
	// -TPAutoShot=<seconds>: a development aid for checking a device's picture without the API (phones): saves one
	// screenshot of the view then, another looking up at the sky three seconds later, that view again in the other
	// style, and the yard notice board (Saved/Screenshots).
	if (!bSatellite) TickAutoShot();
#endif
	if (bSyncRealTime)
	{
		UpdateClock(DeltaSeconds);
	}
	else if (DayLengthSeconds > 0.f)
	{
		const float Speed = bFastForward ? 60.f : 1.f;
		TimeOfDay = FMath::Fmod(TimeOfDay + DeltaSeconds * Speed / DayLengthSeconds, 1.f);
		UpdateSun();
	}
	if (CloudPivot && CloudDriftSpeed != 0.f)
	{
		CloudPivot->AddLocalRotation(FQuat(FVector(0.2f, 0.f, 1.f).GetSafeNormal(), FMath::DegreesToRadians(CloudDriftSpeed * DeltaSeconds)));
	}
	UpdateSkyForViewer();
	UpdateStarBrightness();
	UpdateExposure();
	UpdateHomeLights();
	UpdateGrass(false);
}

void APlanetWorld::GetTreeSpots(TArray<FVector4>& Out) const
{
	Out.Reset();
	for (const UInstancedStaticMeshComponent* ISM : TreeISMs)
	{
		if (!ISM || !ISM->GetStaticMesh()) continue;
		const FVector Ext = ISM->GetStaticMesh()->GetBounds().BoxExtent;
		const float Canopy = FMath::Max(Ext.X, Ext.Y) * 0.85f;
		for (int32 i = 0; i < ISM->GetInstanceCount(); ++i)
		{
			FTransform T;
			if (!ISM->GetInstanceTransform(i, T, true)) continue;
			const float R = Canopy * T.GetScale3D().GetMax();
			if (R > 20.f) Out.Add(FVector4(T.GetLocation(), R));
		}
	}
}

bool APlanetWorld::IsTerrain(const UPrimitiveComponent* Comp) const
{
	return Comp && Comp == static_cast<const UPrimitiveComponent*>(TerrainMesh.Get());
}
