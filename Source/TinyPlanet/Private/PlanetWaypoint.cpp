// Teleport towers: the model, where they stand, lighting them up, and remembering which are lit.

#include "PlanetWaypoint.h"
#include "PlanetUser.h"
#include "PlanetSkyDeck.h"
#include "PlanetWorld.h"
#include "LowPolyMeshBuilder.h"
#include "PlanetMeshShapes.h"

#include "Components/StaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "ProceduralMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/StaticMesh.h"
#include "Engine/CollisionProfile.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "Misc/ConfigCacheIni.h"

namespace PlanetWaypointDetail
{
	using B = FLowPolyMeshBuilder;

	// Model dimensions (cm, actor space: Z up, X = front)
	constexpr float Tier1R = 155.f, Tier1Top = 15.f, Tier1Bottom = -70.f;
	constexpr float Tier2R = 118.f, Tier2Top = 37.f;
	constexpr float PillarR0 = 36.f, PillarR1 = 22.f, PillarTop = 337.f;
	constexpr float CrystalZ = 440.f;
	constexpr float ArrivalDist = 300.f;
	constexpr float ClearRadius = 330.f;
	constexpr int32 NumSites = 1200;       // candidate spots for the towers away from home: a Fibonacci lattice
	FVector SiteDir(int32 i)
	{
		const float Golden = PI * (3.f - FMath::Sqrt(5.f));
		const float Z = 1.f - 2.f * (i + 0.5f) / NumSites;
		const float Rr = FMath::Sqrt(1.f - Z * Z);
		return FVector(FMath::Cos(Golden * i) * Rr, FMath::Sin(Golden * i) * Rr, Z);
	}   // nothing standing within this of the tower (trees, rocks, walls)
	const TCHAR* ConfigSection = TEXT("TinyPlanet.Waypoints");

	/** Flat-shaded n-gon prism / frustum around +Z. Phase 30 deg on a hexagon puts a flat face towards +X. */
	void Prism(B& M, float Z0, float Z1, float R0, float R1, int32 Sides, float PhaseDeg, const FLinearColor& Col, bool bTop = true)
	{
		auto P = [&](int32 s, float R, float Z)
		{
			const float A = FMath::DegreesToRadians(PhaseDeg + 360.f * s / Sides);
			return FVector(FMath::Cos(A) * R, FMath::Sin(A) * R, Z);
		};
		const FVector Mid(0.f, 0.f, (Z0 + Z1) * 0.5f);
		for (int32 s = 0; s < Sides; ++s)
		{
			const FVector B0 = P(s, R0, Z0), B1 = P(s + 1, R0, Z0), T0 = P(s, R1, Z1), T1 = P(s + 1, R1, Z1);
			M.AddTri(B0, B1, T1, Col, Mid);
			if (R1 > 0.01f) M.AddTri(B0, T1, T0, Col, Mid);
			if (bTop && R1 > 0.01f) M.AddTri(T0, T1, FVector(0.f, 0.f, Z1), Col, FVector(0.f, 0.f, Z1 - 10.f));
		}
	}

	/** A thin glowing strip lying on a (possibly tapered) prism face, from Z0 to Z1. */
	void FaceStrip(B& M, float AngleDeg, float Z0, float Z1, float Apo0, float Apo1, float HalfW, const FLinearColor& Col)
	{
		const float A = FMath::DegreesToRadians(AngleDeg);
		const FVector N(FMath::Cos(A), FMath::Sin(A), 0.f);
		const FVector T(-N.Y, N.X, 0.f);
		const FVector P0 = N * (Apo0 + 0.6f) + FVector(0, 0, Z0), P1 = N * (Apo1 + 0.6f) + FVector(0, 0, Z1);
		const FVector Inside(0.f, 0.f, (Z0 + Z1) * 0.5f);
		M.AddTri(P0 - T * HalfW, P0 + T * HalfW, P1 + T * HalfW, Col, Inside);
		M.AddTri(P0 - T * HalfW, P1 + T * HalfW, P1 - T * HalfW, Col, Inside);
	}

