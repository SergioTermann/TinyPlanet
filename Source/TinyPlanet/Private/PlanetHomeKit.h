#pragma once

// Shared building kit and villa dimensions (house-local frame: X = front, Y = right, Z = up, origin on
// the ground at the centre of the ground floor). Used by PlanetHome.cpp and PlanetHomeProps.cpp.

#include "CoreMinimal.h"
#include "LowPolyMeshBuilder.h"
#include "PlanetFlora.h"

namespace PlanetHomeDetail
{
	using B = FLowPolyMeshBuilder;

	// Local frame: X = towards the front (and the spawn point), Y = right, Z = up; origin on the ground
	// at the centre of the ground floor.
	constexpr float GX = 400.f;               // half depth (front facade at +GX)
	constexpr float GY = 750.f;               // half length of the ground floor
	constexpr float UY1 = 250.f;              // upper floor spans Y [-GY, UY1]; the terrace is beyond
	constexpr float WT = 25.f;                // wall thickness
	constexpr float FT = 40.f;                // ground floor top
	constexpr float SlabZ = 360.f;            // underside of the slab between the floors
	constexpr float F2 = 380.f;               // upper floor top / terrace
	constexpr float RoofZ = 680.f;            // underside of the roof slab
	constexpr float IX = GX - WT, IY = GY - WT;
	// Staircase along the back wall, climbing towards +Y
	constexpr float StX0 = -IX, StX1 = -IX + 112.f, StY0 = -560.f;
	constexpr int32 StSteps = 17;
	constexpr float StRise = (F2 - FT) / StSteps, StRun = 28.f;
	constexpr float StY1 = StY0 + StSteps * StRun;   // -84
	// Pool deck (front-right) and pool, aligned to the 70 cm deck tile grid
	constexpr float DX0 = GX, DX1 = 1100.f, DY0 = 60.f, DY1 = 900.f;
	constexpr float PX0 = 540.f, PX1 = 960.f, PY0 = 200.f, PY1 = 690.f;
	constexpr float PoolFloor = -110.f, WaterZ = FT - 12.f;
	// Entrance
	constexpr float DoorY0 = -350.f, DoorY1 = -190.f, EntryY = -270.f;
	constexpr float PathStartX = GX + 260.f;
	// Garage (detached, left of the house) has its own frame centred on the front of the garage,
	// tilted to follow the planet's curvature. In that frame: garage X [-700, 0], driveway X [0, 700].
	constexpr float GarX = GX, GarY = -1115.f, GarHalfW = 215.f, GarDepth = 700.f, GarWallTop = 290.f;

	/** Sorts triangles into two builders by a predicate on the triangle (centroid, face normal). */
	static void SplitTris(const FLowPolyMeshBuilder& Src, FLowPolyMeshBuilder& Yes, FLowPolyMeshBuilder& No,
		TFunctionRef<bool(const FVector& Centroid, const FVector& Normal)> Pred)
	{
		for (const FLowPolyMeshBuilder::FTri& T : Src.Tris)
		{
			const FVector C = FVector(T.P[0] + T.P[1] + T.P[2]) / 3.f;
			const FVector N = FVector(T.N[0] + T.N[1] + T.N[2]).GetSafeNormal();
			(Pred(C, N) ? Yes : No).Tris.Add(T);
		}
	}

	/** Inside the villa's rooms (house-local). The upper floor stops at the terrace wall. */
	static bool InVilla(const FVector& C)
	{
		if (C.X < -IX - 1.f || C.X > IX + 1.f || C.Y < -IY - 1.f || C.Y > IY + 1.f) return false;
		if (C.Z < FT - 1.f || C.Z > RoofZ + 1.f) return false;
		return !(C.Z > SlabZ + 1.f && C.Y > UY1 - WT + 1.f);
	}

	/** Inside the garage (garage-local frame). */
	static bool InGarage(const FVector& C)
	{
		return C.X > -GarDepth + WT - 1.f && C.X < -WT + 1.f && FMath::Abs(C.Y) < GarHalfW - WT + 1.f && C.Z > 11.f && C.Z < GarWallTop + 1.f;
	}

