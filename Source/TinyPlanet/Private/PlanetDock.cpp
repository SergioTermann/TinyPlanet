// The wooden dock on the shore nearest the villa, and the boat moored at its end.

#include "PlanetWorld.h"
#include "PlanetBoat.h"

#include "LowPolyMeshBuilder.h"
#include "Components/StaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/StaticMesh.h"
#include "Engine/CollisionProfile.h"
#include "Engine/World.h"

namespace PlanetDockDetail
{
	constexpr float HalfWidth = 100.f;    // deck half width
	constexpr float DeckHeight = 70.f;    // deck top above sea level
	constexpr float MoorGap = 25.f;       // between the dock edge and the boat's side
	constexpr float BoatBack = 210.f;     // boat centre this far back from the dock end
}

void APlanetWorld::CreateDockComponents()
{
	auto NewSM = [this](const TCHAR* Name)
	{
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this, MakeUniqueObjectName(this, UStaticMeshComponent::StaticClass(), Name), RF_Transient);
		C->SetupAttachment(Root);
		C->SetMobility(EComponentMobility::Movable);
		C->SetCanEverAffectNavigation(false);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->RegisterComponent();
		return C;
	};
	DockMesh = NewSM(TEXT("Dock"));
	DockGlow = NewSM(TEXT("DockGlow"));
	DockGlow->SetCastShadow(false);

	DockCollision = NewObject<UInstancedStaticMeshComponent>(this, MakeUniqueObjectName(this, UInstancedStaticMeshComponent::StaticClass(), TEXT("DockCollision")), RF_Transient);
	DockCollision->SetupAttachment(Root);
	DockCollision->SetMobility(EComponentMobility::Movable);
	DockCollision->SetCanEverAffectNavigation(false);
	DockCollision->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	DockCollision->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
	DockCollision->SetVisibility(false);
	DockCollision->RegisterComponent();

	DockLight = NewObject<UPointLightComponent>(this, MakeUniqueObjectName(this, UPointLightComponent::StaticClass(), TEXT("DockLight")), RF_Transient);
	DockLight->SetupAttachment(Root);
	DockLight->SetMobility(EComponentMobility::Movable);
	DockLight->SetIntensityUnits(ELightUnits::Lumens);
	DockLight->SetLightColor(FLinearColor(1.f, 0.78f, 0.5f));
	DockLight->SetAttenuationRadius(1400.f);
	DockLight->SetSourceRadius(10.f);
	DockLight->SetCastShadows(false);
	DockLight->SetVisibility(false);
	DockLight->RegisterComponent();
}

FVector APlanetWorld::DockDir(float S, float L) const
{
	const float A = S / Radius;
	const FVector Base = HomeDir * FMath::Cos(A) + DockT * FMath::Sin(A);
	const FVector N = FVector::CrossProduct(HomeDir, DockT).GetSafeNormal();
	return (Base + N * (L / Radius)).GetSafeNormal();
}

void APlanetWorld::DockCoords(const FVector& D, float& S, float& L) const
{
	const FVector N = FVector::CrossProduct(HomeDir, DockT).GetSafeNormal();
	S = FMath::Atan2(FVector::DotProduct(D, DockT), FVector::DotProduct(D, HomeDir)) * Radius;
	L = FVector::DotProduct(D, N) * Radius;
}

bool APlanetWorld::IsNearDock(const FVector& D, float MeterMargin) const
{
	using namespace PlanetDockDetail;
	if (!bHasDock || FVector::DotProduct(D, HomeDir) < 0.5f) return false;
	float S, L;
	DockCoords(D, S, L);
	const float M = MeterMargin * 100.f;
	if (S > DockS0 - M && S < DockS1 + M && FMath::Abs(L) < HalfWidth + M) return true;
	const float BoatSpan = APlanetBoat::HalfLength + 40.f + M;
	if (FMath::Abs(S - BoatS) < BoatSpan && FMath::Abs(L - BoatLat) < APlanetBoat::HalfBeam + 40.f + M) return true;
	// Keep the lane the boat leaves by free of rocks and other props
	return S > BoatS && S < BoatS + 3000.f + M && FMath::Abs(L - BoatLat) < 300.f + M;
}

float APlanetWorld::DockDeckTop(float S) const
{
	using namespace PlanetDockDetail;
	// Level over the water, ramping up where the beach is higher than the deck
	float Ground = -BIG_NUMBER;
	for (const float dS : { -60.f, 0.f, 60.f })
	{
		for (const float L : { -HalfWidth, 0.f, HalfWidth })
		{
			Ground = FMath::Max(Ground, HeightAt(DockDir(S + dS, L)));
		}
	}
	return FMath::Max(DeckHeight, Ground + 12.f);
}

