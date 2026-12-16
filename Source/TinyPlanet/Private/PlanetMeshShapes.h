#pragma once

// Smooth-shaded shapes for the small props: lathed profiles (bottles, mugs, pots, vases), tubes swept along
// a path (handles, rims, wire), UV spheres and rounded boxes. All feed FLowPolyMeshBuilder::AddTriN.

#include "CoreMinimal.h"
#include "LowPolyMeshBuilder.h"

namespace PlanetShapes
{
	using B = FLowPolyMeshBuilder;

	/**
	 * Surface of revolution around +Z through Base. Profile points are (radius, height), bottom to top.
	 * ColorFn(segment index) colours each band; caps close the ends when the radius there is > 0.
	 */
	inline void Lathe(B& M, const FVector& Base, const TArray<FVector2D>& Profile, int32 Sides, TFunctionRef<FLinearColor(int32)> ColorFn,
		bool bCapBottom = true, bool bCapTop = true, const FQuat& Rot = FQuat::Identity)
	{
		const int32 N = Profile.Num();
		if (N < 2) return;
		auto P = [&](int32 i, int32 s)
		{
			const float a = 2.f * PI * s / Sides;
			return Base + Rot.RotateVector(FVector(FMath::Cos(a) * Profile[i].X, FMath::Sin(a) * Profile[i].X, Profile[i].Y));
		};
		// Smooth normals per ring from the neighbouring profile slopes
		auto Nrm = [&](int32 i, int32 s)
		{
			const FVector2D Prev = Profile[FMath::Max(i - 1, 0)], Next = Profile[FMath::Min(i + 1, N - 1)];
			const FVector2D T = (Next - Prev).GetSafeNormal();
			const FVector2D N2(T.Y, -T.X);   // outward when the profile goes up
			const float a = 2.f * PI * s / Sides;
			return Rot.RotateVector(FVector(FMath::Cos(a) * N2.X, FMath::Sin(a) * N2.X, N2.Y)).GetSafeNormal();
		};
		for (int32 i = 0; i + 1 < N; ++i)
		{
			const FLinearColor C = ColorFn(i);
			// A sharp corner (step in radius at the same height) gets flat normals
			for (int32 s = 0; s < Sides; ++s)
			{
				const FVector A = P(i, s), Bv = P(i, s + 1), Cv = P(i + 1, s + 1), D = P(i + 1, s);
				FVector NA = Nrm(i, s), NB = Nrm(i, s + 1), NC = Nrm(i + 1, s + 1), ND = Nrm(i + 1, s);
				if (FMath::Abs(Profile[i + 1].Y - Profile[i].Y) < 0.01f)
				{
					const FVector F = Rot.RotateVector(FVector(0.f, 0.f, Profile[i + 1].X < Profile[i].X ? 1.f : -1.f));
					NA = NB = NC = ND = F;
				}
				M.AddTriN(A, Bv, Cv, NA, NB, NC, C);
				M.AddTriN(A, Cv, D, NA, NC, ND, C);
			}
		}
		const FVector Up = Rot.RotateVector(FVector::UpVector);
		if (bCapBottom && Profile[0].X > 0.f)
		{
			const FVector Ctr = Base + Up * Profile[0].Y;
			for (int32 s = 0; s < Sides; ++s) M.AddTriN(Ctr, P(0, s + 1), P(0, s), -Up, -Up, -Up, ColorFn(0));
		}
		if (bCapTop && Profile[N - 1].X > 0.f)
		{
			const FVector Ctr = Base + Up * Profile[N - 1].Y;
			for (int32 s = 0; s < Sides; ++s) M.AddTriN(Ctr, P(N - 1, s), P(N - 1, s + 1), Up, Up, Up, ColorFn(N - 2));
		}
	}

	inline void Lathe(B& M, const FVector& Base, const TArray<FVector2D>& Profile, int32 Sides, const FLinearColor& Col,
		bool bCapBottom = true, bool bCapTop = true, const FQuat& Rot = FQuat::Identity)
	{
		Lathe(M, Base, Profile, Sides, [&](int32) { return Col; }, bCapBottom, bCapTop, Rot);
	}