	static void TangentBasis(const FVector& D, FVector& T1, FVector& T2)
	{
		const FVector Ref = FMath::Abs(D.Z) < 0.99f ? FVector::UpVector : FVector::ForwardVector;
		T1 = FVector::CrossProduct(D, Ref).GetSafeNormal();
		T2 = FVector::CrossProduct(D, T1);
	}

	static FVector OffsetDir(const FVector& D, float Ang, float Dist)
	{
		FVector T1, T2;
		TangentBasis(D, T1, T2);
		return (D + (T1 * FMath::Cos(Ang) + T2 * FMath::Sin(Ang)) * Dist).GetSafeNormal();
	}

	struct FOpening { float S0, S1, Z0, Z1; bool bOpen = false; };

	// Point on a wall: S runs along the wall, F across it.
	static FVector W(bool bAlongY, float S, float F, float Z) { return bAlongY ? FVector(F, S, Z) : FVector(S, F, Z); }

	struct FKit
	{
		B Body, Glass, Glow, Water;
		B Green;   // garden plants: section 0 bark (vertex colour), section 1 leaf cards
		TArray<FTransform> Coll;
		FRandomStream Rng{ 4242 };

		FLinearColor Plaster  = B::VC(242, 240, 234);
		FLinearColor Ceiling  = B::VC(244, 236, 222);
		FLinearColor Frosted  = B::VC(178, 204, 212);   // balustrade glass (does not glow at night)
		FLinearColor Clad     = B::VC(178, 122, 76);
		FLinearColor CladDk   = B::VC(150, 100, 60);
		FLinearColor Frame    = B::VC(54, 58, 62);
		FLinearColor Oak      = B::VC(200, 156, 108);
		FLinearColor OakAlt   = B::VC(184, 140, 94);
		FLinearColor Walnut   = B::VC(112, 76, 50);
		FLinearColor Stone    = B::VC(130, 128, 124);
		FLinearColor Tile     = B::VC(214, 208, 196);
		FLinearColor TileAlt  = B::VC(200, 194, 182);
		FLinearColor PoolBlue = B::VC(120, 196, 220);
		FLinearColor White    = B::VC(244, 244, 240);
		FLinearColor Fabric   = B::VC(128, 134, 142);
		FLinearColor Leaf     = B::VC(70, 140, 58);
		FLinearColor LeafDk   = B::VC(48, 110, 48);
		FLinearColor Black    = B::VC(26, 26, 28);
		FLinearColor Steel    = B::VC(190, 194, 198);
		FLinearColor Plain    = FLinearColor::White;   // for glass/glow/water (colour comes from the material)

		void Hexa(B& M, const FVector (&C)[8], const FLinearColor& Col)
		{
			FVector Mid = FVector::ZeroVector;
			for (const FVector& P : C) Mid += P;
			Mid /= 8.f;
			static const int32 F[6][4] = { {0,1,2,3}, {4,5,6,7}, {0,1,5,4}, {1,2,6,5}, {2,3,7,6}, {3,0,4,7} };
			for (const auto& Q : F)
			{
				M.AddTri(C[Q[0]], C[Q[1]], C[Q[2]], Col, Mid);
				M.AddTri(C[Q[0]], C[Q[2]], C[Q[3]], Col, Mid);
			}
		}

		void OBox(B& M, const FVector& Center, const FVector& Half, const FQuat& Q, const FLinearColor& Col, bool bCollide = false)
		{
			static const float SX[4] = { -1.f, 1.f, 1.f, -1.f };
			static const float SY[4] = { -1.f, -1.f, 1.f, 1.f };
			FVector C[8];
			for (int32 i = 0; i < 4; ++i)
			{
				C[i]     = Center + Q.RotateVector(FVector(SX[i] * Half.X, SY[i] * Half.Y, -Half.Z));
				C[i + 4] = Center + Q.RotateVector(FVector(SX[i] * Half.X, SY[i] * Half.Y,  Half.Z));
			}
			Hexa(M, C, Col);
			if (bCollide) Coll.Add(FTransform(Q, Center, Half / 50.f));
		}

