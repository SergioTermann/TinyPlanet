#pragma once

// Trees, bushes, rocks and clouds, modelled in code:
//  - trees: a smooth tapered trunk with limbs (section 0, bark) carrying hundreds of leaf cards (section 1, the
//    alpha-masked foliage atlas of PlanetTextures). Card normals bulge outwards from the crown like a sphere so
//    the canopy shades as one soft volume, and inner / lower leaves are painted darker;
//  - rocks: a noise-displaced sphere with smooth normals, darker in the cracks, mossy on top;
//  - clouds: clusters of smooth puffs.

#include "CoreMinimal.h"
#include "LowPolyMeshBuilder.h"
#include "PlanetTextures.h"

namespace PlanetFlora
{
	using B = FLowPolyMeshBuilder;

	/** Triangle with per-vertex normal / colour / UV; winding chosen so the front faces along Facing. */
	inline void PushTri(B& M, const FVector P[3], const FVector N[3], const FLinearColor C[3], const FVector2f UV[3], const FVector& Facing)
	{
		const FVector Face = FVector::CrossProduct(P[2] - P[0], P[1] - P[0]);
		if (Face.SizeSquared() < 1e-12) return;
		const bool bKeep = FVector::DotProduct(Face, Facing) >= 0.f;
		const int32 Order[3] = { 0, bKeep ? 1 : 2, bKeep ? 2 : 1 };
		B::FTri T;
		for (int32 i = 0; i < 3; ++i)
		{
			T.P[i] = FVector3f(P[Order[i]]);
			T.N[i] = FVector3f(N[Order[i]].GetSafeNormal());
			T.C[i] = C[Order[i]];
			T.UV[i] = UV[Order[i]];
		}
		M.Tris.Add(T);
	}

	/** Tapered tube along a path (trunks, limbs), smooth normals. ColorFn(point index, side) colours each quad. */
	inline void Limb(B& M, const TArray<FVector>& Path, const TArray<float>& Radii, int32 Sides, TFunctionRef<FLinearColor(int32, int32)> ColorFn)
	{
		const int32 N = Path.Num();
		if (N < 2) return;
		TArray<FVector> X, Y;
		X.SetNum(N); Y.SetNum(N);
		FVector PrevX = FVector::ZeroVector;
		for (int32 i = 0; i < N; ++i)
		{
			const FVector T = (Path[FMath::Min(i + 1, N - 1)] - Path[FMath::Max(i - 1, 0)]).GetSafeNormal();
			FVector Ax = i == 0 ? FVector::CrossProduct(T, FMath::Abs(T.Z) < 0.9f ? FVector::UpVector : FVector::ForwardVector) : PrevX - T * FVector::DotProduct(PrevX, T);
			Ax = Ax.GetSafeNormal();
			X[i] = Ax; Y[i] = FVector::CrossProduct(T, Ax);
			PrevX = Ax;
		}
		auto Dir = [&](int32 i, int32 s) { const float A = 2.f * PI * s / Sides; return X[i] * FMath::Cos(A) + Y[i] * FMath::Sin(A); };
		for (int32 i = 0; i + 1 < N; ++i)
		{
			for (int32 s = 0; s < Sides; ++s)
			{
				const FVector D00 = Dir(i, s), D01 = Dir(i, s + 1), D10 = Dir(i + 1, s), D11 = Dir(i + 1, s + 1);
				const FVector P00 = Path[i] + D00 * Radii[i], P01 = Path[i] + D01 * Radii[i];
				const FVector P10 = Path[i + 1] + D10 * Radii[i + 1], P11 = Path[i + 1] + D11 * Radii[i + 1];
				const FLinearColor C = ColorFn(i, s);
				M.AddTriN(P00, P01, P11, D00, D01, D11, C);
				M.AddTriN(P00, P11, P10, D00, D11, D10, C);
			}
		}
	}