	/** Round tube of Radius swept along a polyline (handles, wire, rims). bClosed joins the ends into a loop. */
	inline void Tube(B& M, const TArray<FVector>& Path, float Radius, int32 Sides, const FLinearColor& Col, bool bClosed = false)
	{
		const int32 N = Path.Num();
		if (N < 2) return;
		TArray<FVector> Tan;
		Tan.SetNum(N);
		for (int32 i = 0; i < N; ++i)
		{
			const FVector Prev = bClosed ? Path[(i + N - 1) % N] : Path[FMath::Max(i - 1, 0)];
			const FVector Next = bClosed ? Path[(i + 1) % N] : Path[FMath::Min(i + 1, N - 1)];
			Tan[i] = (Next - Prev).GetSafeNormal();
		}
		// Parallel-transported frame so the tube doesn't twist
		FVector Ref = FMath::Abs(Tan[0].Z) < 0.9f ? FVector::UpVector : FVector::ForwardVector;
		TArray<FVector> U, V;
		U.SetNum(N); V.SetNum(N);
		U[0] = FVector::CrossProduct(Tan[0], Ref).GetSafeNormal();
		V[0] = FVector::CrossProduct(Tan[0], U[0]);
		for (int32 i = 1; i < N; ++i)
		{
			U[i] = FVector::VectorPlaneProject(U[i - 1], Tan[i]).GetSafeNormal();
			if (U[i].IsNearlyZero()) U[i] = U[i - 1];
			V[i] = FVector::CrossProduct(Tan[i], U[i]);
		}
		auto Ring = [&](int32 i, int32 s, FVector& OutP, FVector& OutN)
		{
			const float a = 2.f * PI * s / Sides;
			OutN = U[i] * FMath::Cos(a) + V[i] * FMath::Sin(a);
			OutP = Path[i] + OutN * Radius;
		};
		const int32 Segs = bClosed ? N : N - 1;
		for (int32 i = 0; i < Segs; ++i)
		{
			const int32 j = (i + 1) % N;
			for (int32 s = 0; s < Sides; ++s)
			{
				FVector A, NA, Bv, NB, C, NC, D, ND;
				Ring(i, s, A, NA); Ring(i, s + 1, Bv, NB); Ring(j, s + 1, C, NC); Ring(j, s, D, ND);
				M.AddTriN(A, Bv, C, NA, NB, NC, Col);
				M.AddTriN(A, C, D, NA, NC, ND, Col);
			}
		}
		if (!bClosed)
		{
			for (const int32 i : { 0, N - 1 })
			{
				const FVector F = i == 0 ? -Tan[0] : Tan[N - 1];
				for (int32 s = 0; s < Sides; ++s)
				{
					FVector A, NA, Bv, NB;
					Ring(i, s, A, NA); Ring(i, s + 1, Bv, NB);
					M.AddTriN(Path[i], A, Bv, F, F, F, Col);
				}
			}
		}
	}

	/** Points on an arc (for tube paths): centre, radius, plane axes, start/end angle in degrees. */
	inline TArray<FVector> Arc(const FVector& C, float R, const FVector& AxisX, const FVector& AxisY, float A0, float A1, int32 Steps)
	{
		TArray<FVector> P;
		for (int32 i = 0; i <= Steps; ++i)
		{
			const float a = FMath::DegreesToRadians(FMath::Lerp(A0, A1, float(i) / Steps));
			P.Add(C + AxisX * (FMath::Cos(a) * R) + AxisY * (FMath::Sin(a) * R));
		}
		return P;
	}