		void Box(B& M, const FVector& A, const FVector& Bv, const FLinearColor& Col, bool bCollide = false)
		{
			const FVector Lo = A.ComponentMin(Bv), Hi = A.ComponentMax(Bv);
			if ((Hi - Lo).GetMin() < 0.05f) return;
			OBox(M, (Lo + Hi) * 0.5f, (Hi - Lo) * 0.5f, FQuat::Identity, Col, bCollide);
		}

		void CollOnly(const FVector& A, const FVector& Bv)
		{
			const FVector Lo = A.ComponentMin(Bv), Hi = A.ComponentMax(Bv);
			Coll.Add(FTransform(FQuat::Identity, (Lo + Hi) * 0.5f, (Hi - Lo) / 100.f));
		}

		void Blob(B& M, const FVector& C, const FVector& R, const FLinearColor& Col, int32 Subdiv = 1, float Jitter = 0.2f)
		{
			M.AddBlob(C, R, Subdiv, Jitter, Rng, [&](const FVector& N) { return Col * (0.9f + 0.1f * N.Z); });
		}

		/** A wall with rectangular openings. OuterF = outer face coordinate, Out = +1/-1 (outward). */
		void Wall(bool bAlongY, float OuterF, float Out, float S0, float S1, float Z0, float Z1, TArray<FOpening> Ops, const FLinearColor& Col)
		{
			const float F0 = Out > 0.f ? OuterF - WT : OuterF;
			const float F1 = F0 + WT;
			Ops.Sort([](const FOpening& L, const FOpening& R) { return L.S0 < R.S0; });
			auto Piece = [&](float a, float b, float z0, float z1)
			{
				if (b - a > 0.5f && z1 - z0 > 0.5f) Box(Body, W(bAlongY, a, F0, z0), W(bAlongY, b, F1, z1), Col, true);
			};
			float Cur = S0;
			for (const FOpening& O : Ops)
			{
				Piece(Cur, O.S0, Z0, Z1);
				Piece(O.S0, O.S1, Z0, O.Z0);
				Piece(O.S0, O.S1, O.Z1, Z1);
				Cur = O.S1;
			}
			Piece(Cur, S1, Z0, Z1);
		}

		/** Slim dark aluminium frame, mullions and glass for an opening (no glass if bOpen). */
		void Window(bool b, float OuterF, float Out, const FOpening& O, float MullionStep = 130.f)
		{
			const float F0 = Out > 0.f ? OuterF - WT : OuterF;
			const float F1 = F0 + WT;
			const float Fm = (F0 + F1) * 0.5f;
			const bool bDoor = O.Z0 < FT + 5.f || FMath::IsNearlyEqual(O.Z0, F2, 5.f);
			Box(Body, W(b, O.S0, F0, O.Z1 - 6.f), W(b, O.S1, F1, O.Z1), Frame);
			if (!bDoor) Box(Body, W(b, O.S0, F0, O.Z0), W(b, O.S1, F1, O.Z0 + 6.f), Frame);
			Box(Body, W(b, O.S0, F0, O.Z0), W(b, O.S0 + 6.f, F1, O.Z1), Frame);
			Box(Body, W(b, O.S1 - 6.f, F0, O.Z0), W(b, O.S1, F1, O.Z1), Frame);
			if (O.bOpen) return;

			Box(Glass, W(b, O.S0 + 6.f, Fm - 1.5f, O.Z0), W(b, O.S1 - 6.f, Fm + 1.5f, O.Z1 - 6.f), Plain);
			CollOnly(W(b, O.S0, F0, O.Z0), W(b, O.S1, F1, O.Z1));
			const int32 N = FMath::Max(1, FMath::RoundToInt((O.S1 - O.S0) / MullionStep));
			for (int32 k = 1; k < N; ++k)
			{
				const float S = O.S0 + (O.S1 - O.S0) * k / N;
				Box(Body, W(b, S - 3.f, Fm - 5.f, O.Z0), W(b, S + 3.f, Fm + 5.f, O.Z1), Frame);
			}
		}