	/**
	 * One leaf card: a quad showing an atlas cell, the sprig growing from Base along Along. Normals bulge out of the
	 * ellipsoid (Ctr, Radii). Vertex alpha is the wind weight (more at the tip).
	 */
	inline void Card(B& M, const FVector& Base, const FVector& Along, const FVector& Across, float Len, float Wid, int32 Cell,
		const FVector& Ctr, const FVector& Radii, const FLinearColor& ColBase, const FLinearColor& ColTip, float WindBase, float WindTip, float NormalFlat = 0.3f)
	{
		FVector2f UMin, UMax;
		PlanetTextures::Cell(Cell, UMin, UMax);
		const float Inset = 0.004f;
		const FVector P[4] = { Base - Across * Wid * 0.5f, Base + Across * Wid * 0.5f, Base + Along * Len + Across * Wid * 0.5f, Base + Along * Len - Across * Wid * 0.5f };
		const FVector2f UV[4] = { FVector2f(UMin.X + Inset, UMax.Y - Inset), FVector2f(UMax.X - Inset, UMax.Y - Inset), FVector2f(UMax.X - Inset, UMin.Y + Inset), FVector2f(UMin.X + Inset, UMin.Y + Inset) };
		const FVector Mid = Base + Along * Len * 0.5f;
		FVector Out = (Mid - Ctr) / Radii;
		if (Out.IsNearlyZero()) Out = FVector::UpVector;
		FVector Geo = FVector::CrossProduct(Along, Across).GetSafeNormal();
		if (FVector::DotProduct(Geo, Out) < 0.f) Geo = -Geo;
		FVector Nrm[4];
		FLinearColor Col[4];
		for (int32 i = 0; i < 4; ++i)
		{
			// leaning the normals upward keeps the shaded side of a crown from going black under a high sun
			Nrm[i] = (((P[i] - Ctr) / Radii).GetSafeNormal() * (1.f - NormalFlat) + Geo * NormalFlat + FVector(0, 0, 0.3f)).GetSafeNormal();
			Col[i] = i < 2 ? ColBase : ColTip;
			Col[i].A = i < 2 ? WindBase : WindTip;
		}
		const FVector PA[3] = { P[0], P[1], P[2] }, PB[3] = { P[0], P[2], P[3] };
		const FVector NA[3] = { Nrm[0], Nrm[1], Nrm[2] }, NB[3] = { Nrm[0], Nrm[2], Nrm[3] };
		const FLinearColor CA[3] = { Col[0], Col[1], Col[2] }, CB[3] = { Col[0], Col[2], Col[3] };
		const FVector2f UA[3] = { UV[0], UV[1], UV[2] }, UB[3] = { UV[0], UV[2], UV[3] };
		PushTri(M, PA, NA, CA, UA, Geo);
		PushTri(M, PB, NB, CB, UB, Geo);
	}

	struct FTreeStyle
	{
		float TrunkH = 300.f, TrunkR = 20.f;
		int32 Limbs = 5;
		float LimbLen = 150.f, LimbRise = 0.75f;      // limb length and how steeply limbs climb
		float LimbFrom = 0.5f;                         // limbs start above this fraction of the trunk
		FLinearColor BarkDark, BarkLight;
		bool bBirch = false;
		FLinearColor LeafDark, LeafLight, LeafAccent;
		float AccentChance = 0.f;
		int32 CellA = 0, CellB = 1;
		float CardLen = 70.f;
		int32 Cards = 40;
		FVector ClusterR = FVector(95.f, 95.f, 80.f);
	};

	inline FLinearColor BarkColor(const FTreeStyle& St, FRandomStream& R, int32 Ring, int32 Side)
	{
		if (St.bBirch)
		{
			// white bark with dark scars
			const uint32 H = HashCombine(GetTypeHash(Ring * 7 + 3), GetTypeHash(Side * 13 + 1));
			if (H % 9 == 0) return B::VC(FLinearColor(0.02f, 0.02f, 0.018f));
			return B::VC(FMath::Lerp(St.BarkDark, St.BarkLight, 0.55f + 0.45f * ((H >> 8) % 100) / 100.f));
		}
		// vertical streaks (same shade down a side) with a little noise per ring
		const float Streak = ((GetTypeHash(Side * 31 + 7) >> 4) % 100) / 100.f;
		return B::VC(FMath::Lerp(St.BarkDark, St.BarkLight, FMath::Clamp(Streak * 0.75f + R.FRandRange(0.f, 0.3f), 0.f, 1.f)));
	}

