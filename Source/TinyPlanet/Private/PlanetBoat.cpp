#include "PlanetBoat.h"
#include "PlanetWorld.h"
#include "SmoothMesh.h"

#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace PlanetBoatDetail
{
	using namespace SmoothMesh;

	constexpr float RootZ = 16.f;          // collision box centre above the waterline
	constexpr float BoxHalfZ = 30.f;
	constexpr float MaxForward = 1500.f;   // cm/s (54 km/h)
	constexpr float MaxBoost = 2300.f;     // ~83 km/h with Shift
	constexpr float MaxReverse = 450.f;
	constexpr float Accel = 650.f, BoostAccel = 950.f, Drag = 260.f, ReverseThrust = 900.f;
	constexpr float TurnRate = 50.f;       // deg/s at full rudder and cruising speed
	constexpr float Floor = 4.f;           // cockpit floor above the waterline
	constexpr float Wall = 4.5f;           // hull wall thickness
	constexpr float Stern = -220.f, Bow = 220.f;

	// Hull lines as functions of T (0 = transom, 1 = bow)
	float HalfBeamAt(float T)
	{
		const float U = T < 0.4f ? (T - 0.4f) / 1.2f : (T - 0.4f) / 0.6f;
		const float Q = T < 0.4f ? 0.5f : 0.6f;
		return FMath::Max(88.f * FMath::Pow(FMath::Max(0.f, 1.f - U * U), Q), 0.2f);
	}
	float GunwaleAt(float T) { return 52.f + 18.f * FMath::Pow(T, 2.5f); }
	float KeelAt(float T) { return T < 0.6f ? -26.f : -26.f + 70.f * FMath::Pow((T - 0.6f) / 0.4f, 2.2f); }
	float OpenAt(float T) { return 1.f - FMath::SmoothStep(0.70f, 0.77f, T); }   // cockpit aft, foredeck forward
	float TAt(float X) { return (X - Stern) / (Bow - Stern); }

	enum EM : uint8 { White, Bottom, Stripe, Rail, Inside, Teak, Cushion, Glass, Steel, Black, Accent, Red, Green, Lamp, NumMats };
}

APlanetBoat::APlanetBoat()
{
	using namespace PlanetBoatDetail;
	PrimaryActorTick.bCanEverTick = true;

	Box = CreateDefaultSubobject<UBoxComponent>(TEXT("Collision"));
	Box->InitBoxExtent(FVector(HalfLength, HalfBeam, BoxHalfZ));
	Box->SetCollisionProfileName(TEXT("BlockAll"));
	Box->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	Box->SetMobility(EComponentMobility::Movable);
	Box->SetCanEverAffectNavigation(false);
	RootComponent = Box;

	Hull = CreateDefaultSubobject<USceneComponent>(TEXT("Hull"));
	Hull->SetupAttachment(Box);
	Hull->SetRelativeLocation(FVector(0.f, 0.f, -RootZ));

	MotorPivot = CreateDefaultSubobject<USceneComponent>(TEXT("MotorPivot"));
	MotorPivot->SetupAttachment(Hull);
	MotorPivot->SetRelativeLocation(FVector(-226.f, 0.f, 46.f));

	PropPivot = CreateDefaultSubobject<USceneComponent>(TEXT("PropPivot"));
	PropPivot->SetupAttachment(MotorPivot);
	PropPivot->SetRelativeLocation(FVector(-24.f, 0.f, -78.f));

	SternLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("SternLight"));
	SternLight->SetupAttachment(Hull);
	SternLight->SetRelativeLocation(FVector(-205.f, -62.f, 112.f));
	SternLight->SetIntensityUnits(ELightUnits::Lumens);
	SternLight->SetIntensity(600.f);
	SternLight->SetAttenuationRadius(900.f);
	SternLight->SetLightColor(FLinearColor(1.f, 0.9f, 0.75f));
	SternLight->SetCastShadows(false);
	SternLight->SetVisibility(false);
}

FVector APlanetBoat::GetSeatOffset() const
{
	// Driver's seat (starboard, behind the console); relative to the Hull component (waterline = 0)
	return FVector(-15.f, 38.f, 52.f);
}

float APlanetBoat::DepthAt(const FVector& WorldPos) const
{
	const APlanetWorld* P = Planet.Get();
	return P ? -P->GetGroundHeight(WorldPos) : 1000.f;
}