	/** Smooth UV ellipsoid; ColorFn gets the unit direction of each face centre. */
	inline void Sphere(B& M, const FVector& C, const FVector& R, int32 Rings, int32 Segs, TFunctionRef<FLinearColor(const FVector&)> ColorFn)
	{
		auto Dir = [&](int32 r, int32 s)
		{
			const float th = PI * r / Rings, ph = 2.f * PI * s / Segs;
			return FVector(FMath::Sin(th) * FMath::Cos(ph), FMath::Sin(th) * FMath::Sin(ph), FMath::Cos(th));
		};
		auto Pt = [&](const FVector& D) { return C + D * R; };
		auto Nm = [&](const FVector& D) { return FVector(D.X / R.X, D.Y / R.Y, D.Z / R.Z).GetSafeNormal(); };
		for (int32 r = 0; r < Rings; ++r)
		{
			for (int32 s = 0; s < Segs; ++s)
			{
				const FVector A = Dir(r, s), Bv = Dir(r, s + 1), Cv = Dir(r + 1, s + 1), D = Dir(r + 1, s);
				const FLinearColor Col = ColorFn((A + Bv + Cv + D).GetSafeNormal());
				if (r > 0) M.AddTriN(Pt(A), Pt(Bv), Pt(Cv), Nm(A), Nm(Bv), Nm(Cv), Col);
				if (r < Rings - 1) M.AddTriN(Pt(A), Pt(Cv), Pt(D), Nm(A), Nm(Cv), Nm(D), Col);
			}
		}
	}

	inline void Sphere(B& M, const FVector& C, const FVector& R, int32 Rings, int32 Segs, const FLinearColor& Col)
	{
		Sphere(M, C, R, Rings, Segs, [&](const FVector&) { return Col; });
	}

	/** Spherical triangle (corners are directions from C), subdivided so it follows the sphere. */
	inline void SphereTri(B& M, const FVector& C, float R, const FVector& A, const FVector& Bv, const FVector& Cv, int32 N, const FLinearColor& Col)
	{
		auto P = [&](int32 i, int32 j) { return (A + (Bv - A) * (float(i) / N) + (Cv - A) * (float(j) / N)).GetSafeNormal(); };
		for (int32 i = 0; i < N; ++i)
		{
			for (int32 j = 0; i + j < N; ++j)
			{
				const FVector a = P(i, j), b = P(i + 1, j), c = P(i, j + 1);
				M.AddTriN(C + a * R, C + b * R, C + c * R, a, b, c, Col);
				if (i + j < N - 1)
				{
					const FVector d = P(i + 1, j + 1);
					M.AddTriN(C + b * R, C + d * R, C + c * R, b, d, c, Col);
				}
			}
		}
	}

	/**
	 * Football: 12 pentagon and 20 hexagon panels (a truncated icosahedron blown up to a sphere), each slightly
	 * inset over a darker base so the stitched seams show between them.
	 */
	inline void Football(B& M, const FVector& C, float R, const FLinearColor& White, const FLinearColor& Black, const FLinearColor& Seam)
	{
		const float Phi = (1.f + FMath::Sqrt(5.f)) * 0.5f;
		TArray<FVector> V;
		for (int32 a = -1; a <= 1; a += 2) for (int32 b = -1; b <= 1; b += 2)
		{
			V.Add(FVector(0.f, a, b * Phi).GetSafeNormal());
			V.Add(FVector(a, b * Phi, 0.f).GetSafeNormal());
			V.Add(FVector(b * Phi, 0.f, a).GetSafeNormal());
		}
		auto Adj = [&](int32 i, int32 j) { return i != j && FVector::DotProduct(V[i], V[j]) > 0.4f; };
		auto Panel = [&](TArray<FVector> Pts, const FLinearColor& Col)
		{
			FVector N = FVector::ZeroVector;
			for (FVector& P : Pts) { P = P.GetSafeNormal(); N += P; }
			N = N.GetSafeNormal();
			const FVector X = (Pts[0] - N * FVector::DotProduct(Pts[0], N)).GetSafeNormal(), Y = FVector::CrossProduct(N, X);
			Pts.Sort([&](const FVector& L, const FVector& Rr)
			{
				return FMath::Atan2(FVector::DotProduct(L, Y), FVector::DotProduct(L, X)) < FMath::Atan2(FVector::DotProduct(Rr, Y), FVector::DotProduct(Rr, X));
			});
			for (int32 k = 0; k < Pts.Num(); ++k)
			{
				const FVector Q0 = FMath::Lerp(N, Pts[k], 0.94f), Q1 = FMath::Lerp(N, Pts[(k + 1) % Pts.Num()], 0.94f);
				SphereTri(M, C, R, N, Q0, Q1, 4, Col);
			}
		};
		Sphere(M, C, FVector(R * 0.985f), 16, 28, Seam);
		for (int32 i = 0; i < V.Num(); ++i)
		{
			TArray<FVector> Pts;
			for (int32 j = 0; j < V.Num(); ++j) if (Adj(i, j)) Pts.Add(FMath::Lerp(V[i], V[j], 1.f / 3.f));
			Panel(Pts, Black);
			for (int32 j = i + 1; j < V.Num(); ++j) for (int32 k = j + 1; k < V.Num(); ++k)
			{
				if (!Adj(i, j) || !Adj(j, k) || !Adj(i, k)) continue;
				Panel({ FMath::Lerp(V[i], V[j], 1.f / 3.f), FMath::Lerp(V[i], V[j], 2.f / 3.f), FMath::Lerp(V[j], V[k], 1.f / 3.f),
					FMath::Lerp(V[j], V[k], 2.f / 3.f), FMath::Lerp(V[k], V[i], 1.f / 3.f), FMath::Lerp(V[k], V[i], 2.f / 3.f) }, White);
			}
		}
	}