	/** Leaf cards filling an ellipsoid cluster. Crown (centre, radii) is the whole canopy, for normals and shading. */
	inline void LeafCluster(B& M, const FTreeStyle& St, FRandomStream& R, const FVector& C, const FVector& Rad, int32 Cards,
		const FVector& CrownC, const FVector& CrownR, float TreeTop)
	{
		for (int32 k = 0; k < Cards; ++k)
		{
			const FVector U = R.GetUnitVector();
			const float Rr = FMath::Pow(R.FRand(), 0.45f);
			const FVector Pos = C + U * Rad * Rr;
			FVector Along = (U * 0.7f + R.GetUnitVector() * 0.6f + FVector(0, 0, 0.15f)).GetSafeNormal();
			FVector Across = FVector::CrossProduct(Along, R.GetUnitVector()).GetSafeNormal();
			if (Across.IsNearlyZero()) Across = FVector::CrossProduct(Along, FVector::UpVector).GetSafeNormal();
			const float Len = St.CardLen * R.FRandRange(0.8f, 1.25f);
			// Shade: leaves deep inside the crown and on its underside are darker
			const FVector Rel = (Pos - CrownC) / CrownR;
			const float Depth = FMath::Clamp(Rel.Size(), 0.f, 1.f);
			const float Up = FMath::Clamp(0.5f + 0.5f * Rel.Z, 0.f, 1.f);
			const float Shade = FMath::Lerp(0.7f, 1.06f, FMath::Clamp(0.45f * Depth * Depth + 0.6f * Up, 0.f, 1.f));
			FLinearColor Leaf = FMath::Lerp(St.LeafDark, St.LeafLight, FMath::Pow(R.FRand(), 1.3f));
			if (R.FRand() < St.AccentChance) Leaf = FMath::Lerp(Leaf, St.LeafAccent, R.FRandRange(0.5f, 1.f));
			const FLinearColor Col = B::VC(Leaf * Shade);
			const float Wind = FMath::Clamp(Pos.Z / FMath::Max(TreeTop, 1.f), 0.f, 1.f);
			Card(M, Pos - Along * Len * 0.4f, Along, Across, Len, Len, R.FRand() < 0.5f ? St.CellA : St.CellB, CrownC, CrownR,
				Col, B::VC(Leaf * Shade * 1.08f), Wind * 0.45f, Wind * 0.45f + 0.5f);
		}
	}

	/** Broadleaf tree: trunk, ascending limbs with a twig each, a leaf cluster at every end. Sections: 0 bark, 1 leaves. */
	inline void Broadleaf(B& M, const FTreeStyle& St, FRandomStream& R)
	{
		M.SetSection(0);
		// Trunk: a gentle S-bend, flared at the root
		TArray<FVector> Trunk;
		TArray<float> TR;
		const int32 Segs = 7;
		FVector2D Drift(0, 0);
		for (int32 i = 0; i <= Segs; ++i)
		{
			const float T = float(i) / Segs;
			if (i > 0) Drift += FVector2D(R.FRandRange(-1.f, 1.f), R.FRandRange(-1.f, 1.f)) * St.TrunkR * 0.28f;
			Trunk.Add(FVector(Drift.X, Drift.Y, i == 0 ? -25.f : St.TrunkH * T));
			TR.Add(St.TrunkR * (i == 0 ? 1.55f : FMath::Lerp(1.12f, 0.5f, T) + (i == 1 ? 0.12f : 0.f)));
		}
		Limb(M, Trunk, TR, 9, [&](int32 Ring, int32 Side) { return BarkColor(St, R, Ring, Side); });
		auto TrunkAt = [&](float T) { const float F = T * Segs; const int32 I = FMath::Clamp(FMath::FloorToInt(F), 0, Segs - 1); return FMath::Lerp(Trunk[I], Trunk[I + 1], F - I); };

		TArray<FVector> Ends;
		Ends.Add(Trunk.Last() + FVector(0, 0, St.ClusterR.Z * 0.35f));
		const float Phase = R.FRandRange(0.f, 2.f * PI);
		for (int32 k = 0; k < St.Limbs; ++k)
		{
			const float T0 = FMath::Lerp(St.LimbFrom, 0.95f, (k + R.FRandRange(0.1f, 0.9f)) / St.Limbs);
			const FVector Start = TrunkAt(T0);
			const float Ang = Phase + 2.f * PI * k / St.Limbs * 1.618f + R.FRandRange(-0.3f, 0.3f);
			const FVector Out(FMath::Cos(Ang), FMath::Sin(Ang), 0.f);
			const float L = St.LimbLen * R.FRandRange(0.75f, 1.15f) * FMath::Lerp(1.1f, 0.7f, (T0 - St.LimbFrom) / FMath::Max(0.95f - St.LimbFrom, 0.01f));
			const float Rise = St.LimbRise * R.FRandRange(0.7f, 1.2f);
			const FVector End = Start + Out * L + FVector(0, 0, L * Rise);
			const TArray<FVector> Path = { Start, Start + Out * L * 0.4f + FVector(0, 0, L * Rise * 0.2f), Start + Out * L * 0.75f + FVector(0, 0, L * Rise * 0.58f), End };
			const float R0 = St.TrunkR * FMath::Lerp(0.5f, 0.34f, T0);
			Limb(M, Path, { R0, R0 * 0.72f, R0 * 0.45f, R0 * 0.2f }, 6, [&](int32 Ring, int32 Side) { return BarkColor(St, R, Ring + 3, Side); });
			Ends.Add(End);
			// a side twig halfway
			const FVector Side = FVector::CrossProduct(Out, FVector::UpVector) * (R.FRand() < 0.5f ? 1.f : -1.f);
			const FVector Mid = Path[2];
			const FVector TwigEnd = Mid + (Side * 0.8f + Out * 0.3f + FVector(0, 0, 0.5f)).GetSafeNormal() * L * 0.5f;
			Limb(M, { Mid, FMath::Lerp(Mid, TwigEnd, 0.5f) + FVector(0, 0, 4.f), TwigEnd }, { R0 * 0.34f, R0 * 0.22f, R0 * 0.1f }, 5, [&](int32 Ring, int32 Sd) { return BarkColor(St, R, Ring + 5, Sd); });
			Ends.Add(TwigEnd);
		}

		// Crown bounds
		FBox Box(ForceInit);
		for (const FVector& E : Ends) Box += E;
		const FVector CrownC = Box.GetCenter();
		const FVector CrownR = Box.GetExtent() + St.ClusterR;
		const float Top = CrownC.Z + CrownR.Z;
		M.SetSection(1);
		for (int32 e = 0; e < Ends.Num(); ++e)
			LeafCluster(M, St, R, Ends[e], St.ClusterR * R.FRandRange(0.85f, 1.1f), e == 0 ? St.Cards * 5 / 4 : St.Cards, CrownC, CrownR, Top);
	}