	/** Hexagonal bipyramid (the crystal and its little shards). */
	void Bipyramid(B& M, const FVector& C, float R, float HalfH, int32 Sides, float PhaseDeg, const FLinearColor& Col)
	{
		const FVector Top = C + FVector(0, 0, HalfH), Bot = C - FVector(0, 0, HalfH);
		for (int32 s = 0; s < Sides; ++s)
		{
			const float A0 = FMath::DegreesToRadians(PhaseDeg + 360.f * s / Sides), A1 = FMath::DegreesToRadians(PhaseDeg + 360.f * (s + 1) / Sides);
			const FVector E0 = C + FVector(FMath::Cos(A0) * R, FMath::Sin(A0) * R, 0.f), E1 = C + FVector(FMath::Cos(A1) * R, FMath::Sin(A1) * R, 0.f);
			M.AddTri(E0, E1, Top, Col, C);
			M.AddTri(E1, E0, Bot, Col, C);
		}
	}

	UStaticMeshComponent* NewPart(AActor* Owner, USceneComponent* Parent, const TCHAR* Name, bool bCollide)
	{
		UStaticMeshComponent* C = Owner->CreateDefaultSubobject<UStaticMeshComponent>(Name);
		C->SetupAttachment(Parent);
		C->SetCanEverAffectNavigation(false);
		if (bCollide) C->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
		else
		{
			C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			C->SetCastShadow(false);
		}
		return C;
	}
}

APlanetWaypoint::APlanetWaypoint()
{
	using namespace PlanetWaypointDetail;
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	Root->SetMobility(EComponentMobility::Movable);
	Tier1 = NewPart(this, Root, TEXT("Tier1"), true);
	Tier2 = NewPart(this, Root, TEXT("Tier2"), true);
	Pillar = NewPart(this, Root, TEXT("Pillar"), true);
	Seams = NewPart(this, Root, TEXT("Seams"), false);
	Float = CreateDefaultSubobject<USceneComponent>(TEXT("Float"));
	Float->SetupAttachment(Root);
	Float->SetRelativeLocation(FVector(0.f, 0.f, CrystalZ));
	Crystal = NewPart(this, Float, TEXT("Crystal"), false);
	Ring = NewPart(this, Float, TEXT("Ring"), false);
	Shards = NewPart(this, Float, TEXT("Shards"), false);

	Light = CreateDefaultSubobject<UPointLightComponent>(TEXT("Light"));
	// The light stands still and stays even: the crystal bobs and pulses, but a lamp that breathes makes every
	// shadow edge around it creep (and, in the cartoon style, makes the bands of light on the walls jump).
	Light->SetupAttachment(Root);
	Light->SetRelativeLocation(FVector(0.f, 0.f, CrystalZ));
	Light->SetIntensityUnits(ELightUnits::Lumens);
	Light->SetLightColor(FLinearColor(0.45f, 0.85f, 1.f));
	Light->SetAttenuationRadius(1600.f);
	Light->SetSourceRadius(20.f);
	Light->SetCastShadows(false);
	Light->SetIntensity(0.f);
	Light->SetVisibility(false);
}

void APlanetWaypoint::Init(APlanetWorld* InPlanet, const FString& InId, const FString& InName, const FString& InKind, const FVector& Front)
{
	Planet = InPlanet;
	Id = InId;
	PlaceName = InName;
	Kind = InKind;
	const FVector Up = InPlanet ? (GetActorLocation() - InPlanet->GetPlanetCenter()).GetSafeNormal() : FVector::UpVector;
	FVector F = FVector::VectorPlaneProject(Front, Up).GetSafeNormal();
	if (F.IsNearlyZero()) F = FVector::VectorPlaneProject(FVector::ForwardVector, Up).GetSafeNormal();
	SetActorRotation(FRotationMatrix::MakeFromZX(Up, F).Rotator());
	Time = FMath::FRandRange(0.f, 10.f);
	Build();
}