void APlanetBoat::Init(APlanetWorld* InPlanet, const FVector& WaterPoint, const FVector& Forward)
{
	using namespace PlanetBoatDetail;
	Planet = InPlanet;
	const FVector Center = InPlanet->GetPlanetCenter();
	const FVector Up = (WaterPoint - Center).GetSafeNormal();
	Heading = FVector::VectorPlaneProject(Forward, Up).GetSafeNormal();
	SetActorLocationAndRotation(Center + Up * (InPlanet->GetRadius() + RootZ), FRotationMatrix::MakeFromXZ(Heading, Up).ToQuat(),
		false, nullptr, ETeleportType::TeleportPhysics);
	Clock = FMath::FRand() * 10.f;
	BuildMeshes();
	RememberStart();
}

USceneComponent* APlanetBoat::GetSeatParent() const
{
	return Hull;
}

void APlanetBoat::BuildMeshes()
{
	using namespace PlanetBoatDetail;

	TArray<FB> HullB, MotorB, PropB;
	HullB.SetNum(NumMats);
	MotorB.SetNum(NumMats);
	PropB.SetNum(NumMats);

	// ---------------- Hull: one closed U-shaped section swept from transom to bow ----------------
	{
		const int32 M = 12;      // samples per quarter curve
		const int32 NR = 60;     // sections along the hull
		TArray<uint8> Code;      // 0 outer, 1 rail, 2 inner
		TArray<FVector> G;
		TArray<float> RowOpen;

		auto Section = [&](float X, TArray<FVector>& Out, bool bCodes)
		{
			const float T = TAt(X);
			const float B = HalfBeamAt(T), Gw = GunwaleAt(T), K = KeelAt(T), Open = OpenAt(T);
			const float Tw = Wall * FMath::Clamp(B / 20.f, 0.05f, 1.f);
			const float Wi = FMath::Max(B - Tw, 0.05f);
			const float Fz = FMath::Min(Floor, Gw - 2.f);
			auto Outer = [&](int32 k, float Side)
			{
				const float Th = 0.5f * PI * k / M;
				const float y = B * FMath::Pow(FMath::Max(0.f, FMath::Sin(Th)), 2.f / 2.2f);
				const float r = y / B;
				const float z = Gw - (Gw - K) * FMath::Pow(FMath::Max(0.f, FMath::Cos(Th)), 2.f / 2.2f) + 12.f * r * (1.f - FMath::Pow(r, 4.f)) * (K < 0.f ? 1.f : 0.3f);
				return FVector(X, y * Side, z);
			};
			auto Inner = [&](int32 k, float Side)
			{
				const float Th = 0.5f * PI * k / M;
				const float e = 2.f / 4.f;
				const float yIn = Wi * FMath::Pow(FMath::Max(0.f, FMath::Sin(Th)), e);
				const float zIn = Fz + (Gw - 1.f - Fz) * (1.f - FMath::Pow(FMath::Max(0.f, FMath::Cos(Th)), e));
				const float yDeck = Wi * float(k) / M;
				const float zDeck = Gw + 1.2f + 3.f * (1.f - FMath::Square(yDeck / Wi));
				return FVector(X, FMath::Lerp(yDeck, yIn, Open) * Side, FMath::Lerp(zDeck, zIn, Open));
			};
			auto Add = [&](const FVector& P, uint8 C) { Out.Add(P); if (bCodes) Code.Add(C); };
			for (int32 k = 0; k <= M; ++k) Add(Outer(k, 1.f), 0);
			Add(FVector(X, B + 1.4f, Gw - 2.f), 1);
			Add(FVector(X, B - 0.4f, Gw + 1.2f), 1);
			Add(FVector(X, Wi + 0.4f, Gw + 1.2f), 1);
			for (int32 k = M; k >= 0; --k) Add(Inner(k, 1.f), 2);
			for (int32 k = 1; k <= M; ++k) Add(Inner(k, -1.f), 2);
			Add(FVector(X, -(Wi + 0.4f), Gw + 1.2f), 1);
			Add(FVector(X, -(B - 0.4f), Gw + 1.2f), 1);
			Add(FVector(X, -(B + 1.4f), Gw - 2.f), 1);
			for (int32 k = M; k >= 1; --k) Add(Outer(k, -1.f), 0);
			RowOpen.Add(Open);
		};

		TArray<FVector> Rows;
		Section(Stern, Rows, true);
		const int32 NU = Rows.Num();
		// Transom: a flat cap (pole at the section's centre)
		FVector Cen = FVector::ZeroVector;
		for (const FVector& P : Rows) Cen += P;
		Cen /= float(NU);
		for (int32 u = 0; u < NU; ++u) G.Add(Cen);
		RowOpen.Insert(1.f, 0);
		G.Append(Rows);
		for (int32 r = 1; r < NR; ++r)
		{
			Rows.Reset();
			const float A = float(r) / (NR - 1);
			Section(FMath::Lerp(Stern, Bow, 1.f - FMath::Square(1.f - A) * 0.15f - (1.f - A) * 0.85f), Rows, false);
			G.Append(Rows);
		}
		const int32 NV = G.Num() / NU;

		SurfacePick([&](int32 u, int32 v) -> FB&
		{
			const int32 u1 = (u + 1) % NU;
			const float Z = (G[v * NU + u].Z + G[v * NU + u1].Z + G[(v + 1) * NU + u].Z + G[(v + 1) * NU + u1].Z) * 0.25f;
			const uint8 C0 = Code[u], C1 = Code[u1];
			if (v > 0 && (C0 == 2 || C1 == 2))
			{
				if (RowOpen[v] < 0.5f) return HullB[White];                 // foredeck
				return Z < Floor + 3.f ? HullB[Teak] : HullB[Inside];       // cockpit floor / walls
			}
			if (v > 0 && (C0 == 1 || C1 == 1)) return HullB[Rail];          // rub rail and gunwale cap
			if (Z < 5.f) return HullB[Bottom];
			if (Z < 12.f) return HullB[Stripe];
			return HullB[White];
		}, G, NU, NV);
	}

	auto W = [](float X) { return HalfBeamAt(TAt(X)) - Wall; };
	const float G0 = GunwaleAt(0.f);

	// Inner face of the transom, stern bench with cushion
	RoundBox(HullB[Inside], FVector(-216.f, 0, (Floor + G0) * 0.5f), FVector(2.5f, W(-216.f) - 0.5f, (G0 - Floor) * 0.5f), 1.f);
	RoundBox(HullB[White], FVector(-192.f, 0, Floor + 17.f), FVector(22.f, W(-192.f) - 1.f, 17.f), 3.f);
	RoundBox(HullB[Cushion], FVector(-192.f, 0, Floor + 37.f), FVector(20.f, W(-192.f) - 5.f, 3.5f), 3.f);
	RoundBox(HullB[Cushion], FVector(-212.f, 0, Floor + 52.f), FVector(3.f, W(-212.f) - 8.f, 10.f), 2.5f, FRotator(10.f, 0, 0));

	// Two helm seats on pedestals
	for (const float Y : { 38.f, -38.f })
	{
		Capsule(HullB[Steel], FVector(-15.f, Y, Floor), FVector(-15.f, Y, 35.f), 3.5f, 3.5f, 12);
		RoundBox(HullB[White], FVector(-15.f, Y, 35.f), FVector(15.f, 16.f, 2.f), 1.5f);
		RoundBox(HullB[Cushion], FVector(-15.f, Y, 40.5f), FVector(16.f, 17.f, 4.f), 3.f);
		RoundBox(HullB[Cushion], FVector(-31.f, Y, 59.f), FVector(3.5f, 16.f, 14.f), 3.f, FRotator(10.f, 0, 0));
	}

	// Helm console (starboard) with dash, gauges, windshield and wheel
	{
		const float CY = 40.f;
		RoundBox(HullB[White], FVector(52.f, CY, Floor + 40.f), FVector(16.f, 19.f, 40.f), 4.f);
		RoundBox(HullB[Black], FVector(36.6f, CY, 74.f), FVector(1.f, 15.f, 7.f), 1.f, FRotator(-20.f, 0, 0));
		for (const float GY : { -6.f, 6.f })
		{
			Ellipsoid(HullB[Steel], FVector(36.f, CY + GY, 77.f), FVector(0.8f, 2.6f, 2.6f), FRotator(-20.f, 0, 0), 14, 6);
			Ellipsoid(HullB[Lamp], FVector(35.6f, CY + GY, 77.2f), FVector(0.5f, 2.0f, 2.0f), FRotator(-20.f, 0, 0), 14, 6);
		}
		RoundBox(HullB[Glass], FVector(60.f, CY, 96.f), FVector(1.f, 20.f, 13.f), 0.8f, FRotator(28.f, 0, 0));
		RoundBox(HullB[Steel], FVector(56.4f, CY, 84.5f), FVector(1.6f, 20.5f, 1.2f), 0.6f, FRotator(28.f, 0, 0));

		// Wheel: ring of capsules facing the driver
		const FVector Wc(29.f, CY, 80.f);
		const FVector N = FVector(-FMath::Cos(FMath::DegreesToRadians(35.f)), 0.f, FMath::Sin(FMath::DegreesToRadians(35.f)));
		const FVector U(0, 1, 0);
		const FVector V = FVector::CrossProduct(N, U).GetSafeNormal();
		const float R = 13.f;
		const int32 Seg = 16;
		for (int32 i = 0; i < Seg; ++i)
		{
			const float A0 = 2.f * PI * i / Seg, A1 = 2.f * PI * (i + 1) / Seg;
			Capsule(HullB[Black], Wc + (U * FMath::Cos(A0) + V * FMath::Sin(A0)) * R, Wc + (U * FMath::Cos(A1) + V * FMath::Sin(A1)) * R, 1.3f, 1.3f, 8);
		}
		for (int32 i = 0; i < 3; ++i)
		{
			const float A = 2.f * PI * i / 3.f + PI * 0.5f;
			Capsule(HullB[Steel], Wc, Wc + (U * FMath::Cos(A) + V * FMath::Sin(A)) * R, 0.8f, 0.8f, 8);
		}
		Ellipsoid(HullB[Black], Wc, FVector(2.4f), FRotator::ZeroRotator, 12, 6);
		Capsule(HullB[Steel], Wc, FVector(37.f, CY, 76.f), 1.f, 1.f, 8);
	}

	// Bow rail on posts, cleats, navigation lights, stern light pole
	{
		TArray<FVector> Pts, Outs;
		for (int32 i = 0; i <= 10; ++i)
		{
			const float X = FMath::Lerp(95.f, 208.f, float(i) / 10.f);
			const float T = TAt(X);
			Pts.Add(FVector(X, -(HalfBeamAt(T) - 4.f), GunwaleAt(T) + 15.f));
		}
		Pts.Add(FVector(214.f, 0.f, GunwaleAt(TAt(214.f)) + 15.f));
		for (int32 i = 10; i >= 0; --i)
		{
			const FVector& P = Pts[i];
			Pts.Add(FVector(P.X, -P.Y, P.Z));
		}
		Outs.Init(FVector(0, 0, 1), Pts.Num());
		Tube(HullB[Steel], Pts, Outs, Fill(Pts.Num(), 1.1f), Fill(Pts.Num(), 1.1f), 2.f, 8);
		for (const int32 i : { 0, 4, 8 })
		{
			for (const float S : { 1.f, -1.f })
			{
				const FVector Top(Pts[i].X, Pts[i].Y * S, Pts[i].Z);
				Capsule(HullB[Steel], Top, Top - FVector(0, 0, 15.f), 1.f, 1.f, 8);
			}
		}
		for (const float X : { -150.f, 70.f })
		{
			for (const float S : { 1.f, -1.f })
			{
				const float T = TAt(X);
				const float Y = (HalfBeamAt(T) - Wall * 0.5f) * S;
				Capsule(HullB[Steel], FVector(X - 6.f, Y, GunwaleAt(T) + 3.f), FVector(X + 6.f, Y, GunwaleAt(T) + 3.f), 1.2f, 1.2f, 8);
			}
		}
		const float NX = 175.f, NT = TAt(NX);
		Ellipsoid(HullB[Red], FVector(NX, -(HalfBeamAt(NT) - 2.f), GunwaleAt(NT) + 2.5f), FVector(3.f, 1.6f, 1.8f), FRotator(0, -25.f, 0), 12, 6);
		Ellipsoid(HullB[Green], FVector(NX, HalfBeamAt(NT) - 2.f, GunwaleAt(NT) + 2.5f), FVector(3.f, 1.6f, 1.8f), FRotator(0, 25.f, 0), 12, 6);
		Capsule(HullB[Steel], FVector(-205.f, -62.f, G0), FVector(-205.f, -62.f, G0 + 55.f), 1.2f, 1.f, 8);
		Ellipsoid(HullB[Lamp], FVector(-205.f, -62.f, G0 + 58.f), FVector(2.4f), FRotator::ZeroRotator, 12, 6);
	}

	// ---------------- Outboard motor (MotorPivot space) ----------------
	RoundBox(MotorB[Black], FVector(4.f, 0, 0), FVector(5.f, 8.f, 9.f), 2.f);
	RoundBox(MotorB[Black], FVector(-12.f, 0, 25.f), FVector(19.f, 15.f, 19.f), 7.f);
	RoundBox(MotorB[Accent], FVector(-12.f, 0, 8.5f), FVector(18.6f, 14.6f, 3.5f), 3.f);
	RoundBox(MotorB[Steel], FVector(-12.f, 0, 41.f), FVector(10.f, 8.f, 3.f), 2.f);
	RoundBox(MotorB[Black], FVector(-8.f, 0, -13.f), FVector(9.f, 8.f, 16.f), 4.f);
	RoundBox(MotorB[Black], FVector(-6.f, 0, -50.f), FVector(7.f, 4.5f, 24.f), 3.f, FRotator::ZeroRotator, 3.f);
	RoundBox(MotorB[Black], FVector(-8.f, 0, -60.f), FVector(15.f, 10.f, 0.9f), 0.7f);
	Capsule(MotorB[Black], FVector(6.f, 0, -78.f), FVector(-20.f, 0, -78.f), 5.f, 4.f, 14);
	RoundBox(MotorB[Black], FVector(-10.f, 0, -88.f), FVector(6.f, 1.f, 6.f), 0.8f);
	Capsule(MotorB[Steel], FVector(10.f, 0, 22.f), FVector(32.f, 0, 26.f), 1.6f, 1.6f, 8);   // tiller
	Capsule(MotorB[Black], FVector(32.f, 0, 26.f), FVector(44.f, 0, 28.f), 2.4f, 2.2f, 10);

	// Propeller (PropPivot space, spins around X)
	Capsule(PropB[Steel], FVector(2.f, 0, 0), FVector(-5.f, 0, 0), 2.6f, 1.6f, 12);
	for (int32 b = 0; b < 3; ++b)
	{
		const FRotator Roll(0.f, 0.f, 120.f * b);
		const FQuat Q = Roll.Quaternion() * FRotator(0.f, 25.f, 0.f).Quaternion();
		Ellipsoid(PropB[Steel], Roll.RotateVector(FVector(-1.5f, 0.f, 6.f)), FVector(0.8f, 3.6f, 5.f), Q.Rotator(), 12, 6);
	}

	// ---------------- Materials and components ----------------
	auto Load = [](const TCHAR* Path) { return LoadObject<UMaterialInterface>(nullptr, Path, nullptr, LOAD_NoWarn | LOAD_Quiet); };
	UMaterialInterface* Lit = Load(TEXT("/Game/Materials/M_Lit.M_Lit"));
	if (!Lit) Lit = Load(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	UMaterialInterface* GlassBase = Load(TEXT("/Game/Materials/M_Glass.M_Glass"));
	if (!GlassBase) GlassBase = Lit;
	auto MID = [&](UMaterialInterface* Base, const FLinearColor& C, float Rough, float Metal, const FLinearColor& Em = FLinearColor::Black)
	{
		UMaterialInstanceDynamic* D = UMaterialInstanceDynamic::Create(Base, this);
		D->SetVectorParameterValue(TEXT("Color"), C);
		D->SetScalarParameterValue(TEXT("Roughness"), Rough);
		D->SetScalarParameterValue(TEXT("Metallic"), Metal);
		D->SetVectorParameterValue(TEXT("Emissive"), Em);
		return D;
	};
	UMaterialInterface* Mats[NumMats] = {};
	Mats[White]   = MID(Lit, FLinearColor(0.80f, 0.80f, 0.78f), 0.35f, 0.f);
	Mats[Bottom]  = MID(Lit, FLinearColor(0.30f, 0.035f, 0.03f), 0.6f, 0.f);
	Mats[Stripe]  = MID(Lit, FLinearColor(0.012f, 0.035f, 0.11f), 0.35f, 0.f);
	Mats[Rail]    = MID(Lit, FLinearColor(0.22f, 0.10f, 0.04f), 0.5f, 0.f);
	Mats[Inside]  = MID(Lit, FLinearColor(0.60f, 0.61f, 0.60f), 0.7f, 0.f);
	Mats[Teak]    = MID(Lit, FLinearColor(0.32f, 0.16f, 0.065f), 0.65f, 0.f);
	Mats[Cushion] = MID(Lit, FLinearColor(0.72f, 0.68f, 0.58f), 0.8f, 0.f);
	Mats[Glass]   = MID(GlassBase, FLinearColor(0.15f, 0.25f, 0.3f), 0.05f, 0.f);
	if (UMaterialInstanceDynamic* GM = Cast<UMaterialInstanceDynamic>(Mats[Glass])) GM->SetScalarParameterValue(TEXT("Opacity"), 0.35f);
	Mats[Steel]   = MID(Lit, FLinearColor(0.7f, 0.7f, 0.72f), 0.25f, 1.f);
	Mats[Black]   = MID(Lit, FLinearColor(0.02f, 0.021f, 0.024f), 0.35f, 0.f);
	Mats[Accent]  = MID(Lit, FLinearColor(0.80f, 0.22f, 0.03f), 0.4f, 0.f);
	Mats[Red]     = MID(Lit, FLinearColor(0.5f, 0.02f, 0.02f), 0.2f, 0.f, FLinearColor(6.f, 0.2f, 0.1f));
	Mats[Green]   = MID(Lit, FLinearColor(0.02f, 0.5f, 0.1f), 0.2f, 0.f, FLinearColor(0.2f, 5.f, 0.8f));
	Mats[Lamp]    = MID(Lit, FLinearColor(0.9f, 0.9f, 0.85f), 0.2f, 0.f, FLinearColor(3.f, 2.8f, 2.4f));

	auto AddParts = [&](TArray<FB>& Bs, USceneComponent* Parent)
	{
		for (int32 m = 0; m < NumMats; ++m)
		{
			if (Bs[m].Tris.Num() == 0) continue;
			UStaticMesh* Mesh = Bs[m].Build(this, MakeUniqueObjectName(this, UStaticMesh::StaticClass(), TEXT("BoatMesh")), nullptr, false);
			UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
			C->SetStaticMesh(Mesh);
			C->SetMaterial(0, Mats[m]);
			C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			C->SetCanEverAffectNavigation(false);
			C->SetCastShadow(m != Glass && m != Red && m != Green && m != Lamp);
			C->SetupAttachment(Parent);
			C->RegisterComponent();
			Parts.Add(C);
		}
	};
	AddParts(HullB, Hull);
	AddParts(MotorB, MotorPivot);
	AddParts(PropB, PropPivot);

	// Wake: two foam trails from the stern corners and the prop wash, on the water (not bobbing)
	{
		FB WB;
		const FLinearColor Wc = FLinearColor::White;
		auto Strip = [&](const FVector2D& A0, const FVector2D& A1, float W0, float W1)
		{
			const int32 N = 8;
			for (int32 i = 0; i < N; ++i)
			{
				const float t0 = float(i) / N, t1 = float(i + 1) / N;
				const FVector2D P0 = FMath::Lerp(A0, A1, t0), P1 = FMath::Lerp(A0, A1, t1);
				const FVector2D Dir = (A1 - A0).GetSafeNormal();
				const FVector2D Side(-Dir.Y, Dir.X);
				const float w0 = FMath::Lerp(W0, W1, t0), w1 = FMath::Lerp(W0, W1, t1);
				const FVector a(P0 + Side * w0, 0.f), b(P0 - Side * w0, 0.f), c(P1 - Side * w1, 0.f), d(P1 + Side * w1, 0.f);
				WB.AddTri(a, b, c, Wc, FVector(0, 0, -100.f));
				WB.AddTri(a, c, d, Wc, FVector(0, 0, -100.f));
			}
		};
		Strip(FVector2D(-215.f, 70.f), FVector2D(-900.f, 300.f), 10.f, 70.f);
		Strip(FVector2D(-215.f, -70.f), FVector2D(-900.f, -300.f), 10.f, 70.f);
		Strip(FVector2D(-235.f, 0.f), FVector2D(-700.f, 0.f), 22.f, 55.f);
		Strip(FVector2D(150.f, 55.f), FVector2D(-60.f, 115.f), 4.f, 16.f);    // bow spray along the sides
		Strip(FVector2D(150.f, -55.f), FVector2D(-60.f, -115.f), 4.f, 16.f);
		WakeMID = UMaterialInstanceDynamic::Create(GlassBase, this);
		WakeMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.9f, 0.95f, 0.95f));
		WakeMID->SetScalarParameterValue(TEXT("Roughness"), 0.7f);
		WakeMID->SetScalarParameterValue(TEXT("Specular"), 0.2f);
		WakeMID->SetScalarParameterValue(TEXT("Opacity"), 0.f);
		Wake = NewObject<UStaticMeshComponent>(this);
		Wake->SetStaticMesh(WB.Build(this, MakeUniqueObjectName(this, UStaticMesh::StaticClass(), TEXT("BoatWake")), nullptr, false));
		Wake->SetMaterial(0, WakeMID);
		Wake->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Wake->SetCastShadow(false);
		Wake->SetupAttachment(Box);
		Wake->SetRelativeLocation(FVector(0.f, 0.f, -RootZ + 1.5f));
		Wake->RegisterComponent();
		Wake->SetVisibility(false);
	}
}