	/** Columnar tree (cypress / poplar): a short trunk and leaf clusters stacked up a central stem. */
	inline void Columnar(B& M, const FTreeStyle& St, FRandomStream& R, float Height, float Width)
	{
		M.SetSection(0);
		const TArray<FVector> Stem = { FVector(0, 0, -25.f), FVector(0, 0, St.TrunkH * 0.5f), FVector(2, 1, St.TrunkH), FVector(0, 0, Height * 0.6f), FVector(0, 0, Height * 0.95f) };
		Limb(M, Stem, { St.TrunkR * 1.5f, St.TrunkR, St.TrunkR * 0.85f, St.TrunkR * 0.45f, St.TrunkR * 0.1f }, 8, [&](int32 Ring, int32 Side) { return BarkColor(St, R, Ring, Side); });
		const FVector CrownC(0, 0, (St.TrunkH + Height) * 0.5f), CrownR(Width, Width, (Height - St.TrunkH) * 0.5f + 20.f);
		M.SetSection(1);
		const int32 Levels = 9;
		for (int32 i = 0; i < Levels; ++i)
		{
			const float T = float(i) / (Levels - 1);
			const float Z = FMath::Lerp(St.TrunkH + 25.f, Height - 25.f, T);
			// widest a third of the way up, pointed at the top
			const float W = Width * FMath::Sin(PI * FMath::Pow(FMath::Lerp(0.12f, 0.97f, T), 0.6f)) * R.FRandRange(0.9f, 1.05f);
			const FVector Off(R.FRandRange(-8.f, 8.f), R.FRandRange(-8.f, 8.f), 0.f);
			LeafCluster(M, St, R, FVector(0, 0, Z) + Off, FVector(W, W, (Height - St.TrunkH) / Levels * 0.9f), St.Cards, CrownC, CrownR, Height);
		}
	}