void APlanetWaypoint::Build()
{
	using namespace PlanetWaypointDetail;
	UMaterialInterface* VertexMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Terrain.M_Terrain"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	UMaterialInterface* GlowMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Glow.M_Glow"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	GlowMID = UMaterialInstanceDynamic::Create(GlowMat, this);
	CrystalMID = UMaterialInstanceDynamic::Create(GlowMat, this);

	const FLinearColor Stone = B::VC(206, 201, 189), StoneDark = B::VC(168, 163, 152), StoneLight = B::VC(228, 224, 214);
	const FLinearColor Band = B::VC(64, 70, 84), Metal = B::VC(150, 160, 176);
	const FLinearColor White = FLinearColor::White;
	const FName Base = *FString::Printf(TEXT("WP_%s"), *Id);

	// Stepped plinth (sunk deep enough to sit on gentle slopes)
	{
		B M;
		Prism(M, Tier1Bottom, Tier1Top - 4.f, Tier1R + 4.f, Tier1R, 6, 30.f, StoneDark);
		Prism(M, Tier1Top - 4.f, Tier1Top, Tier1R, Tier1R - 4.f, 6, 30.f, Stone);
		Tier1->SetStaticMesh(M.Build(this, *(Base.ToString() + TEXT("_T1")), VertexMat, true));
	}
	{
		B M;
		Prism(M, Tier1Top - 2.f, Tier2Top - 3.f, Tier2R, Tier2R - 2.f, 6, 30.f, Stone);
		Prism(M, Tier2Top - 3.f, Tier2Top, Tier2R - 2.f, Tier2R - 5.f, 6, 30.f, StoneLight);
		// Three low kerbs on the upper step's rim, between the corners (front, back-left, back-right)
		Tier2->SetStaticMesh(M.Build(this, *(Base.ToString() + TEXT("_T2")), VertexMat, true));
	}
	// Pillar: dark foot band, tapered shaft, collar and a pointed cap with a metal cradle for the crystal
	{
		B M;
		Prism(M, Tier2Top, Tier2Top + 16.f, PillarR0 + 8.f, PillarR0 + 6.f, 6, 30.f, Band);
		const float Z0 = Tier2Top + 16.f, Z1 = PillarTop - 22.f;
		auto RAt = [&](float Z) { return FMath::Lerp(PillarR0, PillarR1, (Z - Z0) / (PillarTop - Z0)); };
		Prism(M, Z0, Z1, PillarR0, RAt(Z1), 6, 30.f, StoneLight);
		Prism(M, Z1, Z1 + 12.f, RAt(Z1) + 6.f, RAt(Z1) + 6.f, 6, 30.f, Band);
		Prism(M, Z1 + 12.f, PillarTop, RAt(Z1) + 2.f, PillarR1, 6, 30.f, StoneLight);
		Prism(M, PillarTop, PillarTop + 18.f, PillarR1, 4.f, 6, 30.f, Metal);
		// Three thin prongs rising towards the floating crystal
		for (int32 k = 0; k < 3; ++k)
		{
			const float A = FMath::DegreesToRadians(90.f + 120.f * k);
			const FVector Dir(FMath::Cos(A), FMath::Sin(A), 0.f);
			PlanetShapes::Tube(M, { Dir * 18.f + FVector(0, 0, PillarTop - 6.f), Dir * 34.f + FVector(0, 0, PillarTop + 22.f), Dir * 30.f + FVector(0, 0, PillarTop + 48.f) }, 2.2f, 6, Metal);
		}
		Pillar->SetStaticMesh(M.Build(this, *(Base.ToString() + TEXT("_P")), VertexMat, true));
	}
	// Glowing seams: a strip down every face of the shaft and a hexagonal inlay on the upper step
	{
		B M;
		const float Z0 = Tier2Top + 16.f;
		auto Apo = [&](float Z) { return FMath::Lerp(PillarR0, PillarR1, (Z - Z0) / (PillarTop - Z0)) * FMath::Cos(PI / 6.f); };
		for (int32 s = 0; s < 6; ++s)
		{
			const float ZA = Z0 + 18.f, ZB = PillarTop - 34.f;
			FaceStrip(M, 60.f * s, ZA, ZB, Apo(ZA), Apo(ZB), 2.2f, White);
		}
		for (int32 s = 0; s < 6; ++s)
		{
			const float A0 = FMath::DegreesToRadians(30.f + 60.f * s), A1 = FMath::DegreesToRadians(30.f + 60.f * (s + 1));
			auto P = [&](float A, float R) { return FVector(FMath::Cos(A) * R, FMath::Sin(A) * R, Tier2Top + 0.5f); };
			const float Ri = 82.f, Ro = 88.f;
			const FVector Below(0.f, 0.f, Tier2Top - 20.f);
			M.AddTri(P(A0, Ri), P(A1, Ri), P(A1, Ro), White, Below);
			M.AddTri(P(A0, Ri), P(A1, Ro), P(A0, Ro), White, Below);
		}
		Seams->SetStaticMesh(M.Build(this, *(Base.ToString() + TEXT("_S")), GlowMat, false));
		Seams->SetMaterial(0, GlowMID);
	}
	// Floating crystal, ring and three shards
	{
		B M;
		Bipyramid(M, FVector::ZeroVector, 24.f, 46.f, 6, 0.f, White);
		Crystal->SetStaticMesh(M.Build(this, *(Base.ToString() + TEXT("_C")), GlowMat, false));
		Crystal->SetMaterial(0, CrystalMID);
	}
	{
		B M;
		PlanetShapes::Tube(M, PlanetShapes::Arc(FVector::ZeroVector, 66.f, FVector::ForwardVector, FVector::RightVector, 0.f, 360.f - 7.5f, 47), 2.4f, 8, White, true);
		PlanetShapes::Tube(M, PlanetShapes::Arc(FVector::ZeroVector, 76.f, FVector::ForwardVector, FVector::RightVector, 20.f, 160.f, 24), 1.2f, 6, White);
		PlanetShapes::Tube(M, PlanetShapes::Arc(FVector::ZeroVector, 76.f, FVector::ForwardVector, FVector::RightVector, 200.f, 340.f, 24), 1.2f, 6, White);
		Ring->SetStaticMesh(M.Build(this, *(Base.ToString() + TEXT("_R")), GlowMat, false));
		Ring->SetMaterial(0, GlowMID);
	}
	{
		B M;
		for (int32 k = 0; k < 3; ++k)
		{
			const float A = FMath::DegreesToRadians(120.f * k);
			Bipyramid(M, FVector(FMath::Cos(A) * 100.f, FMath::Sin(A) * 100.f, (k - 1) * 10.f), 5.f, 12.f, 4, 45.f, White);
		}
		Shards->SetStaticMesh(M.Build(this, *(Base.ToString() + TEXT("_Sh")), GlowMat, false));
		Shards->SetMaterial(0, CrystalMID);
	}
	SetActive(bActive, false);
}