	/** Box with chamfered edges (three overlapping boxes); Lo/Hi are the outer corners. */
	template <typename TKit>
	inline void RBox(TKit& K, B& M, const FVector& Lo, const FVector& Hi, float Bevel, const FLinearColor& Col)
	{
		const FVector b(Bevel);
		K.Box(M, Lo + FVector(Bevel, Bevel, 0.f), Hi - FVector(Bevel, Bevel, 0.f), Col);
		K.Box(M, Lo + FVector(0.f, Bevel, Bevel), Hi - FVector(0.f, Bevel, Bevel), Col);
		K.Box(M, Lo + FVector(Bevel, 0.f, Bevel), Hi - FVector(Bevel, 0.f, Bevel), Col);
	}

	/** Flat polygon plate (rounded rectangle when Corner > 0) of thickness T, lying on Z = Z0. */
	inline void RoundSlab(B& M, const FVector2D& Half, float Corner, float Z0, float T, int32 CornerSteps, const FLinearColor& Col, const FVector& Off = FVector::ZeroVector, const FQuat& Rot = FQuat::Identity)
	{
		TArray<FVector2D> Outline, Normals;
		const FVector2D Ctrs[4] = { FVector2D(Half.X - Corner, Half.Y - Corner), FVector2D(-Half.X + Corner, Half.Y - Corner), FVector2D(-Half.X + Corner, -Half.Y + Corner), FVector2D(Half.X - Corner, -Half.Y + Corner) };
		for (int32 c = 0; c < 4; ++c)
		{
			for (int32 k = 0; k <= CornerSteps; ++k)
			{
				const float a = FMath::DegreesToRadians(c * 90.f + 90.f * k / FMath::Max(CornerSteps, 1));
				Outline.Add(Ctrs[c] + FVector2D(FMath::Cos(a), FMath::Sin(a)) * Corner);
				Normals.Add(FVector2D(FMath::Cos(a), FMath::Sin(a)));
			}
		}
		const int32 N = Outline.Num();
		auto W = [&](const FVector2D& P, float Z) { return Off + Rot.RotateVector(FVector(P.X, P.Y, Z)); };
		const FVector Up = Rot.RotateVector(FVector::UpVector);
		const FVector Mid0 = W(FVector2D::ZeroVector, Z0), Mid1 = W(FVector2D::ZeroVector, Z0 + T);
		for (int32 i = 0; i < N; ++i)
		{
			const FVector2D A = Outline[i], Bv = Outline[(i + 1) % N];
			M.AddTriN(Mid1, W(A, Z0 + T), W(Bv, Z0 + T), Up, Up, Up, Col);
			M.AddTriN(Mid0, W(Bv, Z0), W(A, Z0), -Up, -Up, -Up, Col);
			const FVector UseA = Rot.RotateVector(FVector(Normals[i].X, Normals[i].Y, 0.f));
			const FVector UseB = Rot.RotateVector(FVector(Normals[(i + 1) % N].X, Normals[(i + 1) % N].Y, 0.f));
			M.AddTriN(W(A, Z0), W(Bv, Z0), W(Bv, Z0 + T), UseA, UseB, UseB, Col);
			M.AddTriN(W(A, Z0), W(Bv, Z0 + T), W(A, Z0 + T), UseA, UseB, UseA, Col);
		}
	}

