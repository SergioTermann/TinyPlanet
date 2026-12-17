// The night / space sky: a far shell painted with nebulae and the galactic band, plus glowing star sprites.
// Everything is additive (M_Space) and hangs off SunPivot, so it turns with the day and fades out under a lit sky.

#include "PlanetWorld.h"
#include "ProceduralMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Async/ParallelFor.h"

namespace
{
	/** Fractal noise, roughly 0..1. */
	float SkyFbm(const FVector& P, int32 Octaves)
	{
		float Sum = 0.f, Amp = 0.5f, Norm = 0.f;
		FVector Q = P;
		for (int32 o = 0; o < Octaves; ++o)
		{
			Sum += Amp * FMath::PerlinNoise3D(Q);
			Norm += Amp;
			Amp *= 0.5f;
			Q = Q * 2.03f + FVector(5.1f, -3.7f, 1.9f);
		}
		return FMath::Clamp(0.5f + 0.5f * Sum / Norm * 1.6f, 0.f, 1.f);
	}

	/** Vertex colours carry sqrt(colour) (M_Space squares it back): keeps faint tones out of the 8-bit banding. */
	FLinearColor Encode(const FLinearColor& C, float Scale)
	{
		auto E = [Scale](float V) { return FMath::Sqrt(FMath::Clamp(V / Scale, 0.f, 1.f)); };
		return FLinearColor(E(C.R), E(C.G), E(C.B), 1.f);
	}

	struct FNebula { FVector Dir; float Size; FLinearColor Col; float Seed; };

	// The galactic plane (the star field is denser along it too)
	const FVector GalaxyNormal = FVector(0.3f, 0.f, 1.f).GetSafeNormal();
	const FVector GalaxyCore = FVector::CrossProduct(GalaxyNormal, FVector(0.f, 1.f, 0.f)).GetSafeNormal().RotateAngleAxis(-35.f, GalaxyNormal);

	constexpr float NebulaScale = 0.6f;   // brightest shell colour the 8 bits have to hold
	constexpr float StarScale = 1.f;

	/** The colour of the empty sky in direction D (before Intensity). */
	FLinearColor SkyColour(const FVector& D)
	{
		static const FNebula Clouds[] = {
			{ FVector(0.55f, 0.62f, 0.35f).GetSafeNormal(), 0.42f, FLinearColor(0.30f, 0.05f, 0.22f), 1.f },    // rose
			{ FVector(-0.7f, 0.3f, 0.45f).GetSafeNormal(), 0.36f, FLinearColor(0.04f, 0.17f, 0.24f), 7.f },     // teal
			{ FVector(-0.2f, -0.8f, -0.4f).GetSafeNormal(), 0.5f, FLinearColor(0.10f, 0.06f, 0.30f), 13.f },    // violet
			{ FVector(0.35f, -0.25f, -0.9f).GetSafeNormal(), 0.3f, FLinearColor(0.30f, 0.11f, 0.03f), 21.f },   // ember
			{ FVector(-0.45f, -0.35f, 0.82f).GetSafeNormal(), 0.24f, FLinearColor(0.05f, 0.20f, 0.12f), 29.f },  // green wisp
		};
		// A deep blue night rather than a flat black
		FLinearColor C(0.004f, 0.006f, 0.016f);
		C += FLinearColor(0.003f, 0.004f, 0.012f) * SkyFbm(D * 1.5f, 3);

		// Galactic band: a soft milky glow, clumpy along its length, split by a dark dust lane, brightest at the core
		const float B = FVector::DotProduct(D, GalaxyNormal);
		const float Wobble = (SkyFbm(D * 3.f + FVector(40.f), 3) - 0.5f) * 0.08f;
		const float Band = FMath::Exp(-FMath::Square((B + Wobble) / 0.16f));
		const float Clump = SkyFbm(D * 7.f, 4);
		const float Core = FMath::Exp(-FMath::Square(FMath::Acos(FMath::Clamp(FVector::DotProduct(D, GalaxyCore), -1.f, 1.f)) / 0.7f));
		const float Dust = 1.f - 0.75f * FMath::Exp(-FMath::Square((B - Wobble * 0.6f + 0.01f) / 0.035f)) * SkyFbm(D * 9.f + FVector(11.f), 3);
		C += (FLinearColor(0.07f, 0.065f, 0.075f) * (0.35f + 1.3f * Clump) * Band + FLinearColor(0.22f, 0.15f, 0.09f) * Core * Band * (0.6f + 0.8f * Clump)) * Dust;

		// Coloured nebulae: soft blobs torn into wisps by noise
		for (const FNebula& N : Clouds)
		{
			const float Ang = FMath::Acos(FMath::Clamp(FVector::DotProduct(D, N.Dir), -1.f, 1.f));
			if (Ang > N.Size * 2.6f) continue;
			const float Fall = FMath::Exp(-FMath::Square(Ang / N.Size));
			const float Wisp = FMath::Pow(SkyFbm(D * 5.f + FVector(N.Seed), 5), 2.2f) * 2.4f;
			const float Hot = FMath::Exp(-FMath::Square(Ang / (N.Size * 0.3f))) * SkyFbm(D * 11.f + FVector(N.Seed * 2.f), 3);
			C += N.Col * Fall * Wisp + FLinearColor(0.12f, 0.1f, 0.12f) * Hot * Fall * 0.6f;
		}

		// A far-off spiral galaxy: a tilted oval smudge with a bright nucleus
		{
			const FVector G = FVector(-0.62f, 0.7f, -0.35f).GetSafeNormal();
			const FVector U = FVector::CrossProduct(G, FVector::UpVector).GetSafeNormal(), V = FVector::CrossProduct(U, G);
			const float Cd = FVector::DotProduct(D, G);
			if (Cd > 0.97f)
			{
				const FVector2D P(FVector::DotProduct(D, U), FVector::DotProduct(D, V));
				const FVector2D R(P.X * 0.8f + P.Y * 0.6f, (-P.X * 0.6f + P.Y * 0.8f) * 2.8f);   // tilt and squash
				const float Rr = R.Size();
				C += FLinearColor(0.16f, 0.13f, 0.2f) * FMath::Exp(-FMath::Square(Rr / 0.06f)) + FLinearColor(0.35f, 0.3f, 0.24f) * FMath::Exp(-FMath::Square(Rr / 0.012f));
			}
		}
		return C;
	}