void APlanetWorld::FindDockSite()
{
	using namespace PlanetDockDetail;
	bHasDock = false;
	if (!bHasHome) return;
	// Chosen on the sea floor as it was before it was deepened, so the dock keeps its place
	TGuardValue<bool> OldSeaFloor(bDeepSea, false);
	const float NeedDepth = APlanetBoat::MinDepth + 25.f;
	const FVector HomeDT = DockT;
	float BestScore = BIG_NUMBER;
	FVector BestT = FVector::ZeroVector;
	float BestS0 = 0.f, BestS1 = 0.f, BestBS = 0.f, BestBL = 0.f;

	for (int32 a = 0; a < 72; ++a)
	{
		const float Ang = a * (2.f * PI / 72.f);
		DockT = (HomeF * FMath::Cos(Ang) + HomeR * FMath::Sin(Ang)).GetSafeNormal();

		// Walk out from the house until the ground dips under the sea
		float Shore = -1.f;
		for (float S = 1200.f; S <= 9000.f; S += 50.f)
		{
			if (HeightAt(DockDir(S, 0.f)) < 0.f) { Shore = S; break; }
		}
		if (Shore < 0.f) continue;
		const float S0 = Shore - 350.f;
		if (IsNearHome(DockDir(S0, 0.f), 16.f)) continue;

		for (float E = Shore + 300.f; E <= Shore + 1600.f; E += 100.f)
		{
			// Past the waterline the dock must stay over water (no sandbars poking out)
			bool bOverWater = true;
			for (float S = Shore + 100.f; S <= E; S += 100.f)
			{
				if (HeightAt(DockDir(S, 0.f)) > -10.f) { bOverWater = false; break; }
			}
			if (!bOverWater) break;

			bool bFound = false;
			for (const float Side : { 1.f, -1.f })
			{
				const float BS = E - BoatBack;
				const float BL = Side * (HalfWidth + MoorGap + APlanetBoat::HalfBeam);
				bool bDeep = true;
				for (const float dS : { -260.f, 0.f, 260.f })
				{
					for (const float dL : { -100.f, 0.f, 100.f })
					{
						if (-HeightAt(DockDir(BS + dS, BL + dL)) < NeedDepth) bDeep = false;
					}
				}
				// ...and room to leave: open water ahead of the bow (the more the better)
				float Clear = 0.f;
				for (float dS = 250.f; dS <= 3000.f; dS += 125.f)
				{
					bool bOpen = true;
					for (const float dL : { -150.f, 0.f, 150.f })
					{
						if (-HeightAt(DockDir(BS + dS, BL + dL)) < NeedDepth) bOpen = false;
					}
					if (!bOpen) break;
					Clear = dS;
				}
				if (!bDeep || Clear < 900.f) continue;
				const float Score = Shore + (E - S0) * 2.f - Clear * 1.5f;
				if (Score < BestScore)
				{
					BestScore = Score;
					BestT = DockT;
					BestS0 = S0; BestS1 = E; BestBS = BS; BestBL = BL;
				}
				bFound = true;
				break;
			}
			if (bFound) break;
		}
	}

	DockT = HomeDT;
	if (BestT.IsZero())
	{
		UE_LOG(LogTemp, Warning, TEXT("TinyPlanet: no shore near the villa for a dock"));
		return;
	}
	DockT = BestT;
	DockS0 = BestS0; DockS1 = BestS1; BoatS = BestBS; BoatLat = BestBL;
	bHasDock = true;
	UE_LOG(LogTemp, Log, TEXT("TinyPlanet: dock from %.0f m to %.0f m from the house"), DockS0 / 100.f, DockS1 / 100.f);
}

namespace
{
	/** Oriented box from flat-shaded triangles. */
	void AddBox(FLowPolyMeshBuilder& B, const FVector& C, const FVector& X, const FVector& Y, const FVector& Z, const FVector& H, const FLinearColor& Col)
	{
		FVector P[8];
		for (int32 i = 0; i < 8; ++i)
		{
			P[i] = C + X * H.X * ((i & 1) ? 1.f : -1.f) + Y * H.Y * ((i & 2) ? 1.f : -1.f) + Z * H.Z * ((i & 4) ? 1.f : -1.f);
		}
		static const int32 F[6][4] = { { 0, 1, 3, 2 }, { 4, 5, 7, 6 }, { 0, 1, 5, 4 }, { 2, 3, 7, 6 }, { 0, 2, 6, 4 }, { 1, 3, 7, 5 } };
		for (const auto& Q : F)
		{
			B.AddTri(P[Q[0]], P[Q[1]], P[Q[2]], Col, C);
			B.AddTri(P[Q[0]], P[Q[2]], P[Q[3]], Col, C);
		}
	}
}

