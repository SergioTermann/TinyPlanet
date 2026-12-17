// Waterways: every sea and lake joined up, so the boat can reach all of them.
//
// The terrain noise leaves one big sea and a scatter of lakes. Before the terrain mesh is built, the planet is
// covered with a lattice of points; the points deep enough for the boat are grouped into bodies of water, and the
// bodies are joined by the cheapest set of channels (a spanning tree over all of them: digging through land is
// expensive, shallows are cheap, existing water is nearly free). Each channel follows its lattice path with the
// corners rounded off, and HeightAt() cuts it into the land: a flat bed 1.75 m deep and about 6 m wide, with sandy
// banks rising back to the grass. The channels keep away from the villa, its garden and the dock.

#include "PlanetWorld.h"
#include "PlanetBoat.h"
#include "PlanetWaypoint.h"
#include "Async/ParallelFor.h"
#include "Algo/Reverse.h"
#include "HAL/PlatformTime.h"

namespace PlanetWaterwayDetail
{
	constexpr float SegCell = 600.f;          // grid for WaterwayDistance (cm, on the planet's surface)
	constexpr float SegStep = 200.f;          // centre-line spacing
	constexpr int32 MinBodyNodes = 10;        // smaller puddles are left alone (~40 m²)
	constexpr int32 MinNearPondNodes = 120;   // near the villa, the start or a tower, smaller water is filled in (~480 m²)
	constexpr int32 MinKeepLakeNodes = 700;   // smaller hollows under the sea level are filled in (~2800 m², about 50 x 50 m)

	FIntVector WCell(const FVector& P) { return FIntVector(FMath::FloorToInt(P.X / SegCell), FMath::FloorToInt(P.Y / SegCell), FMath::FloorToInt(P.Z / SegCell)); }

	float Arc(const FVector& A, const FVector& B, float R) { return FMath::Acos(FMath::Clamp(float(FVector::DotProduct(A, B)), -1.f, 1.f)) * R; }

	TArray<FVector> ResampleDirs(const TArray<FVector>& P, float R, float Spacing)
	{
		if (P.Num() < 2) return P;
		TArray<float> Cum;
		Cum.Add(0.f);
		for (int32 i = 1; i < P.Num(); ++i) Cum.Add(Cum.Last() + Arc(P[i - 1], P[i], R));
		const int32 N = FMath::Max(1, FMath::RoundToInt(Cum.Last() / Spacing));
		TArray<FVector> Out;
		int32 Seg = 0;
		for (int32 k = 0; k <= N; ++k)
		{
			const float S = Cum.Last() * k / N;
			while (Seg + 2 < Cum.Num() && Cum[Seg + 1] < S) ++Seg;
			const float L = FMath::Max(Cum[Seg + 1] - Cum[Seg], 1e-3f);
			Out.Add(FMath::Lerp(P[Seg], P[Seg + 1], FMath::Clamp((S - Cum[Seg]) / L, 0.f, 1.f)).GetSafeNormal());
		}
		return Out;
	}
}

float APlanetWorld::WaterwayDistance(const FVector& D) const
{
	using namespace PlanetWaterwayDetail;
	const FVector P = D * Radius;
	const TArray<int32>* List = WaterCells.Find(WCell(P));
	if (!List) return BIG_NUMBER;
	float Best = BIG_NUMBER;
	for (const int32 s : *List)
	{
		const FVector A = WaterSegA[s] * Radius, B = WaterSegB[s] * Radius;
		Best = FMath::Min(Best, float(FMath::PointDistToSegment(P, A, B)));
	}
	return Best;
}

