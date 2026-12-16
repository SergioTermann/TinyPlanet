// The second planet, 赤砂星 ("red sand star"): a small red desert world about 3 km from the home planet, reached by
// the rocket. It is a second APlanetWorld with bSatellite set: its own ground, rocks and glowing crystals, but no sun,
// sky, clock or look of its own. The home planet's sun lights both, and the home planet moves its atmosphere over to
// whichever planet the camera is nearer (tinted rust-orange on the satellite).

#include "PlanetWorld.h"
#include "PlanetRocket.h"
#include "LowPolyMeshBuilder.h"
#include "PlanetFlora.h"

#include "ProceduralMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/PostProcessComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/StaticMesh.h"
#include "Engine/CollisionProfile.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"

namespace PlanetSatDetail
{
	constexpr float SatDistance = 300000.f;   // centre to centre, 3 km
	constexpr float SatRadius = 11000.f;      // 110 m
	constexpr float SiteFlat = 1500.f;        // level ground around the rocket pad (cm along the surface)
	constexpr float SiteBlend = 3200.f;

	float SatFbm(FVector P, int32 Octaves)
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

	float SatRidged(FVector P, int32 Octaves)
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

	FVector SatOffset(int32 Seed)
	{
		FRandomStream R(Seed);
		return FVector(R.FRandRange(-500.f, 500.f), R.FRandRange(-500.f, 500.f), R.FRandRange(-500.f, 500.f));
	}

	FLinearColor SatRGB(uint8 R, uint8 G, uint8 B) { return FLinearColor::FromSRGBColor(FColor(R, G, B)); }

	/** The ground before the pad is levelled: basins, flat-topped mesas with cliffs, dunes in the low ground, craters. */
	float SatRaw(const FVector& D, int32 Seed, float Radius, const TArray<FVector4>& Craters)
	{
		const FVector O = SatOffset(Seed);
		float H = 300.f + SatFbm(D * 1.7f + O, 4) * 900.f;
		const float Ms = SatFbm(D * 2.4f + O * 1.3f + FVector(7.f), 3);
		H += FMath::SmoothStep(0.10f, 0.19f, Ms) * 480.f + FMath::SmoothStep(0.29f, 0.36f, Ms) * 340.f;
		const float Low = 1.f - FMath::SmoothStep(0.04f, 0.14f, Ms);
		H += SatRidged(D * 10.f + O * 0.7f, 2) * 130.f * Low;
		for (const FVector4& C : Craters)
		{
			const FVector Cd(C.X, C.Y, C.Z);
			const float Cos = FVector::DotProduct(D, Cd);
			if (Cos < 0.9f) continue;
			const float X = FMath::Acos(FMath::Clamp(Cos, -1.f, 1.f)) * Radius / C.W;
			if (X > 1.6f) continue;
			const float Depth = C.W * 0.2f;
			if (X < 1.f) H -= (1.f - X * X) * Depth;
			H += FMath::Exp(-FMath::Square((X - 1.f) / 0.2f)) * Depth * 0.35f;
		}
		return FMath::Max(H, 40.f);
	}
}

// ==========================================================================================
// Finding planets
// ==========================================================================================

APlanetWorld* APlanetWorld::FindMain(const UObject* Context)
{
	UWorld* W = GEngine ? GEngine->GetWorldFromContextObject(Context, EGetWorldErrorMode::ReturnNull) : nullptr;
	if (!W) return nullptr;
	APlanetWorld* Any = nullptr;
	for (TActorIterator<APlanetWorld> It(W); It; ++It)
	{
		if (!It->bSatellite) return *It;
		if (!Any) Any = *It;
	}
	return Any;
}

APlanetWorld* APlanetWorld::FindNearest(const UObject* Context, const FVector& WorldPos)
{
	UWorld* W = GEngine ? GEngine->GetWorldFromContextObject(Context, EGetWorldErrorMode::ReturnNull) : nullptr;
	if (!W) return nullptr;
	APlanetWorld* Best = nullptr;
	double BestD = TNumericLimits<double>::Max();
	for (TActorIterator<APlanetWorld> It(W); It; ++It)
	{
		const double D = FVector::Dist(WorldPos, It->GetActorLocation()) - It->Radius;
		if (D < BestD) { BestD = D; Best = *It; }
	}
	return Best;
}

float APlanetWorld::GetNightAt(const FVector& WorldPos) const
{
	const APlanetWorld* Main = bSatellite ? FindMain(this) : this;
	if (!Main || !Main->Sun) return 0.f;
	const FVector Up = (WorldPos - GetActorLocation()).GetSafeNormal();
	return 1.f - FMath::SmoothStep(-0.12f, 0.1f, float(FVector::DotProduct(Up, -Main->Sun->GetForwardVector())));
}