void APlanetWaypoint::SetActive(bool bOn, bool bCelebrate)
{
	bActive = bOn;
	if (bCelebrate) Burst = 1.f;
	else Glow = bOn ? 1.f : 0.f;
	Light->SetVisibility(bOn);
}

FVector APlanetWaypoint::GetArrivalFeet(FVector& OutFacing) const
{
	using namespace PlanetWaypointDetail;
	const FVector Up = GetActorUpVector(), F = GetActorForwardVector();
	FVector Feet = GetActorLocation() + F * ArrivalDist;
	if (bElevated)
	{
		Feet += Up * 4.f;
	}
	else if (const APlanetWorld* P = Planet.Get())
	{
		const FVector D = (Feet - P->GetPlanetCenter()).GetSafeNormal();
		Feet = P->GetSurfacePoint(D);
	}
	// Face along the front, turned so the tower stands at the side of the view rather than behind the camera
	OutFacing = F.RotateAngleAxis(100.f, Up);
	return Feet;
}

FVector APlanetWaypoint::GetBeacon() const
{
	return Float->GetComponentLocation();
}

void APlanetWaypoint::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Time += DeltaSeconds;
	Glow = FMath::FInterpConstantTo(Glow, bActive ? 1.f : 0.f, DeltaSeconds, 0.8f);
	Burst = FMath::Max(0.f, Burst - DeltaSeconds * 0.6f);
	const float Ease = Glow * Glow * (3.f - 2.f * Glow);
	const float Spin = FMath::Lerp(0.25f, 1.f, Ease);

	Float->SetRelativeLocation(FVector(0.f, 0.f, PlanetWaypointDetail::CrystalZ + FMath::Sin(Time * 1.3f) * 7.f * Spin + Burst * 25.f));
	Crystal->SetRelativeRotation(FRotator(0.f, Time * 38.f * Spin + Burst * 400.f, 0.f));
	Ring->SetRelativeRotation(FRotator(18.f + FMath::Sin(Time * 0.7f) * 10.f, -Time * 22.f * Spin, 8.f));
	Ring->SetRelativeScale3D(FVector(1.f + Burst * 0.6f));
	Shards->SetRelativeRotation(FRotator(0.f, -Time * 30.f * Spin, 0.f));

	const float Pulse = 0.88f + 0.12f * FMath::Sin(Time * 2.2f);
	const FLinearColor Dormant(0.05f, 0.07f, 0.09f), Lit(0.3f, 1.25f, 1.9f);
	GlowMID->SetVectorParameterValue(TEXT("Color"), FMath::Lerp(Dormant, Lit, Ease) * (Pulse + Burst * 4.f));
	const FLinearColor CDormant(0.14f, 0.18f, 0.24f), CLit(0.55f, 1.7f, 2.6f);
	CrystalMID->SetVectorParameterValue(TEXT("Color"), FMath::Lerp(CDormant, CLit, Ease) * (Pulse + Burst * 5.f));
	const float Lumens = 1600.f * Ease + Burst * 9000.f;
	if (!FMath::IsNearlyEqual(Light->Intensity, Lumens, 0.5f)) Light->SetIntensity(Lumens);
}