void APlanetWorld::PlanWaterways()
{
	using namespace PlanetWaterwayDetail;
	Waterways.Reset();
	WaterSegA.Reset();
	WaterSegB.Reset();
	WaterCells.Reset();
	PitDirs.Reset();
	PitTarget.Reset();
	PitCells.Reset();
	NumPitsFilled = 0;
	bSpawnCached = false;
	const double T0 = FPlatformTime::Seconds();

	// Where the villa and the dock will go (the same search BuildHome runs later): the channels keep clear of them,
	// so digging can't move either.
	const FVector SpawnDir = FindSpawnDirection();
	SpawnCache = SpawnDir;
	bSpawnCached = true;
	FindHomeSite(SpawnDir);
	FindDockSite();
	SeedStats.bDockPlanned = bHasDock;
	const FVector HomeD = HomeDir;
	const FVector DockD = bHasDock ? DockDir((DockS0 + DockS1) * 0.5f, 0.f) : HomeD;
	const FVector BoatD = bHasDock ? DockDir(BoatS, BoatLat) : HomeD;
	TArray<FVector> Towers;   // towers already lit in the save: their spots stay as they are
	APlanetWaypoint::LitSiteDirs(Towers);

	// ---- Lattice over the whole planet (~2 m apart) ----
	const int32 N = 70000;
	const float Spacing = FMath::Sqrt(4.f * PI * Radius * Radius / N);
	TArray<FVector> ND;
	ND.SetNumUninitialized(N);
	{
		const float Golden = PI * (3.f - FMath::Sqrt(5.f));
		for (int32 i = 0; i < N; ++i)
		{
			const float Z = 1.f - 2.f * (i + 0.5f) / N;
			const float Rr = FMath::Sqrt(1.f - Z * Z);
			ND[i] = FVector(FMath::Cos(Golden * i) * Rr, FMath::Sin(Golden * i) * Rr, Z);
		}
	}
	const float GridCell = Spacing * 1.6f;
	auto GCell = [GridCell, this](const FVector& D) { const FVector P = D * Radius / GridCell; return FIntVector(FMath::FloorToInt(P.X), FMath::FloorToInt(P.Y), FMath::FloorToInt(P.Z)); };
	TMap<FIntVector, TArray<int32>> Grid;
	for (int32 i = 0; i < N; ++i) Grid.FindOrAdd(GCell(ND[i])).Add(i);
	TArray<TArray<int32, TInlineAllocator<8>>> Adj;
	Adj.SetNum(N);
	ParallelFor(N, [&](int32 i)
	{
		const FIntVector K = GCell(ND[i]);
		for (int32 dz = -1; dz <= 1; ++dz) for (int32 dy = -1; dy <= 1; ++dy) for (int32 dx = -1; dx <= 1; ++dx)
			if (const TArray<int32>* L = Grid.Find(K + FIntVector(dx, dy, dz)))
				for (const int32 j : *L) if (j != i && FVector::Dist(ND[i], ND[j]) * Radius <= Spacing * 1.55f) Adj[i].Add(j);
	});


	// ---- Fill the small hollows under the sea level (ponds and puddles), so the land has no pits ----
	// Kept: the big seas and lakes, the dock's water, and anything near the villa, the start or a lit tower.
	{
		TArray<float> BaseH;
		BaseH.SetNumUninitialized(N);
		ParallelFor(N, [&](int32 i) { BaseH[i] = NoiseHeightAt(ND[i]); });
		TArray<int32> Wet;
		Wet.Init(INDEX_NONE, N);
		TArray<int32> WetSize;
		TArray<int32> Stack;
		for (int32 i = 0; i < N; ++i)
		{
			if (BaseH[i] >= 0.f || Wet[i] != INDEX_NONE) continue;
			const int32 Id = WetSize.Add(0);
			Wet[i] = Id;
			Stack.Add(i);
			while (Stack.Num())
			{
				const int32 u = Stack.Pop(EAllowShrinking::No);
				++WetSize[Id];
				for (const int32 v : Adj[u]) if (BaseH[v] < 0.f && Wet[v] == INDEX_NONE) { Wet[v] = Id; Stack.Add(v); }
			}
		}
		const int32 Largest = WetSize.Num() ? FMath::Max(WetSize) : 0;
		TArray<uint8> KeepWet;
		KeepWet.Init(0, WetSize.Num());
		for (int32 i = 0; i < N; ++i)
		{
			const int32 b = Wet[i];
			if (b == INDEX_NONE) continue;
			if (WetSize[b] >= FMath::Max(MinKeepLakeNodes, Largest / 40)) KeepWet[b] = 1;
			const FVector D = ND[i];
			float TowerM = BIG_NUMBER;
			for (const FVector& T : Towers) TowerM = FMath::Min(TowerM, Arc(D, T, Radius) / 100.f);
			if (Arc(D, DockD, Radius) < 2400.f || Arc(D, BoatD, Radius) < 2400.f) KeepWet[b] = 1;
			// near the villa, the start or a tower only a real pond stays; puddles there are filled like anywhere else
			else if (WetSize[b] >= MinNearPondNodes && (Arc(D, HomeD, Radius) < 7200.f || Arc(D, SpawnDir, Radius) < 1400.f || TowerM < 16.f)) KeepWet[b] = 1;
		}
		// Rings around every hollow (hop count on the lattice, ~2 m a hop) and around the kept water
		constexpr int32 MaxHop = 11, KeptHop = 4;
		TArray<int32> Hop, Src, HopKept;
		Hop.Init(INT32_MAX, N);
		Src.Init(INDEX_NONE, N);
		HopKept.Init(INT32_MAX, N);
		{
			TArray<int32> Queue, QueueK;
			for (int32 i = 0; i < N; ++i)
			{
				if (Wet[i] == INDEX_NONE) continue;
				if (KeepWet[Wet[i]]) { HopKept[i] = 0; QueueK.Add(i); }
				else { Hop[i] = 0; Src[i] = Wet[i]; Queue.Add(i); }
			}
			for (int32 q = 0; q < Queue.Num(); ++q)
			{
				const int32 u = Queue[q];
				if (Hop[u] >= MaxHop) continue;
				for (const int32 v : Adj[u]) if (Hop[v] == INT32_MAX) { Hop[v] = Hop[u] + 1; Src[v] = Src[u]; Queue.Add(v); }
			}
			for (int32 q = 0; q < QueueK.Num(); ++q)
			{
				const int32 u = QueueK[q];
				if (HopKept[u] >= KeptHop + 3) continue;
				for (const int32 v : Adj[u]) if (HopKept[v] == INT32_MAX) { HopKept[v] = HopKept[u] + 1; QueueK.Add(v); }
			}
		}
		// The level of the land around each hollow: the upper quarter of the ground 16-22 m out
		const float Plateau = LandPlateau();
		TArray<TArray<float>> Ring;
		Ring.SetNum(WetSize.Num());
		for (int32 i = 0; i < N; ++i) if (Src[i] != INDEX_NONE && Hop[i] >= MaxHop - 3 && BaseH[i] > 0.f) Ring[Src[i]].Add(BaseH[i]);
		TArray<float> Level;
		Level.Init(Plateau, WetSize.Num());
		for (int32 w = 0; w < WetSize.Num(); ++w)
		{
			if (Ring[w].Num() < 4) continue;
			Ring[w].Sort();
			Level[w] = FMath::Clamp(Ring[w][FMath::Min(Ring[w].Num() - 1, Ring[w].Num() * 3 / 4)], FMath::Min(120.f, Plateau * 0.5f), Plateau);
		}
		PitSpacing = Spacing;
		for (int32 i = 0; i < N; ++i)
		{
			if (Src[i] == INDEX_NONE || HopKept[i] <= KeptHop) continue;
			// Level across the hollow and its banks, easing back to the untouched ground further out
			// (and towards the shores of the water that stays)
			float Fade = FMath::SmoothStep(float(MaxHop - 5), float(MaxHop), float(Hop[i]));
			Fade = FMath::Max(Fade, 1.f - FMath::SmoothStep(float(KeptHop), float(KeptHop + 3), float(HopKept[i] == INT32_MAX ? 99 : HopKept[i])));
			const float Target = FMath::Lerp(Level[Src[i]], BaseH[i], Fade);
			if (Target <= BaseH[i] + 5.f) continue;
			const int32 k = PitDirs.Add(ND[i]);
			PitTarget.Add(Target);
			// Register in every grid cell this point's reach touches
			const FVector P = ND[i] * Radius;
			const float CellReach = Spacing * 2.f;
			const FIntVector Lo(FMath::FloorToInt((P.X - CellReach) / 600.f), FMath::FloorToInt((P.Y - CellReach) / 600.f), FMath::FloorToInt((P.Z - CellReach) / 600.f));
			const FIntVector Hi(FMath::FloorToInt((P.X + CellReach) / 600.f), FMath::FloorToInt((P.Y + CellReach) / 600.f), FMath::FloorToInt((P.Z + CellReach) / 600.f));
			for (int32 z = Lo.Z; z <= Hi.Z; ++z) for (int32 y = Lo.Y; y <= Hi.Y; ++y) for (int32 x = Lo.X; x <= Hi.X; ++x) PitCells.FindOrAdd(FIntVector(x, y, z)).Add(k);
		}
		int32 Kept = 0;
		for (int32 b = 0; b < WetSize.Num(); ++b) { if (KeepWet[b]) ++Kept; else ++NumPitsFilled; }
		UE_LOG(LogTemp, Log, TEXT("TinyPlanet: %d bodies of water, kept %d (largest %d points), filled %d hollows (%d points)"),
			WetSize.Num(), Kept, Largest, NumPitsFilled, PitDirs.Num());
	}

	const float NeedDepth = APlanetBoat::MinDepth + 10.f;
	// The boat fits: deep enough at the point and a metre around it
	auto IsDeep = [&](const FVector& D, bool bDug)
	{
		auto H = [&](const FVector& X) { return bDug ? HeightAt(X) : RawHeightAt(X); };
		if (-H(D) < NeedDepth) return false;
		const FVector T1 = FVector::CrossProduct(D, FMath::Abs(D.Z) < 0.9f ? FVector::UpVector : FVector::ForwardVector).GetSafeNormal();
		const FVector T2 = FVector::CrossProduct(D, T1);
		for (int32 k = 0; k < 6; ++k)
		{
			const float A = 2.f * PI * k / 6.f;
			if (-H((D + (T1 * FMath::Cos(A) + T2 * FMath::Sin(A)) * (110.f / Radius)).GetSafeNormal()) < NeedDepth) return false;
		}
		return true;
	};
	TArray<uint8> Deep;
	TArray<float> Cost;   // per cm of channel through this point; < 0 = keep out
	Deep.SetNumZeroed(N);
	Cost.SetNumUninitialized(N);
	ParallelFor(N, [&](int32 i)
	{
		const FVector D = ND[i];
		const float H = RawHeightAt(D);
		const bool bDeep = IsDeep(D, false);
		Deep[i] = bDeep;
		// digging through a hill costs more, the deeper the cut
		float C = bDeep ? 0.05f : H < 0.f ? 0.35f : 1.f + FMath::Max(0.f, H - LandPlateau()) / 150.f;
		const float HomeM = Arc(D, HomeD, Radius) / 100.f;
		const float DockM = FMath::Min(Arc(D, DockD, Radius), Arc(D, BoatD, Radius)) / 100.f;
		const float SpawnM = Arc(D, SpawnDir, Radius) / 100.f;
		float TowerM = BIG_NUMBER;
		for (const FVector& T : Towers) TowerM = FMath::Min(TowerM, Arc(D, T, Radius) / 100.f);
		// No land is dug within 72 m of the villa (so the dock's shore stays where it is), at the dock or at the start.
		// Shallow water near the villa may be dredged, though: the lake in front of it needs a way out for the boat.
		const bool bKeepOut = DockM < 24.f || SpawnM < 14.f || TowerM < 16.f || HomeM < 30.f || (HomeM < 72.f && H >= 0.f);
		if (!bDeep && bKeepOut) C = -1.f;
		Cost[i] = C;
	});

	// ---- Bodies of water the boat fits in ----
	auto Bodies = [&](const TArray<uint8>& IsDeep, TArray<int32>& Body, TArray<int32>& Size)
	{
		Body.Init(INDEX_NONE, N);
		Size.Reset();
		TArray<int32> Stack;
		for (int32 i = 0; i < N; ++i)
		{
			if (!IsDeep[i] || Body[i] != INDEX_NONE) continue;
			const int32 Id = Size.Add(0);
			Stack.Add(i);
			Body[i] = Id;
			while (Stack.Num())
			{
				const int32 u = Stack.Pop(EAllowShrinking::No);
				++Size[Id];
				for (const int32 v : Adj[u]) if (IsDeep[v] && Body[v] == INDEX_NONE) { Body[v] = Id; Stack.Add(v); }
			}
		}
	};
	TArray<int32> Body, Size;
	Bodies(Deep, Body, Size);
	TArray<int32> Keep;   // body id -> index among the bodies worth joining, or INDEX_NONE
	Keep.Init(INDEX_NONE, Size.Num());
	// Puddles, and small ponds in the villa's surroundings (where nothing is dug), are left as they are
	auto IsPond = [&](const TArray<int32>& Of, const TArray<int32>& Sizes, TArray<uint8>& OutPond)
	{
		TArray<FVector> Sum;
		Sum.SetNumZeroed(Sizes.Num());
		for (int32 i = 0; i < N; ++i) if (Of[i] != INDEX_NONE) Sum[Of[i]] += ND[i];
		OutPond.SetNumZeroed(Sizes.Num());
		for (int32 b = 0; b < Sizes.Num(); ++b)
			// Keep tiny puddles, while connecting every real lake and sea, including small ones near the villa.
			OutPond[b] = Sizes[b] < MinBodyNodes;
	};
	TArray<uint8> Pond;
	IsPond(Body, Size, Pond);
	int32 NumKept = 0, NumPuddles = 0;
	for (int32 b = 0; b < Size.Num(); ++b)
	{
		if (!Pond[b]) Keep[b] = NumKept++;
		else ++NumPuddles;
	}
	if (NumKept < 2)
	{
		UE_LOG(LogTemp, Log, TEXT("TinyPlanet: the sea is already one body of water"));
		return;
	}

	// ---- Grow every body outwards at once (cost-weighted), then join neighbouring regions: a spanning tree ----
	TArray<float> Dist;
	TArray<int32> From, Label;
	Dist.Init(BIG_NUMBER, N);
	From.Init(INDEX_NONE, N);
	Label.Init(INDEX_NONE, N);
	struct FOpen { float D; int32 Node; bool operator<(const FOpen& O) const { return D < O.D; } };
	TArray<FOpen> Heap;
	for (int32 i = 0; i < N; ++i)
	{
		if (Body[i] != INDEX_NONE && Keep[Body[i]] != INDEX_NONE)
		{
			Dist[i] = 0.f;
			Label[i] = Keep[Body[i]];
			Heap.HeapPush({ 0.f, i });
		}
	}
	while (Heap.Num())
	{
		FOpen O;
		Heap.HeapPop(O, EAllowShrinking::No);
		if (O.D > Dist[O.Node]) continue;
		const int32 u = O.Node;
		for (const int32 v : Adj[u])
		{
			if (Cost[v] < 0.f) continue;
			const float ND2 = Dist[u] + (Cost[u] + Cost[v]) * 0.5f * FVector::Dist(ND[u], ND[v]) * Radius;
			if (ND2 < Dist[v])
			{
				Dist[v] = ND2;
				From[v] = u;
				Label[v] = Label[u];
				Heap.HeapPush({ ND2, v });
			}
		}
	}
	struct FLink { float Cost; int32 U, V; };
	TMap<uint64, FLink> Best;
	for (int32 u = 0; u < N; ++u)
	{
		if (Label[u] == INDEX_NONE) continue;
		for (const int32 v : Adj[u])
		{
			if (Label[v] == INDEX_NONE || Label[v] <= Label[u]) continue;
			const float C = Dist[u] + Dist[v] + (Cost[u] + Cost[v]) * 0.5f * FVector::Dist(ND[u], ND[v]) * Radius;
			const uint64 Key = (uint64(Label[u]) << 32) | uint64(Label[v]);
			FLink* L = Best.Find(Key);
			if (!L || C < L->Cost) Best.Add(Key, { C, u, v });
		}
	}
	TArray<FLink> Links;
	Best.GenerateValueArray(Links);
	Links.Sort([](const FLink& A, const FLink& B) { return A.Cost < B.Cost; });
	TArray<int32> Parent;
	Parent.SetNum(NumKept);
	for (int32 i = 0; i < NumKept; ++i) Parent[i] = i;
	auto FindSet = [&](int32 x) { while (Parent[x] != x) { Parent[x] = Parent[Parent[x]]; x = Parent[x]; } return x; };

	float Dug = 0.f;
	for (const FLink& L : Links)
	{
		const int32 A = FindSet(Label[L.U]), B = FindSet(Label[L.V]);
		if (A == B) continue;
		Parent[A] = B;

		// The path: back from U to its body, then from V to the other one
		TArray<int32> Path;
		for (int32 n = L.U; n != INDEX_NONE; n = From[n]) Path.Add(n);
		Algo::Reverse(Path);
		for (int32 n = L.V; n != INDEX_NONE; n = From[n]) Path.Add(n);
		// Only the dry part needs digging (plus a few metres into the water at each end)
		int32 I0 = 0, I1 = Path.Num() - 1;
		while (I0 + 1 < Path.Num() && Deep[Path[I0 + 1]]) ++I0;
		while (I1 - 1 > I0 && Deep[Path[I1 - 1]]) --I1;
		I0 = FMath::Max(0, I0 - 2);
		I1 = FMath::Min(Path.Num() - 1, I1 + 2);
		TArray<FVector> Line;
		for (int32 k = I0; k <= I1; ++k) Line.Add(ND[Path[k]]);

		// Round the corners off (ends pinned)
		Line = ResampleDirs(Line, Radius, 100.f);
		for (int32 Pass = 0; Pass < 30; ++Pass)
		{
			TArray<FVector> Next = Line;
			for (int32 k = 1; k + 1 < Line.Num(); ++k)
				Next[k] = (Line[k] + ((Line[k - 1] + Line[k + 1]) * 0.5f - Line[k]) * 0.6f).GetSafeNormal();
			Line = MoveTemp(Next);
		}
		Line = ResampleDirs(Line, Radius, SegStep);

		FWaterway& W = Waterways.AddDefaulted_GetRef();
		W.Dirs = Line;
		for (int32 k = 1; k < Line.Num(); ++k) W.Length += Arc(Line[k - 1], Line[k], Radius);
		Dug += W.Length;
	}
	// Longest first
	Waterways.Sort([](const FWaterway& A, const FWaterway& B) { return A.Length > B.Length; });

	// ---- Segments, filed by every cell they come within reach of ----
	const float SegReach = WaterwayHillReach + 10.f;
	for (const FWaterway& W : Waterways)
	{
		for (int32 k = 0; k + 1 < W.Dirs.Num(); ++k)
		{
			const int32 s = WaterSegA.Add(W.Dirs[k]);
			WaterSegB.Add(W.Dirs[k + 1]);
			const FVector A = W.Dirs[k] * Radius, B = W.Dirs[k + 1] * Radius;
			const FIntVector Lo = WCell(A.ComponentMin(B) - FVector(SegReach)), Hi = WCell(A.ComponentMax(B) + FVector(SegReach));
			for (int32 z = Lo.Z; z <= Hi.Z; ++z) for (int32 y = Lo.Y; y <= Hi.Y; ++y) for (int32 x = Lo.X; x <= Hi.X; ++x)
			{
				const FVector CellMid = (FVector(x, y, z) + 0.5f) * SegCell;
				if (FMath::PointDistToSegment(CellMid, A, B) <= SegReach + SegCell * 0.87f) WaterCells.FindOrAdd(FIntVector(x, y, z)).Add(s);
			}
		}
	}

	// ---- Check: with the channels dug, how many bodies of water are left? ----
	TArray<uint8> DeepNow;
	DeepNow.SetNumZeroed(N);
	ParallelFor(N, [&](int32 i) { DeepNow[i] = IsDeep(ND[i], true); });
	TArray<int32> BodyNow, SizeNow;
	Bodies(DeepNow, BodyNow, SizeNow);
	TArray<uint8> PondNow;
	IsPond(BodyNow, SizeNow, PondNow);
	int32 Left = 0;
	for (const uint8 P : PondNow) if (!P) ++Left;
	if (Left > 1)
	{
		// Say which ones are still cut off (normally only a pond inside the villa's grounds)
		TArray<FVector> Sum;
		Sum.SetNumZeroed(SizeNow.Num());
		for (int32 i = 0; i < N; ++i) if (BodyNow[i] != INDEX_NONE) Sum[BodyNow[i]] += ND[i];
		for (int32 b = 0; b < SizeNow.Num(); ++b)
		{
			if (PondNow[b]) continue;
			const FVector Mid = Sum[b].GetSafeNormal();
			UE_LOG(LogTemp, Log, TEXT("TinyPlanet:   body of water %d: %d points (~%.0f m²), %.0f m from the villa"), b, SizeNow[b], SizeNow[b] * Spacing * Spacing / 10000.f, Arc(Mid, HomeD, Radius) / 100.f);
		}
	}

	UE_LOG(LogTemp, Log, TEXT("TinyPlanet: %d bodies of water (%d puddles and ponds left alone) joined by %d waterways, %.0f m dug, %d body of water now; %.0f ms"),
		NumKept, NumPuddles, Waterways.Num(), Dug / 100.f, Left, (FPlatformTime::Seconds() - T0) * 1000.0);
}