	/**
	 * Soft box for upholstery (cushions, mattresses, pillows, padded arms): every edge rounded by R with smooth
	 * normals. Bulge puffs the middle of the top and bottom faces out (cm), the way a filled cushion does.
	 * Centre C, half size Half in the box's own frame, turned by Rot. ColorFn gets the box-local outward normal.
	 */
	inline void SoftBox(B& M, const FVector& C, const FVector& Half, float R, TFunctionRef<FLinearColor(const FVector&)> ColorFn,
		const FQuat& Rot = FQuat::Identity, float Bulge = 0.f, int32 Seg = 3, int32 Mid = 4)
	{
		R = FMath::Clamp(R, 0.05f, FMath::Min3(Half.X, Half.Y, Half.Z));
		const FVector In = Half - FVector(R);
		// A point Q on the plain box -> the point on the soft surface (and its normal)
		auto Surf = [&](const FVector& Q, FVector& OutN)
		{
			const FVector I(FMath::Clamp(Q.X, -In.X, In.X), FMath::Clamp(Q.Y, -In.Y, In.Y), FMath::Clamp(Q.Z, -In.Z, In.Z));
			const FVector D = (Q - I).GetSafeNormal();
			FVector P = I + D * R;
			OutN = D;
			if (Bulge != 0.f)
			{
				const float U = Q.X / Half.X, V = Q.Y / Half.Y;
				const float Fu = FMath::Max(0.f, 1.f - U * U), Fv = FMath::Max(0.f, 1.f - V * V);
				const float Sz = FMath::Abs(D.Z);
				P.Z += FMath::Sign(Q.Z) * Bulge * Fu * Fv * Sz;
				// Tilt the normal with the slope of the puff
				const float Gx = -2.f * U / Half.X * Fv * Bulge * Sz, Gy = -2.f * V / Half.Y * Fu * Bulge * Sz;
				OutN = (D - FMath::Sign(Q.Z) * FVector(Gx, Gy, 0.f) * Sz).GetSafeNormal();
			}
			return P;
		};
		// Samples along one axis, packed into the rounded edges so they curve smoothly
		auto Axis = [&](float H, float I)
		{
			TArray<float> S;
			for (int32 k = Seg; k >= 1; --k) S.Add(-(I + R * FMath::Tan(FMath::DegreesToRadians(45.f * k / Seg))));
			S.Add(-I);
			if (I > 0.01f) { for (int32 k = 1; k < Mid; ++k) S.Add(-I + 2.f * I * k / Mid); S.Add(I); }
			for (int32 k = 1; k <= Seg; ++k) S.Add(I + R * FMath::Tan(FMath::DegreesToRadians(45.f * k / Seg)));
			return S;
		};
		const TArray<float> Ax[3] = { Axis(Half.X, In.X), Axis(Half.Y, In.Y), Axis(Half.Z, In.Z) };
		for (int32 a = 0; a < 3; ++a)
		{
			const int32 b = (a + 1) % 3, c = (a + 2) % 3;
			for (const float s : { -1.f, 1.f })
			{
				const TArray<float>& Sb = Ax[b];
				const TArray<float>& Sc = Ax[c];
				auto At = [&](int32 i, int32 j, FVector& N)
				{
					FVector Q;
					Q[a] = s * Half[a]; Q[b] = Sb[i]; Q[c] = Sc[j];
					return Surf(Q, N);
				};
				for (int32 i = 0; i + 1 < Sb.Num(); ++i)
				{
					for (int32 j = 0; j + 1 < Sc.Num(); ++j)
					{
						FVector N0, N1, N2, N3;
						const FVector P0 = At(i, j, N0), P1 = At(i + 1, j, N1), P2 = At(i + 1, j + 1, N2), P3 = At(i, j + 1, N3);
						const FLinearColor Col = ColorFn(((N0 + N2) * 0.5f).GetSafeNormal());
						const FVector W0 = C + Rot.RotateVector(P0), W1 = C + Rot.RotateVector(P1), W2 = C + Rot.RotateVector(P2), W3 = C + Rot.RotateVector(P3);
						const FVector R0 = Rot.RotateVector(N0), R1 = Rot.RotateVector(N1), R2 = Rot.RotateVector(N2), R3 = Rot.RotateVector(N3);
						M.AddTriN(W0, W1, W2, R0, R1, R2, Col);
						M.AddTriN(W0, W2, W3, R0, R2, R3, Col);
					}
				}
			}
		}
	}