APlanetRocket* APlanetWorld::GetRocket() const
{
	if (bSatellite)
	{
		const APlanetWorld* Main = FindMain(this);
		return Main && Main != this ? Main->Rocket.Get() : nullptr;
	}
	return Rocket;
}

const APlanetWorld* APlanetWorld::ViewerPlanet() const
{
	if (!Satellite) return this;
	FVector View = GetActorLocation() + FindSpawnDirection() * Radius;
	if (const APlayerCameraManager* Cam = UGameplayStatics::GetPlayerCameraManager(this, 0)) View = Cam->GetCameraLocation();
	else if (const APawn* Pawn = UGameplayStatics::GetPlayerPawn(this, 0)) View = Pawn->GetActorLocation();
	const double Here = FVector::Dist(View, GetActorLocation()) - Radius;
	const double There = FVector::Dist(View, Satellite->GetActorLocation()) - Satellite->Radius;
	return There < Here ? Satellite.Get() : this;
}

// ==========================================================================================
// The sky follows you
// ==========================================================================================

void APlanetWorld::TuneAtmosphere(const APlanetWorld* For)
{
	if (!Atmosphere || !For) return;
	// Atmosphere scaled down to a tiny planet (units are km)
	const float RadiusKm = For->Radius / 100000.f;
	const float K = 0.15f / FMath::Max(RadiusKm, 0.1f);  // tuned for 150 m
	Atmosphere->SetWorldLocation(For->GetActorLocation());
	Atmosphere->BottomRadius = FMath::Max(0.1f, RadiusKm * 0.995f);
	Atmosphere->AtmosphereHeight = 1.5f / K;
	Atmosphere->RayleighExponentialDistribution = 0.22f / K;
	// RayleighScattering's scale is the per-km coefficient. Earth is 0.033/km over an 8 km scale height; this keeps a
	// similar optical depth over the compressed 220 m one, so the sky is a clear blue rather than the grey of thick air.
	Atmosphere->RayleighScatteringScale = 4.2f * K;
	Atmosphere->MieExponentialDistribution = 0.04f / K;
	Atmosphere->MultiScatteringFactor = 1.f;
	Atmosphere->AerialPespectiveViewDistanceScale = 0.4f;
	if (For->bSatellite)
	{
		// Thin, dusty air: a butterscotch sky, hazier near the ground
		Atmosphere->RayleighScattering = FLinearColor(0.62f, 0.36f, 0.2f);
		Atmosphere->MieScatteringScale = 0.5f * K;
		Atmosphere->MieScattering = FLinearColor(1.f, 0.72f, 0.5f);
		Atmosphere->MieAbsorptionScale = 0.05f * K;
		Atmosphere->SkyLuminanceFactor = FLinearColor(2.3f, 2.0f, 1.8f);
	}
	else
	{
		Atmosphere->RayleighScattering = FLinearColor(0.175287f, 0.409607f, 1.f);
		Atmosphere->MieScatteringScale = 0.14f * K;
		Atmosphere->MieScattering = FLinearColor::White;
		Atmosphere->MieAbsorptionScale = 0.01f * K;
		// A shade brighter than physical, so the daytime sky reads as open blue rather than dusk.
		Atmosphere->SkyLuminanceFactor = FLinearColor(2.1f, 2.2f, 2.4f);
	}
	Atmosphere->MarkRenderStateDirty();
}

void APlanetWorld::UpdateSkyForViewer()
{
	if (bSatellite || !Atmosphere) return;
	const APlanetWorld* On = ViewerPlanet();
	if (SkyOn.Get() == On) return;
	SkyOn = const_cast<APlanetWorld*>(On);
	TuneAtmosphere(On);
	UE_LOG(LogTemp, Log, TEXT("Sky: the atmosphere is now round %s"), *On->GetPlanetName());
}

// ==========================================================================================
// The satellite's ground
// ==========================================================================================

float APlanetWorld::SatHeightAt(const FVector& D) const
{
	using namespace PlanetSatDetail;
	const float H = SatRaw(D, Seed, Radius, SatCraters);
	if (SatSiteDir.IsNearlyZero()) return H;
	const float Along = FMath::Acos(FMath::Clamp(float(FVector::DotProduct(D, SatSiteDir)), -1.f, 1.f)) * Radius;
	if (Along >= SiteBlend) return H;
	return FMath::Lerp(SatSiteH, H, FMath::SmoothStep(SiteFlat, SiteBlend, Along));
}

