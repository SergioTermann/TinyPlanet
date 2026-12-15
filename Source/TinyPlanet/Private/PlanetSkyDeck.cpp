// The sky deck: a floating rock island with a wooden deck on top, and the light column that lifts you up to it.

#include "PlanetSkyDeck.h"
#include "PlanetWorld.h"
#include "PlanetCharacter.h"
#include "PlanetPlane.h"
#include "PlanetInteract.h"
#include "LowPolyMeshBuilder.h"
#include "PlanetMeshShapes.h"

#include "Components/StaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "ProceduralMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/StaticMesh.h"
#include "Engine/CollisionProfile.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"

namespace PlanetSkyDeckDetail
{
	using B = FLowPolyMeshBuilder;
	constexpr float DR = APlanetSkyDeck::DeckRadius;
	constexpr float RockR = DR + 70.f;          // the rock's rim, just wider than the deck
	constexpr float RailR = DR - 22.f;
	constexpr float GapDeg = 16.f;              // half the opening in the railing, around +X
	constexpr float LiftOut = DR + 270.f;       // the light column stands this far out from the centre
	constexpr float DeckLiftR = DR - 140.f;     // the circle on the deck that takes you down
	constexpr float PadRadius = 110.f;          // how close to a circle's centre your feet must be

	// A box from 8 corners (outward faces), as the villa kit does
	void OBox(B& M, const FVector& C, const FVector& H, const FQuat& Q, const FLinearColor& Col)
	{
		static const float SX[4] = { -1.f, 1.f, 1.f, -1.f };
		static const float SY[4] = { -1.f, -1.f, 1.f, 1.f };
		FVector P[8];
		for (int32 i = 0; i < 4; ++i)
		{
			P[i] = C + Q.RotateVector(FVector(SX[i] * H.X, SY[i] * H.Y, -H.Z));
			P[i + 4] = C + Q.RotateVector(FVector(SX[i] * H.X, SY[i] * H.Y, H.Z));
		}
		static const int32 F[6][4] = { {0,1,2,3}, {4,5,6,7}, {0,1,5,4}, {1,2,6,5}, {2,3,7,6}, {3,0,4,7} };
		for (const auto& Fc : F)
		{
			M.AddTri(P[Fc[0]], P[Fc[1]], P[Fc[2]], Col, C);
			M.AddTri(P[Fc[0]], P[Fc[2]], P[Fc[3]], Col, C);
		}
	}

	FVector Polar(float R, float Deg, float Z)
	{
		const float A = FMath::DegreesToRadians(Deg);
		return FVector(FMath::Cos(A) * R, FMath::Sin(A) * R, Z);
	}

	UProceduralMeshComponent* SolidFrom(AActor* Owner, USceneComponent* Parent, const B& M)
	{
		UProceduralMeshComponent* PM = NewObject<UProceduralMeshComponent>(Owner, TEXT("SkyDeckSolid"), RF_Transient);
		PM->SetupAttachment(Parent);
		PM->SetCanEverAffectNavigation(false);
		PM->bUseComplexAsSimpleCollision = true;
		PM->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
		PM->RegisterComponent();
		TArray<FVector> V;
		TArray<int32> I;
		V.Reserve(M.Tris.Num() * 3);
		I.Reserve(M.Tris.Num() * 3);
		for (const B::FTri& T : M.Tris)
		{
			for (int32 k = 0; k < 3; ++k)
			{
				I.Add(V.Num());
				V.Add(FVector(T.P[k]));
			}
		}
		PM->CreateMeshSection(0, V, I, TArray<FVector>(), TArray<FVector2D>(), TArray<FColor>(), TArray<FProcMeshTangent>(), true);
		PM->SetVisibility(false);   // invisible, but it is what you stand on
		return PM;
	}
}

APlanetSkyDeck::APlanetSkyDeck()
{
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Root->SetMobility(EComponentMobility::Movable);
	SetRootComponent(Root);
}

float APlanetSkyDeck::FloorZ(float R) const
{
	if (SphereR <= R) return 0.f;
	return FMath::Sqrt(SphereR * SphereR - R * R) - SphereR;
}

void APlanetSkyDeck::Init(APlanetWorld* InPlanet)
{
	using namespace PlanetSkyDeckDetail;
	Planet = InPlanet;
	SphereR = InPlanet ? (GetActorLocation() - InPlanet->GetPlanetCenter()).Size() : 1e6f;
	// The light column comes up just outside the opening; its circle sits on the ground right underneath
	const FVector Top = LocalToWorld(FVector(LiftOut, 0.f, FloorZ(LiftOut)));
	PadGround = InPlanet ? InPlanet->GetSurfacePoint(Top - InPlanet->GetPlanetCenter()) : Top - GetActorUpVector() * Altitude;
	Build();
}

