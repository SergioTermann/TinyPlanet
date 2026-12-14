#include "PlanetTextures.h"

#include "Engine/Texture2D.h"
#include "TextureResource.h"
#include "Async/ParallelFor.h"

namespace
{
	constexpr int32 AtlasSize = 1024;
	constexpr int32 CellSize = AtlasSize / 2;

	struct FLeaf
	{
		FVector2f Base, Dir;   // cell-local 0..1, y down
		float Len = 0.3f, Wid = 0.1f;
		float Lum = 0.95f;
		FVector3f Tint = FVector3f::ZeroVector;
		float Round = 0.f;     // 0 = pointed tip, 1 = round leaf
	};
	struct FStem { FVector2f A, B; float R0 = 0.01f, R1 = 0.005f; float Lum = 0.55f; };
	struct FCellArt { TArray<FStem> Stems; TArray<FLeaf> Leaves; };

	float SegDist(const FVector2f& P, const FVector2f& A, const FVector2f& B, float& OutT)
	{
		const FVector2f AB = B - A;
		OutT = FMath::Clamp(FVector2f::DotProduct(P - A, AB) / FMath::Max(AB.SizeSquared(), 1e-8f), 0.f, 1.f);
		return FVector2f::Distance(P, A + AB * OutT);
	}

	/** Colour (sRGB-ish 0..1) and coverage of the art at one sample point. */
	FLinearColor Sample(const FCellArt& Art, const FVector2f& P)
	{
		FLinearColor Out(0, 0, 0, 0);
		for (const FStem& S : Art.Stems)
		{
			float T;
			const float D = SegDist(P, S.A, S.B, T);
			if (D < FMath::Lerp(S.R0, S.R1, T)) Out = FLinearColor(S.Lum, S.Lum * 0.92f, S.Lum * 0.8f, 1.f);
		}
		for (const FLeaf& L : Art.Leaves)
		{
			const FVector2f Rel = P - L.Base;
			const float U = FVector2f::DotProduct(Rel, L.Dir) / L.Len;
			if (U <= 0.f || U >= 1.f) continue;
			const FVector2f Perp(-L.Dir.Y, L.Dir.X);
			const float V = FMath::Abs(FVector2f::DotProduct(Rel, Perp)) / L.Wid;
			// Leaf outline: rounded at the base, pointed (or round) at the tip
			const float Pointed = FMath::Pow(FMath::Sin(PI * FMath::Pow(U, 0.75f)), 0.85f);
			const float Rounded = FMath::Sqrt(FMath::Max(0.f, 1.f - FMath::Square(2.f * U - 1.f)));
			const float Shape = FMath::Lerp(Pointed, Rounded, L.Round);
			if (V >= Shape) continue;
			const float Across = V / FMath::Max(Shape, 1e-3f);
			float Lum = L.Lum * (0.9f + 0.14f * U);
			if (Across < 0.07f) Lum *= 0.78f;                                   // midrib
			const float SideVein = FMath::Abs(FMath::Frac((U - Across * 0.35f) * 7.f) - 0.5f);
			if (SideVein < 0.04f && Across > 0.1f && Across < 0.85f) Lum *= 0.9f; // side veins
			Lum *= 0.8f + 0.2f * FMath::SmoothStep(0.f, 0.4f, 1.f - Across);     // darker rim
			Out = FLinearColor(Lum * (1.f + L.Tint.X), Lum * (1.f + L.Tint.Y), Lum * (1.f + L.Tint.Z), 1.f);
		}
		return Out;
	}