FLinearColor APlanetWorld::SatColorAt(const FVector& D, float H, float Slope) const
{
	using namespace PlanetSatDetail;
	const FVector O = SatOffset(Seed + 9);
	const float V = SatFbm(D * 7.f + O, 3);
	const float V2 = SatFbm(D * 23.f + O, 2) * 0.5f;
	FLinearColor Col = FMath::Lerp(SatRGB(198, 104, 62), SatRGB(230, 146, 92), FMath::Clamp(V * 2.2f + 0.5f + V2, 0.f, 1.f));
	// rust in the basins, pale caprock on the mesa tops
	Col = FMath::Lerp(Col, SatRGB(150, 70, 46), (1.f - FMath::SmoothStep(80.f, 420.f, H)) * 0.55f);
	Col = FMath::Lerp(Col, SatRGB(226, 176, 128), FMath::SmoothStep(950.f, 1250.f, H) * 0.6f);
	// dark basalt on crater floors
	for (const FVector4& C : SatCraters)
	{
		const float Cos = FVector::DotProduct(D, FVector(C.X, C.Y, C.Z));
		if (Cos < 0.9f) continue;
		const float X = FMath::Acos(FMath::Clamp(Cos, -1.f, 1.f)) * Radius / C.W;
		Col = FMath::Lerp(Col, SatRGB(96, 52, 44), (1.f - FMath::SmoothStep(0.45f, 0.95f, X)) * 0.7f);
	}
	// cliffs: layered strata
	const float Band = 0.5f + 0.5f * FMath::Sin(H / 48.f + V * 5.f);
	const FLinearColor Strata = FMath::Lerp(SatRGB(128, 56, 40), SatRGB(200, 116, 72), Band);
	Col = FMath::Lerp(Col, Strata, FMath::Clamp((Slope - 0.16f) / 0.14f, 0.f, 1.f));
	return Col;
}

void APlanetWorld::GenerateSatellite()
{
	using namespace PlanetSatDetail;
	EnsureGeneratedComponents();
	bHasHome = false;
	bHasDock = false;
	bSpawnCached = false;

	// No sky of its own: the home planet's sun, sky light, look and atmosphere serve both
	for (UDirectionalLightComponent* L : { Sun.Get(), FillLight.Get() })
	{
		if (!L) continue;
		L->SetIntensity(0.f);
		L->SetCastShadows(false);
		L->SetVisibility(false);
	}
	if (Atmosphere) Atmosphere->SetVisibility(false);
	if (SkyLight)
	{
		SkyLight->bRealTimeCapture = false;
		SkyLight->SetVisibility(false);
	}
	if (PostProcess) PostProcess->bEnabled = false;
	for (UPrimitiveComponent* C : { static_cast<UPrimitiveComponent*>(OceanMesh.Get()), static_cast<UPrimitiveComponent*>(GasGiantMesh.Get()),
		static_cast<UPrimitiveComponent*>(Stars.Get()), static_cast<UPrimitiveComponent*>(Clouds.Get()) })
	{
		if (C) C->SetVisibility(false);
	}

	// Craters, kept away from the pad
	SatCraters.Reset();
	FRandomStream R(Seed + 17);
	for (int32 Tries = 0; Tries < 200 && SatCraters.Num() < 9; ++Tries)
	{
		const FVector D = R.GetUnitVector();
		const float Cr = R.FRandRange(700.f, 2400.f);
		if (!SatSiteDir.IsNearlyZero() && FMath::Acos(FMath::Clamp(float(FVector::DotProduct(D, SatSiteDir)), -1.f, 1.f)) * Radius < Cr * 1.6f + SiteBlend) continue;
		SatCraters.Add(FVector4(D.X, D.Y, D.Z, Cr));
	}
	SatSiteH = SatSiteDir.IsNearlyZero() ? 0.f : SatRaw(SatSiteDir, Seed, Radius, SatCraters);

	BuildTerrain();
	ScatterSatellite();

	bHasGenerated = true;
	bGeneratedThisSession = GetWorld() && GetWorld()->IsGameWorld();
	UE_LOG(LogTemp, Log, TEXT("TinyPlanet: %s built (radius %.0f m, %d craters)"), *GetPlanetName(), Radius / 100.f, SatCraters.Num());
}

