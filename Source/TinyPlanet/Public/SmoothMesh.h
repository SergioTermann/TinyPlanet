#pragma once

#include "CoreMinimal.h"
#include "LowPolyMeshBuilder.h"

/**
 * Smooth-surface toolkit used to sculpt the character and the boat in code:
 * lofts of superellipse sections (Catmull-Rom between keys), capsules, rounded boxes,
 * tubes along polylines and raw point grids, all with smooth normals.
 */
namespace SmoothMesh
{
using FB = FLowPolyMeshBuilder;

// ------------------------------------------------------------------------------------------
// Smooth surface toolkit
// ------------------------------------------------------------------------------------------

/** One cross-section of a loft: a superellipse around C in the (F, S) plane. */
struct FSKey
{
	FVector C = FVector::ZeroVector;
	float RF = 0.f;   // half size towards +F
	float RB = 0.f;   // half size towards -F
	float RS = 0.f;   // half size along S
	float N = 2.f;    // 2 = ellipse, larger = boxier
	FVector F = FVector(1, 0, 0);
	FVector S = FVector(0, 1, 0);
};

inline FSKey K(float X, float Y, float Z, float RF, float RB, float RS, float N = 2.f)
{
	FSKey k; k.C = FVector(X, Y, Z); k.RF = RF; k.RB = RB; k.RS = RS; k.N = N; return k;
}
inline FSKey KR(float X, float Y, float Z, float R, float N = 2.f) { return K(X, Y, Z, R, R, R, N); }
/** Section of a loft that runs along X (feet): F = up, S = side. */
inline FSKey KF(float X, float Z, float RUp, float RDown, float RS, float N = 2.3f)
{
	FSKey k = K(X, 0.f, Z, RUp, RDown, RS, N); k.F = FVector(0, 0, 1); k.S = FVector(0, 1, 0); return k;
}

template<typename T>
inline T CatRom(const T& P0, const T& P1, const T& P2, const T& P3, float t)
{
	const float t2 = t * t, t3 = t2 * t;
	return 0.5f * ((2.f * P1) + (P2 - P0) * t + (2.f * P0 - 5.f * P1 + 4.f * P2 - P3) * t2 + (3.f * P1 - P0 - 3.f * P2 + P3) * t3);
}

inline FSKey Blend(const FSKey& A0, const FSKey& A, const FSKey& B, const FSKey& B1, float t)
{
	FSKey k;
	k.C = CatRom(A0.C, A.C, B.C, B1.C, t);
	// Radii that start or end at a pole interpolate linearly (no overshoot through zero)
	auto R = [&](float a0, float a, float b, float b1)
	{
		if (a <= 0.f || b <= 0.f) return FMath::Lerp(a, b, t);
		return FMath::Max(0.f, CatRom(a0, a, b, b1, t));
	};
	k.RF = R(A0.RF, A.RF, B.RF, B1.RF);
	k.RB = R(A0.RB, A.RB, B.RB, B1.RB);
	k.RS = R(A0.RS, A.RS, B.RS, B1.RS);
	k.N = FMath::Lerp(A.N, B.N, t);
	k.F = FMath::Lerp(A.F, B.F, t).GetSafeNormal();
	k.S = FMath::Lerp(A.S, B.S, t);
	k.S = (k.S - k.F * FVector::DotProduct(k.S, k.F)).GetSafeNormal();
	return k;
}

inline TArray<FSKey> Sample(const TArray<FSKey>& Keys, int32 Sub)
{
	TArray<FSKey> Out;
	const int32 Num = Keys.Num();
	for (int32 i = 0; i < Num - 1; ++i)
	{
		const FSKey& P0 = Keys[FMath::Max(i - 1, 0)];
		const FSKey& P3 = Keys[FMath::Min(i + 2, Num - 1)];
		for (int32 s = 0; s < Sub; ++s)
		{
			Out.Add(s == 0 ? Keys[i] : Blend(P0, Keys[i], Keys[i + 1], P3, float(s) / Sub));
		}
	}
	Out.Add(Keys.Last());
	return Out;
}

/** Section of a profile at a coordinate along one axis (keys must be monotonic on it). */
inline FSKey ProfileAt(const TArray<FSKey>& Keys, float V, int32 Axis = 2)
{
	const int32 Num = Keys.Num();
	for (int32 i = 0; i < Num - 1; ++i)
	{
		const float A = Keys[i].C[Axis], B = Keys[i + 1].C[Axis];
		if (A != B && (V - A) * (V - B) <= 0.f)
		{
			return Blend(Keys[FMath::Max(i - 1, 0)], Keys[i], Keys[i + 1], Keys[FMath::Min(i + 2, Num - 1)], (V - A) / (B - A));
		}
	}
	return Keys[0];
}

/** X of the front (or back) surface of a vertical section at a given Y. */
inline float SurfX(const FSKey& R, float Y, bool bFront = true)
{
	const float Ratio = FMath::Clamp(FMath::Abs(Y - R.C.Y) / FMath::Max(R.RS, 0.01f), 0.f, 1.f);
	const float S = FMath::Pow(Ratio, R.N * 0.5f);
	const float C = FMath::Sqrt(FMath::Max(0.f, 1.f - S * S));
	const float X = FMath::Pow(C, 2.f / R.N);
	return bFront ? R.C.X + X * R.RF : R.C.X - X * R.RB;
}

inline FVector RingPoint(const FSKey& k, float A)
{
	const float c = FMath::Cos(A), s = FMath::Sin(A);
	const float e = 2.f / k.N;
	const float x = FMath::Sign(c) * FMath::Pow(FMath::Abs(c), e) * (c >= 0.f ? k.RF : k.RB);
	const float y = FMath::Sign(s) * FMath::Pow(FMath::Abs(s), e) * k.RS;
	return k.C + k.F * x + k.S * y;
}

/** Same as Surface, but each quad (u, v) can go to a different builder (material). */
inline void SurfacePick(TFunctionRef<FB&(int32 U, int32 V)> Pick, const TArray<FVector>& G, int32 NU, int32 NV)
{
	auto P = [&](int32 u, int32 v) -> const FVector& { return G[FMath::Clamp(v, 0, NV - 1) * NU + ((u % NU) + NU) % NU]; };

	TArray<FVector> Cen;
	Cen.SetNumZeroed(NV);
	int32 Wide = 0;
	float WideR = -1.f;
	for (int32 v = 0; v < NV; ++v)
	{
		for (int32 u = 0; u < NU; ++u) Cen[v] += P(u, v);
		Cen[v] /= float(NU);
		float R = 0.f;
		for (int32 u = 0; u < NU; ++u) R += FVector::Dist(P(u, v), Cen[v]);
		if (R > WideR) { WideR = R; Wide = v; }
	}

	auto RawN = [&](int32 u, int32 v)
	{
		const FVector Du = P(u + 1, v) - P(u - 1, v);
		const FVector Dv = P(u, v + 1) - P(u, v - 1);
		return FVector::CrossProduct(Du, Dv);
	};
	// Parametrisation decides the sign: check it once on the widest ring
	float Sum = 0.f;
	for (int32 u = 0; u < NU; ++u) Sum += FVector::DotProduct(RawN(u, Wide), P(u, Wide) - Cen[Wide]);
	const float Sgn = Sum >= 0.f ? 1.f : -1.f;

	TArray<FVector> N;
	N.SetNumUninitialized(G.Num());
	for (int32 v = 0; v < NV; ++v)
	{
		for (int32 u = 0; u < NU; ++u)
		{
			FVector n = RawN(u, v);
			if (n.SizeSquared() < 1e-10f)
			{
				// Pole: point away from the neighbouring ring
				// (two rings in, so flat caps whose first ring is coplanar with the pole still get a normal)
				const int32 Vn = v == 0 ? FMath::Min(2, NV - 1) : (v == NV - 1 ? FMath::Max(NV - 3, 0) : v);
				n = P(u, v) - Cen[Vn];
			}
			else
			{
				n *= Sgn;
			}
			N[v * NU + u] = n.GetSafeNormal();
		}
	}

	const FLinearColor W = FLinearColor::White;
	for (int32 v = 0; v < NV - 1; ++v)
	{
		for (int32 u = 0; u < NU; ++u)
		{
			const int32 u1 = (u + 1) % NU;
			const int32 a = v * NU + u, b = v * NU + u1, c = (v + 1) * NU + u1, d = (v + 1) * NU + u;
			FB& B = Pick(u, v);
			B.AddTriN(G[a], G[b], G[c], N[a], N[b], N[c], W);
			B.AddTriN(G[a], G[c], G[d], N[a], N[c], N[d], W);
		}
	}
}

/** Triangulates a grid of points (rows wrap around), with smooth normals facing outwards. */
inline void Surface(FB& B, const TArray<FVector>& G, int32 NU, int32 NV)
{
	SurfacePick([&B](int32, int32) -> FB& { return B; }, G, NU, NV);
}

inline void Loft(FB& B, const TArray<FSKey>& Keys, int32 NU = 24, int32 Sub = 4, const FTransform& Xf = FTransform::Identity)
{
	const TArray<FSKey> Rows = Sample(Keys, Sub);
	TArray<FVector> G;
	G.Reserve(Rows.Num() * NU);
	for (const FSKey& k : Rows)
	{
		for (int32 u = 0; u < NU; ++u) G.Add(Xf.TransformPosition(RingPoint(k, 2.f * PI * u / NU)));
	}
	Surface(B, G, NU, Rows.Num());
}

inline FSKey Scaled(FSKey k, float S) { k.RF *= S; k.RB *= S; k.RS *= S; return k; }

/** A band wrapped around a profile between two heights (cuffs, stripes, belts). */
inline void Band(FB& B, const TArray<FSKey>& Profile, float Z0, float Z1, float Grow, int32 NU = 32)
{
	const FSKey A = ProfileAt(Profile, Z0), E = ProfileAt(Profile, Z1);
	Loft(B, { Scaled(A, 0.94f), Scaled(A, Grow), Scaled(E, Grow), Scaled(E, 0.94f) }, NU, 2);
}

inline void Ellipsoid(FB& B, const FVector& C, const FVector& R, const FRotator& Rot = FRotator::ZeroRotator, int32 NU = 20, int32 NV = 10)
{
	TArray<FSKey> Ks;
	for (int32 i = 0; i <= NV; ++i)
	{
		const float T = PI * i / NV;
		const float s = (i == 0 || i == NV) ? 0.f : FMath::Sin(T);
		Ks.Add(K(0, 0, -R.Z * FMath::Cos(T), R.X * s, R.X * s, R.Y * s));
	}
	Loft(B, Ks, NU, 1, FTransform(Rot, C));
}

inline void Capsule(FB& B, const FVector& A, const FVector& E, float RA, float RE, int32 NU = 12)
{
	const FVector D = (E - A).GetSafeNormal();
	const float L = FVector::Dist(A, E);
	const FVector F = FVector::CrossProduct(D, FMath::Abs(D.Z) < 0.9f ? FVector::UpVector : FVector::ForwardVector).GetSafeNormal();
	const FVector S = FVector::CrossProduct(D, F);
	auto Key = [&](float Along, float R) { FSKey k; k.C = A + D * Along; k.RF = k.RB = k.RS = R; k.F = F; k.S = S; return k; };
	static const float Ang[4] = { 0.f, 35.f, 65.f, 90.f };
	TArray<FSKey> Ks;
	for (int32 i = 0; i < 4; ++i) { const float t = FMath::DegreesToRadians(Ang[i]); Ks.Add(Key(-RA * FMath::Cos(t), i == 0 ? 0.f : RA * FMath::Sin(t))); }
	for (int32 i = 3; i >= 0; --i) { const float t = FMath::DegreesToRadians(Ang[i]); Ks.Add(Key(L + RE * FMath::Cos(t), i == 0 ? 0.f : RE * FMath::Sin(t))); }
	Loft(B, Ks, NU, 2);
}

/** Rounded box (superellipse sides, rounded top and bottom). */
inline void RoundBox(FB& B, const FVector& C, const FVector& H, float R, const FRotator& Rot = FRotator::ZeroRotator, float N = 4.f, int32 NU = 20)
{
	R = FMath::Min(R, FMath::Min3(H.X, H.Y, H.Z) * 0.9f);
	const float ix = H.X - R, iy = H.Y - R;
	const float a = 0.293f * R, b = 0.707f * R;
	const TArray<FSKey> Ks = {
		K(0, 0, -H.Z, 0, 0, 0, N),
		K(0, 0, -H.Z, ix, ix, iy, N),
		K(0, 0, -H.Z + a, ix + b, ix + b, iy + b, N),
		K(0, 0, -H.Z + R, H.X, H.X, H.Y, N),
		K(0, 0, H.Z - R, H.X, H.X, H.Y, N),
		K(0, 0, H.Z - a, ix + b, ix + b, iy + b, N),
		K(0, 0, H.Z, ix, ix, iy, N),
		K(0, 0, H.Z, 0, 0, 0, N),
	};
	Loft(B, Ks, NU, 2, FTransform(Rot, C));
}

/** A strap/strip/tube along a polyline. Outs give the thickness direction at each point. */
inline void Tube(FB& B, const TArray<FVector>& Pts, const TArray<FVector>& Outs, const TArray<float>& HT, const TArray<float>& HW, float N = 2.f, int32 NU = 12)
{
	const int32 Num = Pts.Num();
	TArray<FSKey> Ks;
	for (int32 i = 0; i < Num; ++i)
	{
		const FVector T = (Pts[FMath::Min(i + 1, Num - 1)] - Pts[FMath::Max(i - 1, 0)]).GetSafeNormal();
		FSKey k;
		k.C = Pts[i];
		k.RF = k.RB = HT[i];
		k.RS = HW[i];
		k.N = N;
		k.F = (Outs[i] - T * FVector::DotProduct(Outs[i], T)).GetSafeNormal();
		k.S = FVector::CrossProduct(T, k.F);
		const float M = FMath::Min(HT[i], HW[i]);
		if (i == 0)
		{
			FSKey p = k; p.C -= T * M * 0.75f; p.RF = p.RB = p.RS = 0.f; Ks.Add(p);
			Ks.Add(Scaled([&] { FSKey q = k; q.C -= T * M * 0.4f; return q; }(), 0.8f));
		}
		Ks.Add(k);
		if (i == Num - 1)
		{
			Ks.Add(Scaled([&] { FSKey q = k; q.C += T * M * 0.4f; return q; }(), 0.8f));
			FSKey p = k; p.C += T * M * 0.75f; p.RF = p.RB = p.RS = 0.f; Ks.Add(p);
		}
	}
	Loft(B, Ks, NU, 3);
}

/** A ring tube of radius r around C, radius R, in the plane of A and B (a whole ring, or the arc A0..A1 degrees). */
inline void Torus(FB& M, const FVector& C, const FVector& A, const FVector& B, float R, float r, int32 NMaj = 40, int32 NMin = 8,
	float A0 = 0.f, float A1 = 360.f)
{
	const FVector N = FVector::CrossProduct(A, B).GetSafeNormal();
	TArray<FVector> G;
	const int32 Rows = NMaj + 1;
	for (int32 i = 0; i < Rows; ++i)
	{
		const float a = FMath::DegreesToRadians(FMath::Lerp(A0, A1, float(i) / NMaj));
		const FVector Dir = A * FMath::Cos(a) + B * FMath::Sin(a);
		const FVector Ctr = C + Dir * R;
		for (int32 j = 0; j < NMin; ++j)
		{
			const float b = 2.f * PI * j / NMin;
			G.Add(Ctr + Dir * r * FMath::Cos(b) + N * r * FMath::Sin(b));
		}
	}
	Surface(M, G, NMin, Rows);
}

inline TArray<float> Fill(int32 Num, float V) { TArray<float> A; A.Init(V, Num); return A; }
inline TArray<FVector> FillV(int32 Num, const FVector& V) { TArray<FVector> A; A.Init(V, Num); return A; }

inline float Piecewise(const TArray<FVector2D>& T, float X)
{
	if (X <= T[0].X) return T[0].Y;
	for (int32 i = 0; i < T.Num() - 1; ++i)
	{
		if (X <= T[i + 1].X)
		{
			const float a = (X - T[i].X) / (T[i + 1].X - T[i].X);
			return FMath::Lerp(T[i].Y, T[i + 1].Y, FMath::SmoothStep(0.f, 1.f, a));
		}
	}
	return T.Last().Y;
}
} // namespace SmoothMesh