FVector APlanetWorld::LatLonCellDir(int32 X, int32 Y, int32 NX, int32 NY)
{
	const float Lat = PI * ((Y + 0.5f) / NY - 0.5f), Lon = 2.f * PI * (X + 0.5f) / NX;
	return FVector(FMath::Cos(Lat) * FMath::Cos(Lon), FMath::Cos(Lat) * FMath::Sin(Lon), FMath::Sin(Lat));
}

void APlanetWorld::ScanWater(int32 NX, int32 NY, TArray<int32>& OutPiece, TArray<int32>& OutSize) const
{
	TArray<uint8> Wet;
	Wet.SetNumZeroed(NX * NY);
	ParallelFor(NY, [&](int32 y) { for (int32 x = 0; x < NX; ++x) Wet[y * NX + x] = HeightAt(LatLonCellDir(x, y, NX, NY)) < 0.f; });
	OutPiece.Init(INDEX_NONE, NX * NY);
	OutSize.Reset();
	TArray<int32> Stack;
	for (int32 i = 0; i < NX * NY; ++i)
	{
		if (!Wet[i] || OutPiece[i] != INDEX_NONE) continue;
		const int32 Id = OutSize.Add(0);
		OutPiece[i] = Id;
		Stack.Add(i);
		while (Stack.Num())
		{
			const int32 u = Stack.Pop(EAllowShrinking::No);
			++OutSize[Id];
			const int32 ux = u % NX, uy = u / NX;
			for (int32 dy = -1; dy <= 1; ++dy) for (int32 dx = -1; dx <= 1; ++dx)
			{
				const int32 vy = uy + dy;
				if (vy < 0 || vy >= NY) continue;
				const int32 v = vy * NX + (ux + dx + NX) % NX;   // wraps round in longitude
				if (Wet[v] && OutPiece[v] == INDEX_NONE) { OutPiece[v] = Id; Stack.Add(v); }
			}
		}
	}
}