void APlanetSkyDeck::Build()
{
	using namespace PlanetSkyDeckDetail;
	UMaterialInterface* VertexMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Terrain.M_Terrain"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	UMaterialInterface* GlowMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Glow.M_Glow"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	LampMID = UMaterialInstanceDynamic::Create(GlowMat, this);
	LiftMID = UMaterialInstanceDynamic::Create(GlowMat, this);
	FRandomStream Rng(20261215);

	const FLinearColor Grass = B::VC(96, 150, 70), GrassDk = B::VC(78, 128, 58);
	const FLinearColor Earth = B::VC(122, 92, 64), EarthDk = B::VC(98, 74, 54);
	const FLinearColor Rock = B::VC(150, 144, 136), RockDk = B::VC(108, 104, 100);
	const FLinearColor Seam = B::VC(62, 46, 34), Rim = B::VC(128, 88, 58);
	const FLinearColor Wood[3] = { B::VC(184, 132, 88), B::VC(170, 120, 78), B::VC(192, 142, 96) };
	const FLinearColor Rail = B::VC(240, 234, 222), Iron = B::VC(58, 60, 66);
	const FLinearColor Steel = B::VC(190, 194, 198), Cushion = B::VC(236, 230, 214), Stripe = B::VC(70, 150, 162);
	const FLinearColor Leaf = B::VC(70, 140, 58), LeafDk = B::VC(50, 112, 50), Bark = B::VC(112, 82, 58), Planter = B::VC(84, 66, 52);
	const FLinearColor White = FLinearColor::White;

	B SolidM;   // what you can stand on and bump into
	B Deco;    // furniture, tufts, lanterns: looks only

	// ---- The rock island underneath: a jagged upside-down cone, grass on its rim ----
	{
		struct FRing { float Z, R; };
		const float Z0 = FloorZ(RockR) - 26.f;
		const FRing Shell[] = { { Z0, RockR }, { Z0 - 140.f, RockR * 0.97f }, { Z0 - 400.f, RockR * 0.8f }, { Z0 - 680.f, RockR * 0.58f },
			{ Z0 - 930.f, RockR * 0.36f }, { Z0 - 1130.f, RockR * 0.16f } };
		const int32 NR = UE_ARRAY_COUNT(Shell), Sides = 18;
		TArray<FVector> P;
		for (int32 k = 0; k < NR; ++k)
		{
			for (int32 s = 0; s < Sides; ++s)
			{
				const float J = k == 0 ? 1.f : 1.f + Rng.FRandRange(-0.09f, 0.09f);
				const float Z = Shell[k].Z + (k == 0 ? 0.f : Rng.FRandRange(-45.f, 45.f));
				P.Add(Polar(Shell[k].R * J, 360.f * s / Sides + (k % 2) * 10.f, Z));
			}
		}
		const FVector Tip(0.f, 0.f, Shell[NR - 1].Z - 220.f);
		auto Band = [&](int32 k) -> FLinearColor
		{
			const FLinearColor Base = k == 0 ? Earth : k == 1 ? EarthDk : FMath::Lerp(Rock, RockDk, (k - 2) / 3.f);
			return Base * Rng.FRandRange(0.92f, 1.06f);
		};
		for (int32 k = 0; k + 1 < NR; ++k)
		{
			const FVector In(0.f, 0.f, (Shell[k].Z + Shell[k + 1].Z) * 0.5f);
			for (int32 s = 0; s < Sides; ++s)
			{
				const FVector& A = P[k * Sides + s];
				const FVector& Bv = P[k * Sides + (s + 1) % Sides];
				const FVector& C = P[(k + 1) * Sides + (s + 1) % Sides];
				const FVector& D = P[(k + 1) * Sides + s];
				SolidM.AddTri(A, Bv, C, Band(k), In);
				SolidM.AddTri(A, C, D, Band(k), In);
			}
		}
		for (int32 s = 0; s < Sides; ++s)
		{
			SolidM.AddTri(P[(NR - 1) * Sides + s], P[(NR - 1) * Sides + (s + 1) % Sides], Tip, RockDk, FVector(0.f, 0.f, Shell[NR - 1].Z));
		}
		// Grass on the rim, between the deck's edge and the rock's
		const float Zin = FloorZ(DR) - 10.f;
		for (int32 s = 0; s < Sides; ++s)
		{
			const FVector A = Polar(DR + 2.f, 360.f * s / Sides, Zin), Bv = Polar(DR + 2.f, 360.f * (s + 1) / Sides, Zin);
			const FVector& C = P[(s + 1) % Sides];
			const FVector& D = P[s];
			const FLinearColor G = (s % 2) ? Grass : GrassDk;
			SolidM.AddTri(A, Bv, C, G, FVector(0.f, 0.f, -400.f));
			SolidM.AddTri(A, C, D, G, FVector(0.f, 0.f, -400.f));
		}
		// A few tufts and stones on the grass, not in the opening
		for (int32 i = 0; i < 14; ++i)
		{
			const float A = GapDeg + 8.f + (360.f - 2.f * GapDeg - 16.f) * (i + Rng.FRand()) / 14.f;
			const float R = Rng.FRandRange(DR + 18.f, RockR - 14.f);
			const FVector C = Polar(R, A, FloorZ(R) - 12.f);
			const bool bStone = (i % 4) == 3;
			const FLinearColor Col = bStone ? Rock : (i % 2 ? Grass : Leaf);
			Deco.AddBlob(C, bStone ? FVector(16.f, 13.f, 10.f) : FVector(24.f, 22.f, 18.f), 1, 0.25f, Rng,
				[&](const FVector& N) { return Col * (0.86f + 0.14f * N.Z); });
		}
	}

	// ---- The deck: planks over a dark base (the gaps read as seams), and an edge band ----
	{
		const int32 NRing = 6, Sectors = 40;
		for (int32 k = 0; k < NRing; ++k)
		{
			const float R0 = DR * k / NRing, R1 = DR * (k + 1) / NRing;
			for (int32 s = 0; s < Sectors; ++s)
			{
				const float A0 = 360.f * s / Sectors, A1 = 360.f * (s + 1) / Sectors;
				const FVector In(0.f, 0.f, -200.f);
				const FVector P00 = Polar(R0, A0, FloorZ(R0) - 2.f), P01 = Polar(R0, A1, FloorZ(R0) - 2.f);
				const FVector P10 = Polar(R1, A0, FloorZ(R1) - 2.f), P11 = Polar(R1, A1, FloorZ(R1) - 2.f);
				if (k == 0) SolidM.AddTri(P00, P10, P11, Seam, In);
				else { SolidM.AddTri(P00, P10, P11, Seam, In); SolidM.AddTri(P00, P11, P01, Seam, In); }
			}
		}
		// Planks along X, 30 cm wide with a 2 cm gap, cut into 1 m pieces, staggered
		const float W = 30.f, Gap = 2.f, Piece = 100.f;
		for (int32 j = 0; ; ++j)
		{
			const float Y0 = -DR + j * W + Gap * 0.5f, Y1 = -DR + (j + 1) * W - Gap * 0.5f;
			if (Y0 >= DR) break;
			const float YM = FMath::Max(FMath::Abs(Y0), FMath::Abs(Y1));
			if (YM >= DR) continue;
			const float XMax = FMath::Sqrt(DR * DR - YM * YM) - 4.f;
			const float Stagger = (j % 3) * 33.f;
			for (float X0 = -XMax - Stagger; X0 < XMax; X0 += Piece)
			{
				const float A = FMath::Max(X0 + 1.f, -XMax), Bx = FMath::Min(X0 + Piece - 1.f, XMax);
				if (Bx - A < 6.f) continue;
				auto Pt = [&](float X, float Y) { return FVector(X, Y, FloorZ(FMath::Sqrt(X * X + Y * Y))); };
				const FLinearColor Col = Wood[(j + int32((X0 + 2000.f) / Piece)) % 3] * Rng.FRandRange(0.95f, 1.04f);
				const FVector In(0.5f * (A + Bx), 0.5f * (Y0 + Y1), -200.f);
				SolidM.AddTri(Pt(A, Y0), Pt(Bx, Y0), Pt(Bx, Y1), Col, In);
				SolidM.AddTri(Pt(A, Y0), Pt(Bx, Y1), Pt(A, Y1), Col, In);
			}
		}
		// The deck's edge: a band of darker wood
		const int32 Seg = 64;
		for (int32 s = 0; s < Seg; ++s)
		{
			const float A0 = 360.f * s / Seg, A1 = 360.f * (s + 1) / Seg;
			const float Zt = FloorZ(DR) + 1.f, Zb = Zt - 16.f;
			const FVector In(0.f, 0.f, Zt - 8.f);
			const FVector Ta = Polar(DR, A0, Zt), Tb = Polar(DR, A1, Zt), Ba = Polar(DR, A0, Zb), Bb = Polar(DR, A1, Zb);
			SolidM.AddTri(Ta, Tb, Bb, Rim, In);
			SolidM.AddTri(Ta, Bb, Ba, Rim, In);
			const FVector Ia = Polar(DR - 8.f, A0, Zt), Ib = Polar(DR - 8.f, A1, Zt);
			SolidM.AddTri(Ia, Tb, Ta, Rim, FVector(0.f, 0.f, -200.f));
			SolidM.AddTri(Ia, Ib, Tb, Rim, FVector(0.f, 0.f, -200.f));
		}
	}

	// ---- Railing: posts and two rails all round, open towards home (+X) ----
	{
		const float Zf = FloorZ(RailR);
		const int32 Posts = 22;
		for (int32 i = 0; i <= Posts; ++i)
		{
			const float A = GapDeg + (360.f - 2.f * GapDeg) * i / Posts;
			const bool bEnd = i == 0 || i == Posts;
			const FVector C = Polar(RailR, A, Zf + 53.f);
			const FQuat Q(FVector::UpVector, FMath::DegreesToRadians(A));
			OBox(SolidM, C, FVector(bEnd ? 8.f : 5.f, bEnd ? 8.f : 5.f, 53.f), Q, Rail);
			if (bEnd) OBox(SolidM, C + FVector(0.f, 0.f, 58.f), FVector(10.f, 10.f, 4.f), Q, Rail);
		}
		PlanetShapes::Tube(SolidM, PlanetShapes::Arc(FVector(0.f, 0.f, Zf + 104.f), RailR, FVector::ForwardVector, FVector::RightVector, GapDeg, 360.f - GapDeg, 90), 4.5f, 8, Rail);
		PlanetShapes::Tube(SolidM, PlanetShapes::Arc(FVector(0.f, 0.f, Zf + 56.f), RailR, FVector::ForwardVector, FVector::RightVector, GapDeg, 360.f - GapDeg, 90), 2.6f, 6, Rail);
		PlanetShapes::Tube(SolidM, PlanetShapes::Arc(FVector(0.f, 0.f, Zf + 18.f), RailR, FVector::ForwardVector, FVector::RightVector, GapDeg, 360.f - GapDeg, 90), 2.6f, 6, Rail);
	}

	// ---- Loungers facing out over the far rail, and their seats ----
	struct FLounger { FVector Foot; FVector Along; FVector Side; };
	TArray<FLounger> Loungers;
	for (const float A : { 160.f, 180.f, 200.f })
	{
		const FVector Out = Polar(1.f, A, 0.f);
		const FVector Foot = Out * (DR - 150.f);
		FLounger L{ FVector(Foot.X, Foot.Y, FloorZ(DR - 245.f)), -Out, FVector::CrossProduct(FVector::UpVector, -Out) };
		Loungers.Add(L);
		const FQuat Q = FRotationMatrix::MakeFromXZ(L.Side, FVector::UpVector).ToQuat();   // lounger X = its side
		auto LP = [&](float X, float Y, float Z) { return L.Foot + L.Side * X + L.Along * Y + FVector(0.f, 0.f, Z); };
		// frame, cushion, backrest at 40 degrees, legs (the beach lounger of the villa, head end away from the rail)
		OBox(Deco, LP(0.f, 65.f, 25.f), FVector(34.f, 65.f, 5.f), Q, Steel);
		OBox(Deco, LP(0.f, 64.f, 33.5f), FVector(31.f, 61.f, 3.5f), Q, Cushion);
		OBox(Deco, LP(0.f, 64.f, 37.5f), FVector(31.f, 8.f, 0.6f), Q, Stripe);
		const FQuat Back = Q * FQuat(FVector::XAxisVector, FMath::DegreesToRadians(40.f));
		OBox(Deco, LP(0.f, 156.f, 52.f), FVector(32.f, 34.f, 4.f), Back, Cushion);
		OBox(Deco, LP(0.f, 134.f, 25.f), FVector(34.f, 6.f, 5.f), Q, Steel);
		for (const float X : { -30.f, 30.f }) for (const float Y : { 8.f, 126.f })
			OBox(Deco, LP(X, Y, 10.f), FVector(2.f, 2.f, 10.f), Q, Steel);
	}
	// A little table between the loungers
	{
		const FVector C = Polar(DR - 210.f, 170.f, FloorZ(DR - 210.f));
		PlanetShapes::Lathe(Deco, C, { FVector2D(20.f, 0.f), FVector2D(6.f, 4.f), FVector2D(5.f, 44.f), FVector2D(30.f, 46.f), FVector2D(30.f, 50.f) }, 16, Rail);
	}

	// ---- Lanterns on posts ----
	TArray<FVector> LampSpots;
	{
		B G;
		for (const float A : { 62.f, 128.f, 232.f, 298.f })
		{
			const float R = DR - 62.f;
			const FVector Base = Polar(R, A, FloorZ(R));
			OBox(Deco, Base + FVector(0.f, 0.f, 4.f), FVector(14.f, 14.f, 4.f), FQuat::Identity, Iron);
			PlanetShapes::Tube(Deco, { Base, Base + FVector(0.f, 0.f, 196.f) }, 3.5f, 8, Iron);
			const FVector Lamp = Base + FVector(0.f, 0.f, 216.f);
			OBox(Deco, Lamp + FVector(0.f, 0.f, 19.f), FVector(15.f, 15.f, 3.f), FQuat::Identity, Iron);   // roof
			OBox(Deco, Lamp - FVector(0.f, 0.f, 18.f), FVector(13.f, 13.f, 2.f), FQuat::Identity, Iron);   // floor
			for (const float X : { -12.f, 12.f }) for (const float Y : { -12.f, 12.f })
				OBox(Deco, Lamp + FVector(X, Y, 0.f), FVector(1.5f, 1.5f, 17.f), FQuat::Identity, Iron);
			OBox(G, Lamp, FVector(10.5f, 10.5f, 15.f), FQuat::Identity, White);
			LampSpots.Add(Lamp);
		}
		Glow = NewObject<UStaticMeshComponent>(this, TEXT("SkyDeckLampGlow"), RF_Transient);
		Glow->SetupAttachment(Root);
		Glow->SetStaticMesh(G.Build(this, TEXT("SkyDeck_Lamps"), GlowMat, false));
		Glow->SetMaterial(0, LampMID);
		Glow->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Glow->SetCastShadow(false);
		Glow->RegisterComponent();
	}

	// ---- A tree in a planter ----
	{
		const float R = DR - 190.f, A = 252.f;
		const FVector Base = Polar(R, A, FloorZ(R));
		OBox(SolidM, Base + FVector(0.f, 0.f, 30.f), FVector(48.f, 48.f, 30.f), FQuat(FVector::UpVector, FMath::DegreesToRadians(A)), Planter);
		OBox(Deco, Base + FVector(0.f, 0.f, 60.5f), FVector(43.f, 43.f, 1.f), FQuat(FVector::UpVector, FMath::DegreesToRadians(A)), EarthDk);
		PlanetShapes::Tube(Deco, { Base + FVector(0.f, 0.f, 58.f), Base + FVector(6.f, 4.f, 160.f), Base + FVector(-4.f, 10.f, 250.f), Base + FVector(2.f, 6.f, 300.f) }, 7.f, 8, Bark);
		const FVector Crowns[] = { FVector(0.f, 4.f, 330.f), FVector(-46.f, 18.f, 300.f), FVector(40.f, -12.f, 296.f), FVector(10.f, 44.f, 290.f), FVector(-6.f, -40.f, 286.f) };
		for (int32 i = 0; i < UE_ARRAY_COUNT(Crowns); ++i)
		{
			const FLinearColor Col = i % 2 ? Leaf : LeafDk;
			Deco.AddBlob(Base + Crowns[i], FVector(70.f, 66.f, 54.f) * (i == 0 ? 1.1f : 0.8f), 1, 0.22f, Rng,
				[&](const FVector& N) { return Col * (0.82f + 0.18f * N.Z); });
		}
	}

	// ---- Meshes ----
	Body = NewObject<UStaticMeshComponent>(this, TEXT("SkyDeckBody"), RF_Transient);
	Body->SetupAttachment(Root);
	{
		B All = SolidM;
		All.Tris.Append(Deco.Tris);
		Body->SetStaticMesh(All.Build(this, TEXT("SkyDeck_Body"), VertexMat, false));
	}
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Body->RegisterComponent();
	Solid = SolidFrom(this, Root, SolidM);

	// ---- The lift: a circle on the deck, a stone disc with a circle on the ground, rings up the column ----
	{
		B G;
		const FVector C = FVector(DeckLiftR, 0.f, FloorZ(DeckLiftR) + 1.f);
		PlanetShapes::Tube(G, PlanetShapes::Arc(C, 92.f, FVector::ForwardVector, FVector::RightVector, 0.f, 360.f - 4.f, 48), 3.f, 6, White, true);
		PlanetShapes::Tube(G, PlanetShapes::Arc(C, 64.f, FVector::ForwardVector, FVector::RightVector, 0.f, 360.f - 4.f, 40), 1.6f, 6, White, true);
		// a chevron pointing out through the opening: "down this way"
		PlanetShapes::Tube(G, { C + FVector(-14.f, -26.f, 0.f), C + FVector(14.f, 0.f, 0.f), C + FVector(-14.f, 26.f, 0.f) }, 2.5f, 6, White);
		UStaticMeshComponent* DeckLift = NewObject<UStaticMeshComponent>(this, TEXT("SkyDeckLiftGlow"), RF_Transient);
		DeckLift->SetupAttachment(Root);
		DeckLift->SetStaticMesh(G.Build(this, TEXT("SkyDeck_DeckLift"), GlowMat, false));
		DeckLift->SetMaterial(0, LiftMID);
		DeckLift->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		DeckLift->SetCastShadow(false);
		DeckLift->RegisterComponent();
	}
	{
		const FVector Up = Planet.IsValid() ? (PadGround - Planet->GetPlanetCenter()).GetSafeNormal() : GetActorUpVector();
		const FQuat PadQ = FRotationMatrix::MakeFromZX(Up, GetActorForwardVector()).ToQuat();
		B Stone;
		PlanetShapes::Lathe(Stone, FVector(0.f, 0.f, -45.f), { FVector2D(150.f, 0.f), FVector2D(150.f, 45.f), FVector2D(146.f, 51.f), FVector2D(0.f, 51.f) }, 32, Rock);
		PadBody = NewObject<UStaticMeshComponent>(this, TEXT("SkyDeckPad"), RF_Transient);
		PadBody->SetupAttachment(Root);
		PadBody->SetStaticMesh(Stone.Build(this, TEXT("SkyDeck_Pad"), VertexMat, false));
		PadBody->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		PadBody->RegisterComponent();
		PadBody->SetWorldLocationAndRotation(PadGround, PadQ);

		B G;
		PlanetShapes::Tube(G, PlanetShapes::Arc(FVector(0.f, 0.f, 7.5f), 112.f, FVector::ForwardVector, FVector::RightVector, 0.f, 360.f - 4.f, 48), 3.5f, 6, White, true);
		PlanetShapes::Tube(G, PlanetShapes::Arc(FVector(0.f, 0.f, 7.5f), 80.f, FVector::ForwardVector, FVector::RightVector, 0.f, 360.f - 4.f, 40), 1.8f, 6, White, true);
		PadGlow = NewObject<UStaticMeshComponent>(this, TEXT("SkyDeckPadGlow"), RF_Transient);
		PadGlow->SetupAttachment(Root);
		PadGlow->SetStaticMesh(G.Build(this, TEXT("SkyDeck_PadGlow"), GlowMat, false));
		PadGlow->SetMaterial(0, LiftMID);
		PadGlow->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		PadGlow->SetCastShadow(false);
		PadGlow->RegisterComponent();
		PadGlow->SetWorldLocationAndRotation(PadGround, PadQ);

		B RingM;
		PlanetShapes::Tube(RingM, PlanetShapes::Arc(FVector::ZeroVector, 96.f, FVector::ForwardVector, FVector::RightVector, 0.f, 360.f - 4.f, 48), 2.2f, 6, White, true);
		UStaticMesh* RingMesh = RingM.Build(this, TEXT("SkyDeck_Ring"), GlowMat, false);
		for (int32 i = 0; i < 7; ++i)
		{
			UStaticMeshComponent* R = NewObject<UStaticMeshComponent>(this, *FString::Printf(TEXT("SkyDeckRing%d"), i), RF_Transient);
			R->SetupAttachment(Root);
			R->SetStaticMesh(RingMesh);
			R->SetMaterial(0, LiftMID);
			R->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			R->SetCastShadow(false);
			R->RegisterComponent();
			R->SetWorldRotation(PadQ);
			Rings.Add(R);
		}
	}

	// ---- Lights ----
	for (const FVector& L : LampSpots)
	{
		UPointLightComponent* P = NewObject<UPointLightComponent>(this, NAME_None, RF_Transient);
		P->SetupAttachment(Root);
		P->SetRelativeLocation(L);
		P->SetIntensityUnits(ELightUnits::Lumens);
		P->SetLightColor(FLinearColor(1.f, 0.78f, 0.5f));
		P->SetAttenuationRadius(700.f);
		P->SetSourceRadius(10.f);
		P->SetCastShadows(false);
		P->SetIntensity(0.f);
		P->RegisterComponent();
		Lamps.Add(P);
	}

	// ---- Seats on the loungers (lie back and watch the sky) ----
	if (UWorld* World = GetWorld())
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Params.ObjectFlags |= RF_Transient;
		for (const FLounger& L : Loungers)
		{
			APlanetSeat* S = World->SpawnActor<APlanetSeat>(APlanetSeat::StaticClass(), FTransform::Identity, Params);
			if (!S) continue;
			const FVector HipL = L.Foot + L.Along * 75.f + FVector(0.f, 0.f, 52.f);
			const FVector Facing = -L.Along;   // looking past your feet, out over the rail
			const FTransform Hip(FRotationMatrix::MakeFromXZ(GetActorTransform().TransformVectorNoScale(Facing), GetActorUpVector()).Rotator(),
				LocalToWorld(HipL));
			const FVector Exit = LocalToWorld(L.Foot + L.Along * 60.f + L.Side * 75.f);
			S->Init(Planet.Get(), Hip, EPlanetSeatPose::Recline, Exit, TEXT("空中躺椅"), FVector(20.f, 0.f, -12.f), FVector(95.f, 36.f, 14.f));
			Seats.Add(S);
		}
	}
}