void APlanetWorld::BuildDock()
{
	using namespace PlanetDockDetail;
	if (!DockMesh) return;
	DockCollision->ClearInstances();
	DockMesh->SetStaticMesh(nullptr);
	DockGlow->SetStaticMesh(nullptr);
	DockLight->SetVisibility(false);
	if (!bHasDock) return;

	FLowPolyMeshBuilder B, Glow;
	FRandomStream Rng(Seed + 77);
	const FVector N = FVector::CrossProduct(HomeDir, DockT).GetSafeNormal();
	auto Tangent = [&](float S)
	{
		const float A = S / Radius;
		return (DockT * FMath::Cos(A) - HomeDir * FMath::Sin(A)).GetSafeNormal();
	};
	auto At = [&](float S, float L, float H) { return DockDir(S, L) * (Radius + H); };
	auto Wood = [&](float Shade) { return FLowPolyMeshBuilder::VC(FLinearColor(0.30f, 0.19f, 0.10f) * Shade); };
	auto Coll = [&](const FVector& C, const FVector& X, const FVector& Y, const FVector& Size)
	{
		DockCollision->AddInstance(FTransform(FRotationMatrix::MakeFromXY(X, Y).ToQuat(), C, Size / 100.f));
	};

	// Deck planks (with small gaps) on two stringers
	for (float S = DockS0; S <= DockS1; S += 28.f)
	{
		const FVector Up = DockDir(S, 0.f), Tg = Tangent(S);
		const float Top = DockDeckTop(S);
		AddBox(B, At(S, 0.f, Top - 2.5f), Tg, N, Up, FVector(12.5f, HalfWidth, 2.5f), Wood(Rng.FRandRange(0.8f, 1.15f)));
	}
	for (float S = DockS0 + 50.f; S < DockS1; S += 100.f)
	{
		const FVector Up = DockDir(S, 0.f), Tg = Tangent(S);
		const float Top = DockDeckTop(S);
		for (const float L : { -HalfWidth + 20.f, HalfWidth - 20.f })
		{
			AddBox(B, At(S, L, Top - 11.f), Tg, N, Up, FVector(52.f, 5.f, 6.f), Wood(0.6f));
		}
		Coll(At(S, 0.f, Top - 10.f), Tg, N, FVector(106.f, HalfWidth * 2.f, 20.f));
	}
	// Edge boards along both sides
	for (float S = DockS0 + 50.f; S < DockS1; S += 100.f)
	{
		const FVector Up = DockDir(S, 0.f), Tg = Tangent(S);
		const float Top = DockDeckTop(S);
		for (const float L : { -HalfWidth - 2.f, HalfWidth + 2.f })
		{
			AddBox(B, At(S, L, Top - 6.f), Tg, N, Up, FVector(51.f, 2.f, 6.f), Wood(0.7f));
		}
	}

	// Piles down to the sea bed; the last pair stand up as bollards
	TArray<float> PileS;
	for (float S = DockS0 + 150.f; S < DockS1 - 60.f; S += 220.f) PileS.Add(S);
	PileS.Add(DockS1 - 15.f);
	for (int32 i = 0; i < PileS.Num(); ++i)
	{
		const float S = PileS[i];
		const bool bEnd = i == PileS.Num() - 1;
		for (const float L : { -HalfWidth - 6.f, HalfWidth + 6.f })
		{
			const FVector Up = DockDir(S, L);
			const float Bottom = HeightAt(Up) - 40.f;
			const float Top = DockDeckTop(S) + (bEnd ? 45.f : -3.f);
			if (Top - Bottom < 10.f) continue;
			B.AddFrustum(Up * (Radius + Bottom), 9.f, bEnd ? 8.f : 9.f, Top - Bottom, 10, Wood(0.5f), Rng, 0.f, false, FRotationMatrix::MakeFromZ(Up).ToQuat());
			if (bEnd) B.AddFrustum(Up * (Radius + Top), 8.f, 0.f, 4.f, 10, Wood(0.45f), Rng);
			Coll(Up * (Radius + (Bottom + Top) * 0.5f), Tangent(S), N, FVector(18.f, 18.f, Top - Bottom));
		}
	}

	// Mooring cleats on the boat side
	const float Side = FMath::Sign(BoatLat);
	for (const float dS : { -150.f, 150.f })
	{
		const float S = BoatS + dS;
		const FVector Up = DockDir(S, Side * (HalfWidth - 12.f)), Tg = Tangent(S);
		const float Top = DockDeckTop(S);
		AddBox(B, Up * (Radius + Top + 3.f), Tg, N, Up, FVector(3.f, 3.f, 3.f), FLowPolyMeshBuilder::VC(70, 72, 76));
		AddBox(B, Up * (Radius + Top + 6.5f), Tg, N, Up, FVector(11.f, 2.5f, 1.5f), FLowPolyMeshBuilder::VC(70, 72, 76));
	}

	// Lamp post at the far end, on the side away from the boat
	{
		const float S = DockS1 - 45.f, L = -Side * (HalfWidth - 15.f);
		const FVector Up = DockDir(S, L);
		const float Base = DockDeckTop(S);
		const FLinearColor Dark = FLowPolyMeshBuilder::VC(38, 40, 44);
		const FQuat Rot = FRotationMatrix::MakeFromZ(Up).ToQuat();
		B.AddFrustum(Up * (Radius + Base), 7.f, 6.f, 12.f, 10, Dark, Rng, 0.f, false, Rot);
		B.AddFrustum(Up * (Radius + Base), 3.5f, 3.f, 250.f, 10, Dark, Rng, 0.f, false, Rot);
		B.AddFrustum(Up * (Radius + Base + 262.f), 12.f, 4.f, 9.f, 10, Dark, Rng, 0.f, false, Rot);
		Glow.AddBlob(Up * (Radius + Base + 255.f), FVector(8.f, 8.f, 8.f), 1, 0.f, Rng, [](const FVector&) { return FLinearColor::White; });
		DockLight->SetRelativeLocation(Up * (Radius + Base + 240.f));
	}

	UMaterialInterface* VertexMat = LoadMat(TEXT("/Game/Materials/M_Terrain.M_Terrain"), TEXT("/Engine/EngineDebugMaterials/VertexColorMaterial.VertexColorMaterial"));
	DockMesh->SetStaticMesh(B.Build(this, MakeUniqueObjectName(this, UStaticMesh::StaticClass(), TEXT("DockMesh")), VertexMat, false));
	DockMesh->SetMaterial(0, VertexMat);
	if (HomeGlowMID)
	{
		DockGlow->SetStaticMesh(Glow.Build(this, MakeUniqueObjectName(this, UStaticMesh::StaticClass(), TEXT("DockGlowMesh")), HomeGlowMID, false));
		DockGlow->SetMaterial(0, HomeGlowMID);
	}
}