void APlanetWorld::FillPuddles()
{
	constexpr int32 NX = 1080, NY = 540;      // ~0.9 m cells at the equator
	constexpr int32 MaxPuddleCells = 1500;    // anything bigger is a real lake, left alone
	TArray<int32> Piece, Size;
	ScanWater(NX, NY, Piece, Size);
	if (Size.Num() < 2) return;
	const int32 Main = Size.Find(FMath::Max(Size));
	// The ground just around each puddle (its dry neighbours)
	TArray<TArray<float>> Rim;
	Rim.SetNum(Size.Num());
	for (int32 i = 0; i < NX * NY; ++i)
	{
		const int32 p = Piece[i];
		if (p == INDEX_NONE || p == Main || Size[p] > MaxPuddleCells) continue;
		const int32 ux = i % NX, uy = i / NX;
		for (int32 dy = -2; dy <= 2; ++dy) for (int32 dx = -2; dx <= 2; ++dx)
		{
			const int32 vy = uy + dy;
			if (vy < 0 || vy >= NY) continue;
			const int32 v = vy * NX + (ux + dx + NX) % NX;
			if (Piece[v] == INDEX_NONE) Rim[p].Add(RawHeightAt(LatLonCellDir(v % NX, vy, NX, NY)));
		}
	}
	TArray<float> Level;
	Level.Init(0.f, Size.Num());
	int32 Filled = 0;
	for (int32 p = 0; p < Size.Num(); ++p)
	{
		if (Rim[p].Num() == 0) continue;
		Rim[p].Sort();
		Level[p] = FMath::Clamp(Rim[p][Rim[p].Num() / 2], 15.f, LandPlateau()) + 3.f;
		++Filled;
	}
	if (PitSpacing <= 0.f) PitSpacing = 220.f;
	const float CellReach = PitSpacing * 2.f;
	for (int32 i = 0; i < NX * NY; ++i)
	{
		const int32 p = Piece[i];
		if (p == INDEX_NONE || p == Main || Size[p] > MaxPuddleCells || Rim[p].Num() == 0) continue;
		const FVector D = LatLonCellDir(i % NX, i / NX, NX, NY);
		const int32 k = PitDirs.Add(D);
		PitTarget.Add(Level[p]);
		const FVector P = D * Radius;
		const FIntVector Lo(FMath::FloorToInt((P.X - CellReach) / 600.f), FMath::FloorToInt((P.Y - CellReach) / 600.f), FMath::FloorToInt((P.Z - CellReach) / 600.f));
		const FIntVector Hi(FMath::FloorToInt((P.X + CellReach) / 600.f), FMath::FloorToInt((P.Y + CellReach) / 600.f), FMath::FloorToInt((P.Z + CellReach) / 600.f));
		for (int32 z = Lo.Z; z <= Hi.Z; ++z) for (int32 y = Lo.Y; y <= Hi.Y; ++y) for (int32 x = Lo.X; x <= Hi.X; ++x) PitCells.FindOrAdd(FIntVector(x, y, z)).Add(k);
	}
	NumPitsFilled += Filled;
	UE_LOG(LogTemp, Log, TEXT("TinyPlanet: filled %d puddles too small for the lattice"), Filled);
}