	FCellArt MakeCell(int32 Index)
	{
		FRandomStream R(9100 + Index);
		FCellArt Art;
		auto Tint = [&R]() { return FVector3f(R.FRandRange(-0.06f, 0.08f), R.FRandRange(-0.03f, 0.04f), R.FRandRange(-0.08f, 0.03f)); };
		auto Clamp = [](FLeaf& L)
		{
			// keep the leaf tip inside the cell (with a margin for filtering)
			const FVector2f Tip = L.Base + L.Dir * L.Len;
			const float M = 0.03f;
			float Scale = 1.f;
			if (Tip.X < M) Scale = FMath::Min(Scale, (L.Base.X - M) / FMath::Max(L.Base.X - Tip.X, 1e-3f));
			if (Tip.X > 1.f - M) Scale = FMath::Min(Scale, (1.f - M - L.Base.X) / FMath::Max(Tip.X - L.Base.X, 1e-3f));
			if (Tip.Y < M) Scale = FMath::Min(Scale, (L.Base.Y - M) / FMath::Max(L.Base.Y - Tip.Y, 1e-3f));
			if (Tip.Y > 1.f - M) Scale = FMath::Min(Scale, (1.f - M - L.Base.Y) / FMath::Max(Tip.Y - L.Base.Y, 1e-3f));
			L.Len *= FMath::Clamp(Scale, 0.3f, 1.f);
		};
		auto Dir = [](float DegFromUp) { const float A = FMath::DegreesToRadians(DegFromUp); return FVector2f(FMath::Sin(A), -FMath::Cos(A)); };

		if (Index == 0)
		{
			// Sprig: a twig with alternate leaves and one at the tip
			const FVector2f A(0.5f, 0.99f), B(0.5f, 0.2f);
			Art.Stems.Add({ A, B, 0.012f, 0.005f, 0.5f });
			for (int32 k = 0; k < 7; ++k)
			{
				const float T = 0.12f + k * 0.11f;
				FLeaf L;
				L.Base = FMath::Lerp(A, B, T);
				L.Dir = Dir((k % 2 ? 1.f : -1.f) * R.FRandRange(45.f, 70.f));
				L.Len = R.FRandRange(0.3f, 0.36f) * (1.f - T * 0.35f);
				L.Wid = L.Len * R.FRandRange(0.3f, 0.36f);
				L.Lum = R.FRandRange(0.84f, 1.f);
				L.Tint = Tint();
				Clamp(L);
				Art.Leaves.Add(L);
			}
			FLeaf L;
			L.Base = B; L.Dir = Dir(R.FRandRange(-8.f, 8.f)); L.Len = 0.2f; L.Wid = 0.07f; L.Lum = 0.98f; L.Tint = Tint();
			Art.Leaves.Add(L);
		}
		else if (Index == 1)
		{
			// Dense cluster radiating from a few short twigs
			const FVector2f C(0.5f, 0.62f);
			Art.Stems.Add({ FVector2f(0.5f, 0.99f), C, 0.012f, 0.008f, 0.5f });
			for (int32 k = 0; k < 15; ++k)
			{
				FLeaf L;
				const float Ang = R.FRandRange(-115.f, 115.f);
				L.Base = C + Dir(Ang) * R.FRandRange(0.0f, 0.06f);
				L.Dir = Dir(Ang);
				L.Len = R.FRandRange(0.26f, 0.38f);
				L.Wid = L.Len * R.FRandRange(0.3f, 0.38f);
				L.Lum = R.FRandRange(0.8f, 1.f);
				L.Tint = Tint();
				Clamp(L);
				Art.Leaves.Add(L);
			}
			// back-to-front: the larger leaves first so small ones overlap them
			Art.Leaves.Sort([](const FLeaf& X, const FLeaf& Y) { return X.Len > Y.Len; });
		}
		else if (Index == 2)
		{
			// Pine twig: needles on both sides, shorter towards the tip
			const FVector2f A(0.5f, 0.99f), B(0.5f, 0.04f);
			for (float T = 0.04f; T < 0.98f; T += 0.0105f)
			{
				for (int32 Side = -1; Side <= 1; Side += 2)
				{
					const FVector2f P = FMath::Lerp(A, B, T) + FVector2f(R.FRandRange(-0.004f, 0.004f), 0.f);
					const FVector2f D = Dir(Side * R.FRandRange(38.f, 62.f));
					const float Len = R.FRandRange(0.17f, 0.22f) * (1.f - T * 0.45f);
					const float Lum = R.FRandRange(0.78f, 1.f);
					Art.Stems.Add({ P, P + D * Len, 0.0055f, 0.0025f, Lum });
				}
			}
			Art.Stems.Add({ A, B, 0.011f, 0.006f, 0.42f });
		}
		else
		{
			// Birch: small round leaves on three thin twigs
			const FVector2f A(0.5f, 0.99f);
			const FVector2f Tips[3] = { FVector2f(0.22f, 0.18f), FVector2f(0.52f, 0.08f), FVector2f(0.8f, 0.22f) };
			for (const FVector2f& Tip : Tips)
			{
				Art.Stems.Add({ A, Tip, 0.008f, 0.004f, 0.45f });
				for (int32 k = 0; k < 6; ++k)
				{
					const float T = 0.3f + k * 0.13f;
					FLeaf L;
					L.Base = FMath::Lerp(A, Tip, T);
					const FVector2f Tw = (Tip - A).GetSafeNormal();
					const float Base = FMath::RadiansToDegrees(FMath::Atan2(Tw.X, -Tw.Y));
					L.Dir = Dir(Base + (k % 2 ? 1.f : -1.f) * R.FRandRange(40.f, 75.f));
					L.Len = R.FRandRange(0.14f, 0.18f);
					L.Wid = L.Len * 0.42f;
					L.Round = 0.55f;
					L.Lum = R.FRandRange(0.84f, 1.f);
					L.Tint = Tint();
					Clamp(L);
					Art.Leaves.Add(L);
				}
			}
		}
		return Art;
	}
}

