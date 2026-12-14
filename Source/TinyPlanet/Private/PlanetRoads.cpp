// Roads and bridges.
//
// Once the teleport towers stand (PlanetWaypoint.cpp), a road network is laid from the end of the villa's driveway
// to the dock and to every tower. Routes are searched on a lattice of points over the whole planet: land is cheap,
// beaches cost more and open water a lot more, so a road goes round a bay when that is not much longer and only
// crosses the sea where the land gives out. Each new road starts from the nearest point of what is already built,
// which gives the junctions. The lattice path is pulled straight where the ground allows, its corners are rounded,
// and it is sampled every metre.
//
// Along that line the road gets its height: just above the ground on land, and over water a deck 3 m above the sea
// with ramps of at most 10 % at both ends. Wherever the surface ends up clear of the ground the road becomes a
// bridge: a stone deck with parapets, lanterns, and arches on piers standing on the sea bed.
// The paving, decks, parapets and piers are solid (people and the car use them); trees, rocks and grass make way.

#include "PlanetWorld.h"
#include "PlanetHomeKit.h"
#include "LowPolyMeshBuilder.h"

#include "ProceduralMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/StaticMesh.h"
#include "Engine/CollisionProfile.h"
#include "Engine/World.h"
#include "Async/ParallelFor.h"
#include "Algo/Reverse.h"

namespace PlanetRoadDetail
{
	constexpr float RoadHalf = 190.f;      // half width of the carriageway
	constexpr float KerbW = 22.f;          // darker edge stones each side
	constexpr float RoadLift = 5.f;        // paving above the ground
	constexpr float RoadStep = 100.f;      // distance between samples
	constexpr float WaterLine = 25.f;      // ground lower than this (above sea level) needs a bridge
	constexpr float DeckHeight = 300.f;    // bridge deck above sea level
	constexpr float MaxSlope = 0.10f;      // ramps
	constexpr float SlabT = 42.f;          // deck thickness
	constexpr float ParapetH = 80.f, ParapetW = 30.f;
	constexpr float PlazaR = 430.f;        // paved circle around a tower
	constexpr float CellSize = 700.f;      // FindRoad's grid
	constexpr float WaterCost = 1.4f;      // a metre of bridge is worth this many metres of road: cross a bay rather than drive all the way round it
	constexpr float HomeBridgeAvoidRadius = 4200.f;
	constexpr float BranchSink = 0.6f;     // a branch lies a hair lower, so it tucks under the road it joins

	float ArcCm(const FVector& A, const FVector& B, float R)
	{
		return FMath::Acos(FMath::Clamp(float(FVector::DotProduct(A, B)), -1.f, 1.f)) * R;
	}

	/** Resamples a line of unit directions at an even spacing (cm on a sphere of radius R). */
	TArray<FVector> Resample(const TArray<FVector>& P, float R, float Spacing)
	{
		if (P.Num() < 2) return P;
		TArray<float> Cum;
		Cum.Add(0.f);
		for (int32 i = 1; i < P.Num(); ++i) Cum.Add(Cum.Last() + ArcCm(P[i - 1], P[i], R));
		const float Total = Cum.Last();
		const int32 N = FMath::Max(1, FMath::RoundToInt(Total / Spacing));
		TArray<FVector> Out;
		Out.Reserve(N + 1);
		int32 k = 0;
		for (int32 i = 0; i <= N; ++i)
		{
			const float S = Total * i / N;
			while (k + 2 < P.Num() && Cum[k + 1] < S) ++k;
			const float T = FMath::Clamp((S - Cum[k]) / FMath::Max(Cum[k + 1] - Cum[k], 1e-3f), 0.f, 1.f);
			Out.Add(FMath::Lerp(P[k], P[k + 1], T).GetSafeNormal());
		}
		return Out;
	}

	FIntVector CellOf(const FVector& P, float Size)
	{
		return FIntVector(FMath::FloorToInt(float(P.X) / Size), FMath::FloorToInt(float(P.Y) / Size), FMath::FloorToInt(float(P.Z) / Size));
	}

	struct FOpenNode
	{
		float D;
		int32 I;
		bool operator<(const FOpenNode& O) const { return D < O.D; }
	};

	FLinearColor Stone(uint8 R, uint8 G, uint8 B, float Shade = 1.f)
	{
		FLinearColor L = FLinearColor::FromSRGBColor(FColor(R, G, B)) * Shade;
		L.A = 1.f;
		return FLowPolyMeshBuilder::VC(L);
	}
}

// ==========================================================================================
// Queries
// ==========================================================================================

void APlanetWorld::AddRoadToCells(int32 Road)
{
	using namespace PlanetRoadDetail;
	if (!Roads.IsValidIndex(Road)) return;
	const FRoad& Rd = Roads[Road];
	for (int32 i = 0; i < Rd.Dirs.Num(); ++i)
	{
		const FIntVector K = CellOf(Rd.Dirs[i] * Radius, CellSize);
		RoadCells.FindOrAdd(K).Add(FIntPoint(Road, i));
		for (int32 dz = -1; dz <= 1; ++dz) for (int32 dy = -1; dy <= 1; ++dy) for (int32 dx = -1; dx <= 1; ++dx) RoadNear.Add(K + FIntVector(dx, dy, dz));
	}
}

bool APlanetWorld::RoadAtDir(const FVector& D, float MarginCm, float* OutTop, bool* bOutDeck) const
{
	using namespace PlanetRoadDetail;
	const FVector P = D * Radius;
	const float RoadReach = RoadHalf + KerbW + MarginCm;
	if (Roads.Num() > 0)
	{
		const FIntVector K = CellOf(P, CellSize);
		const int32 R = FMath::Max(1, FMath::CeilToInt((RoadReach + RoadStep) / CellSize));
		if (R > 1 || RoadNear.Contains(K))
		{
			float Best = RoadReach, Top = 0.f;
			bool bFound = false, bDeck = false;
			for (int32 dz = -R; dz <= R; ++dz) for (int32 dy = -R; dy <= R; ++dy) for (int32 dx = -R; dx <= R; ++dx)
			{
				const TArray<FIntPoint>* List = RoadCells.Find(K + FIntVector(dx, dy, dz));
				if (!List) continue;
				for (const FIntPoint& S : *List)
				{
					const FRoad& Rd = Roads[S.X];
					const int32 i = S.Y;
					const FVector A = Rd.Dirs[i] * Radius;
					FVector Q = A;
					float T = 0.f;
					const bool bNext = i + 1 < Rd.Dirs.Num();
					if (bNext)
					{
						const FVector AB = Rd.Dirs[i + 1] * Radius - A;
						T = FMath::Clamp(float(FVector::DotProduct(P - A, AB) / FMath::Max(AB.SizeSquared(), 1.0)), 0.f, 1.f);
						Q = A + AB * T;
					}
					const float Dist = FVector::Dist(P, Q);
					if (Dist < Best)
					{
						Best = Dist;
						bFound = true;
						Top = bNext ? FMath::Lerp(Rd.Top[i], Rd.Top[i + 1], T) : Rd.Top[i];
						bDeck = Rd.Deck[i] || (bNext && Rd.Deck[i + 1]);
					}
				}
			}
			if (bFound)
			{
				if (OutTop) *OutTop = Top;
				if (bOutDeck) *bOutDeck = bDeck;
				return true;
			}
		}
	}
	for (const FVector& C : RoadPlazas)
	{
		if (FVector::Dist(P, C * Radius) < PlazaR + KerbW + MarginCm)
		{
			if (OutTop) *OutTop = HeightAt(D) + RoadLift;
			if (bOutDeck) *bOutDeck = false;
			return true;
		}
	}
	return false;
}