bool APlanetWorld::FindBoatRoute(const FVector& FromDir, const FVector* ToDir, TArray<FVector>& OutDirs, bool& bOutReached) const
{
	using namespace PlanetWaterwayDetail;
	OutDirs.Reset();
	bOutReached = false;
	const int32 N = 60000;
	const float Spacing = FMath::Sqrt(4.f * PI * Radius * Radius / N);
	TArray<FVector> ND;
	ND.SetNumUninitialized(N);
	const float Golden = PI * (3.f - FMath::Sqrt(5.f));
	for (int32 i = 0; i < N; ++i)
	{
		const float Z = 1.f - 2.f * (i + 0.5f) / N, Rr = FMath::Sqrt(1.f - Z * Z);
		ND[i] = FVector(FMath::Cos(Golden * i) * Rr, FMath::Sin(Golden * i) * Rr, Z);
	}
	// Deep enough for the hull, with room for the whole boat around (its probes reach 2.5 m ahead of the middle).
	// Where that leaves no way through (a narrow channel end, the dock), a metre around is enough.
	const float Need = APlanetBoat::MinDepth + 10.f;
	auto Clear = [&](const FVector& D, float ClearR)
	{
		if (-HeightAt(D) < Need) return false;
		const FVector T1 = FVector::CrossProduct(D, FMath::Abs(D.Z) < 0.9f ? FVector::UpVector : FVector::ForwardVector).GetSafeNormal();
		const FVector T2 = FVector::CrossProduct(D, T1);
		const int32 K = ClearR > 150.f ? 12 : 6;
		for (const float Rr : { ClearR * 0.5f, ClearR })
		{
			for (int32 k = 0; k < K; ++k)
			{
				const float A = 2.f * PI * k / K;
				if (-HeightAt((D + (T1 * FMath::Cos(A) + T2 * FMath::Sin(A)) * (Rr / Radius)).GetSafeNormal()) < Need) return false;
			}
		}
		return true;
	};
	TArray<uint8> Ok;
	Ok.SetNumZeroed(N);
	ParallelFor(N, [&](int32 i)
	{
		if (Clear(ND[i], 250.f)) Ok[i] = 2;        // roomy
		else if (Clear(ND[i], 100.f)) Ok[i] = 1;   // tight
	});
	const float Cell = Spacing * 1.6f;
	auto GC = [Cell, this](const FVector& D) { const FVector P = D * Radius / Cell; return FIntVector(FMath::FloorToInt(P.X), FMath::FloorToInt(P.Y), FMath::FloorToInt(P.Z)); };
	TMap<FIntVector, TArray<int32>> Grid;
	for (int32 i = 0; i < N; ++i) if (Ok[i]) Grid.FindOrAdd(GC(ND[i])).Add(i);
	auto Nearest = [&](const FVector& D)
	{
		int32 Best = INDEX_NONE;
		float BestD = 800.f;   // within 8 m
		for (int32 i = 0; i < N; ++i)
		{
			if (!Ok[i]) continue;
			const float Dd = Arc(ND[i], D, Radius);
			if (Dd < BestD) { BestD = Dd; Best = i; }
		}
		return Best;
	};
	const int32 Start = Nearest(FromDir.GetSafeNormal());
	if (Start == INDEX_NONE) return false;
	const int32 Goal = ToDir ? Nearest(ToDir->GetSafeNormal()) : INDEX_NONE;
	// Cheapest path: tight water (room only for the hull) costs a lot more than open water, so the route keeps
	// off the shores and round the corners the way you'd steer it
	TArray<int32> From;
	From.Init(INDEX_NONE, N);
	TArray<float> Cost;
	Cost.Init(BIG_NUMBER, N);
	From[Start] = Start;
	Cost[Start] = 0.f;
	struct FOpen { float C; int32 Node; bool operator<(const FOpen& O) const { return C < O.C; } };
	TArray<FOpen> Heap = { { 0.f, Start } };
	int32 Far = Start;
	float FarD = 0.f;
	while (Heap.Num())
	{
		FOpen O;
		Heap.HeapPop(O, EAllowShrinking::No);
		const int32 u = O.Node;
		if (O.C > Cost[u]) continue;
		if (u == Goal) break;
		const float Du = Arc(ND[u], ND[Start], Radius);
		if (Du > FarD) { FarD = Du; Far = u; }
		const FIntVector K = GC(ND[u]);
		for (int32 dz = -1; dz <= 1; ++dz) for (int32 dy = -1; dy <= 1; ++dy) for (int32 dx = -1; dx <= 1; ++dx)
			if (const TArray<int32>* L = Grid.Find(K + FIntVector(dx, dy, dz)))
				for (const int32 v : *L)
				{
					const float Step = FVector::Dist(ND[u], ND[v]) * Radius;
					if (v == u || Step > Spacing * 1.55f) continue;
					const float C = O.C + Step * (Ok[v] == 2 ? 1.f : 8.f);
					if (C < Cost[v]) { Cost[v] = C; From[v] = u; Heap.HeapPush({ C, v }); }
				}
	}
	int32 End = Far;
	if (Goal != INDEX_NONE)
	{
		if (From[Goal] == INDEX_NONE) End = INDEX_NONE;
		else { End = Goal; bOutReached = true; }
	}
	if (End == INDEX_NONE) return true;
	TArray<FVector> Path;
	for (int32 v = End; ; v = From[v]) { Path.Add(ND[v]); if (v == Start) break; }
	Algo::Reverse(Path);
	for (int32 i = 0; i < Path.Num(); i += 3) OutDirs.Add(Path[i]);
	if (OutDirs.Last() != Path.Last()) OutDirs.Add(Path.Last());
	if (!ToDir) bOutReached = true;
	return true;
}