		/** Vertical timber slats over a wall face, skipping openings. */
		void Cladding(bool b, float OuterF, float Out, float S0, float S1, float Z0, float Z1, const TArray<FOpening>& Ops)
		{
			int32 i = 0;
			for (float s = S0 + 2.f; s + 10.f <= S1; s += 14.f, ++i)
			{
				const FLinearColor C = (i % 3 == 0) ? CladDk : Clad;
				TArray<FVector2D> Ranges = { FVector2D(Z0, Z1) };
				for (const FOpening& O : Ops)
				{
					if (s + 10.f <= O.S0 - 4.f || s >= O.S1 + 4.f) continue;
					TArray<FVector2D> Next;
					for (const FVector2D& R : Ranges)
					{
						if (R.X < O.Z0 - 4.f) Next.Add(FVector2D(R.X, FMath::Min(R.Y, O.Z0 - 4.f)));
						if (R.Y > O.Z1 + 4.f) Next.Add(FVector2D(FMath::Max(R.X, O.Z1 + 4.f), R.Y));
					}
					Ranges = Next;
				}
				for (const FVector2D& R : Ranges)
				{
					Box(Body, W(b, s, OuterF, R.X), W(b, s + 10.f, OuterF + Out * 2.5f, R.Y), C);
				}
			}
		}

		/** Floor boards along Y between [X0,X1]x[Y0,Y1], leaving out a rectangular hole. */
		void Planks(float X0, float X1, float Y0, float Y1, float Z, const FBox2D& Hole, const FLinearColor& A, const FLinearColor& Bc)
		{
			int32 i = 0;
			for (float x = X0; x < X1; x += 24.f, ++i)
			{
				const float xe = FMath::Min(x + 24.f, X1);
				const FLinearColor C = (i % 2) ? A : Bc;
				if (Hole.bIsValid && xe > Hole.Min.X && x < Hole.Max.X)
				{
					Box(Body, FVector(x, Y0, Z), FVector(xe, Hole.Min.Y, Z + 2.f), C);
					Box(Body, FVector(x, Hole.Max.Y, Z), FVector(xe, Y1, Z + 2.f), C);
				}
				else
				{
					Box(Body, FVector(x, Y0, Z), FVector(xe, Y1, Z + 2.f), C);
				}
			}
		}

		/** Leaf cards filling an ellipsoid (hedges, shrubs, pot plants), over a dark core so you can't see through it. */
		void Leaves(const FVector& C, const FVector& R, int32 Cards, float CardLen, bool bCore = true)
		{
			PlanetFlora::FTreeStyle St;
			St.LeafDark = FLinearColor(0.03f, 0.13f, 0.03f); St.LeafLight = FLinearColor(0.17f, 0.42f, 0.09f);
			St.LeafAccent = FLinearColor(0.34f, 0.52f, 0.12f); St.AccentChance = 0.1f;
			St.CellA = 1; St.CellB = 3; St.CardLen = CardLen;
			if (bCore) Body.AddBlob(C, R * 0.62f, 2, 0.08f, Rng, [&](const FVector& N) { return B::VC(18, 44, 20) * (0.8f + 0.2f * N.Z); });
			Green.SetSection(1);
			PlanetFlora::LeafCluster(Green, St, Rng, C, R * 0.8f, Cards, C - FVector(0, 0, R.Z * 0.3f), R * 1.15f, 1.e6f);
		}

		void Shrub(const FVector& P, float S)
		{
			Leaves(P + FVector(0, 0, 26.f * S), FVector(30.f, 30.f, 28.f) * S, 34, 30.f * S);
		}

		void Planter(const FVector& P, float Half, float H)
		{
			Box(Body, P + FVector(-Half, -Half, 0.f), P + FVector(Half, Half, H), B::VC(176, 174, 168), true);
			Box(Body, P + FVector(-Half + 4.f, -Half + 4.f, H), P + FVector(Half - 4.f, Half - 4.f, H + 1.f), B::VC(90, 64, 44));
			Shrub(P + FVector(0, 0, H - 4.f), Half / 30.f);
		}