bool APlanetWorld::GetDockDeck(FVector& OutDir0, FVector& OutDir1, float& OutHalfWidth) const
{
	if (!bHasDock) return false;
	OutDir0 = DockDir(DockS0, 0.f);
	OutDir1 = DockDir(DockS1, 0.f);
	OutHalfWidth = PlanetDockDetail::HalfWidth;
	return true;
}

bool APlanetWorld::GetDockSpot(FVector& OutPos, FVector& OutFacing) const
{
	if (!bHasDock) return false;
	const FVector Up = DockDir(BoatS, 0.f);
	OutPos = GetActorLocation() + Up * (Radius + DockDeckTop(BoatS) + 100.f);
	OutFacing = FVector::CrossProduct(HomeDir, DockT).GetSafeNormal() * FMath::Sign(BoatLat);
	return true;
}

void APlanetWorld::SpawnBoat()
{
	UWorld* W = GetWorld();
	if (!W || !W->IsGameWorld() || !bHasDock || Boat) return;
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Params.ObjectFlags |= RF_Transient;
	const FVector Up = DockDir(BoatS, BoatLat);
	const float A = BoatS / Radius;
	const FVector Fwd = (DockT * FMath::Cos(A) - HomeDir * FMath::Sin(A)).GetSafeNormal();
	Boat = W->SpawnActor<APlanetBoat>(APlanetBoat::StaticClass(), FTransform(GetActorLocation() + Up * Radius), Params);
	if (Boat) Boat->Init(this, GetActorLocation() + Up * Radius, Fwd);
}