FVector APlanetSkyDeck::GetArrivalFeet(FVector& OutFacing) const
{
	// Near the back of the deck, looking out through the opening towards home
	OutFacing = GetActorForwardVector();
	return LocalToWorld(FVector(-240.f, 0.f, FloorZ(240.f)));
}

void APlanetSkyDeck::GetTowerSpot(FVector& OutPos, FVector& OutFront) const
{
	using namespace PlanetSkyDeckDetail;
	const FVector L = Polar(DR * 0.52f, 112.f, 0.f);
	OutPos = LocalToWorld(FVector(L.X, L.Y, FloorZ(L.Size2D())));
	OutFront = GetActorTransform().TransformVectorNoScale(-L.GetSafeNormal());   // facing the middle of the deck
}

void APlanetSkyDeck::Tick(float DeltaSeconds)
{
	using namespace PlanetSkyDeckDetail;
	Super::Tick(DeltaSeconds);
	Time += DeltaSeconds;
	const float Night = Planet.IsValid() ? Planet->GetNightAmount() : 0.f;

	// Lanterns: dim panes by day, warm light at night
	if (LampMID) LampMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(1.f, 0.72f, 0.4f) * FMath::Lerp(0.35f, 3.2f, Night));
	for (UPointLightComponent* L : Lamps) if (L) L->SetIntensity(Night * 900.f);

	// The light column: a soft pulse, and rings drifting up from the ground circle to the deck
	const float Pulse = 0.8f + 0.2f * FMath::Sin(Time * 2.4f);
	if (LiftMID) LiftMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.45f, 0.9f, 1.f) * (FMath::Lerp(1.4f, 3.f, Night) * Pulse));
	const FVector Top = LocalToWorld(FVector(LiftOut, 0.f, FloorZ(LiftOut)));
	for (int32 i = 0; i < Rings.Num(); ++i)
	{
		const float F = FMath::Fmod(Time * 0.06f + float(i) / Rings.Num(), 1.f);
		if (Rings[i]) Rings[i]->SetWorldLocation(FMath::Lerp(PadGround + (Top - PadGround).GetSafeNormal() * 30.f, Top, F));
	}
	TickLift(DeltaSeconds);
}