	/**
	 * Fan palm (the tall Washingtonia of California's streets and beaches): a slim trunk banded with leaf scars,
	 * a skirt of dry fronds hanging under the head, and a round head of long arching green fronds.
	 */
	inline void Palm(B& M, const FTreeStyle& St, FRandomStream& R, float Height, float FrondLen)
	{
		M.SetSection(0);
		TArray<FVector> Trunk;
		TArray<float> TR;
		const FVector2D Bend(R.FRandRange(-1.f, 1.f), R.FRandRange(-1.f, 1.f));
		const int32 Segs = 22;
		for (int32 i = 0; i <= Segs; ++i)
		{
			const float T = float(i) / Segs;
			Trunk.Add(FVector(Bend.X * T * T * Height * 0.07f, Bend.Y * T * T * Height * 0.07f, i == 0 ? -25.f : Height * T));
			TR.Add(St.TrunkR * (i == 0 ? 1.7f : i == 1 ? 1.25f : FMath::Lerp(1.05f, 0.82f, T)));
		}
		Limb(M, Trunk, TR, 8, [&](int32 Ring, int32 Side)
		{
			// rings of old leaf bases: alternating light and dark bands
			const float Band = (Ring % 2 == 0) ? 0.85f : 0.35f;
			return B::VC(FMath::Lerp(St.BarkDark, St.BarkLight, FMath::Clamp(Band + R.FRandRange(-0.1f, 0.1f), 0.f, 1.f)));
		});
		const FVector Top = Trunk.Last();
		// the skirt of dead fronds: a shaggy brown cone hugging the top of the trunk
		{
			const TArray<FVector> Skirt = { Top - FVector(0, 0, FrondLen * 0.62f), Top - FVector(0, 0, FrondLen * 0.3f), Top + FVector(0, 0, 6.f) };
			Limb(M, Skirt, { St.TrunkR * 1.1f, St.TrunkR * 1.9f, St.TrunkR * 2.3f }, 12, [&](int32 Ring, int32 Side)
			{
				const float T = FMath::Clamp(0.35f + 0.3f * Ring + R.FRandRange(-0.15f, 0.15f), 0.f, 1.f);
				return B::VC(FMath::Lerp(FLinearColor(0.20f, 0.13f, 0.06f), FLinearColor(0.50f, 0.38f, 0.22f), T));
			});
		}
		// the green head: solid fronds (a stiff spine arching over, a row of narrow leaflets down each side),
		// double-faced so they read from below as well as from above
		auto Leaflet = [&M](const FVector& A, const FVector& Bb, const FVector& Tip, const FLinearColor& C0, const FLinearColor& C1)
		{
			const FVector N = FVector::CrossProduct(Bb - A, Tip - A).GetSafeNormal();
			const FVector Up = FVector::UpVector;
			const FVector NTop = (N.Z >= 0.f ? N : -N);
			const FVector NFront = (NTop * 0.6f + Up * 0.4f).GetSafeNormal(), NBack = (-NTop * 0.7f + Up * 0.3f).GetSafeNormal();
			B::FTri T;
			for (const bool bFront : { true, false })
			{
				const FVector Nn = bFront ? NFront : NBack;
				const FVector Face = FVector::CrossProduct(Bb - A, Tip - A);
				const bool bKeep = FVector::DotProduct(Face, bFront ? NTop : -NTop) >= 0.f;
				const FVector P[3] = { A, bKeep ? Bb : Tip, bKeep ? Tip : Bb };
				const FLinearColor Cc[3] = { C0, C0, C1 };
				for (int32 v = 0; v < 3; ++v)
				{
					T.P[v] = FVector3f(P[v]);
					T.N[v] = FVector3f(Nn);
					T.C[v] = Cc[v == 0 ? 0 : (P[v] == Tip ? 2 : 1)];
					T.C[v].A = v == 0 ? 0.3f : 0.6f;
					T.UV[v] = FVector2f::ZeroVector;
				}
				M.Tris.Add(T);
			}
		};
		const int32 Fronds = 18;
		for (int32 k = 0; k < Fronds; ++k)
		{
			const float A = 2.f * PI * k / Fronds * 1.618f + R.FRandRange(-0.2f, 0.2f);
			const FVector Out(FMath::Cos(A), FMath::Sin(A), 0.f);
			const float Rise = FMath::Lerp(1.0f, -0.1f, float(k % 6) / 5.f) + R.FRandRange(-0.1f, 0.1f);
			const FVector Side = FVector::CrossProduct(FVector::UpVector, Out).GetSafeNormal();
			const float Len = FrondLen * R.FRandRange(0.85f, 1.1f);
			const int32 Steps = 10;
			FVector P = Top + FVector(0, 0, 6.f);
			const FLinearColor Dark = B::VC(St.LeafDark * R.FRandRange(0.9f, 1.1f)), Light = B::VC(St.LeafLight * R.FRandRange(0.9f, 1.05f));
			// a bare stalk first, then the leafy blade
			const int32 Stalk = 2;
			TArray<FVector> Spine;
			Spine.Add(P);
			for (int32 j = 0; j < Steps; ++j)
			{
				const float T = float(j) / Steps;
				const FVector Dir = (Out + FVector(0, 0, Rise - 1.6f * T * T)).GetSafeNormal();
				P += Dir * Len / Steps;
				Spine.Add(P);
			}
			TArray<float> SR;
			for (int32 j = 0; j <= Steps; ++j) SR.Add(FMath::Lerp(3.2f, 0.8f, float(j) / Steps));
			Limb(M, Spine, SR, 4, [&](int32, int32) { return Dark; });
			for (int32 j = Stalk; j < Steps; ++j)
			{
				const FVector S0 = Spine[j], S1 = Spine[j + 1];
				const FVector Dir = (S1 - S0).GetSafeNormal();
				const float T = float(j - Stalk) / (Steps - Stalk);
				const float LeafLen = Len * 0.34f * FMath::Sin(PI * FMath::Lerp(0.18f, 0.95f, T));
				const FLinearColor C0 = FMath::Lerp(Dark, Light, 0.3f + 0.5f * T), C1 = FMath::Lerp(Dark, Light, 0.6f + 0.4f * T);
				for (const float Sd : { -1.f, 1.f })
				{
					for (int32 h = 0; h < 2; ++h)
					{
						const FVector Base = FMath::Lerp(S0, S1, h * 0.5f);
						const FVector LeafDir = (Side * Sd * 0.85f + Dir * 0.35f + FVector(0, 0, -0.35f - 0.3f * T)).GetSafeNormal();
						Leaflet(Base, Base + Dir * (Len / Steps) * 0.45f, Base + LeafDir * LeafLen, C0, C1);
					}
				}
			}
		}
		// a few leaf cards at the heart of the head, so it looks full from any side
		M.SetSection(1);
		const FVector CrownC = Top + FVector(0, 0, FrondLen * 0.15f), CrownR(FrondLen * 0.5f, FrondLen * 0.5f, FrondLen * 0.35f);
		FTreeStyle Heart = St;
		Heart.CardLen = 52.f;
		LeafCluster(M, Heart, R, Top + FVector(0, 0, 20.f), FVector(40.f, 40.f, 32.f), 14, CrownC, CrownR, Top.Z + 60.f);
	}