		/** Simple dining chair; Facing = +1 means the seat faces +X. */
		void Chair(float X, float Y, float Z, float Facing)
		{
			Box(Body, FVector(X - 22.f, Y - 22.f, Z + 44.f), FVector(X + 22.f, Y + 22.f, Z + 49.f), Walnut);
			for (const float a : { -1.f, 1.f }) for (const float c : { -1.f, 1.f })
			{
				Box(Body, FVector(X + a * 18.f - 2.f, Y + c * 18.f - 2.f, Z), FVector(X + a * 18.f + 2.f, Y + c * 18.f + 2.f, Z + 44.f), Walnut);
			}
			const float BX = X - Facing * 22.f;
			Box(Body, FVector(BX - 2.f, Y - 22.f, Z + 49.f), FVector(BX + 2.f, Y + 22.f, Z + 92.f), Walnut);
		}

		/** Pool/terrace lounger lying along Y, head end at +Y. */
		void Lounger(float X, float Y0, float Z)
		{
			const float Y1 = Y0 + 190.f;
			Box(Body, FVector(X - 34.f, Y0, Z + 20.f), FVector(X + 34.f, Y1 - 60.f, Z + 30.f), Steel, true);
			Box(Body, FVector(X - 31.f, Y0 + 3.f, Z + 30.f), FVector(X + 31.f, Y1 - 62.f, Z + 37.f), White);
			const FQuat Q(FVector::XAxisVector, FMath::DegreesToRadians(40.f));
			Box(Body, FVector(X - 34.f, Y1 - 62.f, Z + 20.f), FVector(X + 34.f, Y1 - 50.f, Z + 30.f), Steel);
			OBox(Body, FVector(X, Y1 - 34.f, Z + 52.f), FVector(32.f, 34.f, 4.f), Q, White);
			for (const float a : { -1.f, 1.f }) for (const float y : { Y0 + 6.f, Y1 - 66.f })
			{
				Box(Body, FVector(X + a * 30.f - 2.f, y, Z), FVector(X + a * 30.f + 2.f, y + 4.f, Z + 20.f), Steel);
			}
		}

		void Books(float X0, float X1, float Y0, float Y1, float Z0, float Z1, int32 Shelves)
		{
			Box(Body, FVector(X0, Y0, Z0), FVector(X1, Y0 + 3.f, Z1), Walnut);
			Box(Body, FVector(X0, Y1 - 3.f, Z0), FVector(X1, Y1, Z1), Walnut);
			Box(Body, FVector(X0, Y0, Z1 - 3.f), FVector(X1, Y1, Z1), Walnut);
			const FLinearColor Cols[6] = { B::VC(176, 52, 48), B::VC(54, 96, 160), B::VC(64, 132, 80), B::VC(222, 180, 70), B::VC(120, 70, 140), B::VC(230, 226, 210) };
			const float Gap = (Z1 - Z0) / Shelves;
			for (int32 s = 0; s < Shelves; ++s)
			{
				const float Z = Z0 + s * Gap;
				Box(Body, FVector(X0, Y0 + 3.f, Z), FVector(X1, Y1 - 3.f, Z + 3.f), Walnut);
				for (float y = Y0 + 5.f; y < Y1 - 12.f; )
				{
					const float Wd = Rng.FRandRange(4.f, 8.f);
					if (Rng.FRand() < 0.12f) { y += Wd * 2.f; continue; }
					const float Inset = FMath::Min(X1 - X0 - 4.f, 26.f);
					const float Xa = X0 < 0.f ? X0 + 2.f : X1 - 2.f - Inset;
					Box(Body, FVector(Xa, y, Z + 3.f), FVector(Xa + Inset, y + Wd, Z + 3.f + FMath::Min(Gap - 8.f, Rng.FRandRange(22.f, 34.f))), Cols[Rng.RandRange(0, 5)]);
					y += Wd + 0.6f;
				}
			}
			CollOnly(FVector(X0, Y0, Z0), FVector(X1, Y1, Z1));
		}
	};
}