void APlanetWorld::BoatWaterBodies(float ClearR, TArray<int32>& OutSizes, TArray<FVector>& OutInside) const
{
	using namespace PlanetWaterwayDetail;
	OutSizes.Reset();
	OutInside.Reset();
	const int32 N = 60000;
	const float Spacing = FMath::Sqrt(4.f * PI * Radius * Radius / N);
	TArray<FVector> ND;
	ND.SetNumUninitialized(N);
	const float Golden = PI * (3.f - FMath::Sqrt(5.f));
	for (int32 i = 0; i < N; ++i)
	{
		const float Z = 1.f - 2.f * (i + 0.5f) / N, Rr = FMath::Sqrt(1.f - Z * Z);
		ND[i] = FVector(FMath::Cos(Golden * i) * Rr, FMath::Sin(Golden * i) * Rr, Z);
	}
	const float Need = APlanetBoat::MinDepth;
	TArray<uint8> Ok;
	Ok.SetNumZeroed(N);
	ParallelFor(N, [&](int32 i)
	{
		const FVector D = ND[i];
		if (-HeightAt(D) < Need) return;
		const FVector T1 = FVector::CrossProduct(D, FMath::Abs(D.Z) < 0.9f ? FVector::UpVector : FVector::ForwardVector).GetSafeNormal();
		const FVector T2 = FVector::CrossProduct(D, T1);
		for (const float Rr : { ClearR * 0.5f, ClearR })
		{
			for (int32 k = 0; k < 12; ++k)
			{
				const float A = 2.f * PI * k / 12.f;
				if (-HeightAt((D + (T1 * FMath::Cos(A) + T2 * FMath::Sin(A)) * (Rr / Radius)).GetSafeNormal()) < Need) return;
			}
		}
		Ok[i] = 1;
	});
	const float Cell = Spacing * 1.6f;
	auto GC = [Cell, this](const FVector& D) { const FVector P = D * Radius / Cell; return FIntVector(FMath::FloorToInt(P.X), FMath::FloorToInt(P.Y), FMath::FloorToInt(P.Z)); };
	TMap<FIntVector, TArray<int32>> Grid;
	for (int32 i = 0; i < N; ++i) if (Ok[i]) Grid.FindOrAdd(GC(ND[i])).Add(i);
	TArray<int32> Body;
	Body.Init(INDEX_NONE, N);
	TArray<TPair<int32, FVector>> Found;
	TArray<int32> Stack;
	for (int32 i = 0; i < N; ++i)
	{
		if (!Ok[i] || Body[i] != INDEX_NONE) continue;
		const int32 Id = Found.Add({ 0, ND[i] });
		Body[i] = Id;
		Stack.Add(i);
		while (Stack.Num())
		{
			const int32 u = Stack.Pop(EAllowShrinking::No);
			++Found[Id].Key;
			const FIntVector K = GC(ND[u]);
			for (int32 dz = -1; dz <= 1; ++dz) for (int32 dy = -1; dy <= 1; ++dy) for (int32 dx = -1; dx <= 1; ++dx)
				if (const TArray<int32>* L = Grid.Find(K + FIntVector(dx, dy, dz)))
					for (const int32 v : *L)
						if (Body[v] == INDEX_NONE && FVector::Dist(ND[u], ND[v]) * Radius <= Spacing * 1.55f) { Body[v] = Id; Stack.Add(v); }
		}
	}
	Found.Sort([](const TPair<int32, FVector>& A, const TPair<int32, FVector>& B) { return A.Key > B.Key; });
	for (const TPair<int32, FVector>& F : Found) { OutSizes.Add(F.Key); OutInside.Add(F.Value); }
}