	/** Conifer: a straight trunk with whorls of drooping branches, each carrying crossed needle cards. */
	inline void Pine(B& M, const FTreeStyle& St, FRandomStream& R, float Height, float BaseSpread)
	{
		M.SetSection(0);
		TArray<FVector> Trunk;
		TArray<float> TR;
		for (int32 i = 0; i <= 6; ++i)
		{
			const float T = i / 6.f;
			Trunk.Add(FVector(0, 0, i == 0 ? -25.f : Height * T));
			TR.Add(St.TrunkR * (i == 0 ? 1.5f : FMath::Lerp(1.05f, 0.08f, T)));
		}
		Limb(M, Trunk, TR, 8, [&](int32 Ring, int32 Side) { return BarkColor(St, R, Ring, Side); });

		struct FBranch { FVector Start, Dir; float Len; float T; };
		TArray<FBranch> Branches;
		const int32 Levels = 12;
		for (int32 i = 0; i < Levels; ++i)
		{
			const float T = float(i) / (Levels - 1);
			const float Z = Height * FMath::Lerp(0.2f, 0.95f, T);
			const float L = FMath::Lerp(BaseSpread, 26.f, FMath::Pow(T, 0.85f)) * R.FRandRange(0.88f, 1.08f);
			const int32 Count = T > 0.8f ? 5 : 7;
			const float Phase = R.FRandRange(0.f, 2.f * PI);
			for (int32 k = 0; k < Count; ++k)
			{
				const float A = Phase + 2.f * PI * k / Count + R.FRandRange(-0.2f, 0.2f);
				const FVector Dir = FVector(FMath::Cos(A), FMath::Sin(A), FMath::Lerp(-0.28f, 0.45f, T) + R.FRandRange(-0.08f, 0.08f)).GetSafeNormal();
				const float BranchLength = L * R.FRandRange(0.85f, 1.1f);
				Branches.Add({ FVector(0, 0, Z + R.FRandRange(-10.f, 10.f)), Dir, BranchLength, T });
			}
		}
		for (const FBranch& Br : Branches)
		{
			if (Br.Len > 70.f)
			{
				const FVector End = Br.Start + Br.Dir * Br.Len * 0.8f + FVector(0, 0, -Br.Len * 0.06f);
				Limb(M, { Br.Start, FMath::Lerp(Br.Start, End, 0.5f) + FVector(0, 0, Br.Len * 0.03f), End }, { 3.6f, 2.4f, 1.f }, 4, [&](int32 Ring, int32 Side) { return BarkColor(St, R, Ring + 2, Side); });
			}
		}
		M.SetSection(1);
		const FVector ConeC(0, 0, Height * 0.5f);
		for (const FBranch& Br : Branches)
		{
			const int32 N = FMath::Clamp(FMath::RoundToInt(Br.Len / 62.f), 1, 3);
			for (int32 j = 0; j < N; ++j)
			{
				const float S0 = N == 1 ? 0.f : FMath::Lerp(0.f, 0.52f, float(j) / (N - 1));
				const float Len = FMath::Clamp(Br.Len * (N == 1 ? 1.f : 0.62f), 30.f, 125.f);
				const FVector Base = Br.Start + Br.Dir * Br.Len * S0 + FVector(0, 0, -Br.Len * 0.05f * S0);
				FVector Flat = FVector::CrossProduct(Br.Dir, FVector::UpVector).GetSafeNormal();
				const FVector Up = FVector::CrossProduct(Flat, Br.Dir).GetSafeNormal();
				const float Roll = R.FRandRange(-0.35f, 0.35f);
				const FVector AcrossA = (Flat * FMath::Cos(Roll) + Up * FMath::Sin(Roll)).GetSafeNormal();
				const FVector AcrossB = (Up * FMath::Cos(Roll) - Flat * FMath::Sin(Roll)).GetSafeNormal();
				// lighter towards the branch tips and the tree top, darker near the trunk
				const float Light = FMath::Clamp(0.35f + 0.45f * (S0 + 0.4f) + 0.25f * Br.T, 0.f, 1.f);
				const FLinearColor Leaf = FMath::Lerp(St.LeafDark, St.LeafLight, FMath::Clamp(Light * R.FRandRange(0.8f, 1.15f), 0.f, 1.f));
				const float Wind = FMath::Clamp(Base.Z / Height, 0.f, 1.f) * 0.5f;
				// normals: outwards and upwards, like a cone
				const FVector Fake = Base + FVector(Br.Dir.X, Br.Dir.Y, 0.f) * 40.f + FVector(0, 0, 60.f);
				const FVector NC = Base - (Fake - Base);
				Card(M, Base, Br.Dir, AcrossA, Len, Len * 0.82f, St.CellA, NC, FVector(1.f), B::VC(Leaf * 0.8f), B::VC(Leaf), Wind, Wind + 0.35f, 0.45f);
				Card(M, Base, Br.Dir, AcrossB, Len, Len * 0.7f, St.CellA, NC, FVector(1.f), B::VC(Leaf * 0.7f), B::VC(Leaf * 0.92f), Wind, Wind + 0.35f, 0.1f);
			}
		}
		// The leader
		for (int32 k = 0; k < 3; ++k)
		{
			const float A = PI * k / 3.f;
			Card(M, FVector(0, 0, Height * 0.9f), FVector::UpVector, FVector(FMath::Cos(A), FMath::Sin(A), 0.f), Height * 0.14f, Height * 0.09f, St.CellA,
				FVector(0, 0, Height * 0.8f), FVector(1.f), B::VC(St.LeafLight * 0.85f), B::VC(St.LeafLight), 0.5f, 0.9f, 0.6f);
		}
	}