FVector APlanetBoat::FindExitSpot(float CapsuleRadius, float CapsuleHalfHeight) const
{
	const APlanetWorld* P = Planet.Get();
	const FVector Loc = GetActorLocation();
	const FQuat Q = GetActorQuat();
	const FVector Center = P ? P->GetPlanetCenter() : Loc - Q.GetUpVector() * 15000.f;
	const float SeaR = P ? P->GetRadius() : 15000.f;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PlanetBoatExit), false, this);
	if (Driver) Params.AddIgnoredActor(Driver);
	const FCollisionShape Cap = FCollisionShape::MakeCapsule(CapsuleRadius, CapsuleHalfHeight);

	// Step onto the dock or the shore if there is one close by
	const FVector F = Q.GetForwardVector(), R = Q.GetRightVector();
	const FVector Dirs[] = { R, -R, F, -F, (R + F).GetSafeNormal(), (R - F).GetSafeNormal(), (-R + F).GetSafeNormal(), (-R - F).GetSafeNormal() };
	for (const float Dist : { 150.f, 220.f, 320.f, 450.f, 600.f })
	{
		for (const FVector& D : Dirs)
		{
			const float Along = FMath::Abs(FVector::DotProduct(D, F));
			const FVector C = Loc + D * (Dist + Along * (HalfLength - HalfBeam));
			const FVector CUp = (C - Center).GetSafeNormal();
			FHitResult Hit;
			if (GetWorld()->LineTraceSingleByChannel(Hit, C + CUp * 400.f, C - CUp * 500.f, ECC_Visibility, Params)
				&& (Hit.ImpactPoint - Center).Size() > SeaR + 20.f && FVector::DotProduct(Hit.ImpactNormal, CUp) > 0.7f)
			{
				const FVector Spot = Hit.ImpactPoint + CUp * (CapsuleHalfHeight + 5.f);
				if (!GetWorld()->OverlapAnyTestByChannel(Spot, FQuat::Identity, ECC_Pawn, Cap, Params)) return Spot;
			}
		}
	}
	// Open water: stand up in the boat (the jetpack still works from there)
	return Loc + Q.GetUpVector() * (PlanetBoatDetail::BoxHalfZ + CapsuleHalfHeight + 15.f);
}