	FLinearColor StarTint(float T)
	{
		if (T < 0.28f) return FLinearColor(0.72f, 0.83f, 1.f);    // blue-white
		if (T < 0.64f) return FLinearColor(1.f, 0.98f, 0.96f);    // white
		if (T < 0.84f) return FLinearColor(1.f, 0.9f, 0.7f);      // yellow
		if (T < 0.95f) return FLinearColor(1.f, 0.7f, 0.45f);     // orange
		return FLinearColor(1.f, 0.5f, 0.42f);                     // red
	}
}

void APlanetWorld::BuildStars()
{
	if (!Stars) return;
	Stars->ClearAllMeshSections();
	UMaterialInterface* SpaceMat = LoadMat(TEXT("/Game/Materials/M_Space.M_Space"), TEXT("/Engine/EngineDebugMaterials/VertexColorMaterial.VertexColorMaterial"));
	NebulaMID = UMaterialInstanceDynamic::Create(SpaceMat, this);
	StarMID = UMaterialInstanceDynamic::Create(SpaceMat, this);

	// ---- Section 0: the painted shell ----
	{
		const float ShellRadius = 45000000.f;   // 450 km: behind the stars and everything else
		TArray<FVector> Verts, Dirs;
		TArray<int32> Tris;
		BuildCubeSphere(80, [ShellRadius](const FVector& D) { return D * ShellRadius; }, Verts, Tris, Dirs);
		TArray<FLinearColor> Colors;
		Colors.SetNumUninitialized(Dirs.Num());
		ParallelFor(Dirs.Num(), [&](int32 i) { Colors[i] = Encode(SkyColour(Dirs[i]), NebulaScale); });
		Stars->CreateMeshSection_LinearColor(0, Verts, Tris, Dirs, TArray<FVector2D>(), Colors, TArray<FProcMeshTangent>(), false);
		Stars->SetMaterial(0, NebulaMID);
	}

	// ---- Section 1: star sprites (a bright core, a soft halo, and spikes on the brightest) ----
	{
		const float Dist = 40000000.f;   // 400 km
		TArray<FVector> Verts, Norms;
		TArray<int32> Tris;
		TArray<FLinearColor> Colors;
		FRandomStream R(Seed + 3);
		auto Add = [&](const FVector& P, const FVector& N, const FLinearColor& C) { Norms.Add(N); Colors.Add(C); return Verts.Add(P); };
		int32 Made = 0;
		for (int32 Tries = 0; Tries < 40000 && Made < 5200; ++Tries)
		{
			const FVector D = R.GetUnitVector();
			const float B = FMath::Abs(FVector::DotProduct(D, GalaxyNormal));
			if (B > 0.25f && R.FRand() < 0.6f) continue;   // denser along the galactic band
			++Made;
			const float Mag = FMath::Pow(R.FRand(), 5.f);   // mostly faint, a few bright ones
			const float Bright = 0.18f + 0.82f * Mag;
			const float Glow = FMath::Lerp(55000.f, 260000.f, FMath::Sqrt(Mag));   // 0.55 – 2.6 km at 400 km: 1–5 px glows
			const FLinearColor Tint = StarTint(R.FRand());
			const FVector C = D * Dist;
			FVector U, V;
			D.FindBestAxisVectors(U, V);
			const float Spin = R.FRandRange(0.f, 2.f * PI);
			const FVector U2 = U * FMath::Cos(Spin) + V * FMath::Sin(Spin), V2 = FVector::CrossProduct(D, U2);

			const FLinearColor Core = Encode(Tint * Bright, StarScale), Mid = Encode(Tint * Bright * 0.22f, StarScale), Edge(0.f, 0.f, 0.f);
			const int32 Ci = Add(C, -D, Core);
			constexpr int32 Ring = 6;
			int32 Inner[Ring], Outer[Ring];
			for (int32 k = 0; k < Ring; ++k)
			{
				const float A = 2.f * PI * k / Ring;
				const FVector Dir = U2 * FMath::Cos(A) + V2 * FMath::Sin(A);
				Inner[k] = Add(C + Dir * Glow * 0.24f, -D, Mid);
				Outer[k] = Add(C + Dir * Glow, -D, Edge);
			}
			for (int32 k = 0; k < Ring; ++k)
			{
				const int32 n = (k + 1) % Ring;
				Tris.Append({ Ci, Inner[k], Inner[n], Inner[k], Outer[k], Outer[n], Inner[k], Outer[n], Inner[n] });
			}
			if (Mag > 0.8f)   // diffraction spikes on the brightest stars
			{
				const FLinearColor Spike = Encode(Tint * Bright * 0.7f, StarScale);
				for (const FVector& Ax : { U, V, -U, -V })
				{
					const FVector Side = FVector::CrossProduct(D, Ax) * Glow * 0.05f;
					const int32 L = Add(C - Side, -D, Spike), Rt = Add(C + Side, -D, Spike), Tip = Add(C + Ax * Glow * 3.6f, -D, Edge);
					Tris.Append({ L, Rt, Tip });
				}
			}
		}
		Stars->CreateMeshSection_LinearColor(1, Verts, Tris, Norms, TArray<FVector2D>(), Colors, TArray<FProcMeshTangent>(), false);
		Stars->SetMaterial(1, StarMID);
	}

	// ---- Section 2: the moon, where the moonlight (FillLight) comes from; its brightness follows the night (ApplyStyleLight) ----
	{
		MoonMID = UMaterialInstanceDynamic::Create(SpaceMat, this);
		MoonMID->SetScalarParameterValue(TEXT("Intensity"), 0.f);
		const float Dist = 39000000.f;   // just in front of the stars
		const float R = Dist * FMath::Tan(FMath::DegreesToRadians(2.f));   // about eight times the real moon: it's a small planet's sky
		const FVector D = MoonDir();
		FVector U, V;
		D.FindBestAxisVectors(U, V);
		const FVector C = D * Dist;
		const FLinearColor Tint(0.93f, 0.95f, 1.f);
		TArray<FVector> Verts, Norms;
		TArray<int32> Tris;
		TArray<FLinearColor> Colors;
		auto Add = [&](float X, float Y, const FLinearColor& Col) { Norms.Add(-D); Colors.Add(Encode(Col, 1.f)); return Verts.Add(C + (U * X + V * Y) * R); };
		// The face: bright highlands, darker "seas", a little grain, a soft limb
		auto Face = [&](float X, float Y)
		{
			const float Z = FMath::Sqrt(FMath::Max(0.f, 1.f - X * X - Y * Y));
			const FVector P(X, Y, Z);
			const float Maria = FMath::SmoothStep(0.48f, 0.58f, SkyFbm(P * 1.5f + FVector(3.1f, 7.7f, 1.3f), 4));
			const float Grain = SkyFbm(P * 7.f + FVector(1.7f, 0.4f, 5.2f), 3);
			const float B = (0.7f + 0.3f * Z) * FMath::Lerp(1.f, 0.5f, Maria) * (0.88f + 0.24f * Grain);
			return Tint * B;
		};
		constexpr int32 NR = 18, NS = 72;
		const int32 Centre = Add(0.f, 0.f, Face(0.f, 0.f));
		TArray<int32> Prev;
		for (int32 r = 1; r <= NR; ++r)
		{
			const float F = float(r) / NR;
			TArray<int32> Ring;
			for (int32 k = 0; k < NS; ++k)
			{
				const float A = 2.f * PI * k / NS;
				const float X = F * FMath::Cos(A), Y = F * FMath::Sin(A);
				Ring.Add(Add(X, Y, Face(X * 0.999f, Y * 0.999f)));
			}
			for (int32 k = 0; k < NS; ++k)
			{
				const int32 n = (k + 1) % NS;
				if (r == 1) Tris.Append({ Centre, Ring[k], Ring[n] });
				else Tris.Append({ Prev[k], Ring[k], Ring[n], Prev[k], Ring[n], Prev[n] });
			}
			Prev = MoveTemp(Ring);
		}
		// A soft glow round it
		const float HaloR[] = { 1.f, 1.3f, 2.f, 3.6f };
		const float HaloB[] = { 0.2f, 0.08f, 0.025f, 0.f };
		Prev.Reset();
		for (int32 h = 0; h < UE_ARRAY_COUNT(HaloR); ++h)
		{
			TArray<int32> Ring;
			for (int32 k = 0; k < NS; ++k)
			{
				const float A = 2.f * PI * k / NS;
				Ring.Add(Add(HaloR[h] * FMath::Cos(A), HaloR[h] * FMath::Sin(A), Tint * HaloB[h]));
			}
			if (h > 0)
			{
				for (int32 k = 0; k < NS; ++k)
				{
					const int32 n = (k + 1) % NS;
					Tris.Append({ Prev[k], Ring[k], Ring[n], Prev[k], Ring[n], Prev[n] });
				}
			}
			Prev = MoveTemp(Ring);
		}
		Stars->CreateMeshSection_LinearColor(2, Verts, Tris, Norms, TArray<FVector2D>(), Colors, TArray<FProcMeshTangent>(), false);
		Stars->SetMaterial(2, MoonMID);
	}
	SetSkyGlow(1.f);
}