	/** Bush: a few short stems and low leaf clusters. */
	inline void Bush(B& M, const FTreeStyle& St, FRandomStream& R)
	{
		M.SetSection(0);
		TArray<FVector> Ends;
		for (int32 k = 0; k < 4; ++k)
		{
			const float A = 2.f * PI * k / 4.f + R.FRandRange(-0.4f, 0.4f);
			const FVector End(FMath::Cos(A) * R.FRandRange(25.f, 48.f), FMath::Sin(A) * R.FRandRange(25.f, 48.f), R.FRandRange(34.f, 58.f));
			Limb(M, { FVector(0, 0, -8.f), End * 0.5f + FVector(0, 0, 6.f), End }, { 4.f, 2.6f, 1.f }, 5, [&](int32 Ring, int32 Side) { return BarkColor(St, R, Ring, Side); });
			Ends.Add(End);
		}
		Ends.Add(FVector(0, 0, 52.f));
		const FVector CrownC(0, 0, 38.f), CrownR(95.f, 95.f, 70.f);
		M.SetSection(1);
		for (const FVector& E : Ends) LeafCluster(M, St, R, E, St.ClusterR * R.FRandRange(0.85f, 1.1f), St.Cards, CrownC, CrownR, 110.f);
	}

	/**
	 * Rock: a UV sphere pushed in and out by Noise(direction), smooth normals from the displaced surface.
	 * Flattened underneath so it sits on the ground. Vertex colour: Dark in the cracks, Light on the bulges, Moss on top.
	 */
	inline void Rock(B& M, const FVector& Center, const FVector& Radii, int32 Rings, int32 Segs, TFunctionRef<float(const FVector&)> Noise,
		const FLinearColor& Dark, const FLinearColor& Light, const FLinearColor& Moss, float MossAmount)
	{
		TArray<FVector> P;
		TArray<float> Disp;
		P.SetNum((Rings + 1) * (Segs + 1));
		Disp.SetNum(P.Num());
		auto Idx = [&](int32 r, int32 s) { return r * (Segs + 1) + s; };
		for (int32 r = 0; r <= Rings; ++r)
		{
			for (int32 s = 0; s <= Segs; ++s)
			{
				const float Th = PI * r / Rings, Ph = 2.f * PI * (s % Segs) / Segs;
				FVector D(FMath::Sin(Th) * FMath::Cos(Ph), FMath::Sin(Th) * FMath::Sin(Ph), FMath::Cos(Th));
				const float N = Noise(D);
				// plateaus and ledges: quantise part of the displacement
				const float Ledge = FMath::RoundToFloat(N * 3.f) / 3.f;
				const float Dsp = FMath::Lerp(N, Ledge, 0.45f);
				FVector Q = D * (1.f + Dsp);
				if (Q.Z < -0.45f) Q.Z = -0.45f + (Q.Z + 0.45f) * 0.25f;   // flat base
				P[Idx(r, s)] = Center + Q * Radii;
				Disp[Idx(r, s)] = Dsp;
			}
		}
		TArray<FVector> Nrm;
		Nrm.SetNumZeroed(P.Num());
		for (int32 r = 0; r <= Rings; ++r)
		{
			for (int32 s = 0; s <= Segs; ++s)
			{
				const FVector A = P[Idx(FMath::Min(r + 1, Rings), s)] - P[Idx(FMath::Max(r - 1, 0), s)];
				const FVector Bv = P[Idx(r, (s + 1) % Segs)] - P[Idx(r, (s + Segs - 1) % Segs)];
				FVector N = FVector::CrossProduct(Bv, A).GetSafeNormal();
				const FVector Out = ((P[Idx(r, s)] - Center) / Radii).GetSafeNormal();
				if (N.IsNearlyZero() || r == 0 || r == Rings) N = Out;
				else if (FVector::DotProduct(N, Out) < 0.f) N = -N;
				Nrm[Idx(r, s)] = N;
			}
		}
		auto Col = [&](int32 i)
		{
			const float T = FMath::Clamp(0.5f + Disp[i] * 2.2f, 0.f, 1.f);
			FLinearColor C = FMath::Lerp(Dark, Light, T) * (0.75f + 0.25f * FMath::Clamp(0.5f + 0.5f * Nrm[i].Z, 0.f, 1.f));
			const float MossT = FMath::SmoothStep(0.55f, 0.85f, float(Nrm[i].Z)) * FMath::Clamp(MossAmount + Disp[i] * 2.f, 0.f, 1.f);
			return B::VC(FMath::Lerp(C, Moss, MossT));
		};
		const FVector2f NoUV[3] = { FVector2f::ZeroVector, FVector2f::ZeroVector, FVector2f::ZeroVector };
		for (int32 r = 0; r < Rings; ++r)
		{
			for (int32 s = 0; s < Segs; ++s)
			{
				const int32 I00 = Idx(r, s), I01 = Idx(r, s + 1), I10 = Idx(r + 1, s), I11 = Idx(r + 1, s + 1);
				const FVector Face = Nrm[I00] + Nrm[I01] + Nrm[I10] + Nrm[I11];
				{
					const FVector Pa[3] = { P[I00], P[I01], P[I11] }, Na[3] = { Nrm[I00], Nrm[I01], Nrm[I11] };
					const FLinearColor Ca[3] = { Col(I00), Col(I01), Col(I11) };
					PushTri(M, Pa, Na, Ca, NoUV, Face);
				}
				{
					const FVector Pa[3] = { P[I00], P[I11], P[I10] }, Na[3] = { Nrm[I00], Nrm[I11], Nrm[I10] };
					const FLinearColor Ca[3] = { Col(I00), Col(I11), Col(I10) };
					PushTri(M, Pa, Na, Ca, NoUV, Face);
				}
			}
		}
	}