void APlanetSkyDeck::TickLift(float DeltaSeconds)
{
	using namespace PlanetSkyDeckDetail;
	APlanetCharacter* C = Rider.Get();
	if (!C) C = Cast<APlanetCharacter>(UGameplayStatics::GetPlayerCharacter(this, 0));
	if (!C) return;
	UCharacterMovementComponent* M = C->GetCharacterMovement();
	const float HalfH = C->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const FVector Up = -M->GetGravityDirection();
	const FVector Feet = C->GetActorLocation() - Up * HalfH;

	const FVector DeckPad = LocalToWorld(FVector(DeckLiftR, 0.f, FloorZ(DeckLiftR)));
	const FVector Top = LocalToWorld(FVector(LiftOut, 0.f, FloorZ(LiftOut) + 20.f));
	auto OnPad = [&](const FVector& Pad)
	{
		const FVector D = Feet - Pad;
		const float Along = FVector::DotProduct(D, Up);
		return FVector::VectorPlaneProject(D, Up).Size() < PadRadius && Along > -60.f && Along < 140.f;
	};

	if (LiftT < 0.f)
	{
		const bool bOnGround = OnPad(PadGround), bOnDeck = OnPad(DeckPad);
		if (!bOnGround) bGroundArmed = true;
		if (!bOnDeck) bDeckArmed = true;
		const bool bFree = !C->GetDrivenVehicle() && !C->IsSeated() && M->IsMovingOnGround();
		if (!bFree) return;
		if (bOnGround && bGroundArmed)
		{
			LiftPath = { Feet, PadGround + (Top - PadGround) * 0.5f, Top, DeckPad };
		}
		else if (bOnDeck && bDeckArmed)
		{
			LiftPath = { Feet, Top, PadGround + (Top - PadGround) * 0.5f, PadGround };
		}
		else
		{
			return;
		}
		LiftLen = 0.f;
		for (int32 i = 0; i + 1 < LiftPath.Num(); ++i) LiftLen += FVector::Dist(LiftPath[i], LiftPath[i + 1]);
		LiftT = 0.f;
		Rider = C;
		bGroundArmed = bDeckArmed = false;
		M->StopMovementImmediately();
		M->SetMovementMode(MOVE_None);
		return;
	}

	// Riding: eased along the path, about 6 m/s at full speed
	const float Duration = LiftLen / 650.f + 1.2f;
	LiftT += DeltaSeconds / Duration;
	const float E = FMath::InterpEaseInOut(0.f, 1.f, FMath::Clamp(LiftT, 0.f, 1.f), 2.2f);
	float Dist = E * LiftLen;
	FVector P = LiftPath.Last();
	for (int32 i = 0; i + 1 < LiftPath.Num(); ++i)
	{
		const float Seg = FVector::Dist(LiftPath[i], LiftPath[i + 1]);
		if (Dist <= Seg || i + 2 == LiftPath.Num())
		{
			P = FMath::Lerp(LiftPath[i], LiftPath[i + 1], Seg > 0.f ? FMath::Clamp(Dist / Seg, 0.f, 1.f) : 1.f);
			break;
		}
		Dist -= Seg;
	}
	const FVector PUp = Planet.IsValid() ? (P - Planet->GetPlanetCenter()).GetSafeNormal() : Up;
	C->SetActorLocation(P + PUp * (HalfH + 4.f), false, nullptr, ETeleportType::TeleportPhysics);
	if (LiftT >= 1.f)
	{
		LiftT = -1.f;
		Rider = nullptr;
		M->SetMovementMode(MOVE_Falling);
	}
}