// ------------------------------------------------------------------------------------------
// Placement
// ------------------------------------------------------------------------------------------

namespace PlanetWaypointDetail
{
	struct FSite { FVector Dir; FString Id, Name, Kind; FVector Front; };

	/** Is there room for a tower here: on land, flat, nothing standing within ClearRadius? */
	bool IsClear(const APlanetWorld* P, const FVector& D)
	{
		const FVector C = P->GetPlanetCenter();
		const float R = P->GetRadius();
		const FVector Surface = P->GetSurfacePoint(D);
		const float H = P->GetGroundHeight(Surface);
		if (H < 60.f) return false;
		FVector T1 = FVector::CrossProduct(D, FMath::Abs(D.Z) < 0.9f ? FVector::UpVector : FVector::ForwardVector).GetSafeNormal();
		FVector T2 = FVector::CrossProduct(D, T1);
		for (int32 k = 0; k < 8; ++k)
		{
			const float A = PI * 2.f * k / 8.f;
			for (float Dist : { 200.f, ClearRadius + 20.f })
			{
				const FVector SD = (D + (T1 * FMath::Cos(A) + T2 * FMath::Sin(A)) * (Dist / R)).GetSafeNormal();
				const float SH = P->GetGroundHeight(C + SD * R);
				if (SH < 40.f || FMath::Abs(SH - H) > 30.f) return false;
			}
		}
		// Nothing solid in a box around the spot except the ground itself
		TArray<FOverlapResult> Hits;
		FCollisionObjectQueryParams Obj;
		Obj.AddObjectTypesToQuery(ECC_WorldStatic);
		Obj.AddObjectTypesToQuery(ECC_WorldDynamic);
		Obj.AddObjectTypesToQuery(ECC_PhysicsBody);
		Obj.AddObjectTypesToQuery(ECC_Vehicle);
		const FQuat Q = FRotationMatrix::MakeFromZ(D).ToQuat();
		P->GetWorld()->OverlapMultiByObjectType(Hits, Surface + D * 260.f, Q, Obj, FCollisionShape::MakeBox(FVector(ClearRadius, ClearRadius, 250.f)));
		for (const FOverlapResult& O : Hits)
		{
			if (Cast<UProceduralMeshComponent>(O.GetComponent())) continue;   // terrain / sea
			return false;
		}
		return true;
	}