	/** Smooth UV ellipsoid with a colour per vertex from ColorFn(unit direction). */
	inline void Puff(B& M, const FVector& Center, const FVector& Radii, int32 Rings, int32 Segs, TFunctionRef<FLinearColor(const FVector&)> ColorFn)
	{
		const FVector2f NoUV[3] = { FVector2f::ZeroVector, FVector2f::ZeroVector, FVector2f::ZeroVector };
		auto Dir = [&](int32 r, int32 s)
		{
			const float Th = PI * r / Rings, Ph = 2.f * PI * (s % Segs) / Segs;
			return FVector(FMath::Sin(Th) * FMath::Cos(Ph), FMath::Sin(Th) * FMath::Sin(Ph), FMath::Cos(Th));
		};
		for (int32 r = 0; r < Rings; ++r)
		{
			for (int32 s = 0; s < Segs; ++s)
			{
				const FVector D[4] = { Dir(r, s), Dir(r, s + 1), Dir(r + 1, s + 1), Dir(r + 1, s) };
				FVector P[4], N[4];
				FLinearColor C[4];
				for (int32 i = 0; i < 4; ++i) { P[i] = Center + D[i] * Radii; N[i] = (D[i] / Radii).GetSafeNormal(); C[i] = ColorFn(D[i]); }
				const FVector Face = N[0] + N[1] + N[2] + N[3];
				{ const FVector Pa[3] = { P[0], P[1], P[2] }, Na[3] = { N[0], N[1], N[2] }; const FLinearColor Ca[3] = { C[0], C[1], C[2] }; PushTri(M, Pa, Na, Ca, NoUV, Face); }
				{ const FVector Pa[3] = { P[0], P[2], P[3] }, Na[3] = { N[0], N[2], N[3] }; const FLinearColor Ca[3] = { C[0], C[2], C[3] }; PushTri(M, Pa, Na, Ca, NoUV, Face); }
			}
		}
	}
}