void APlanetBoat::Tick(float DeltaSeconds)
{
	using namespace PlanetBoatDetail;
	Super::Tick(DeltaSeconds);
	TickEngineSound(DeltaSeconds, TEXT("BoatMotor"), MaxBoost);
	APlanetWorld* P = Planet.Get();
	if (!P) return;
	const float Dt = FMath::Min(DeltaSeconds, 0.05f);
	Clock += Dt;
	const FVector Center = P->GetPlanetCenter();
	const float RideR = P->GetRadius() + RootZ;
	FVector Loc = GetActorLocation();
	FVector Up = (Loc - Center).GetSafeNormal();
	if (Heading.IsZero()) Heading = GetActorForwardVector();
	Heading = FVector::VectorPlaneProject(Heading, Up).GetSafeNormal();

	// ---- Throttle (no brakes on water: reverse thrust slows it) ----
	const float In = Driver ? Throttle : 0.f;
	const float MaxFwd = bBoost ? MaxBoost : MaxForward;
	if (bHandbrake || !Driver)
	{
		Speed = FMath::FInterpConstantTo(Speed, 0.f, Dt, Driver ? ReverseThrust : Drag);
	}
	else if (In * Speed < -1.f)
	{
		Speed = FMath::FInterpConstantTo(Speed, 0.f, Dt, ReverseThrust);
	}
	else if (FMath::Abs(In) > 0.05f)
	{
		Speed += In * (bBoost ? BoostAccel : Accel) * Dt;
		if (Speed < -MaxReverse) Speed = -MaxReverse;
		if (Speed > MaxFwd) Speed = FMath::FInterpConstantTo(Speed, MaxFwd, Dt, ReverseThrust);
	}
	else
	{
		Speed = FMath::FInterpConstantTo(Speed, 0.f, Dt, Drag);
	}

	// ---- Steering with the outboard: needs some way on, turns tighter at low speed ----
	const float St = Driver ? Steer : 0.f;
	SteerAngle = FMath::FInterpTo(SteerAngle, St * 30.f, Dt, 5.f);
	float Way = FMath::Clamp(Speed / 500.f, -0.6f, 1.f);
	// The outboard's thrust swings the stern even from rest, so you can turn away from a beach
	if (Driver && FMath::Abs(Throttle) > 0.05f && FMath::Abs(Way) < 0.35f) Way = 0.35f * FMath::Sign(Throttle);
	const float YawRate = TurnRate * (SteerAngle / 30.f) * Way;
	Heading = FQuat(Up, FMath::DegreesToRadians(YawRate) * Dt).RotateVector(Heading);

	// ---- Move on the sea surface; stop before running aground, bump off the dock ----
	const FVector Delta = Heading * Speed * Dt;
	if (!Delta.IsNearlyZero(0.01f))
	{
		const FVector Target = Center + (Loc + Delta - Center).GetSafeNormal() * RideR;
		const FVector Lead = Heading * FMath::Sign(Speed);
		const FVector Side = FVector::CrossProduct(Up, Heading);
		// Sand coming up ahead at speed: throttle back hard rather than slam into it
		const float LookAhead = HalfLength + 30.f + FMath::Abs(Speed) * 0.55f;
		if (FMath::Abs(Speed) > 160.f && DepthAt(Target + Lead * LookAhead) < MinDepth)
		{
			Speed = FMath::FInterpConstantTo(Speed, 160.f * FMath::Sign(Speed), Dt, 2600.f);
		}
		const bool bShallow = DepthAt(Target + Lead * (HalfLength + 30.f)) < MinDepth
			|| DepthAt(Target + Lead * HalfLength * 0.5f + Side * HalfBeam) < MinDepth
			|| DepthAt(Target + Lead * HalfLength * 0.5f - Side * HalfBeam) < MinDepth;
		if (bShallow)
		{
			Speed = -Speed * 0.25f;   // touched the sand: bounce back a little
		}
		else
		{
			FHitResult Hit;
			SetActorLocation(Target, true, &Hit);
			if (Hit.bBlockingHit)
			{
				if (Hit.bStartPenetrating)
				{
					SetActorLocation(Loc + Hit.Normal * (Hit.PenetrationDepth + 1.f), false);
					Speed *= 0.5f;
				}
				else
				{
					const FVector HN = FVector::VectorPlaneProject(Hit.Normal, Up).GetSafeNormal();
					const float HeadOn = -FVector::DotProduct(Lead, HN);
					Speed = HeadOn > 0.7f ? -Speed * 0.2f : Speed * 0.6f;
					FHitResult Hit2;
					SetActorLocation(GetActorLocation() + FVector::VectorPlaneProject(Delta * (1.f - Hit.Time), HN), true, &Hit2);
				}
			}
		}
	}

	// Keep it on the water surface, level with the sea
	Loc = GetActorLocation();
	Up = (Loc - Center).GetSafeNormal();
	Heading = FVector::VectorPlaneProject(Heading, Up).GetSafeNormal();
	SetActorLocationAndRotation(Center + Up * RideR, FRotationMatrix::MakeFromXZ(Heading, Up).ToQuat(), false, nullptr, ETeleportType::TeleportPhysics);

	// ---- Bob, trim (bow lifts with speed) and bank into turns ----
	const float SpeedN = FMath::Clamp(Speed / MaxForward, -0.5f, 1.6f);
	const float TrimT = 4.5f * FMath::Clamp(SpeedN, 0.f, 1.f) - 1.5f * FMath::Clamp(SpeedN - 0.7f, 0.f, 0.9f) - 1.5f * FMath::Clamp(-SpeedN, 0.f, 0.5f);
	Trim = FMath::FInterpTo(Trim, TrimT, Dt, 2.f);
	Bank = FMath::FInterpTo(Bank, (SteerAngle / 30.f) * 7.f * FMath::Clamp(SpeedN, 0.f, 1.f), Dt, 2.5f);
	const float Calm = 1.f - 0.5f * FMath::Clamp(FMath::Abs(SpeedN), 0.f, 1.f);
	const float Bob = (2.2f * FMath::Sin(Clock * 1.4f) + 1.f * FMath::Sin(Clock * 2.3f + 1.f)) * Calm + 4.f * FMath::Clamp(SpeedN, 0.f, 1.f);
	const float WavePitch = 1.3f * FMath::Sin(Clock * 1.1f + 0.5f) * Calm;
	const float WaveRoll = 1.8f * FMath::Sin(Clock * 0.9f) * Calm;
	Hull->SetRelativeLocationAndRotation(FVector(0.f, 0.f, -RootZ + Bob), FRotator(Trim + WavePitch, 0.f, Bank + WaveRoll));

	// ---- Motor turns with the rudder, propeller spins with the throttle ----
	MotorPivot->SetRelativeRotation(FRotator(0.f, -SteerAngle, 0.f));
	const float Rpm = Driver ? (6.f + 40.f * FMath::Abs(In)) : 0.f;   // turns per second
	PropSpin = FMath::Fmod(PropSpin + Rpm * 360.f * Dt * FMath::Sign(In == 0.f ? 1.f : In), 360.f);
	PropPivot->SetRelativeRotation(FRotator(0.f, 0.f, PropSpin));

	// ---- Wake ----
	if (Wake && WakeMID)
	{
		const float Foam = FMath::Clamp((FMath::Abs(Speed) - 120.f) / 900.f, 0.f, 1.f);
		Wake->SetVisibility(Foam > 0.f && Speed > 0.f);
		WakeMID->SetScalarParameterValue(TEXT("Opacity"), 0.38f * Foam);
		Wake->SetRelativeScale3D(FVector(0.6f + 0.6f * Foam, 1.f, 1.f));
	}

	// ---- Stern light at night ----
	const float Night = P->GetNightAmount();
	SternLight->SetVisibility(Night > 0.25f);
	SternLight->SetIntensity(600.f * Night);
}