void APlanetWorld::ScatterSatellite()
{
	using namespace PlanetSatDetail;
	using B = FLowPolyMeshBuilder;
	UMaterialInterface* VertexMat = LoadMat(TEXT("/Game/Materials/M_Terrain.M_Terrain"), TEXT("/Engine/EngineDebugMaterials/VertexColorMaterial.VertexColorMaterial"));

	auto NewISM = [this](const TCHAR* Name, bool bCollide)
	{
		UInstancedStaticMeshComponent* C = NewObject<UInstancedStaticMeshComponent>(this, MakeUniqueObjectName(this, UInstancedStaticMeshComponent::StaticClass(), Name), RF_Transient);
		C->SetupAttachment(Root);
		C->SetMobility(EComponentMobility::Movable);
		C->SetCanEverAffectNavigation(false);
		if (bCollide) C->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
		else C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->RegisterComponent();
		return C;
	};
	for (UInstancedStaticMeshComponent* C : SatRocks) if (C) C->DestroyComponent();
	SatRocks.Reset();

	// Rock shapes: a rounded boulder, a flat slab, a tall hoodoo
	struct FShape { FVector Radii; int32 Rings, Segs; FLinearColor Dark, Light; int32 Count; float MinS, MaxS; };
	const FShape Shapes[] = {
		{ FVector(60, 52, 40), 7, 10, SatRGB(110, 50, 36), SatRGB(206, 120, 76), 170, 0.4f, 2.2f },
		{ FVector(90, 70, 22), 5, 10, SatRGB(120, 58, 40), SatRGB(220, 150, 100), 70, 0.6f, 1.8f },
		{ FVector(38, 34, 240), 9, 8, SatRGB(128, 56, 38), SatRGB(214, 132, 84), 26, 0.7f, 1.4f },
	};
	FRandomStream R(Seed + 23);
	for (int32 k = 0; k < UE_ARRAY_COUNT(Shapes); ++k)
	{
		const FShape& S = Shapes[k];
		B M;
		const FVector Off = SatOffset(Seed + 300 + k);
		PlanetFlora::Rock(M, FVector(0, 0, S.Radii.Z * 0.4f), S.Radii, S.Rings, S.Segs,
			[&](const FVector& D) { return SatFbm(D * 1.5f + Off, 2) * 0.4f; }, S.Dark, S.Light, S.Light, 0.f);
		UInstancedStaticMeshComponent* ISM = NewISM(TEXT("SatRocks"), true);
		ISM->SetStaticMesh(M.Build(this, FName(*FString::Printf(TEXT("SM_SatRock%d"), k)), VertexMat, true));
		SatRocks.Add(ISM);
		for (int32 Tries = 0, Placed = 0; Tries < S.Count * 8 && Placed < S.Count; ++Tries)
		{
			const FVector D = R.GetUnitVector();
			if (FMath::Acos(FMath::Clamp(float(FVector::DotProduct(D, SatSiteDir)), -1.f, 1.f)) * Radius < SiteBlend + 300.f) continue;
			if (k == 2 && SatHeightAt(D) > 700.f) continue;   // hoodoos stand in the low ground
			if (SlopeAt(D) > 0.6f) continue;
			const float Sc = FMath::Lerp(S.MinS, S.MaxS, FMath::Pow(R.FRand(), 2.f));
			PlaceOnSurface(ISM, D, R.FRandRange(0.f, 360.f), FVector(Sc, Sc * R.FRandRange(0.8f, 1.2f), Sc * R.FRandRange(0.8f, 1.15f)), 10.f * Sc,
				FVector(R.FRandRange(-8.f, 8.f), 0.f, R.FRandRange(-8.f, 8.f)));
			++Placed;
		}
	}

	// Glowing crystal clusters (one mesh in the planet's own space)
	{
		B M;
		for (int32 Tries = 0, Placed = 0; Tries < 600 && Placed < 46; ++Tries)
		{
			const FVector D = R.GetUnitVector();
			const float Along = FMath::Acos(FMath::Clamp(float(FVector::DotProduct(D, SatSiteDir)), -1.f, 1.f)) * Radius;
			if (Along < SiteFlat + 400.f) continue;
			if (Placed < 6 && Along > 6000.f) continue;   // the first few near the pad, where you arrive
			if (SlopeAt(D) > 0.5f) continue;
			const FVector Base = D * (Radius + SatHeightAt(D) - 12.f);
			FVector T1 = FVector::CrossProduct(D, FMath::Abs(D.Z) < 0.9f ? FVector::UpVector : FVector::ForwardVector).GetSafeNormal();
			const FVector T2 = FVector::CrossProduct(D, T1);
			const int32 N = R.RandRange(4, 8);
			const float Scale = R.FRandRange(0.7f, 1.6f);
			for (int32 i = 0; i < N; ++i)
			{
				const float A = R.FRandRange(0.f, 2.f * PI);
				const FVector Lean = (D + (T1 * FMath::Cos(A) + T2 * FMath::Sin(A)) * R.FRandRange(0.15f, 0.7f)).GetSafeNormal();
				const FVector Foot = Base + (T1 * FMath::Cos(A) + T2 * FMath::Sin(A)) * R.FRandRange(0.f, 22.f) * Scale;
				const float Rr = R.FRandRange(6.f, 13.f) * Scale;
				const float Hh = R.FRandRange(45.f, 120.f) * Scale * (i == 0 ? 1.4f : 1.f);
				const FQuat Q = FRotationMatrix::MakeFromZ(Lean).ToQuat();
				const float Tint = R.FRand();
				const FLinearColor Col = FMath::Lerp(FLinearColor(0.35f, 0.95f, 1.f), FLinearColor(0.75f, 0.45f, 1.f), Tint);
				M.AddFrustum(Foot, Rr, Rr * 0.85f, Hh, 6, B::VC(Col), R, 0.f, false, Q);
				M.AddFrustum(Foot + Lean * Hh, Rr * 0.85f, 0.f, Hh * 0.35f, 6, B::VC(Col * 1.2f), R, 0.f, false, Q);
			}
			++Placed;
		}
		if (!SatGlow)
		{
			SatGlow = NewObject<UStaticMeshComponent>(this, MakeUniqueObjectName(this, UStaticMeshComponent::StaticClass(), TEXT("SatCrystals")), RF_Transient);
			SatGlow->SetupAttachment(Root);
			SatGlow->SetMobility(EComponentMobility::Movable);
			SatGlow->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			SatGlow->SetCastShadow(false);
			SatGlow->RegisterComponent();
		}
		// Lit facets with a cold glow of their own, bright enough to read at night
		UMaterialInterface* LitMat = LoadMat(TEXT("/Game/Materials/M_Lit.M_Lit"), TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
		UMaterialInstanceDynamic* Mid = MakeLitMID(LitMat, FLinearColor(0.35f, 0.75f, 1.f), 0.15f, 0.f, FLinearColor(0.25f, 0.85f, 1.3f) * 1.6f);
		SatGlow->SetStaticMesh(M.Build(this, TEXT("SM_SatCrystals"), Mid, false));
		SatGlow->SetMaterial(0, Mid);
	}
}

// ==========================================================================================
// Spawning
// ==========================================================================================

void APlanetWorld::SpawnSatellite()
{
	using namespace PlanetSatDetail;
	UWorld* World = GetWorld();
	if (!World || !World->IsGameWorld() || bSatellite || Satellite) return;
	// Hang it in the sun's path, about 50° up from home, so you see it cross the day sky and its pad has days and nights
	const FVector Home = FindSpawnDirection();
	const FVector Axis = FVector(0.25f, 1.f, 0.f).GetSafeNormal();
	FVector Along = FVector::CrossProduct(Axis, Home).GetSafeNormal();
	if (Along.IsNearlyZero()) Along = FVector::CrossProduct(Home, FVector::ForwardVector).GetSafeNormal();
	const FVector Dir = (Home * FMath::Cos(FMath::DegreesToRadians(50.f)) + Along * FMath::Sin(FMath::DegreesToRadians(50.f))).GetSafeNormal();
	// Its pad looks back at the home planet, 55° up in its sky
	const FVector Tilt = FVector::VectorPlaneProject(Home, Dir).GetSafeNormal();
	const FVector Site = (-Dir * FMath::Cos(FMath::DegreesToRadians(35.f)) + Tilt * FMath::Sin(FMath::DegreesToRadians(35.f))).GetSafeNormal();

	const FTransform Xf(FRotator::ZeroRotator, GetActorLocation() + Dir * SatDistance);
	APlanetWorld* S = World->SpawnActorDeferred<APlanetWorld>(APlanetWorld::StaticClass(), Xf, this, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!S) return;
	S->bSatellite = true;
	S->Radius = SatRadius;
	S->Resolution = 160;
	S->Seed = Seed + 7771;
	S->SatSiteDir = Site;
	S->bSyncRealTime = false;
	S->DayLengthSeconds = 0.f;
	S->FinishSpawning(Xf);
	Satellite = S;
	UE_LOG(LogTemp, Log, TEXT("TinyPlanet: %s is %.1f km away"), *S->GetPlanetName(), SatDistance / 100000.f);
}