	/** Nearest clear spot on rings around Around (cm), searching outwards. */
	bool FindClearNear(const APlanetWorld* P, const FVector& Around, float MinR, float MaxR, FVector& OutDir)
	{
		const FVector C = P->GetPlanetCenter();
		const float R = P->GetRadius();
		const FVector D0 = (Around - C).GetSafeNormal();
		const FVector T1 = FVector::CrossProduct(D0, FMath::Abs(D0.Z) < 0.9f ? FVector::UpVector : FVector::ForwardVector).GetSafeNormal();
		const FVector T2 = FVector::CrossProduct(D0, T1);
		for (float Ring = MinR; Ring <= MaxR; Ring += 120.f)
		{
			const int32 N = FMath::Clamp(FMath::RoundToInt(2.f * PI * Ring / 140.f), 12, 64);
			for (int32 k = 0; k < N; ++k)
			{
				const float A = 2.f * PI * k / N;
				const FVector D = (D0 + (T1 * FMath::Cos(A) + T2 * FMath::Sin(A)) * (Ring / R)).GetSafeNormal();
				if (IsClear(P, D)) { OutDir = D; return true; }
			}
		}
		return false;
	}

	float ArcCm(const APlanetWorld* P, const FVector& A, const FVector& B)
	{
		return FMath::Acos(FMath::Clamp(FVector::DotProduct(A, B), -1.f, 1.f)) * P->GetRadius();
	}

	TSet<FString> LoadUnlocked()
	{
		TSet<FString> Out;
		FString S;
		if (GConfig && GConfig->GetString(*PlanetUser::Section(ConfigSection), TEXT("Unlocked"), S, GGameUserSettingsIni))
		{
			TArray<FString> Parts;
			S.ParseIntoArray(Parts, TEXT(","), true);
			for (const FString& Part : Parts) Out.Add(Part.TrimStartAndEnd());
		}
		return Out;
	}
}

void APlanetWaypoint::SaveUnlocked(const TArray<APlanetWaypoint*>& All)
{
	using namespace PlanetWaypointDetail;
	TSet<FString> Ids = LoadUnlocked();   // keep towers this run didn't place (another planet seed)
	for (const APlanetWaypoint* W : All) if (W && W->IsActive()) Ids.Add(W->GetId());
	if (!GConfig) return;
	GConfig->SetString(*PlanetUser::Section(ConfigSection), TEXT("Unlocked"), *FString::Join(Ids.Array(), TEXT(",")), GGameUserSettingsIni);
	GConfig->Flush(false, GGameUserSettingsIni);
}

void APlanetWaypoint::LitSiteDirs(TArray<FVector>& Out)
{
	using namespace PlanetWaypointDetail;
	for (const FString& Id : LoadUnlocked())
	{
		if (Id.Len() < 2 || Id[0] != TCHAR('s') || !Id.Mid(1).IsNumeric()) continue;
		const int32 i = FCString::Atoi(*Id.Mid(1));
		if (i >= 0 && i < NumSites) Out.Add(SiteDir(i));
	}
}