UTexture2D* PlanetTextures::FoliageAtlas()
{
	static UTexture2D* Cached = nullptr;
	if (Cached) return Cached;

	// Paint mip 0 (premultiplied, 3 x 3 supersampled)
	TArray<FLinearColor> Px;
	Px.SetNumZeroed(AtlasSize * AtlasSize);
	for (int32 Cell = 0; Cell < 4; ++Cell)
	{
		const FCellArt Art = MakeCell(Cell);
		const int32 OX = (Cell % 2) * CellSize, OY = (Cell / 2) * CellSize;
		ParallelFor(CellSize, [&](int32 Y)
		{
			for (int32 X = 0; X < CellSize; ++X)
			{
				FLinearColor Acc(0, 0, 0, 0);
				for (int32 SY = 0; SY < 3; ++SY)
					for (int32 SX = 0; SX < 3; ++SX)
					{
						const FVector2f P((X + (SX + 0.5f) / 3.f) / CellSize, (Y + (SY + 0.5f) / 3.f) / CellSize);
						const FLinearColor C = Sample(Art, P);
						Acc += FLinearColor(C.R * C.A, C.G * C.A, C.B * C.A, C.A);
					}
				Px[(OY + Y) * AtlasSize + OX + X] = Acc / 9.f;
			}
		});
	}

	// Mip chain: box filter (premultiplied), then un-premultiply, fill empty texels with the average leaf
	// colour (no dark fringes when filtered) and boost alpha a little per level so distant canopies stay full.
	TArray<TArray<FColor>> Mips;
	TArray<FLinearColor> Level = Px;
	int32 Size = AtlasSize;
	for (int32 Mip = 0; Size >= 1; ++Mip)
	{
		FLinearColor Mean(0, 0, 0, 0);
		for (const FLinearColor& C : Level) Mean += C;
		const FLinearColor Fill = Mean.A > 0.f ? FLinearColor(Mean.R / Mean.A, Mean.G / Mean.A, Mean.B / Mean.A, 0.f) : FLinearColor(0.8f, 0.8f, 0.8f, 0.f);
		TArray<FColor>& Out = Mips.AddDefaulted_GetRef();
		Out.SetNum(Size * Size);
		const float Boost = 1.f + 0.35f * Mip;
		for (int32 i = 0; i < Size * Size; ++i)
		{
			const FLinearColor& C = Level[i];
			FLinearColor U = C.A > 0.004f ? FLinearColor(C.R / C.A, C.G / C.A, C.B / C.A, C.A) : Fill;
			const float A = FMath::Clamp(C.A * Boost, 0.f, 1.f);
			if (C.A < 0.5f) U = FMath::Lerp(Fill, U, C.A * 2.f);
			Out[i] = FColor(FMath::Clamp(FMath::RoundToInt(U.R * 255.f), 0, 255), FMath::Clamp(FMath::RoundToInt(U.G * 255.f), 0, 255),
				FMath::Clamp(FMath::RoundToInt(U.B * 255.f), 0, 255), FMath::Clamp(FMath::RoundToInt(A * 255.f), 0, 255));
		}
		if (Size == 1) break;
		const int32 Half = Size / 2;
		TArray<FLinearColor> Next;
		Next.SetNumZeroed(Half * Half);
		for (int32 Y = 0; Y < Half; ++Y)
			for (int32 X = 0; X < Half; ++X)
				Next[Y * Half + X] = (Level[(2 * Y) * Size + 2 * X] + Level[(2 * Y) * Size + 2 * X + 1] + Level[(2 * Y + 1) * Size + 2 * X] + Level[(2 * Y + 1) * Size + 2 * X + 1]) * 0.25f;
		Level = MoveTemp(Next);
		Size = Half;
	}

	UTexture2D* T = UTexture2D::CreateTransient(AtlasSize, AtlasSize, PF_B8G8R8A8, TEXT("T_FoliageAtlas"));
	if (!T) return nullptr;
	T->SRGB = true;
	T->Filter = TF_Trilinear;
	T->NeverStream = true;
	T->AddressX = TA_Clamp;
	T->AddressY = TA_Clamp;
	FTexturePlatformData* PD = T->GetPlatformData();
	for (int32 Mip = 0; Mip < Mips.Num(); ++Mip)
	{
		const int32 S = FMath::Max(AtlasSize >> Mip, 1);
		FTexture2DMipMap* M = nullptr;
		if (Mip < PD->Mips.Num()) M = &PD->Mips[Mip];
		else
		{
			M = new FTexture2DMipMap(S, S, 1);
			PD->Mips.Add(M);
		}
		void* Data = M->BulkData.Lock(LOCK_READ_WRITE);
		Data = M->BulkData.Realloc(int64(S) * S * 4);
		FMemory::Memcpy(Data, Mips[Mip].GetData(), int64(S) * S * 4);
		M->BulkData.Unlock();
	}
	T->UpdateResource();
	T->AddToRoot();
	Cached = T;
	return T;
}