	inline void SoftBox(B& M, const FVector& C, const FVector& Half, float R, const FLinearColor& Col,
		const FQuat& Rot = FQuat::Identity, float Bulge = 0.f, int32 Seg = 3, int32 Mid = 4)
	{
		SoftBox(M, C, Half, R, [&](const FVector&) { return Col; }, Rot, Bulge, Seg, Mid);
	}

	/**
	 * A tube whose radius changes along the path (fruit, handles, horns). Radii has one entry per path point;
	 * Ridges > 0 gives the cross-section that many soft ridges of relative height RidgeAmp (a banana has five).
	 * ColorFn(segment index) colours each stretch. Ends are closed when their radius is > 0.
	 */
	inline void TaperTube(B& M, const TArray<FVector>& Path, const TArray<float>& Radii, int32 Sides, TFunctionRef<FLinearColor(int32)> ColorFn,
		int32 Ridges = 0, float RidgeAmp = 0.f)
	{
		const int32 N = Path.Num();
		if (N < 2 || Radii.Num() != N) return;
		TArray<FVector> Tan, U, V;
		Tan.SetNum(N); U.SetNum(N); V.SetNum(N);
		for (int32 i = 0; i < N; ++i) Tan[i] = (Path[FMath::Min(i + 1, N - 1)] - Path[FMath::Max(i - 1, 0)]).GetSafeNormal();
		const FVector Ref = FMath::Abs(Tan[0].Z) < 0.9f ? FVector::UpVector : FVector::ForwardVector;
		U[0] = FVector::CrossProduct(Tan[0], Ref).GetSafeNormal();
		V[0] = FVector::CrossProduct(Tan[0], U[0]);
		for (int32 i = 1; i < N; ++i)
		{
			U[i] = FVector::VectorPlaneProject(U[i - 1], Tan[i]).GetSafeNormal();
			if (U[i].IsNearlyZero()) U[i] = U[i - 1];
			V[i] = FVector::CrossProduct(Tan[i], U[i]);
		}
		auto Ring = [&](int32 i, int32 s, FVector& OutP, FVector& OutN)
		{
			const float a = 2.f * PI * s / Sides;
			const FVector D = U[i] * FMath::Cos(a) + V[i] * FMath::Sin(a);
			const float Rr = Radii[i] * (1.f + RidgeAmp * FMath::Cos(a * Ridges));
			OutP = Path[i] + D * Rr;
			// Slope of the taper tilts the normal towards the thinner end
			const float dR = (Radii[FMath::Min(i + 1, N - 1)] - Radii[FMath::Max(i - 1, 0)]) / FMath::Max(1e-3f, float(FVector::Dist(Path[FMath::Min(i + 1, N - 1)], Path[FMath::Max(i - 1, 0)])));
			OutN = (D - Tan[i] * dR).GetSafeNormal();
		};
		for (int32 i = 0; i + 1 < N; ++i)
		{
			const FLinearColor Col = ColorFn(i);
			for (int32 s = 0; s < Sides; ++s)
			{
				FVector A, NA, Bv, NB, C, NC, D, ND;
				Ring(i, s, A, NA); Ring(i, s + 1, Bv, NB); Ring(i + 1, s + 1, C, NC); Ring(i + 1, s, D, ND);
				M.AddTriN(A, Bv, C, NA, NB, NC, Col);
				M.AddTriN(A, C, D, NA, NC, ND, Col);
			}
		}
		for (const int32 i : { 0, N - 1 })
		{
			if (Radii[i] <= 0.f) continue;
			const FVector F = i == 0 ? -Tan[0] : Tan[N - 1];
			const FLinearColor Col = ColorFn(i == 0 ? 0 : N - 2);
			for (int32 s = 0; s < Sides; ++s)
			{
				FVector A, NA, Bv, NB;
				Ring(i, s, A, NA); Ring(i, s + 1, Bv, NB);
				M.AddTriN(Path[i], A, Bv, F, F, F, Col);
			}
		}
	}