bool APlanetWorld::FindRoad(const FVector& WorldPos, float MarginCm, float* OutTop, bool* bOutDeck) const
{
	return RoadAtDir((WorldPos - GetActorLocation()).GetSafeNormal(), MarginCm, OutTop, bOutDeck);
}

FVector APlanetWorld::GetRoadPoint(int32 Road, int32 Sample, FVector* OutForward) const
{
	if (!Roads.IsValidIndex(Road) || Roads[Road].Dirs.Num() == 0) return GetActorLocation();
	const FRoad& Rd = Roads[Road];
	const int32 N = Rd.Dirs.Num();
	const int32 i = FMath::Clamp(Sample, 0, N - 1);
	if (OutForward)
	{
		*OutForward = FVector::VectorPlaneProject(Rd.Dirs[FMath::Min(i + 1, N - 1)] - Rd.Dirs[FMath::Max(i - 1, 0)], Rd.Dirs[i]).GetSafeNormal();
	}
	return GetActorLocation() + Rd.Dirs[i] * (Radius + Rd.Top[i]);
}

// ==========================================================================================
// Planning
// ==========================================================================================

void APlanetWorld::BuildRoads(const TArray<FRoadStop>& Stops)
{
	using namespace PlanetRoadDetail;
	Roads.Reset();
	Bridges.Reset();
	RoadPlazas.Reset();
	RoadLamps.Reset();
	RoadCells.Reset();
	RoadNear.Reset();
	UWorld* World = GetWorld();
	if (!World || !World->IsGameWorld() || !bHasHome) return;
	const double StartTime = FPlatformTime::Seconds();

	const float PlateauH = 450.f / 2600.f * TerrainHeight;
	const float GarX = PlanetHomeDetail::GarX, GarY = PlanetHomeDetail::GarY;

	// Things a road must not run over: ore veins and crystals (trees and rocks simply make way later)
	TArray<FVector> Keep;
	for (UInstancedStaticMeshComponent* ISM : { IronOre.Get(), CopperOre.Get(), Crystals.Get() })
	{
		for (int32 i = 0; ISM && i < ISM->GetInstanceCount(); ++i)
		{
			FTransform X;
			ISM->GetInstanceTransform(i, X, false);
			Keep.Add(X.GetLocation().GetSafeNormal());
		}
	}
	const float KeepCos = FMath::Cos(450.f / Radius), TowerCos = FMath::Cos(620.f / Radius);

	auto HomeDirAt = [this](float X, float Y)
	{
		const float Z = FMath::Sqrt(FMath::Max(0.f, 1.f - (X * X + Y * Y) / (Radius * Radius)));
		return (HomeDir * Z + (HomeF * X + HomeR * Y) / Radius).GetSafeNormal();
	};

	// The driveway has two ways out: straight ahead, and off its side (towards the sea)
	const float SideX = GarX + 420.f, SideY = GarY - PlanetHomeDetail::GarHalfW;
	const FVector StartDir = (GetPlayerStart() - GetActorLocation()).GetSafeNormal();
	const float StartCos = FMath::Cos(600.f / Radius);

	// How dear a metre of road is here (1 = open land); negative = no road at all
	auto CostAt = [&](const FVector& D) -> float
	{
		float X = 0.f, Y = 0.f, C = 1.f;
		if (HomeLocal(D, X, Y))
		{
			// the villa's grounds (house, terrace, garage, garden), except the two lanes out of the driveway
			using namespace PlanetHomeDetail;
			const bool bGrounds = X > -GX - 350.f && X < DX1 + 350.f && Y > SideY - 350.f && Y < DY1 + 350.f;
			const bool bFront = X > GarX + 600.f && FMath::Abs(Y - GarY) < 330.f;
			const bool bSide = FMath::Abs(X - SideX) < 330.f && Y < SideY + 60.f;
			if (bGrounds && !bFront && !bSide) return -1.f;
			if (FVector::DotProduct(D, StartDir) > StartCos) return -1.f;   // where the explorer starts
			if (IsOnHomePath(D, 3.5f)) C *= 6.f;                            // cross the stepping stones if need be, don't follow them
		}
		if (IsNearDock(D, 3.f)) return -1.f;
		// the lowest ground under the whole width of the road
		const FVector T1 = FVector::CrossProduct(D, FMath::Abs(D.Z) < 0.9f ? FVector::UpVector : FVector::ForwardVector).GetSafeNormal();
		const FVector T2 = FVector::CrossProduct(D, T1);
		const float E = 260.f / Radius;
		float H = HeightAt(D);
		for (const FVector& O : { T1, -T1, T2, -T2 }) H = FMath::Min(H, HeightAt((D + O * E).GetSafeNormal()));
			const bool bWater = H < WaterLine + 10.f;
			if (bWater && HomeLocal(D, X, Y) && FMath::Sqrt(X * X + Y * Y) < HomeBridgeAvoidRadius) return -1.f;
			C *= bWater ? WaterCost : H < PlateauH - 25.f ? 2.f : 1.f;
		for (const FVector& K : Keep) if (FVector::DotProduct(D, K) > KeepCos) { C *= 30.f; break; }
		for (const FRoadStop& S : Stops) if (FVector::DotProduct(D, S.Dir) > TowerCos) { C *= 8.f; break; }
		bool bDeck = false;
		if (RoadAtDir(D, 260.f, nullptr, &bDeck))
		{
			if (bDeck) return -1.f;   // not under or through a bridge
			C *= 3.f;
		}
		return C;
	};
	auto LineCost = [&](const FVector& A, const FVector& B) -> float
	{
		const float L = ArcCm(A, B, Radius);
		const int32 K = FMath::Max(1, FMath::CeilToInt(L / 120.f));
		float Sum = 0.f;
		for (int32 k = 0; k < K; ++k)
		{
			const float C = CostAt(FMath::Lerp(A, B, (k + 0.5f) / K).GetSafeNormal());
			if (C < 0.f) return -1.f;
			Sum += C;
		}
		return Sum * L / K;
	};

	// ---- Lattice of route points over the whole planet (a Fibonacci spiral, ~2.4 m apart) ----
	const int32 N = 48000;
	const float Spacing = FMath::Sqrt(4.f * PI * Radius * Radius / N);
	TArray<FVector> ND;
	TArray<float> NC;
	ND.SetNumUninitialized(N);
	NC.SetNumUninitialized(N);
	{
		const float Golden = PI * (3.f - FMath::Sqrt(5.f));
		for (int32 i = 0; i < N; ++i)
		{
			const float Z = 1.f - 2.f * (i + 0.5f) / N;
			const float Rr = FMath::Sqrt(1.f - Z * Z);
			ND[i] = FVector(FMath::Cos(Golden * i) * Rr, FMath::Sin(Golden * i) * Rr, Z);
		}
	}
	ParallelFor(N, [&](int32 i) { NC[i] = CostAt(ND[i]); });

	const float Cell = Spacing * 1.6f;
	TMap<FIntVector, TArray<int32>> Grid;
	for (int32 i = 0; i < N; ++i) Grid.FindOrAdd(CellOf(ND[i] * Radius, Cell)).Add(i);
	auto ForNear = [&](const FVector& D, float MaxCm, TFunctionRef<void(int32, float)> Fn)
	{
		const FIntVector K = CellOf(D * Radius, Cell);
		const int32 R = FMath::Max(1, FMath::CeilToInt(MaxCm / Cell));
		for (int32 dz = -R; dz <= R; ++dz) for (int32 dy = -R; dy <= R; ++dy) for (int32 dx = -R; dx <= R; ++dx)
		{
			const TArray<int32>* List = Grid.Find(K + FIntVector(dx, dy, dz));
			if (!List) continue;
			for (const int32 j : *List)
			{
				const float Dist = FVector::Dist(ND[j], D) * Radius;
				if (Dist <= MaxCm) Fn(j, Dist);
			}
		}
	};
	TArray<TArray<int32, TInlineAllocator<8>>> Adj;
	Adj.SetNum(N);
	ParallelFor(N, [&](int32 i)
	{
		ForNear(ND[i], Spacing * 1.55f, [&](int32 j, float) { if (j != i) Adj[i].Add(j); });
	});
	auto NearestNode = [&](const FVector& D) -> int32
	{
		int32 Best = INDEX_NONE;
		for (const float SearchRadius : { Spacing * 1.5f, Spacing * 5.f })
		{
			float BestD = BIG_NUMBER;
			ForNear(D, SearchRadius, [&](int32 j, float Dist) { if (NC[j] > 0.f && Dist < BestD) { BestD = Dist; Best = j; } });
			if (Best != INDEX_NONE) break;
		}
		return Best;
	};

	// ---- Where the roads go ----
	struct FTerm { FString Name; int32 Node = INDEX_NONE; TArray<FVector> Lead; FVector Centre = FVector::ZeroVector; bool bPlaza = false; };
	TArray<FTerm> Terms;
	if (bHasDock)
	{
		FTerm T;
		T.Name = TEXT("码头");
		for (float S = DockS0 - 450.f; S <= DockS0 + 26.f; S += 95.f) T.Lead.Add(DockDir(S, 0.f));   // straight onto the planks
		T.Node = NearestNode(T.Lead[0]);
		if (T.Node != INDEX_NONE) Terms.Add(T);
	}
	for (const FRoadStop& S : Stops)
	{
		if (!S.bConnect) continue;
		FTerm T;
		T.Name = S.Name;
		T.Centre = S.Dir.GetSafeNormal();
		T.bPlaza = true;
		T.Node = NearestNode(T.Centre);
		RoadPlazas.Add(T.Centre);
		if (T.Node != INDEX_NONE) Terms.Add(T);
	}
	// Out of the driveway: straight ahead, or off its side
	struct FRootLane { TArray<FVector> Lead; int32 Node = INDEX_NONE; bool bUsed = false; };
	FRootLane Lanes[2];
	for (float X = GarX + 640.f; X <= GarX + 1390.f; X += 93.75f) Lanes[0].Lead.Add(HomeDirAt(X, GarY));
	for (float Y = SideY + 25.f; Y >= SideY - 580.f; Y -= 100.f) Lanes[1].Lead.Add(HomeDirAt(SideX, Y));
	TArray<uint8> Net;      // lattice points lying on a road already built
	Net.SetNumZeroed(N);
	for (FRootLane& L : Lanes)
	{
		L.Node = NearestNode(L.Lead.Last());
		if (L.Node != INDEX_NONE) Net[L.Node] = 1;
	}
	if (Lanes[0].Node == INDEX_NONE && Lanes[1].Node == INDEX_NONE)
	{
		UE_LOG(LogTemp, Warning, TEXT("TinyPlanet: no room for a road out of the driveway"));
		RoadPlazas.Reset();
		return;
	}
	TArray<float> Dist;
	TArray<int32> Prev;

	// Turns a line (fixed points at both ends, free points in between) into a road: even metres, rounded corners, heights, bridges
	auto Lay = [&](const TArray<FVector>& Head, const TArray<FVector>& Pulled, const TArray<FVector>& Tail, bool bFirst, bool bPlaza, const FVector& Centre, const FString& To) -> bool
	{
	TArray<FVector> Line = Head;
	Line.Pop();
	Line.Append(Pulled);
	for (int32 k = 1; k < Tail.Num(); ++k) Line.Add(Tail[k]);

	// Even metres, rounded corners (the fixed ends stay where they are)
	float HeadLen = 0.f, TailLen = 0.f;
	for (int32 k = 1; k < Head.Num(); ++k) HeadLen += ArcCm(Head[k - 1], Head[k], Radius);
	for (int32 k = 1; k < Tail.Num(); ++k) TailLen += ArcCm(Tail[k - 1], Tail[k], Radius);
	TArray<FVector> P = Resample(Line, Radius, RoadStep);
	const int32 PinA = FMath::Max(1, FMath::FloorToInt(HeadLen / RoadStep) + 1), PinB = FMath::Max(1, FMath::FloorToInt(TailLen / RoadStep) + 1);
	if (P.Num() > PinA + PinB + 2)
	{
		TArray<FVector> Q = P;
		for (int32 It = 0; It < 36; ++It)
		{
			for (int32 i = PinA; i < P.Num() - PinB; ++i) Q[i] = (P[i] * 0.5f + (P[i - 1] + P[i + 1]) * 0.25f).GetSafeNormal();
			P = Q;
		}
		P = Resample(P, Radius, RoadStep);
	}
	if (bPlaza)
	{
		// stop at the edge of the paved circle
		while (P.Num() > 3 && ArcCm(P.Last(), Centre, Radius) < PlazaR - 45.f) P.Pop();
	}
	if (P.Num() < 4) return false;

	// ---- Height along it ----
	FRoad Rd;
	Rd.From = bFirst ? TEXT("别墅车道") : TEXT("岔路口");
	Rd.To = To;
	Rd.Dirs = P;
	const int32 M = P.Num();
	Rd.Top.SetNum(M);
	Rd.Ground.SetNum(M);
	Rd.Deck.SetNumZeroed(M);
	TArray<float> Base;
	Base.SetNum(M);
	ParallelFor(M, [&](int32 i)
	{
		const FVector Up = P[i];
		const FVector Tan = FVector::VectorPlaneProject(P[FMath::Min(i + 1, M - 1)] - P[FMath::Max(i - 1, 0)], Up).GetSafeNormal();
		const FVector Side = FVector::CrossProduct(Up, Tan);
		float Lo = BIG_NUMBER, Hi = -BIG_NUMBER;
		for (const float L : { -(RoadHalf + KerbW), -RoadHalf * 0.5f, 0.f, RoadHalf * 0.5f, RoadHalf + KerbW })
		{
			const float H = HeightAt((Up + Side * (L / Radius)).GetSafeNormal());
			Lo = FMath::Min(Lo, H);
			Hi = FMath::Max(Hi, H);
		}
		Rd.Ground[i] = Lo;
		Base[i] = Hi + RoadLift;
	});
	Rd.Top = Base;
	// decks over the water (not on the last metres down to the dock or out of the driveway)
	const int32 DryA = bFirst ? PinA : 0, DryB = bPlaza ? 0 : PinB;
	for (int32 i = DryA; i < M - DryB; )
	{
		if (Rd.Ground[i] >= WaterLine) { ++i; continue; }
		int32 j = i;
		while (j + 1 < M - DryB && Rd.Ground[j + 1] < WaterLine) ++j;
		const float Camber = FMath::Clamp((j - i + 1) * RoadStep * 0.02f, 0.f, 70.f);
		for (int32 k = i; k <= j; ++k) Rd.Top[k] = FMath::Max(Rd.Top[k], DeckHeight + Camber * FMath::Sin(PI * (k - i + 0.5f) / (j - i + 1)));
		i = j + 1;
	}
	for (int32 i = 1; i < M; ++i) Rd.Top[i] = FMath::Max(Rd.Top[i], Rd.Top[i - 1] - MaxSlope * RoadStep);
	for (int32 i = M - 2; i >= 0; --i) Rd.Top[i] = FMath::Max(Rd.Top[i], Rd.Top[i + 1] - MaxSlope * RoadStep);
	for (int32 Pass = 0; Pass < 3; ++Pass)
	{
		TArray<float> S = Rd.Top;
		for (int32 i = 0; i < M; ++i)
		{
			float Sum = 0.f;
			for (int32 k = -2; k <= 2; ++k) Sum += S[FMath::Clamp(i + k, 0, M - 1)];
			Rd.Top[i] = FMath::Max(Base[i], Sum / 5.f);
		}
	}
	for (int32 i = 0; i < M; ++i)
	{
		// both ends meet what they join at ground level
		const float Cap = FMath::Min(Base[0] + 0.2f * i * RoadStep, Base[M - 1] + 0.2f * (M - 1 - i) * RoadStep);
		Rd.Top[i] = FMath::Max(Base[i], FMath::Min(Rd.Top[i], Cap));
		Rd.Deck[i] = Rd.Top[i] - Rd.Ground[i] > 70.f;   // lower than that, the edge stones reach the ground
		if (!bFirst) Rd.Top[i] -= BranchSink;
	}

	const int32 Index = Roads.Add(Rd);
	AddRoadToCells(Index);
	for (int32 i = 0; i < M; )
	{
		if (!Rd.Deck[i]) { ++i; continue; }
		int32 j = i;
		while (j + 1 < M && Rd.Deck[j + 1]) ++j;
		if (j - i >= 4)
		{
			FBridge B;
			B.Road = Index; B.First = i; B.Last = j;
			B.Length = (j - i) * RoadStep;
			for (int32 k = i; k <= j; ++k) B.bOverWater |= Rd.Ground[k] < WaterLine;
			Bridges.Add(B);
		}
		i = j + 1;
	}

	// Later roads may branch off anywhere along it, except from a bridge (and they keep away from those)
	for (int32 i = 0; i < M; ++i)
	{
		const float Clear = Rd.Top[i] - Rd.Ground[i];
		if (Clear > 100.f) ForNear(P[i], 520.f, [&](int32 j, float) { if (!Net[j]) NC[j] = -1.f; });
		else if (!Rd.Deck[i]) ForNear(P[i], 230.f, [&](int32 j, float) { if (NC[j] > 0.f) Net[j] = 1; });
	}
		return true;
	};

	while (Terms.Num() > 0)
	{
		// Cheapest way from anything built so far to every lattice point
		Dist.Init(BIG_NUMBER, N);
		Prev.Init(INDEX_NONE, N);
		TArray<FOpenNode> Heap;
		for (int32 i = 0; i < N; ++i) if (Net[i]) { Dist[i] = 0.f; Heap.HeapPush(FOpenNode{ 0.f, i }); }
		while (Heap.Num() > 0)
		{
			FOpenNode O;
			Heap.HeapPop(O, EAllowShrinking::No);
			if (O.D > Dist[O.I]) continue;
			for (const int32 j : Adj[O.I])
			{
				if (NC[j] < 0.f) continue;
				const float W = O.D + FVector::Dist(ND[O.I], ND[j]) * Radius * 0.5f * (FMath::Max(NC[O.I], 1.f) + NC[j]);
				if (W < Dist[j]) { Dist[j] = W; Prev[j] = O.I; Heap.HeapPush(FOpenNode{ W, j }); }
			}
		}
		int32 Pick = INDEX_NONE;
		for (int32 t = 0; t < Terms.Num(); ++t) if (Pick == INDEX_NONE || Dist[Terms[t].Node] < Dist[Terms[Pick].Node]) Pick = t;
		const FTerm T = Terms[Pick];
		Terms.RemoveAt(Pick);
		if (Dist[T.Node] >= BIG_NUMBER * 0.5f)
		{
			UE_LOG(LogTemp, Warning, TEXT("TinyPlanet: no way to lay a road to %s"), *T.Name);
			continue;
		}
		TArray<int32> Path;
		for (int32 n = T.Node; n != INDEX_NONE; n = Prev[n]) Path.Add(n);
		Algo::Reverse(Path);
		if (Path.Num() < 2) continue;   // the place already lies on a road

		// ---- The line: fixed points at both ends, the lattice path in between ----
		bool bFirst = false;   // starts at the driveway (otherwise it branches off a road)
		TArray<FVector> Head, Mid, Tail;
		for (FRootLane& L : Lanes)
		{
			if (L.Node == Path[0] && !L.bUsed)
			{
				L.bUsed = bFirst = true;
				Head = L.Lead;
			}
		}
		if (!bFirst)
		{
			// leave from the road that is already there
			float BestD = BIG_NUMBER;
			FVector Start = ND[Path[0]];
			for (const FRoad& Rd : Roads) for (const FVector& D : Rd.Dirs)
			{
				const float Dd = FVector::DistSquared(D, ND[Path[0]]);
				if (Dd < BestD) { BestD = Dd; Start = D; }
			}
			Head.Add(Start);
		}
		if (T.bPlaza) Tail.Add(T.Centre);
		else Tail = T.Lead;
		for (int32 k = 1; k + 1 < Path.Num(); ++k)
		{
			// a crossing of the sea is one straight line: drop the points over the water
			if (HeightAt(ND[Path[k]]) >= WaterLine) Mid.Add(ND[Path[k]]);
		}

		// Pull it straight: skip ahead as far as the straight line costs no more than the path it replaces
		TArray<FVector> All;
		All.Add(Head.Last());
		All.Append(Mid);
		All.Add(Tail[0]);
		TArray<float> Cum;
		Cum.Add(0.f);
		bool bBlocked = false;
		for (int32 k = 1; k < All.Num(); ++k)
		{
			const float C = LineCost(All[k - 1], All[k]);
			if (C < 0.f) bBlocked = true;
			Cum.Add(Cum.Last() + FMath::Max(C, 0.f));
		}
		TArray<FVector> Pulled;
		Pulled.Add(All[0]);
		for (int32 i = 0; i + 1 < All.Num() && !bBlocked; )
		{
			auto Ok = [&](int32 j)
			{
				const float C = LineCost(All[i], All[j]);
				return C >= 0.f && C <= (Cum[j] - Cum[i]) * 1.01f + 20.f;
			};
			int32 Good = i + 1, Bad = INDEX_NONE;
			for (int32 Jump = 2; i + Jump < All.Num(); Jump *= 2)
			{
				if (Ok(i + Jump)) Good = i + Jump;
				else { Bad = i + Jump; break; }
			}
			if (Bad == INDEX_NONE && Good < All.Num() - 1)
			{
				if (Ok(All.Num() - 1)) Good = All.Num() - 1;
				else Bad = All.Num() - 1;
			}
			while (Bad != INDEX_NONE && Bad - Good > 1)
			{
				const int32 Half = (Good + Bad) / 2;
				if (Ok(Half)) Good = Half; else Bad = Half;
			}
			Pulled.Add(All[Good]);
			i = Good;
		}
		if (bBlocked) Pulled = All;

		Lay(Head, Pulled, Tail, bFirst, T.bPlaza, T.Centre, T.Name);
	}

	Bridges.Sort([](const FBridge& A, const FBridge& B) { return A.Length > B.Length; });
	BuildRoadMeshes();
	ClearRoadside();
	UpdateHomeLights();
	UpdateGrass(true);

	float Total = 0.f, Bridged = 0.f;
	for (const FRoad& Rd : Roads) Total += (Rd.Dirs.Num() - 1) * RoadStep;
	for (const FBridge& B : Bridges) Bridged += B.Length;
	UE_LOG(LogTemp, Log, TEXT("TinyPlanet: %d roads, %.0f m in all, %d bridges (%.0f m), laid in %.0f ms"),
		Roads.Num(), Total / 100.f, Bridges.Num(), Bridged / 100.f, (FPlatformTime::Seconds() - StartTime) * 1000.0);
	for (const FRoad& Rd : Roads) UE_LOG(LogTemp, Log, TEXT("TinyPlanet:   road %s -> %s, %d m"), *Rd.From, *Rd.To, Rd.Dirs.Num() - 1);
}