// ------------------------------------------------------------------------------------------
// Where it goes: beside the villa, high enough over the ground, with dry level land under the light column
// ------------------------------------------------------------------------------------------

void APlanetWorld::SpawnSkyDeck()
{
	using namespace PlanetSkyDeckDetail;
	UWorld* World = GetWorld();
	if (!World || !World->IsGameWorld() || !bHasHome || SkyDeck) return;
	const FVector Center = GetActorLocation();
	const FVector Home = HomeDir.GetSafeNormal();
	const FVector T1 = FVector::VectorPlaneProject(HomeR, Home).GetSafeNormal();
	const FVector T2 = FVector::CrossProduct(Home, T1);
	auto Walk = [&](const FVector& From, const FVector& Dir, float Dist)
	{
		const FVector Axis = FVector::CrossProduct(From, Dir).GetSafeNormal();
		return FQuat(Axis, Dist / Radius).RotateVector(From).GetSafeNormal();
	};
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PlanetSkyDeckSpot), false, this);
	Params.AddIgnoredComponent(TerrainMesh.Get());

	for (float Ring = 3600.f; Ring <= 9000.f; Ring += 600.f)
	{
		for (int32 a = 0; a < 16; ++a)
		{
			// Try the villa's sides first, then round
			const float Ang = 2.f * PI * ((a % 2 == 0) ? a / 2 : 16 - (a + 1) / 2) / 16.f;
			const FVector Dir = Walk(Home, T1 * FMath::Cos(Ang) + T2 * FMath::Sin(Ang), Ring);
			const FVector Toward = FVector::VectorPlaneProject(Home - Dir, Dir).GetSafeNormal();   // the opening faces home
			if (Toward.IsNearlyZero()) continue;
			const FVector Side = FVector::CrossProduct(Dir, Toward);

			// Highest ground under the island, so its rock never touches the hills
			float MaxR = (GetSurfacePoint(Dir) - Center).Size();
			for (int32 k = 0; k < 12; ++k)
			{
				const float A = 2.f * PI * k / 12.f;
				for (const float D : { DR * 0.5f, RockR + 100.f })
				{
					MaxR = FMath::Max(MaxR, (GetSurfacePoint(Walk(Dir, Toward * FMath::Cos(A) + Side * FMath::Sin(A), D)) - Center).Size());
				}
			}
			const float FloorR = MaxR + APlanetSkyDeck::Altitude;
			// The light column's circle, straight under the point beside the opening
			const FVector Beside = Center + Dir * FloorR + Toward * LiftOut;
			const FVector PadDir = (Beside - Center).GetSafeNormal();
			const float PadH = HeightAt(PadDir);
			if (PadH < 60.f) continue;   // not in the sea or on the beach line
			bool bLevel = true;
			for (int32 k = 0; k < 6 && bLevel; ++k)
			{
				const float A = 2.f * PI * k / 6.f;
				bLevel = FMath::Abs(HeightAt(Walk(PadDir, Toward * FMath::Cos(A) + Side * FMath::Sin(A), 220.f)) - PadH) < 70.f;
			}
			if (!bLevel) continue;
			const FVector Pad = GetSurfacePoint(PadDir);
			if (FVector::Dist(Pad, GetHomeLocation()) < 2400.f) continue;
			if (Plane && FVector::Dist(Pad, Plane->GetActorLocation()) < 2600.f) continue;
			// Nothing standing there (trees, the garage, the car...)
			if (World->OverlapAnyTestByChannel(Pad + PadDir * 160.f, FQuat::Identity, ECC_Visibility, FCollisionShape::MakeSphere(240.f), Params)) continue;

			FActorSpawnParameters SP;
			SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			SP.ObjectFlags |= RF_Transient;
			const FTransform Xf(FRotationMatrix::MakeFromZX(Dir, Toward).Rotator(), Center + Dir * FloorR);
			SkyDeck = World->SpawnActor<APlanetSkyDeck>(APlanetSkyDeck::StaticClass(), Xf, SP);
			if (SkyDeck) SkyDeck->Init(this);
			UE_LOG(LogTemp, Log, TEXT("Sky deck: %.0f m from home, floor %.0f m above the highest ground under it"), Ring / 100.f, APlanetSkyDeck::Altitude / 100.f);
			return;
		}
	}
	UE_LOG(LogTemp, Warning, TEXT("Sky deck: no place found"));
}
