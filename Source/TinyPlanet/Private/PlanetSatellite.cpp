// The other planets, reached by the rocket: 赤砂星 (red desert), 冰霜星 (ice), 翠菇星 (giant glowing mushrooms),
// 熔岩星 (lava), 珊瑚星 (a turquoise lagoon with coral), 樱花星 (blossom hills), 糖果星 (candy) and 银月星 (a low-gravity moon). Each is a second APlanetWorld with bSatellite set and a SatKind picking its theme below: its own
// ground, rocks and glowing decor, but no sun, sky, clock or look of its own. The home planet's sun lights them all,
// and the home planet moves its atmosphere over to whichever planet the camera is nearest (tinted per theme).

#include "PlanetLoading.h"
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
	constexpr float SiteFlat = 1500.f;        // level ground around the rocket pad (cm along the surface)
	constexpr float SiteBlend = 3200.f;
	constexpr float PondRadius = 900.f, PondRim = 1400.f, PondFromPad = 2900.f;   // 冰霜星's skating pond (cm)

	/** Everything that makes one planet different from the others. Heights in cm above the base radius. */
	struct FSatTheme
	{
		const TCHAR* Name;
		const TCHAR* Key;          // for the API
		const TCHAR* Blurb;
		float Radius, Distance;    // cm
		float Turn, Up;            // where it hangs: degrees round the home axis, and down from overhead at home
		int32 Resolution;
		// Ground
		float Base, Mesa, Dunes, Peaks;
		int32 Craters;
		float CraterMin, CraterMax;
		float Flat;                // > 0: the low ground fills with a level sea (lava, ice, ponds) at this height
		float CapLo, CapHi;        // where the pale tops start
		FColor Lo, Hi, Basin, Cap, Strata0, Strata1, CraterFloor, FlatShore;
		// Rocks: boulders, slabs, spires
		FColor RockDark, RockLight;
		int32 Boulders, Slabs, Spires;
		// Decor: 0 crystals, 1 ice spires, 2 giant mushrooms, 3 ember shards
		int32 Decor;
		FLinearColor GlowCol, GlowEmissive;
		// The flat sea's surface
		FLinearColor ShellCol, ShellEmissive;
		float ShellRough;
		// Air
		FLinearColor Rayleigh, Mie, Luminance;
		float MieScale, MieAbsorb;
		FLinearColor Dust;
		// How hard it pulls (1 = home), and whether the flat sea is shallow water you wade through (the ground sits
		// WadeDepth under its surface) rather than a crust you walk on (ice, lava)
		float Gravity = 1.f;
		bool bWade = false;
	};
	constexpr float WadeDepth = 32.f;

	const FSatTheme Themes[] = {
		{ TEXT("赤砂星"), TEXT("red"), TEXT("红色荒漠：平顶方山、沙丘、陨石坑，还有会发光的水晶"),
			11000.f, 300000.f, 0.f, 50.f, 160,
			900.f, 1.f, 130.f, 0.f, 9, 700.f, 2400.f, 0.f, 950.f, 1250.f,
			FColor(198, 104, 62), FColor(230, 146, 92), FColor(150, 70, 46), FColor(226, 176, 128), FColor(128, 56, 40), FColor(200, 116, 72), FColor(96, 52, 44), FColor(0, 0, 0),
			FColor(110, 50, 36), FColor(206, 120, 76), 170, 70, 26,
			0, FLinearColor(0.35f, 0.75f, 1.f), FLinearColor(0.25f, 0.85f, 1.3f) * 1.6f,
			FLinearColor::Black, FLinearColor::Black, 0.5f,
			FLinearColor(0.62f, 0.36f, 0.2f), FLinearColor(1.f, 0.72f, 0.5f), FLinearColor(2.3f, 2.0f, 1.8f), 0.5f, 0.05f,
			FLinearColor(0.78f, 0.42f, 0.24f) },
		{ TEXT("冰霜星"), TEXT("ice"), TEXT("冰雪世界：尖尖的雪峰、结冰的湖面和一丛丛冰柱"),
			9500.f, 420000.f, 118.f, 58.f, 128,
			700.f, 0.f, 50.f, 1500.f, 4, 900.f, 1800.f, 230.f, 900.f, 1300.f,
			FColor(206, 222, 240), FColor(246, 249, 255), FColor(176, 204, 230), FColor(255, 255, 255), FColor(104, 134, 172), FColor(168, 194, 226), FColor(150, 186, 216), FColor(186, 212, 236),
			FColor(78, 94, 120), FColor(206, 220, 238), 110, 60, 0,
			1, FLinearColor(0.75f, 0.92f, 1.f), FLinearColor(0.3f, 0.6f, 1.f) * 0.9f,
			FLinearColor(0.5f, 0.74f, 0.92f), FLinearColor(0.02f, 0.05f, 0.08f), 0.06f,
			FLinearColor(0.26f, 0.5f, 1.f), FLinearColor::White, FLinearColor(2.5f, 2.6f, 2.8f), 0.3f, 0.01f,
			FLinearColor(0.92f, 0.95f, 1.f) },
		{ TEXT("翠菇星"), TEXT("mushroom"), TEXT("苔藓丘陵和发光的巨型蘑菇林，小水塘泛着青光"),
			13000.f, 520000.f, 232.f, 46.f, 128,
			1200.f, 0.f, 90.f, 300.f, 0, 0.f, 0.f, 120.f, 800.f, 1100.f,
			FColor(78, 150, 84), FColor(150, 200, 96), FColor(46, 112, 96), FColor(190, 220, 120), FColor(70, 90, 60), FColor(110, 130, 80), FColor(0, 0, 0), FColor(60, 120, 96),
			FColor(58, 70, 62), FColor(112, 140, 96), 80, 40, 0,
			2, FLinearColor(1.f, 0.45f, 0.8f), FLinearColor(1.2f, 0.32f, 0.9f),
			FLinearColor(0.1f, 0.42f, 0.4f), FLinearColor(0.03f, 0.22f, 0.2f), 0.1f,
			FLinearColor(0.42f, 0.34f, 0.95f), FLinearColor(1.f, 0.8f, 0.95f), FLinearColor(2.2f, 2.0f, 2.4f), 0.3f, 0.02f,
			FLinearColor(0.55f, 0.75f, 0.5f) },
		{ TEXT("熔岩星"), TEXT("lava"), TEXT("黑色玄武岩和流动的熔岩海，火山口里冒着橙光"),
			10000.f, 470000.f, 318.f, 66.f, 128,
			800.f, 0.f, 0.f, 1100.f, 7, 800.f, 2000.f, 190.f, 1000.f, 1400.f,
			FColor(52, 46, 48), FColor(84, 76, 74), FColor(40, 34, 36), FColor(128, 120, 116), FColor(34, 28, 30), FColor(72, 60, 56), FColor(30, 26, 28), FColor(40, 20, 16),
			FColor(26, 22, 24), FColor(82, 72, 68), 150, 60, 20,
			3, FLinearColor(1.f, 0.45f, 0.15f), FLinearColor(2.6f, 0.8f, 0.12f),
			FLinearColor(0.9f, 0.25f, 0.05f), FLinearColor(1.9f, 0.42f, 0.05f), 0.7f,
			FLinearColor(0.42f, 0.16f, 0.13f), FLinearColor(0.8f, 0.4f, 0.3f), FLinearColor(1.25f, 0.95f, 0.9f), 0.9f, 0.3f,
			FLinearColor(0.32f, 0.28f, 0.27f) },
		{ TEXT("珊瑚星"), TEXT("coral"), TEXT("发光的青绿浅海和沙岛，岸边长满珊瑚，水母在空中飘"),
			10500.f, 360000.f, 62.f, 30.f, 128,
			1000.f, 0.f, 40.f, 0.f, 0, 0.f, 0.f, 330.f, 900.f, 1200.f,
			FColor(236, 214, 160), FColor(250, 238, 200), FColor(214, 192, 146), FColor(255, 250, 232), FColor(196, 168, 120), FColor(228, 204, 156), FColor(0, 0, 0), FColor(170, 222, 206),
			FColor(150, 120, 100), FColor(232, 214, 184), 60, 30, 0,
			4, FLinearColor(1.f, 0.88f, 0.8f), FLinearColor(1.2f, 0.7f, 0.6f),
			FLinearColor(0.08f, 0.72f, 0.7f), FLinearColor(0.02f, 0.2f, 0.22f), 0.08f,
			FLinearColor(0.2f, 0.55f, 1.f), FLinearColor::White, FLinearColor(2.3f, 2.4f, 2.5f), 0.2f, 0.01f,
			FLinearColor(0.95f, 0.88f, 0.7f), 1.f, true },
		{ TEXT("樱花星"), TEXT("blossom"), TEXT("开满樱花的绿色小山和清清的水塘，花瓣旋风到处转"),
			12000.f, 340000.f, 178.f, 30.f, 128,
			900.f, 0.f, 25.f, 500.f, 0, 0.f, 0.f, 300.f, 1100.f, 1400.f,
			FColor(118, 176, 96), FColor(170, 208, 122), FColor(96, 150, 90), FColor(250, 226, 236), FColor(110, 96, 88), FColor(150, 130, 116), FColor(0, 0, 0), FColor(204, 192, 150),
			FColor(100, 100, 104), FColor(192, 188, 182), 70, 30, 0,
			5, FLinearColor(1.f, 0.6f, 0.76f), FLinearColor(0.45f, 0.14f, 0.26f),
			FLinearColor(0.3f, 0.58f, 0.75f), FLinearColor(0.01f, 0.03f, 0.05f), 0.05f,
			FLinearColor(0.3f, 0.5f, 1.f), FLinearColor(1.f, 0.85f, 0.9f), FLinearColor(2.3f, 2.2f, 2.4f), 0.3f, 0.01f,
			FLinearColor(0.95f, 0.78f, 0.85f), 1.f, true },
		{ TEXT("糖果星"), TEXT("candy"), TEXT("奶油山、蛋糕崖、棒棒糖树、粉红汽水海和果冻蹦床"),
			9000.f, 390000.f, 275.f, 30.f, 128,
			1000.f, 0.6f, 60.f, 0.f, 3, 600.f, 1400.f, 180.f, 800.f, 1100.f,
			FColor(250, 182, 206), FColor(176, 232, 206), FColor(236, 150, 180), FColor(255, 250, 240), FColor(128, 78, 58), FColor(250, 230, 200), FColor(110, 64, 48), FColor(255, 220, 236),
			FColor(240, 120, 170), FColor(255, 220, 120), 120, 0, 0,
			6, FLinearColor(1.f, 0.9f, 0.95f), FLinearColor(0.6f, 0.4f, 0.6f),
			FLinearColor(1.f, 0.45f, 0.65f), FLinearColor(0.15f, 0.02f, 0.06f), 0.05f,
			FLinearColor(0.6f, 0.45f, 1.f), FLinearColor(1.f, 0.85f, 0.95f), FLinearColor(2.4f, 2.2f, 2.5f), 0.3f, 0.01f,
			FLinearColor(1.f, 0.75f, 0.88f), 1.f, true },
		{ TEXT("银月星"), TEXT("moon"), TEXT("灰白月面和大陨石坑，引力只有家里的三分之一，一跳好高"),
			8000.f, 260000.f, 150.f, 80.f, 128,
			500.f, 0.f, 10.f, 0.f, 16, 500.f, 2200.f, 0.f, 700.f, 1000.f,
			FColor(150, 150, 154), FColor(196, 196, 200), FColor(92, 94, 100), FColor(226, 226, 230), FColor(110, 110, 116), FColor(170, 170, 176), FColor(112, 112, 118), FColor(0, 0, 0),
			FColor(80, 80, 86), FColor(182, 182, 188), 160, 20, 0,
			0, FLinearColor(0.75f, 0.85f, 1.f), FLinearColor(0.24f, 0.36f, 0.72f),
			FLinearColor::Black, FLinearColor::Black, 0.5f,
			FLinearColor(0.01f, 0.01f, 0.013f), FLinearColor::White, FLinearColor(0.12f, 0.12f, 0.14f), 0.005f, 0.01f,   // next to no air: a black sky
			FLinearColor(0.78f, 0.78f, 0.8f), 0.35f, false },
	};
	constexpr int32 NumThemes = UE_ARRAY_COUNT(Themes);

	const FSatTheme& ThemeOf(int32 Kind) { return Themes[FMath::Clamp(Kind, 0, NumThemes - 1)]; }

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

	FLinearColor SatRGB(const FColor& C) { return FLinearColor::FromSRGBColor(C); }
	FLinearColor SatRGB(uint8 R, uint8 G, uint8 B) { return FLinearColor::FromSRGBColor(FColor(R, G, B)); }

	/** The ground before the pad is levelled: basins, mesas with cliffs, dunes, ridged peaks, craters. */
	float SatRaw(const FVector& D, const FSatTheme& Th, int32 Seed, float Radius, const TArray<FVector4>& Craters)
	{
		const FVector O = SatOffset(Seed);
		float H = 300.f + SatFbm(D * 1.7f + O, 4) * Th.Base;
		float Low = 1.f;
		if (Th.Mesa > 0.f)
		{
			const float Ms = SatFbm(D * 2.4f + O * 1.3f + FVector(7.f), 3);
			H += (FMath::SmoothStep(0.10f, 0.19f, Ms) * 480.f + FMath::SmoothStep(0.29f, 0.36f, Ms) * 340.f) * Th.Mesa;
			Low = 1.f - FMath::SmoothStep(0.04f, 0.14f, Ms);
		}
		H += SatRidged(D * 10.f + O * 0.7f, 2) * Th.Dunes * Low;
		if (Th.Peaks > 0.f) H += FMath::Square(SatRidged(D * 2.6f + O * 1.1f + FVector(3.f), 4)) * Th.Peaks - Th.Peaks * 0.25f;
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

TArray<APlanetWorld*> APlanetWorld::AllPlanets(const UObject* Context)
{
	TArray<APlanetWorld*> Out;
	APlanetWorld* Main = FindMain(Context);
	if (!Main) return Out;
	Out.Add(Main);
	for (APlanetWorld* S : Main->Satellites) if (S) Out.Add(S);
	return Out;
}

APlanetWorld* APlanetWorld::FindPlanetByName(const UObject* Context, const FString& Name)
{
	using namespace PlanetSatDetail;
	const TArray<APlanetWorld*> All = AllPlanets(Context);
	const FString N = Name.TrimStartAndEnd();
	if (N.IsEmpty()) return nullptr;
	if (N.IsNumeric())
	{
		const int32 I = FCString::Atoi(*N) - 1;
		return All.IsValidIndex(I) ? All[I] : nullptr;
	}
	for (APlanetWorld* P : All)
	{
		if (!P) continue;
		const FString PName = P->GetPlanetName();
		// The name, part of it (熔岩), with 星 / 星球 (熔岩星球), or inside a phrase (去熔岩星) — but not a thing that starts
		// the same way (熔岩喷口)
		const FString Rest = N.StartsWith(PName.Left(2)) ? N.Mid(2) : FString(TEXT("-"));
		if (PName == N || (N.Len() >= 2 && (PName.Contains(N) || N.Contains(PName) || Rest.IsEmpty() || Rest == TEXT("星") || Rest == TEXT("星球")))) return P;
		if (!P->bSatellite && (N.Equals(TEXT("home"), ESearchCase::IgnoreCase) || N == TEXT("家") || N == TEXT("母星"))) return P;
		if (P->bSatellite && N.Equals(ThemeOf(P->SatKind).Key, ESearchCase::IgnoreCase)) return P;
	}
	if (N.Equals(TEXT("satellite"), ESearchCase::IgnoreCase) || N.Equals(TEXT("mars"), ESearchCase::IgnoreCase)) return All.Num() > 1 ? All[1] : nullptr;
	return nullptr;
}

FString APlanetWorld::GetPlanetName() const
{
	return bSatellite ? FString(PlanetSatDetail::ThemeOf(SatKind).Name) : FString(TEXT("小星球"));
}

FString APlanetWorld::GetPlanetBlurb() const
{
	return bSatellite ? FString(PlanetSatDetail::ThemeOf(SatKind).Blurb) : FString(TEXT("家：别墅、海滩、码头、草地和传送塔"));
}

FLinearColor APlanetWorld::GetDustColor() const
{
	return bSatellite ? PlanetSatDetail::ThemeOf(SatKind).Dust : FLinearColor(0.9f, 0.9f, 0.88f);
}

float APlanetWorld::GetGravityFactor() const
{
	return bSatellite ? PlanetSatDetail::ThemeOf(SatKind).Gravity : 1.f;
}

bool APlanetWorld::HasWadingWater() const
{
	return bSatellite && PlanetSatDetail::ThemeOf(SatKind).bWade && PlanetSatDetail::ThemeOf(SatKind).Flat > 0.f;
}

float APlanetWorld::GetFlatLevel() const
{
	return bSatellite ? FMath::Max(PlanetSatDetail::ThemeOf(SatKind).Flat, 0.f) : 0.f;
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
	if (Satellites.Num() == 0) return this;
	FVector View = GetActorLocation() + FindSpawnDirection() * Radius;
	if (const APlayerCameraManager* Cam = UGameplayStatics::GetPlayerCameraManager(this, 0)) View = Cam->GetCameraLocation();
	else if (const APawn* Pawn = UGameplayStatics::GetPlayerPawn(this, 0)) View = Pawn->GetActorLocation();
	const APlanetWorld* Best = this;
	double BestD = FVector::Dist(View, GetActorLocation()) - Radius;
	for (const APlanetWorld* S : Satellites)
	{
		if (!S) continue;
		const double D = FVector::Dist(View, S->GetActorLocation()) - S->Radius;
		if (D < BestD) { BestD = D; Best = S; }
	}
	return Best;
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
		// Each world's own air: butterscotch dust, clear ice-blue, lavender, smoky red
		const PlanetSatDetail::FSatTheme& Th = PlanetSatDetail::ThemeOf(For->SatKind);
		Atmosphere->RayleighScattering = Th.Rayleigh;
		Atmosphere->MieScatteringScale = Th.MieScale * K;
		Atmosphere->MieScattering = Th.Mie;
		Atmosphere->MieAbsorptionScale = Th.MieAbsorb * K;
		Atmosphere->SkyLuminanceFactor = Th.Luminance;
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
// A satellite's ground
// ==========================================================================================

float APlanetWorld::SatHeightAt(const FVector& D) const
{
	using namespace PlanetSatDetail;
	const FSatTheme& Th = ThemeOf(SatKind);
	float H = SatRaw(D, Th, Seed, Radius, SatCraters);
	if (!SatSiteDir.IsNearlyZero())
	{
		const float Along = FMath::Acos(FMath::Clamp(float(FVector::DotProduct(D, SatSiteDir)), -1.f, 1.f)) * Radius;
		if (Along < SiteBlend) H = FMath::Lerp(SatSiteH, H, FMath::SmoothStep(SiteFlat, SiteBlend, Along));
	}
	if (!SatPondDir.IsNearlyZero() && Th.Flat > 0.f)
	{
		// A round hollow that the ice fills: a skating pond a short walk from the pad
		const float FromPond = FMath::Acos(FMath::Clamp(float(FVector::DotProduct(D, SatPondDir)), -1.f, 1.f)) * Radius;
		if (FromPond < PondRim) H = FMath::Min(H, FMath::Lerp(Th.Flat - 80.f, H, FMath::SmoothStep(PondRadius, PondRim, FromPond)));
	}
	return Th.Flat > 0.f ? FMath::Max(H, Th.bWade ? Th.Flat - WadeDepth : Th.Flat) : H;
}

FLinearColor APlanetWorld::SatColorAt(const FVector& D, float H, float Slope) const
{
	using namespace PlanetSatDetail;
	const FSatTheme& Th = ThemeOf(SatKind);
	const FVector O = SatOffset(Seed + 9);
	const float V = SatFbm(D * 7.f + O, 3);
	const float V2 = SatFbm(D * 23.f + O, 2) * 0.5f;
	FLinearColor Col = FMath::Lerp(SatRGB(Th.Lo), SatRGB(Th.Hi), FMath::Clamp(V * 2.2f + 0.5f + V2, 0.f, 1.f));
	// darker basins, pale tops
	const float Floor = Th.Flat > 0.f ? Th.Flat : 80.f;
	Col = FMath::Lerp(Col, SatRGB(Th.Basin), (1.f - FMath::SmoothStep(Floor, Floor + 340.f, H)) * 0.55f);
	Col = FMath::Lerp(Col, SatRGB(Th.Cap), FMath::SmoothStep(Th.CapLo, Th.CapHi, H) * 0.6f);
	// crater floors
	for (const FVector4& C : SatCraters)
	{
		const float Cos = FVector::DotProduct(D, FVector(C.X, C.Y, C.Z));
		if (Cos < 0.9f) continue;
		const float X = FMath::Acos(FMath::Clamp(Cos, -1.f, 1.f)) * Radius / C.W;
		Col = FMath::Lerp(Col, SatRGB(Th.CraterFloor), (1.f - FMath::SmoothStep(0.45f, 0.95f, X)) * 0.7f);
	}
	// cliffs: layered strata
	const float Band = 0.5f + 0.5f * FMath::Sin(H / 48.f + V * 5.f);
	const FLinearColor Strata = FMath::Lerp(SatRGB(Th.Strata0), SatRGB(Th.Strata1), Band);
	Col = FMath::Lerp(Col, Strata, FMath::Clamp((Slope - 0.16f) / 0.14f, 0.f, 1.f));
	// the shore of the flat sea
	if (Th.Flat > 0.f) Col = FMath::Lerp(Col, SatRGB(Th.FlatShore), 1.f - FMath::SmoothStep(Th.Flat + 2.f, Th.Flat + 60.f, H));
	return Col;
}

void APlanetWorld::GenerateSatellite()
{
	PlanetLoading::SetStage(TEXT("造邻居星球"), 0.9f); 
	using namespace PlanetSatDetail;
	const FSatTheme& Th = ThemeOf(SatKind);
	EnsureGeneratedComponents();
	bHasHome = false;
	bHasDock = false;
	bSpawnCached = false;

	// No sky of its own: the home planet's sun, sky light, look and atmosphere serve all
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
	for (int32 Tries = 0; Tries < 200 && SatCraters.Num() < Th.Craters; ++Tries)
	{
		const FVector D = R.GetUnitVector();
		const float Cr = R.FRandRange(Th.CraterMin, Th.CraterMax);
		if (!SatSiteDir.IsNearlyZero() && FMath::Acos(FMath::Clamp(float(FVector::DotProduct(D, SatSiteDir)), -1.f, 1.f)) * Radius < Cr * 1.6f + SiteBlend) continue;
		SatCraters.Add(FVector4(D.X, D.Y, D.Z, Cr));
	}
	// 冰霜星: a frozen pond beside the pad (Decor 1 = the ice planet); 樱花星 gets a lily pond there
	if ((Th.Decor == 1 || Th.Decor == 5) && !SatSiteDir.IsNearlyZero())   // 冰霜星's skating pond, 樱花星's lily pond
	{
		FVector Way = FVector::CrossProduct(SatSiteDir, FVector::UpVector).GetSafeNormal();
		if (Way.IsNearlyZero()) Way = FVector::CrossProduct(SatSiteDir, FVector::ForwardVector).GetSafeNormal();
		SatPondDir = FQuat(Way, PondFromPad / Radius).RotateVector(SatSiteDir).GetSafeNormal();
	}
	// The pad stands clear of any sea
	SatSiteH = SatSiteDir.IsNearlyZero() ? 0.f : SatRaw(SatSiteDir, Th, Seed, Radius, SatCraters);
	if (Th.Flat > 0.f) SatSiteH = FMath::Max(SatSiteH, Th.Flat + 90.f);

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
	const FSatTheme& Th = ThemeOf(SatKind);
	UMaterialInterface* VertexMat = LoadMat(TEXT("/Game/Materials/M_Terrain.M_Terrain"), TEXT("/Engine/EngineDebugMaterials/VertexColorMaterial.VertexColorMaterial"));
	UMaterialInterface* LitMat = LoadMat(TEXT("/Game/Materials/M_Lit.M_Lit"), TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	const FString Tag = FString::Printf(TEXT("Sat%d"), SatKind);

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
	auto NewMesh = [this](TObjectPtr<UStaticMeshComponent>& Slot, const TCHAR* Name)
	{
		if (Slot) return;
		Slot = NewObject<UStaticMeshComponent>(this, MakeUniqueObjectName(this, UStaticMeshComponent::StaticClass(), Name), RF_Transient);
		Slot->SetupAttachment(Root);
		Slot->SetMobility(EComponentMobility::Movable);
		Slot->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Slot->SetCastShadow(false);
		Slot->RegisterComponent();
	};
	for (UInstancedStaticMeshComponent* C : SatRocks) if (C) C->DestroyComponent();
	SatRocks.Reset();
	auto AwayFromPad = [&](const FVector& D) { return FMath::Acos(FMath::Clamp(float(FVector::DotProduct(D, SatSiteDir)), -1.f, 1.f)) * Radius; };
	auto Dry = [&](const FVector& D) { return Th.Flat <= 0.f || SatHeightAt(D) > Th.Flat + 15.f; };

	// Rock shapes: a rounded boulder, a flat slab, a tall spire
	struct FShape { FVector Radii; int32 Rings, Segs; int32 Count; float MinS, MaxS; };
	const FShape Shapes[] = {
		{ FVector(60, 52, 40), 7, 10, Th.Boulders, 0.4f, 2.2f },
		{ FVector(90, 70, 22), 5, 10, Th.Slabs, 0.6f, 1.8f },
		{ FVector(38, 34, 240), 9, 8, Th.Spires, 0.7f, 1.4f },
	};
	const FLinearColor RockDark = SatRGB(Th.RockDark), RockLight = SatRGB(Th.RockLight);
	FRandomStream R(Seed + 23);
	for (int32 k = 0; k < UE_ARRAY_COUNT(Shapes); ++k)
	{
		const FShape& S = Shapes[k];
		if (S.Count <= 0) continue;
		B M;
		const FVector Off = SatOffset(Seed + 300 + k);
		PlanetFlora::Rock(M, FVector(0, 0, S.Radii.Z * 0.4f), S.Radii, S.Rings, S.Segs,
			[&](const FVector& D) { return SatFbm(D * 1.5f + Off, 2) * 0.4f; }, RockDark, RockLight, RockLight, 0.f);
		UInstancedStaticMeshComponent* ISM = NewISM(TEXT("SatRocks"), true);
		ISM->SetStaticMesh(M.Build(this, FName(*FString::Printf(TEXT("SM_%sRock%d"), *Tag, k)), VertexMat, true));
		SatRocks.Add(ISM);
		for (int32 Tries = 0, Placed = 0; Tries < S.Count * 8 && Placed < S.Count; ++Tries)
		{
			const FVector D = R.GetUnitVector();
			if (AwayFromPad(D) < SiteBlend + 300.f) continue;
			if (k == 2 && Th.Mesa > 0.f && SatHeightAt(D) > 700.f) continue;   // hoodoos stand in the low ground
			if (SlopeAt(D) > 0.6f || !Dry(D)) continue;
			const float Sc = FMath::Lerp(S.MinS, S.MaxS, FMath::Pow(R.FRand(), 2.f));
			PlaceOnSurface(ISM, D, R.FRandRange(0.f, 360.f), FVector(Sc, Sc * R.FRandRange(0.8f, 1.2f), Sc * R.FRandRange(0.8f, 1.15f)), 10.f * Sc,
				FVector(R.FRandRange(-8.f, 8.f), 0.f, R.FRandRange(-8.f, 8.f)));
			++Placed;
		}
	}

	// Glowing decor in the planet's own space, and (for mushrooms) the unlit stems beside it
	B Glow, Plain;
	auto Frame = [](const FVector& D, FVector& T1, FVector& T2)
	{
		T1 = FVector::CrossProduct(D, FMath::Abs(D.Z) < 0.9f ? FVector::UpVector : FVector::ForwardVector).GetSafeNormal();
		T2 = FVector::CrossProduct(D, T1);
	};
	const int32 Clusters = Th.Decor == 2 ? 64 : Th.Decor == 3 ? 34 : Th.Decor == 1 ? 60 : Th.Decor == 4 ? 80 : Th.Decor == 5 ? 120 : Th.Decor == 6 ? 64 : 46;
	for (int32 Tries = 0, Placed = 0; Tries < 900 && Placed < Clusters; ++Tries)
	{
		const FVector D = R.GetUnitVector();
		const float Along = AwayFromPad(D);
		if (Along < SiteFlat + 400.f) continue;
		if (Placed < 6 && Along > 6000.f) continue;   // the first few near the pad, where you arrive
		if (SlopeAt(D) > 0.5f || !Dry(D)) continue;
		if (Th.Decor == 4 && SatHeightAt(D) > Th.Flat + 170.f) continue;   // coral grows along the shore
		const FVector Base = D * (Radius + SatHeightAt(D) - 12.f);
		FVector T1, T2;
		Frame(D, T1, T2);
		if (Th.Decor == 4)
		{
			// Coral: chunky branching heads in reef colours (each trunk forks twice, a glowing bud on every tip) and
			// round brain corals between them
			static const FColor Reef[] = { FColor(255, 112, 110), FColor(255, 150, 70), FColor(196, 110, 230), FColor(255, 206, 80), FColor(255, 128, 180) };
			const int32 N = R.RandRange(2, 4);
			for (int32 i = 0; i < N; ++i)
			{
				const float A = R.FRandRange(0.f, 2.f * PI);
				const FVector Foot = Base + (T1 * FMath::Cos(A) + T2 * FMath::Sin(A)) * (i == 0 ? 0.f : R.FRandRange(60.f, 200.f));
				const FLinearColor Col = B::VC(Reef[R.RandRange(0, UE_ARRAY_COUNT(Reef) - 1)]);
				if (R.FRand() < 0.35f)
				{
					// brain coral: a squat ridged dome
					const float Rr = R.FRandRange(35.f, 70.f);
					Plain.AddBlob(Foot, FVector(Rr, Rr, Rr * 0.6f), 1, 0.12f, R, [&](const FVector& Nn) { return Col * (0.8f + 0.2f * FMath::Abs(FMath::Sin(Nn.X * 11.f + Nn.Y * 7.f))); });
					continue;
				}
				struct FTwig { FVector From, Dir; float Len, Rad; int32 Depth; };
				TArray<FTwig> Twigs = { { Foot, (D + (T1 * FMath::Cos(A) + T2 * FMath::Sin(A)) * R.FRandRange(0.f, 0.3f)).GetSafeNormal(), R.FRandRange(55.f, 110.f), R.FRandRange(11.f, 17.f), 0 } };
				for (int32 t = 0; t < Twigs.Num(); ++t)
				{
					const FTwig W = Twigs[t];
					Plain.AddFrustum(W.From, W.Rad, W.Rad * 0.75f, W.Len, 7, Col, R, 0.f, false, FRotationMatrix::MakeFromZ(W.Dir).ToQuat());
					const FVector Tip = W.From + W.Dir * W.Len;
					Plain.AddBlob(Tip, FVector(W.Rad * 0.78f), 0, 0.f, R, [&](const FVector&) { return Col; });   // rounds off the joint
					if (W.Depth >= 2)
					{
						Glow.AddBlob(Tip + W.Dir * W.Rad * 0.5f, FVector(W.Rad * 1.1f), 0, 0.1f, R, [](const FVector&) { return FLinearColor::White; });
						continue;
					}
					const int32 Kids = R.RandRange(2, 3);
					for (int32 k = 0; k < Kids; ++k)
					{
						const float B2 = R.FRandRange(0.f, 2.f * PI);
						FVector Out = (W.Dir + (T1 * FMath::Cos(B2) + T2 * FMath::Sin(B2)) * R.FRandRange(0.35f, 0.8f)).GetSafeNormal();
						Twigs.Add({ Tip, Out, W.Len * R.FRandRange(0.6f, 0.85f), W.Rad * 0.72f, W.Depth + 1 });
					}
				}
			}
		}
		else if (Th.Decor == 5)
		{
			// Blossom trees: a dark leaning trunk splitting into boughs, clouds of pink blossom on top
			const int32 N = R.RandRange(2, 4);
			for (int32 i = 0; i < N; ++i)
			{
				const float A = R.FRandRange(0.f, 2.f * PI);
				const FVector Side = T1 * FMath::Cos(A) + T2 * FMath::Sin(A);
				const FVector FootDir = (Base + Side * (i == 0 ? 0.f : R.FRandRange(450.f, 900.f))).GetSafeNormal();
				if (i > 0 && (SlopeAt(FootDir) > 0.5f || !Dry(FootDir))) continue;
				const FVector Foot = FootDir * (Radius + SatHeightAt(FootDir) - 12.f);
				const float Hh = R.FRandRange(420.f, 780.f);
				const FVector Lean = (D + Side * R.FRandRange(0.05f, 0.25f)).GetSafeNormal();
				const FLinearColor Bark = B::VC(92, 62, 56);
				Plain.AddFrustum(Foot, Hh * 0.07f, Hh * 0.045f, Hh * 0.62f, 8, Bark, R, 0.f, false, FRotationMatrix::MakeFromZ(Lean).ToQuat());
				const FVector Fork = Foot + Lean * Hh * 0.6f;
				const int32 Boughs = R.RandRange(3, 4);
				for (int32 b = 0; b < Boughs; ++b)
				{
					const float Ab = A + b * 2.f * PI / Boughs + R.FRandRange(-0.4f, 0.4f);
					const FVector Out = (Lean + (T1 * FMath::Cos(Ab) + T2 * FMath::Sin(Ab)) * R.FRandRange(0.6f, 1.f)).GetSafeNormal();
					const float Len = Hh * R.FRandRange(0.3f, 0.45f);
					Plain.AddFrustum(Fork, Hh * 0.04f, Hh * 0.02f, Len, 6, Bark, R, 0.f, false, FRotationMatrix::MakeFromZ(Out).ToQuat());
					const FVector End = Fork + Out * Len;
					const float Puff = Hh * R.FRandRange(0.2f, 0.28f);
					Glow.AddBlob(End + D * Puff * 0.3f, FVector(Puff, Puff, Puff * 0.75f), 1, 0.18f, R, [](const FVector&) { return FLinearColor::White; });
				}
				Glow.AddBlob(Fork + Lean * Hh * 0.32f, FVector(Hh * 0.3f, Hh * 0.3f, Hh * 0.22f), 1, 0.18f, R, [](const FVector&) { return FLinearColor::White; });
			}
		}
		else if (Th.Decor == 6)
		{
			// Lollipop trees: a white stick and a striped round sweet on top, standing face-on; sugar crystals at the foot
			static const FColor Candy[] = { FColor(255, 120, 170), FColor(120, 220, 190), FColor(255, 214, 90), FColor(190, 150, 255), FColor(255, 150, 90) };
			const int32 N = R.RandRange(1, 3);
			for (int32 i = 0; i < N; ++i)
			{
				const float A = R.FRandRange(0.f, 2.f * PI);
				const FVector Side = T1 * FMath::Cos(A) + T2 * FMath::Sin(A);
				const FVector Foot = Base + Side * (i == 0 ? 0.f : R.FRandRange(150.f, 380.f));
				const float Hh = R.FRandRange(140.f, 360.f), Head = Hh * R.FRandRange(0.22f, 0.32f);
				const FVector Lean = (D + Side * R.FRandRange(0.f, 0.12f)).GetSafeNormal();
				Plain.AddFrustum(Foot, 4.f + Hh * 0.012f, 3.f + Hh * 0.01f, Hh, 8, B::VC(250, 248, 244), R, 0.f, false, FRotationMatrix::MakeFromZ(Lean).ToQuat());
				// the sweet: rings from the rim in, alternating its colour and white, as a flat drum facing sideways
				const FVector Axis = FVector::CrossProduct(Lean, Side).GetSafeNormal();
				const FVector Centre = Foot + Lean * (Hh + Head * 0.9f);
				const FLinearColor Col = B::VC(Candy[R.RandRange(0, UE_ARRAY_COUNT(Candy) - 1)]);
				const float Thick = Head * 0.3f;
				for (int32 Ring = 0; Ring < 5; ++Ring)
				{
					const float Rr = Head * (1.f - Ring * 0.19f);
					const float T = Thick * (1.f + Ring * 0.06f);
					Plain.AddFrustum(Centre - Axis * T * 0.5f, Rr, Rr, T, 18, Ring % 2 == 0 ? Col : B::VC(255, 252, 248), R, 0.f, true, FRotationMatrix::MakeFromZ(Axis).ToQuat());
				}
			}
			// sugar crystals
			for (int32 c = 0; c < 5; ++c)
			{
				const float A = R.FRandRange(0.f, 2.f * PI);
				const FVector Lean = (D + (T1 * FMath::Cos(A) + T2 * FMath::Sin(A)) * R.FRandRange(0.1f, 0.5f)).GetSafeNormal();
				const FVector Foot = Base + (T1 * FMath::Cos(A) + T2 * FMath::Sin(A)) * R.FRandRange(10.f, 60.f);
				const float Hh = R.FRandRange(18.f, 45.f), Rr = Hh * 0.22f;
				Glow.AddFrustum(Foot, Rr, Rr * 0.9f, Hh, 4, FLinearColor::White, R, 0.f, false, FRotationMatrix::MakeFromZ(Lean).ToQuat());
				Glow.AddFrustum(Foot + Lean * Hh, Rr * 0.9f, 0.f, Hh * 0.3f, 4, FLinearColor::White, R, 0.f, false, FRotationMatrix::MakeFromZ(Lean).ToQuat());
			}
		}
		else if (Th.Decor == 2)
		{
			// Giant mushrooms: cream stems, wide glowing caps with a darker gill ring under them
			const int32 N = R.RandRange(1, 4);
			for (int32 i = 0; i < N; ++i)
			{
				const float A = R.FRandRange(0.f, 2.f * PI);
				const FVector Foot = Base + (T1 * FMath::Cos(A) + T2 * FMath::Sin(A)) * (i == 0 ? 0.f : R.FRandRange(160.f, 420.f));
				const FVector Lean = (D + (T1 * FMath::Cos(A) + T2 * FMath::Sin(A)) * R.FRandRange(0.f, 0.18f)).GetSafeNormal();
				const FQuat Q = FRotationMatrix::MakeFromZ(Lean).ToQuat();
				const float Hh = (i == 0 ? R.FRandRange(420.f, 900.f) : R.FRandRange(120.f, 380.f));
				const float Sr = Hh * R.FRandRange(0.05f, 0.075f), Cr = Hh * R.FRandRange(0.34f, 0.5f);
				Plain.AddFrustum(Foot, Sr * 1.4f, Sr, Hh * 0.92f, 10, B::VC(FColor(232, 222, 200)), R, 0.f, false, Q);
				Plain.AddFrustum(Foot + Lean * Hh * 0.86f, Cr * 0.96f, Sr, Hh * 0.08f, 14, B::VC(FColor(150, 110, 140)), R, 0.f, true, Q);   // gills
				Glow.AddFrustum(Foot + Lean * Hh * 0.88f, Cr, Cr * 0.55f, Hh * 0.12f, 14, FLinearColor::White, R, 0.f, true, Q);
				Glow.AddFrustum(Foot + Lean * Hh * 1.f, Cr * 0.55f, 0.f, Hh * 0.1f, 14, FLinearColor::White, R, 0.f, false, Q);
			}
		}
		else
		{
			// Crystals, ice spires or ember shards: a leaning cluster of six-sided prisms with pointed tips
			const bool bIce = Th.Decor == 1, bEmber = Th.Decor == 3;
			const int32 N = R.RandRange(4, bIce ? 9 : 8);
			const float Scale = R.FRandRange(0.7f, 1.6f) * (bEmber ? 0.7f : 1.f);
			for (int32 i = 0; i < N; ++i)
			{
				const float A = R.FRandRange(0.f, 2.f * PI);
				const FVector Lean = (D + (T1 * FMath::Cos(A) + T2 * FMath::Sin(A)) * R.FRandRange(bIce ? 0.05f : 0.15f, bIce ? 0.35f : 0.7f)).GetSafeNormal();
				const FVector Foot = Base + (T1 * FMath::Cos(A) + T2 * FMath::Sin(A)) * R.FRandRange(0.f, 22.f) * Scale;
				const float Rr = R.FRandRange(6.f, 13.f) * Scale * (bIce ? 1.5f : 1.f);
				const float Hh = R.FRandRange(45.f, 120.f) * Scale * (i == 0 ? 1.4f : 1.f) * (bIce ? 3.f : 1.f);
				const FQuat Q = FRotationMatrix::MakeFromZ(Lean).ToQuat();
				Glow.AddFrustum(Foot, Rr, Rr * 0.85f, Hh, 6, FLinearColor::White, R, 0.f, false, Q);
				Glow.AddFrustum(Foot + Lean * Hh, Rr * 0.85f, 0.f, Hh * 0.35f, 6, FLinearColor::White, R, 0.f, false, Q);
			}
		}
		++Placed;
	}
	NewMesh(SatGlow, TEXT("SatGlow"));
	UMaterialInstanceDynamic* GlowMID = MakeLitMID(LitMat, Th.GlowCol, Th.Decor == 1 ? 0.08f : 0.15f, 0.f, Th.GlowEmissive);
	SatGlow->SetStaticMesh(Glow.Build(this, FName(*FString::Printf(TEXT("SM_%sGlow"), *Tag)), GlowMID, false));
	SatGlow->SetMaterial(0, GlowMID);
	if (Plain.Tris.Num() > 0)
	{
		NewMesh(SatDecor, TEXT("SatDecor"));
		SatDecor->SetStaticMesh(Plain.Build(this, FName(*FString::Printf(TEXT("SM_%sDecor"), *Tag)), VertexMat, false));
		SatDecor->SetCastShadow(true);
	}

	// The flat sea: one sphere just above the levelled low ground; higher ground hides the rest of it
	if (Th.Flat > 0.f)
	{
		if (!SatShell)
		{
			SatShell = NewObject<UProceduralMeshComponent>(this, MakeUniqueObjectName(this, UProceduralMeshComponent::StaticClass(), TEXT("SatShell")), RF_Transient);
			SatShell->SetupAttachment(Root);
			SatShell->SetCanEverAffectNavigation(false);
			SatShell->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			SatShell->SetCastShadow(false);
			SatShell->RegisterComponent();
		}
		const float ShellR = Radius + Th.Flat + 4.f;
		TArray<FVector> Verts, Dirs;
		TArray<int32> Tris;
		const bool bLava = Th.Decor == 3;
		BuildCubeSphere(bLava ? 128 : 96, [ShellR](const FVector& D) { return D * ShellR; }, Verts, Tris, Dirs);
		TArray<FLinearColor> Colors;
		if (bLava)
		{
			// Glowing lava under a dark cooling crust: bright veins between the plates (additive, so the dark ground
			// under it shows through the crust). Colours are stored as sqrt for M_Space.
			const FVector O = SatOffset(Seed + 51);
			Colors.SetNumUninitialized(Dirs.Num());
			for (int32 i = 0; i < Dirs.Num(); ++i)
			{
				const FVector& D = Dirs[i];
				const float Vein = FMath::Pow(SatRidged(D * 9.f + O, 3), 3.f);
				const float Heat = 0.35f + 0.65f * FMath::Clamp(SatFbm(D * 3.f + O * 0.5f, 2) * 1.6f + 0.5f, 0.f, 1.f);
				const FLinearColor Crust(0.05f, 0.006f, 0.f), Hot(0.95f, 0.36f, 0.05f), White(1.f, 0.8f, 0.35f);
				FLinearColor C = FMath::Lerp(Crust, Hot, FMath::Clamp(Vein * 1.6f * Heat, 0.f, 1.f));
				C = FMath::Lerp(C, White, FMath::Clamp((Vein - 0.75f) * 3.f, 0.f, 1.f) * Heat);
				Colors[i] = FLinearColor(FMath::Sqrt(C.R), FMath::Sqrt(C.G), FMath::Sqrt(C.B), 1.f);
			}
		}
		SatShell->CreateMeshSection_LinearColor(0, Verts, Tris, Dirs, TArray<FVector2D>(), Colors, TArray<FProcMeshTangent>(), false);
		if (bLava)
		{
			UMaterialInstanceDynamic* LavaMID = UMaterialInstanceDynamic::Create(LoadMat(TEXT("/Game/Materials/M_Space.M_Space"), TEXT("/Engine/EngineDebugMaterials/VertexColorMaterial.VertexColorMaterial")), this);
			LavaMID->SetScalarParameterValue(TEXT("Intensity"), 2.6f);
			SatShell->SetMaterial(0, LavaMID);
		}
		else SatShell->SetMaterial(0, MakeLitMID(LitMat, Th.ShellCol, Th.ShellRough, 0.f, Th.ShellEmissive));
	}
}

// ==========================================================================================
// Spawning
// ==========================================================================================

void APlanetWorld::SpawnSatellite()
{
	using namespace PlanetSatDetail;
	UWorld* World = GetWorld();
	if (!World || !World->IsGameWorld() || bSatellite || Satellites.Num() > 0) return;
	// The first hangs in the sun's path, about 50° up from home, so you see it cross the day sky; the others are
	// spread round the home sky at their own heights and distances
	const FVector Home = FindSpawnDirection();
	const FVector Axis = FVector(0.25f, 1.f, 0.f).GetSafeNormal();
	FVector Along = FVector::CrossProduct(Axis, Home).GetSafeNormal();
	if (Along.IsNearlyZero()) Along = FVector::CrossProduct(Home, FVector::ForwardVector).GetSafeNormal();
	for (int32 k = 0; k < NumThemes; ++k)
	{
		const FSatTheme& Th = Themes[k];
		const float Up = FMath::DegreesToRadians(Th.Up);
		const FVector Dir = FQuat(Home, FMath::DegreesToRadians(Th.Turn)).RotateVector(Home * FMath::Cos(Up) + Along * FMath::Sin(Up)).GetSafeNormal();
		// Its pad looks back at the home planet, 55° up in its sky
		const FVector Tilt = FVector::VectorPlaneProject(Home, Dir).GetSafeNormal();
		const FVector Site = (-Dir * FMath::Cos(FMath::DegreesToRadians(35.f)) + Tilt * FMath::Sin(FMath::DegreesToRadians(35.f))).GetSafeNormal();

		const FTransform Xf(FRotator::ZeroRotator, GetActorLocation() + Dir * Th.Distance);
		APlanetWorld* S = World->SpawnActorDeferred<APlanetWorld>(APlanetWorld::StaticClass(), Xf, this, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (!S) continue;
		S->bSatellite = true;
		S->SatKind = k;
		S->Radius = Th.Radius;
		S->Resolution = Th.Resolution;
		S->Seed = Seed + 7771 + k * 1013;
		S->SatSiteDir = Site;
		S->bSyncRealTime = false;
		S->DayLengthSeconds = 0.f;
		S->FinishSpawning(Xf);
		Satellites.Add(S);
		UE_LOG(LogTemp, Log, TEXT("TinyPlanet: %s is %.1f km away"), *S->GetPlanetName(), Th.Distance / 100000.f);
	}
	for (int32 a = 0; a < Satellites.Num(); ++a)
		for (int32 b = a + 1; b < Satellites.Num(); ++b)
			UE_LOG(LogTemp, Log, TEXT("TinyPlanet: %s - %s %.1f km"), *Satellites[a]->GetPlanetName(), *Satellites[b]->GetPlanetName(),
				FVector::Dist(Satellites[a]->GetActorLocation(), Satellites[b]->GetActorLocation()) / 100000.f);
}