	/**
	 * A flat shape cut from a closed 2D outline (star-shaped about its first point's centroid), extruded from Z0
	 * to Z1 along +Z with smooth side normals. Used for the guitar body and similar cut-out shapes.
	 */
	inline void Extrude(B& M, const TArray<FVector2D>& Outline, float Z0, float Z1, const FLinearColor& TopCol, const FLinearColor& SideCol,
		const FLinearColor& BottomCol, const FVector& Off = FVector::ZeroVector)
	{
		const int32 N = Outline.Num();
		if (N < 3) return;
		FVector2D Ctr = FVector2D::ZeroVector;
		for (const FVector2D& P : Outline) Ctr += P;
		Ctr /= N;
		auto W = [&](const FVector2D& P, float Z) { return Off + FVector(P.X, P.Y, Z); };
		auto SideN = [&](int32 i)
		{
			const FVector2D T = (Outline[(i + 1) % N] - Outline[(i + N - 1) % N]).GetSafeNormal();
			FVector2D Nn(T.Y, -T.X);
			if (FVector2D::DotProduct(Nn, Outline[i] - Ctr) < 0.f) Nn = -Nn;
			return FVector(Nn.X, Nn.Y, 0.f);
		};
		for (int32 i = 0; i < N; ++i)
		{
			const int32 j = (i + 1) % N;
			M.AddTriN(W(Ctr, Z1), W(Outline[i], Z1), W(Outline[j], Z1), FVector::UpVector, FVector::UpVector, FVector::UpVector, TopCol);
			M.AddTriN(W(Ctr, Z0), W(Outline[j], Z0), W(Outline[i], Z0), -FVector::UpVector, -FVector::UpVector, -FVector::UpVector, BottomCol);
			const FVector Ni = SideN(i), Nj = SideN(j);
			M.AddTriN(W(Outline[i], Z0), W(Outline[j], Z0), W(Outline[j], Z1), Ni, Nj, Nj, SideCol);
			M.AddTriN(W(Outline[i], Z0), W(Outline[j], Z1), W(Outline[i], Z1), Ni, Nj, Ni, SideCol);
		}
	}

	/** Copies every triangle of Src into Dst, moved by Xf (no scale): build a piece once in its own frame, place it anywhere. */
	inline void AppendXf(B& Dst, const B& Src, const FTransform& Xf)
	{
		for (const B::FTri& T : Src.Tris)
		{
			B::FTri O = T;
			for (int32 k = 0; k < 3; ++k)
			{
				O.P[k] = FVector3f(Xf.TransformPosition(FVector(T.P[k])));
				O.N[k] = FVector3f(Xf.TransformVectorNoScale(FVector(T.N[k])));
			}
			Dst.Tris.Add(O);
		}
	}

	/** SoftBox given by its corners (axis-aligned). */
	inline void SoftBoxLH(B& M, const FVector& Lo, const FVector& Hi, float R, const FLinearColor& Col, float Bulge = 0.f)
	{
		SoftBox(M, (Lo + Hi) * 0.5f, (Hi - Lo) * 0.5f, R, Col, FQuat::Identity, Bulge);
	}
}