FVector APlanetWorld::MoonDir()
{
	// +Z (SunPivot space) is straight away from the sun; tilted off it so the moon isn't right overhead at midnight
	return FVector(0.42f, 0.18f, 1.f).GetSafeNormal();
}

void APlanetWorld::SetSkyGlow(float Glow)
{
	if (!Stars || !StarMID || !NebulaMID) return;
	Glow = FMath::Clamp(Glow, 0.f, 1.f);
	StarMID->SetScalarParameterValue(TEXT("Intensity"), Glow * 9.f * StarScale);
	NebulaMID->SetScalarParameterValue(TEXT("Intensity"), Glow * 1.6f * NebulaScale);
	Stars->SetVisibility(Glow > 0.01f);
}

void APlanetWorld::BuildSkyDome()
{
	// Desktop renders the SkyAtmosphere straight into the background. The mobile renderer does not: there the sky is
	// black unless a mesh with an IsSky material (M_SkyDome: the atmosphere's view luminance plus the sun's disk) is
	// drawn behind everything. A big dome round the whole system of planets, beyond the nebula shell (450 km), so the
	// stars and nebulae (additive, drawn after it) still show at night and in space, where the atmosphere is dark.
	UWorld* World = GetWorld();
	if (!World || bSatellite || World->GetFeatureLevel() >= ERHIFeatureLevel::SM5) return;
	if (!SkyDome)
	{
		SkyDome = NewObject<UProceduralMeshComponent>(this, TEXT("SkyDome"), RF_Transient);
		SkyDome->SetupAttachment(GetRootComponent());
		SkyDome->SetCanEverAffectNavigation(false);
		SkyDome->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		SkyDome->SetCastShadow(false);
		SkyDome->bAffectDynamicIndirectLighting = false;
		SkyDome->bAffectDistanceFieldLighting = false;
		SkyDome->RegisterComponent();
	}
	SkyDome->ClearAllMeshSections();
	const float DomeRadius = 90000000.f;   // 900 km
	TArray<FVector> Verts, Dirs;
	TArray<int32> Tris;
	BuildCubeSphere(24, [DomeRadius](const FVector& D) { return D * DomeRadius; }, Verts, Tris, Dirs);
	SkyDome->CreateMeshSection_LinearColor(0, Verts, Tris, Dirs, TArray<FVector2D>(), TArray<FLinearColor>(), TArray<FProcMeshTangent>(), false);
	SkyDome->SetMaterial(0, LoadMat(TEXT("/Game/Materials/M_SkyDome.M_SkyDome"), TEXT("/Engine/EngineDebugMaterials/VertexColorMaterial.VertexColorMaterial")));
	UE_LOG(LogTemp, Log, TEXT("Sky: mobile renderer, drawing the atmosphere on a sky dome"));
}