void APlanetWaypoint::SpawnAll(APlanetWorld* P, TArray<APlanetWaypoint*>& Out)
{
	using namespace PlanetWaypointDetail;
	if (!P || !P->HasHome()) return;
	const FVector C = P->GetPlanetCenter();
	const float R = P->GetRadius();
	const FVector HomeD = (P->GetHomeLocation() - C).GetSafeNormal();
	TArray<FSite> Sites;

	// 1) Beside the villa, a little away from the doorstep and facing it
	{
		const FVector Door = P->GetHomeDoorstep();
		FVector D;
		if (FindClearNear(P, Door + P->GetHomeRight() * 300.f, 300.f, 2600.f, D))
			Sites.Add({ D, TEXT("home"), TEXT("别墅"), TEXT("家门口"), Door - P->GetSurfacePoint(D) });
	}
	// 2) On the shore next to the dock
	{
		FVector Spot, Facing;
		FVector D;
		if (P->GetDockSpot(Spot, Facing) && FindClearNear(P, Spot, 400.f, 3000.f, D))
			Sites.Add({ D, TEXT("dock"), TEXT("码头"), TEXT("码头 · 小船停在这里"), Spot - P->GetSurfacePoint(D) });
	}

	// 3) Spread over the rest of the planet: a Fibonacci lattice of candidates, picked farthest-first
	struct FCand { FVector Dir; int32 Index; };
	TArray<FCand> Cands;
	for (int32 i = 0; i < NumSites; ++i)
	{
		const FVector D = SiteDir(i);
		bool bNear = false;
		for (const FSite& S : Sites) if (ArcCm(P, D, S.Dir) < 4500.f) bNear = true;
		if (ArcCm(P, D, HomeD) < 4500.f) bNear = true;
		if (!bNear && IsClear(P, D)) Cands.Add({ D, i });
	}
	const int32 Wanted = 6;
	TArray<FCand> Picked;
	// Towers already lit in the save go first (in the same farthest-first order), so they stay put even if the
	// land around has changed a little since; the rest are picked from all the candidates.
	const TSet<FString> Lit = LoadUnlocked();
	auto IsLit = [&](const FCand& Cd) { return Lit.Contains(FString::Printf(TEXT("s%d"), Cd.Index)); };
	for (int32 n = 0; n < Wanted && Cands.Num() > 0; ++n)
	{
		bool bAnyLit = false;
		for (const FCand& Cd : Cands) bAnyLit |= IsLit(Cd);
		int32 Best = INDEX_NONE;
		float BestD = 0.f;
		for (int32 c = 0; c < Cands.Num(); ++c)
		{
			if (bAnyLit && !IsLit(Cands[c])) continue;
			float MinD = ArcCm(P, Cands[c].Dir, HomeD);
			for (const FSite& S : Sites) MinD = FMath::Min(MinD, ArcCm(P, Cands[c].Dir, S.Dir));
			for (const FCand& Pk : Picked) MinD = FMath::Min(MinD, ArcCm(P, Cands[c].Dir, Pk.Dir));
			if (MinD > BestD) { BestD = MinD; Best = c; }
		}
		if (Best == INDEX_NONE || BestD < 5000.f) break;
		Picked.Add(Cands[Best]);
		Cands.RemoveAtSwap(Best);
	}

	// Name each by what is around it
	struct FPool { const TCHAR* Kind; TArray<const TCHAR*> Names; int32 Next = 0; };
	FPool Cape   { TEXT("海角 · 三面临海"),     { TEXT("落日海角"), TEXT("浪尖岬"), TEXT("孤帆海岬") } };
	FPool Coast  { TEXT("海岸 · 走几步就是海"), { TEXT("白沙海岸"), TEXT("潮汐海岸"), TEXT("珊瑚湾"), TEXT("贝壳滩") } };
	FPool Forest { TEXT("林间 · 四周都是树"),   { TEXT("松风林地"), TEXT("云杉谷地"), TEXT("静谧林间") } };
	FPool Far    { TEXT("星球背面 · 离家最远"), { TEXT("星球背面") } };
	FPool Polar  { TEXT("南极 · 冰雪覆盖"),     { TEXT("南极冰原") } };
	FPool Plain  { TEXT("草原 · 开阔平坦"),     { TEXT("晴空草原"), TEXT("远风原野"), TEXT("花海平原"), TEXT("微风坡地"), TEXT("青石高地") } };
	UInstancedStaticMeshComponent* Trees = nullptr;
	for (UActorComponent* AC : P->GetComponents())
		if (AC->GetName().StartsWith(TEXT("TreeCollision"))) Trees = Cast<UInstancedStaticMeshComponent>(AC);

	for (const FCand& Pk : Picked)
	{
		const FVector D = Pk.Dir;
		const FVector T1 = FVector::CrossProduct(D, FMath::Abs(D.Z) < 0.9f ? FVector::UpVector : FVector::ForwardVector).GetSafeNormal();
		const FVector T2 = FVector::CrossProduct(D, T1);
		int32 Sea = 0, Samples = 0;
		for (float Dist : { 1500.f, 3000.f })
			for (int32 k = 0; k < 12; ++k)
			{
				const float A = 2.f * PI * k / 12.f;
				const FVector SD = (D + (T1 * FMath::Cos(A) + T2 * FMath::Sin(A)) * (Dist / R)).GetSafeNormal();
				Sea += P->GetGroundHeight(C + SD * R) < 0.f ? 1 : 0;
				++Samples;
			}
		const float SeaFrac = float(Sea) / Samples;
		int32 TreeCount = 0;
		if (Trees) TreeCount = Trees->GetInstancesOverlappingSphere(P->GetSurfacePoint(D), 1500.f, true).Num();

		FPool* Pool = &Plain;
		if (D.Z < -0.86f) Pool = &Polar;
		else if (SeaFrac >= 0.5f) Pool = &Cape;
		else if (SeaFrac >= 0.17f) Pool = &Coast;
		else if (TreeCount >= 5) Pool = &Forest;
		else if (FVector::DotProduct(D, HomeD) < -0.75f) Pool = &Far;
		if (Pool->Next >= Pool->Names.Num()) Pool = &Plain;
		const FString Name = Pool->Next < Pool->Names.Num() ? FString(Pool->Names[Pool->Next++]) : FString::Printf(TEXT("传送塔 %d"), Sites.Num() + 1);

		// Face the villa (along the great circle towards home), so arriving shows the way back
		FVector Front = FVector::VectorPlaneProject(HomeD - D, D);
		if (Front.IsNearlyZero()) Front = T1;
		Sites.Add({ D, FString::Printf(TEXT("s%d"), Pk.Index), Name, Pool->Kind, Front });
	}

	const TSet<FString> Unlocked = LoadUnlocked();
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Params.ObjectFlags |= RF_Transient;
	for (const FSite& S : Sites)
	{
		const FVector Pos = P->GetSurfacePoint(S.Dir);
		APlanetWaypoint* W = P->GetWorld()->SpawnActor<APlanetWaypoint>(APlanetWaypoint::StaticClass(), FTransform(FRotationMatrix::MakeFromZ(S.Dir).Rotator(), Pos), Params);
		if (!W) continue;
		W->bActive = S.Id == TEXT("home") || Unlocked.Contains(S.Id);
		W->Init(P, S.Id, S.Name, S.Kind, S.Front);
		Out.Add(W);
	}
	// On the sky deck: always lit, so the star map can take you straight up there
	if (const APlanetSkyDeck* Deck = P->GetSkyDeck())
	{
		FVector Pos, Front;
		Deck->GetTowerSpot(Pos, Front);
		if (APlanetWaypoint* W = P->GetWorld()->SpawnActor<APlanetWaypoint>(APlanetWaypoint::StaticClass(), FTransform(FRotationMatrix::MakeFromZ(Deck->GetUp()).Rotator(), Pos), Params))
		{
			W->bActive = true;
			W->bElevated = true;
			W->Init(P, TEXT("sky"), TEXT("空中平台"), TEXT("空中平台 · 离地三十多米"), Front);
			Out.Add(W);
		}
	}
	UE_LOG(LogTemp, Log, TEXT("Waypoints: placed %d (%d candidates)"), Out.Num(), Cands.Num() + Picked.Num());
}