// ==========================================================================================
// Geometry
// ==========================================================================================

void APlanetWorld::BuildRoadMeshes()
{
	using namespace PlanetRoadDetail;
	using B = FLowPolyMeshBuilder;

	// Components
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
	if (!RoadMesh) RoadMesh = NewSM(TEXT("Roads"));
	if (!RoadGlow)
	{
		RoadGlow = NewSM(TEXT("RoadGlow"));
		RoadGlow->SetCastShadow(false);
	}
	if (!RoadCollision)
	{
		RoadCollision = NewObject<UProceduralMeshComponent>(this, MakeUniqueObjectName(this, UProceduralMeshComponent::StaticClass(), TEXT("RoadCollision")), RF_Transient);
		RoadCollision->SetupAttachment(Root);
		RoadCollision->SetCanEverAffectNavigation(false);
		RoadCollision->bUseComplexAsSimpleCollision = true;
		RoadCollision->bUseAsyncCooking = false;
		RoadCollision->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
		RoadCollision->SetVisibility(false);
		RoadCollision->SetCastShadow(false);
		RoadCollision->RegisterComponent();
	}
	for (UPointLightComponent* L : RoadLights) if (L) L->DestroyComponent();
	RoadLights.Reset();
	RoadLamps.Reset();

	B Vis, Glow;
	TArray<FVector> CV;
	TArray<int32> CT;
	FRandomStream Rng(Seed + 303);
	auto Tri = [&](const FVector& A, const FVector& Bv, const FVector& C, const FLinearColor& Col, const FVector& Inside, bool bSolid)
	{
		Vis.AddTri(A, Bv, C, Col, Inside);
		if (bSolid)
		{
			// both windings: solid from either side
			const int32 I = CV.Num();
			CV.Add(A); CV.Add(Bv); CV.Add(C);
			CT.Append({ I, I + 1, I + 2, I, I + 2, I + 1 });
		}
	};
	auto Quad = [&](const FVector& A, const FVector& Bv, const FVector& C, const FVector& D, const FLinearColor& Col, const FVector& Inside, bool bSolid = true)
	{
		Tri(A, Bv, C, Col, Inside, bSolid);
		Tri(A, C, D, Col, Inside, bSolid);
	};
	auto Box = [&](const FVector& Ctr, const FVector& X, const FVector& Y, const FVector& Z, const FVector& H, const FLinearColor& Col, bool bSolid = true)
	{
		FVector P[8];
		for (int32 i = 0; i < 8; ++i)
		{
			P[i] = Ctr + X * H.X * ((i & 1) ? 1.f : -1.f) + Y * H.Y * ((i & 2) ? 1.f : -1.f) + Z * H.Z * ((i & 4) ? 1.f : -1.f);
		}
		static const int32 F[6][4] = { { 0, 1, 3, 2 }, { 4, 5, 7, 6 }, { 0, 1, 5, 4 }, { 2, 3, 7, 6 }, { 0, 2, 6, 4 }, { 1, 3, 7, 5 } };
		for (const auto& Q : F) Quad(P[Q[0]], P[Q[1]], P[Q[2]], P[Q[3]], Col, Ctr, bSolid);
	};

	struct FFrame { FVector Up, Tan, Side; float Top, Ground; };
	auto FrameAt = [](const FRoad& Rd, float S) -> FFrame
	{
		const int32 N = Rd.Dirs.Num();
		S = FMath::Clamp(S, 0.f, float(N - 1));
		const int32 i = FMath::Min(FMath::FloorToInt(S), N - 2);
		const float f = S - i;
		auto TanAt = [&](int32 k) { return Rd.Dirs[FMath::Min(k + 1, N - 1)] - Rd.Dirs[FMath::Max(k - 1, 0)]; };
		FFrame F;
		F.Up = FMath::Lerp(Rd.Dirs[i], Rd.Dirs[i + 1], f).GetSafeNormal();
		F.Tan = FVector::VectorPlaneProject(FMath::Lerp(TanAt(i), TanAt(i + 1), f), F.Up).GetSafeNormal();
		F.Side = FVector::CrossProduct(F.Up, F.Tan);
		F.Top = FMath::Lerp(Rd.Top[i], Rd.Top[i + 1], f);
		F.Ground = FMath::Lerp(Rd.Ground[i], Rd.Ground[i + 1], f);
		return F;
	};
	const float R0 = Radius;
	auto At = [R0](const FFrame& F, float L, float H) { return (F.Up + F.Side * (L / R0)).GetSafeNormal() * (R0 + H); };

	const float Edge = RoadHalf + KerbW;       // outer edge of the paving
	const float Outer = Edge + ParapetW;       // outer face of a bridge
	const FLinearColor ParapetCol = Stone(216, 208, 192), WallCol = Stone(192, 184, 170), SoffitCol = Stone(146, 140, 132);
	const FLinearColor PierCol = Stone(178, 170, 158), FootCol = Stone(150, 146, 140), Dark = Stone(52, 54, 58);

	for (int32 r = 0; r < Roads.Num(); ++r)
	{
		const FRoad& Rd = Roads[r];
		const int32 N = Rd.Dirs.Num();
		if (N < 2) continue;
		TArray<FFrame> Fr;
		Fr.Reserve(N);
		for (int32 i = 0; i < N; ++i) Fr.Add(FrameAt(Rd, float(i)));

		// Where a deck is high enough for arches: [first, last] sample of each such stretch
		TArray<uint8> Arch;
		Arch.SetNumZeroed(N);
		TArray<FIntPoint> ArchRuns, DeckRuns;
		for (int32 i = 0; i < N; )
		{
			if (!Rd.Deck[i]) { ++i; continue; }
			int32 j = i;
			while (j + 1 < N && Rd.Deck[j + 1]) ++j;
			DeckRuns.Add(FIntPoint(i, j));
			for (int32 a = i; a <= j; )
			{
				auto High = [&](int32 k) { return Rd.Top[k] - SlabT - FMath::Max(Rd.Ground[k], 0.f) >= 140.f; };
				if (!High(a)) { ++a; continue; }
				int32 b = a;
				while (b + 1 <= j && High(b + 1)) ++b;
				if (b - a >= 5)
				{
					ArchRuns.Add(FIntPoint(a, b));
					for (int32 k = a; k <= b; ++k) Arch[k] = 1;
				}
				a = b + 1;
			}
			i = j + 1;
		}

		// ---- Paving, kerbs, and what carries them ----
		for (int32 i = 0; i + 1 < N; ++i)
		{
			const FFrame& F0 = Fr[i];
			const FFrame& F1 = Fr[i + 1];
			const float T0 = F0.Top, T1 = F1.Top;
			const FVector In = At(F0, 0.f, T0 - 60.f);
			const float Lanes[4] = { -RoadHalf, -RoadHalf / 3.f, RoadHalf / 3.f, RoadHalf };
			for (int32 l = 0; l < 3; ++l)
			{
				const float Shade = ((i + l) % 2 ? 1.035f : 0.965f) + Rng.FRandRange(-0.025f, 0.025f);
				Quad(At(F0, Lanes[l], T0), At(F0, Lanes[l + 1], T0), At(F1, Lanes[l + 1], T1), At(F1, Lanes[l], T1), Stone(202, 192, 172, Shade), In);
			}
			const FLinearColor KerbCol = Stone(140, 134, 126, (i % 2 ? 1.05f : 0.95f));
			const bool bDeck = Rd.Deck[i] || Rd.Deck[i + 1];
			const bool bArch = Arch[i] && Arch[i + 1];
			for (const float Sd : { -1.f, 1.f })
			{
				Quad(At(F0, Sd * RoadHalf, T0), At(F0, Sd * Edge, T0), At(F1, Sd * Edge, T1), At(F1, Sd * RoadHalf, T1), KerbCol, In);
				if (!bDeck)
				{
					// edge stones down into the ground
					Quad(At(F0, Sd * Edge, T0), At(F1, Sd * Edge, T1), At(F1, Sd * Edge, F1.Ground - 25.f), At(F0, Sd * Edge, F0.Ground - 25.f), KerbCol, In, T0 - F0.Ground > 30.f);
					continue;
				}
				// parapet: inner face, top, outer face down to the underside of the deck (or to the ground where it is a solid ramp)
				const float P0 = T0 + ParapetH, P1 = T1 + ParapetH;
				const float B0 = bArch ? T0 - SlabT : F0.Ground - 25.f, B1 = bArch ? T1 - SlabT : F1.Ground - 25.f;
				const FVector InP = At(F0, Sd * (Edge + ParapetW * 0.5f), T0);
				Quad(At(F0, Sd * Edge, T0), At(F1, Sd * Edge, T1), At(F1, Sd * Edge, P1), At(F0, Sd * Edge, P0), ParapetCol, InP);
				Quad(At(F0, Sd * Edge, P0), At(F1, Sd * Edge, P1), At(F1, Sd * Outer, P1), At(F0, Sd * Outer, P0), ParapetCol, InP);
				Quad(At(F0, Sd * Outer, P0), At(F1, Sd * Outer, P1), At(F1, Sd * Outer, B1), At(F0, Sd * Outer, B0), WallCol, In);
			}
		}

		// ---- End posts where a parapet begins and ends ----
		for (const FIntPoint& Run : DeckRuns)
		{
			if (Run.Y - Run.X < 2) continue;
			for (const int32 i : { Run.X, Run.Y })
			{
				const FFrame& F = Fr[i];
				for (const float Sd : { -1.f, 1.f })
				{
					const FVector Up = At(F, Sd * (Edge + ParapetW * 0.5f), 0.f).GetSafeNormal();
					const float Z0 = FMath::Min(F.Top, F.Ground) - 20.f, Z1 = F.Top + ParapetH + 24.f;
					Box(Up * (Radius + (Z0 + Z1) * 0.5f), F.Tan, F.Side, Up, FVector(24.f, ParapetW * 0.5f + 7.f, (Z1 - Z0) * 0.5f), ParapetCol);
					Box(Up * (Radius + Z1 + 4.f), F.Tan, F.Side, Up, FVector(28.f, ParapetW * 0.5f + 11.f, 4.f), WallCol, false);
				}
			}
		}

		// ---- Arches and piers ----
		for (const FIntPoint& Run : ArchRuns)
		{
			const float Len = float(Run.Y - Run.X);                          // in samples (metres)
			const int32 Spans = FMath::Max(1, FMath::RoundToInt(Len / 8.5f));
			const float PierHalf = 0.55f;
			// Pier positions (in samples); none in a waterway, so the boat has the whole channel
			TArray<float> PierAt;
			for (int32 k = 0; k <= Spans; ++k)
			{
				const float S = Run.X + Len * k / Spans;
				if (k > 0 && k < Spans && WaterwayDistance(FrameAt(Rd, S).Up) < WaterwayBedHalf + 250.f) continue;
				PierAt.Add(S);
			}
			for (const float S : PierAt)
			{
				const FFrame F = FrameAt(Rd, S);
				const float Top = F.Top - SlabT, Bottom = F.Ground - 60.f;
				if (Top - Bottom < 20.f) continue;
				Box(F.Up * (Radius + (Top + Bottom) * 0.5f), F.Tan, F.Side, F.Up, FVector(PierHalf * RoadStep, Outer + 5.f, (Top - Bottom) * 0.5f), PierCol);
				// a wider foot at the waterline (or on the sand)
				const float FootTop = FMath::Max(F.Ground, 0.f) + 32.f;
				if (Top - FootTop > 70.f)
				{
					Box(F.Up * (Radius + (FootTop + Bottom) * 0.5f), F.Tan, F.Side, F.Up, FVector(PierHalf * RoadStep + 14.f, Outer + 20.f, (FootTop - Bottom) * 0.5f), FootCol);
				}
			}
			for (int32 k = 0; k + 1 < PierAt.Num(); ++k)
			{
				const float S0 = PierAt[k] + PierHalf, S1 = PierAt[k + 1] - PierHalf;
				const float MidS = (S0 + S1) * 0.5f, Half = (S1 - S0) * 0.5f;
				const FFrame FA = FrameAt(Rd, S0 - PierHalf), FB = FrameAt(Rd, S1 + PierHalf), FM = FrameAt(Rd, MidS);
				const float Spring = FMath::Max3(30.f, FA.Ground + 25.f, FB.Ground + 25.f);
				const float Rise = FMath::Min(Half * RoadStep * 0.95f, FM.Top - SlabT - 8.f - Spring);
				const int32 Segs = 14;
				TArray<FFrame> AF;
				TArray<float> AZ;
				for (int32 j = 0; j <= Segs; ++j)
				{
					const float U = -FMath::Cos(PI * j / Segs);
					const FFrame F = FrameAt(Rd, MidS + U * Half);
					AF.Add(F);
					// too low for an arch: a flat underside
					AZ.Add(Rise < 45.f ? F.Top - SlabT : F.Top - SlabT - 8.f - Rise * (1.f - FMath::Sqrt(FMath::Max(0.f, 1.f - U * U))));
				}
				for (int32 j = 0; j < Segs; ++j)
				{
					const FFrame& F0 = AF[j];
					const FFrame& F1 = AF[j + 1];
					const FVector In = At(F0, 0.f, F0.Top - 10.f);
					Quad(At(F0, -Outer, AZ[j]), At(F0, Outer, AZ[j]), At(F1, Outer, AZ[j + 1]), At(F1, -Outer, AZ[j + 1]), SoffitCol, In);
					for (const float Sd : { -1.f, 1.f })
					{
						Quad(At(F0, Sd * Outer, AZ[j]), At(F1, Sd * Outer, AZ[j + 1]), At(F1, Sd * Outer, F1.Top - SlabT), At(F0, Sd * Outer, F0.Top - SlabT), WallCol, In);
					}
				}
			}
		}

		// ---- Lanterns along the longer bridges ----
		for (const FIntPoint& Run : DeckRuns)
		{
			const float Len = float(Run.Y - Run.X);
			if (Len < 10.f) continue;
			const int32 Count = FMath::Max(2, FMath::RoundToInt(Len / 13.f) + 1);
			for (int32 k = 0; k < Count; ++k)
			{
				const FFrame F = FrameAt(Rd, Run.X + 1.5f + (Len - 3.f) * k / (Count - 1));
				const float Sd = (k % 2) ? 1.f : -1.f;
				const FVector Up = At(F, Sd * (Edge + ParapetW * 0.5f), 0.f).GetSafeNormal();
				const float Z = F.Top + ParapetH;
				Box(Up * (Radius + Z + 6.f), F.Tan, F.Side, Up, FVector(9.f, 9.f, 6.f), WallCol, false);
				Box(Up * (Radius + Z + 95.f), F.Tan, F.Side, Up, FVector(3.5f, 3.5f, 85.f), Dark, false);
				Box(Up * (Radius + Z + 181.f), F.Tan, F.Side, Up, FVector(10.f, 10.f, 2.f), Dark, false);
				Box(Up * (Radius + Z + 211.f), F.Tan, F.Side, Up, FVector(13.f, 13.f, 2.5f), Dark, false);
				const FVector Lamp = Up * (Radius + Z + 196.f);
				Glow.AddBlob(Lamp, FVector(10.f, 10.f, 12.f), 1, 0.f, Rng, [](const FVector&) { return FLinearColor::White; });
				RoadLamps.Add(Lamp);
			}
		}
	}

	// ---- Paved circles around the towers ----
	for (const FVector& C : RoadPlazas)
	{
		const FVector T1 = FVector::CrossProduct(C, FMath::Abs(C.Z) < 0.9f ? FVector::UpVector : FVector::ForwardVector).GetSafeNormal();
		const FVector T2 = FVector::CrossProduct(C, T1);
		const int32 Sectors = 24;
		const float Rings[4] = { 140.f, 290.f, PlazaR, PlazaR + KerbW };
		auto Pt = [&](float Rr, int32 s, float Drop)
		{
			const float A = 2.f * PI * s / Sectors;
			const FVector D = (C + (T1 * FMath::Cos(A) + T2 * FMath::Sin(A)) * (Rr / Radius)).GetSafeNormal();
			return D * (Radius + HeightAt(D) + RoadLift + 0.6f - Drop);
		};
		const FVector In = C * (Radius + HeightAt(C) - 80.f);
		for (int32 s = 0; s < Sectors; ++s)
		{
			for (int32 g = 0; g < 3; ++g)
			{
				const FLinearColor Col = g == 2 ? Stone(140, 134, 126, s % 2 ? 1.05f : 0.95f)
					: Stone(202, 192, 172, ((s + g) % 2 ? 1.04f : 0.96f) + Rng.FRandRange(-0.02f, 0.02f));
				Quad(Pt(Rings[g], s, 0.f), Pt(Rings[g + 1], s, 0.f), Pt(Rings[g + 1], s + 1, 0.f), Pt(Rings[g], s + 1, 0.f), Col, In);
			}
			Quad(Pt(Rings[3], s, 0.f), Pt(Rings[3], s + 1, 0.f), Pt(Rings[3], s + 1, 40.f), Pt(Rings[3], s, 40.f), Stone(140, 134, 126), In, false);
		}
	}

	UMaterialInterface* VertexMat = LoadMat(TEXT("/Game/Materials/M_Terrain.M_Terrain"), TEXT("/Engine/EngineDebugMaterials/VertexColorMaterial.VertexColorMaterial"));
	RoadMesh->SetStaticMesh(Vis.Tris.Num() > 0 ? Vis.Build(this, MakeUniqueObjectName(this, UStaticMesh::StaticClass(), TEXT("RoadMesh")), VertexMat, false) : nullptr);
	RoadMesh->SetMaterial(0, VertexMat);
	RoadGlow->SetStaticMesh(Glow.Tris.Num() > 0 && HomeGlowMID ? Glow.Build(this, MakeUniqueObjectName(this, UStaticMesh::StaticClass(), TEXT("RoadGlowMesh")), HomeGlowMID, false) : nullptr);
	if (HomeGlowMID) RoadGlow->SetMaterial(0, HomeGlowMID);

	RoadCollision->ClearAllMeshSections();
	if (CV.Num() > 0)
	{
		RoadCollision->CreateMeshSection_LinearColor(0, CV, CT, TArray<FVector>(), TArray<FVector2D>(), TArray<FLinearColor>(), TArray<FProcMeshTangent>(), true);
	}

	// A few real lights among the lanterns (the rest only glow)
	const int32 MaxLights = 10;
	const int32 Stride = FMath::Max(1, FMath::CeilToInt(float(RoadLamps.Num()) / MaxLights));
	for (int32 i = Stride / 2; i < RoadLamps.Num(); i += Stride)
	{
		UPointLightComponent* L = NewObject<UPointLightComponent>(this, MakeUniqueObjectName(this, UPointLightComponent::StaticClass(), TEXT("RoadLight")), RF_Transient);
		L->SetupAttachment(Root);
		L->SetMobility(EComponentMobility::Movable);
		L->SetIntensityUnits(ELightUnits::Lumens);
		L->SetLightColor(FLinearColor(1.f, 0.78f, 0.5f));
		L->SetAttenuationRadius(1300.f);
		L->SetSourceRadius(10.f);
		L->SetCastShadows(false);
		L->SetVisibility(false);
		L->RegisterComponent();
		L->SetRelativeLocation(RoadLamps[i]);
		RoadLights.Add(L);
	}
	UE_LOG(LogTemp, Log, TEXT("TinyPlanet: road mesh %d triangles (%d solid), %d lanterns"), Vis.Tris.Num(), CT.Num() / 6, RoadLamps.Num());
}

void APlanetWorld::ClearRoadside()
{
	int32 Removed = 0;
	auto Clear = [&](UInstancedStaticMeshComponent* ISM, float MarginCm)
	{
		if (!ISM) return;
		for (int32 i = ISM->GetInstanceCount() - 1; i >= 0; --i)
		{
			FTransform X;
			ISM->GetInstanceTransform(i, X, false);
			if (RoadAtDir(X.GetLocation().GetSafeNormal(), MarginCm))
			{
				ISM->RemoveInstance(i);
				++Removed;
			}
		}
	};
	for (UInstancedStaticMeshComponent* ISM : TreeISMs) Clear(ISM, 260.f);
	Clear(TreeCollision, 285.f);   // a little wider than the trees, so no unseen trunk is left standing by the road
	Clear(Bushes, 110.f);
	for (UInstancedStaticMeshComponent* ISM : RockISMs) Clear(ISM, 190.f);
	Clear(Pebbles, 25.f);
	Clear(HomePath, 30.f);
	UE_LOG(LogTemp, Log, TEXT("TinyPlanet: %d trees, bushes, rocks and pebbles made way for the roads"), Removed);
}
