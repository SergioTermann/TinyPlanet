#include "HumanBody.h"

#include "LowPolyMeshBuilder.h"
#include "Components/SceneComponent.h"
#include "Engine/StaticMesh.h"

#include "SmoothMesh.h"

namespace HumanBody
{
using namespace SmoothMesh;


// ------------------------------------------------------------------------------------------
// The explorer
// ------------------------------------------------------------------------------------------

void Build(UObject* Outer, const FPivots& P, TArray<FPart>& Out, bool bGearOnly)
{
	constexpr int32 NM = int32(EMat::Count);
	enum { BODY = 0, HEAD = 1, HIP = 2, KNEE = 4, SHO = 6, ELB = 8, ANK = 10, NPIV = 12 };
	USceneComponent* Piv[NPIV] = { P.Body, P.Head, P.Hip[0], P.Hip[1], P.Knee[0], P.Knee[1], P.Shoulder[0], P.Shoulder[1], P.Elbow[0], P.Elbow[1], P.Ankle[0], P.Ankle[1] };
	TArray<FB> Bs;
	Bs.SetNum(NPIV * NM);
	auto At = [&](int32 Pi, EMat M) -> FB& { return Bs[Pi * NM + int32(M)]; };
	// Gear (jetpack, wrist computer) is bracketed with GearBegin / GearEnd so it can be kept on its own
	TArray<TArray<FIntPoint>> GearRanges;
	GearRanges.SetNum(NPIV * NM);
	TArray<int32> GearMark;
	auto GearBegin = [&]() { GearMark.SetNum(Bs.Num()); for (int32 k = 0; k < Bs.Num(); ++k) GearMark[k] = Bs[k].Tris.Num(); };
	auto GearEnd = [&]() { for (int32 k = 0; k < Bs.Num(); ++k) if (Bs[k].Tris.Num() > GearMark[k]) GearRanges[k].Add(FIntPoint(GearMark[k], Bs[k].Tris.Num())); };

	// ===================== Torso (BodyPivot space: hip joints at Z = 0) =====================
	const TArray<FSKey> Pelvis = {
		KR(0, 0, -15, 0),
		K(0, 0, -14, 5, 5, 8, 2.4f),
		K(0, 0, -11, 9, 9.6f, 14.5f, 2.4f),
		K(0, 0, -5, 10.4f, 11.4f, 17.f, 2.4f),
		K(0, 0, 2, 10.6f, 11.4f, 17.3f, 2.4f),
		K(0, 0, 9, 10.f, 10.6f, 16.f, 2.4f),
		K(0, 0, 13, 9.6f, 10.2f, 15.3f, 2.4f),
		K(0, 0, 14.5f, 6, 6, 9, 2.4f),
		KR(0, 0, 15, 0),
	};
	Loft(At(BODY, EMat::Pants), Pelvis, 32, 3);

	const float TN = 2.5f;
	const TArray<FSKey> Jacket = {
		KR(0, 0, 6, 0),
		K(0, 0, 7, 8, 8, 13, TN),
		K(0, 0, 8.5f, 11.4f, 11.8f, 16.9f, TN),
		K(0, 0, 12, 11.1f, 11.5f, 16.6f, TN),
		K(0, 0, 18, 10.6f, 11.f, 15.6f, TN),
		K(0, 0, 26, 11.4f, 11.f, 16.2f, TN),
		K(0, 0, 34, 12.4f, 11.2f, 17.f, TN),
		K(0, 0, 41, 12.6f, 11.6f, 17.6f, TN),
		K(0, 0, 47, 11.2f, 11.f, 17.6f, TN),
		K(-0.3f, 0, 51.5f, 9.f, 9.6f, 16.2f, TN),
		K(-0.6f, 0, 54.5f, 7.f, 7.6f, 11.f, TN),
		K(-0.6f, 0, 56.5f, 6.f, 6.4f, 7.6f, TN),
		KR(-0.6f, 0, 57, 0),
	};
	Loft(At(BODY, EMat::Jacket), Jacket, 40, 4);
	auto JX = [&](float Z, float Y, bool bFront = true) { return SurfX(ProfileAt(Jacket, Z), Y, bFront); };

	// Hem, harness belt and its buckle
	Band(At(BODY, EMat::JacketDark), Jacket, 8.6f, 11.f, 1.025f, 40);
	Band(At(BODY, EMat::Gear), Jacket, 14.2f, 17.4f, 1.055f, 40);
	RoundBox(At(BODY, EMat::Metal), FVector(JX(15.8f, 0) + 0.8f, 0, 15.8f), FVector(0.45f, 2.6f, 2.1f), 0.4f);
	RoundBox(At(BODY, EMat::Gear), FVector(JX(15.8f, 0) + 1.1f, 0, 15.8f), FVector(0.3f, 1.4f, 1.0f), 0.25f);

	// Zip with a dark placket
	{
		TArray<FVector> Pts, Outs;
		for (float Z = 9.f; Z <= 54.1f; Z += 1.5f) { Pts.Add(FVector(JX(Z, 0) + 0.05f, 0, Z)); Outs.Add(FVector(1, 0, 0)); }
		Tube(At(BODY, EMat::JacketDark), Pts, Outs, Fill(Pts.Num(), 0.12f), Fill(Pts.Num(), 1.0f), 4.f, 10);
		for (FVector& Pt : Pts) Pt.X += 0.12f;
		Tube(At(BODY, EMat::Metal), Pts, Outs, Fill(Pts.Num(), 0.14f), Fill(Pts.Num(), 0.3f), 2.f, 8);
	}

	// Chest pockets with flaps
	for (int32 i = 0; i < 2; ++i)
	{
		const float s = i == 0 ? 1.f : -1.f;
		const float Y = 6.2f * s, Z = 29.5f;
		const float Slope = JX(Z, Y + 0.5f) - JX(Z, Y - 0.5f);
		const FRotator Yaw(0, FMath::RadiansToDegrees(FMath::Atan(-Slope)), 0);
		const FVector Dir = Yaw.Vector();
		const FVector Base(JX(Z, Y), Y, Z);
		RoundBox(At(BODY, EMat::Jacket), Base - Dir * 0.15f, FVector(0.7f, 2.9f, 3.0f), 0.6f, Yaw);
		RoundBox(At(BODY, EMat::JacketDark), Base + Dir * 0.2f + FVector(0, 0, 2.8f), FVector(0.6f, 3.1f, 0.9f), 0.5f, Yaw);
		RoundBox(At(BODY, EMat::Metal), Base + Dir * 0.75f + FVector(0, 0, 2.4f), FVector(0.25f, 0.45f, 0.45f), 0.2f, Yaw, 2.f, 10);
	}

	// Stand-up collar (a closed ring of fabric around the neck)
	{
		const TArray<FSKey> Collar = {
			K(-0.5f, 0, 55.6f, 6.6f, 7.1f, 8.4f, 2.3f),
			K(-0.5f, 0, 58.5f, 6.4f, 6.9f, 7.0f, 2.3f),
			K(-0.5f, 0, 60.f, 6.3f, 6.8f, 6.6f, 2.3f),
			K(-0.5f, 0, 60.6f, 5.9f, 6.4f, 6.2f, 2.3f),
			K(-0.5f, 0, 60.f, 5.6f, 6.f, 5.8f, 2.3f),
			K(-0.5f, 0, 56.5f, 5.5f, 5.9f, 6.f, 2.3f),
		};
		Loft(At(BODY, EMat::JacketDark), Collar, 32, 3);
	}

	// Neck
	Loft(At(BODY, EMat::Skin), {
		KR(-0.3f, 0, 50, 0), KR(-0.3f, 0, 51, 4.8f), K(-0.3f, 0, 54, 5.4f, 5.6f, 5.6f), K(-0.3f, 0, 60, 5.f, 5.4f, 5.1f),
		K(-0.5f, 0, 66, 5.f, 5.6f, 5.2f), KR(-0.5f, 0, 70, 3.8f), KR(-0.5f, 0, 71, 0) }, 24, 3);

	// Jetpack straps over the shoulders, chest strap and clip
	for (int32 i = 0; i < 2; ++i)
	{
		const float s = i == 0 ? 1.f : -1.f;
		const float Y = 10.8f * s;
		const TArray<FVector> Pts = {
			FVector(JX(17, Y) + 0.4f, Y, 17), FVector(JX(26, Y) + 0.4f, Y, 26), FVector(JX(36, Y) + 0.4f, Y, 36),
			FVector(JX(45, Y) + 0.4f, Y, 45), FVector(JX(50.5f, Y) + 0.4f, Y, 50.5f),
			FVector(4.8f, Y, 53.9f), FVector(0, Y, 55.6f), FVector(-5.2f, Y, 54.0f),
			FVector(JX(50.5f, Y, false) - 0.4f, Y, 50.5f), FVector(JX(46, Y, false) - 0.4f, Y, 46),
		};
		const TArray<FVector> Outs = {
			FVector(1, 0, 0), FVector(1, 0, 0), FVector(1, 0, 0), FVector(1, 0, 0), FVector(1, 0, 0.3f),
			FVector(0.6f, 0, 0.8f), FVector(0, 0, 1), FVector(-0.6f, 0, 0.8f), FVector(-1, 0, 0.3f), FVector(-1, 0, 0),
		};
		Tube(At(BODY, EMat::Gear), Pts, Outs, Fill(Pts.Num(), 0.45f), Fill(Pts.Num(), 1.7f), 4.f, 12);
		// Strap adjuster
		RoundBox(At(BODY, EMat::Metal), FVector(JX(33, Y) + 0.9f, Y, 33), FVector(0.35f, 2.0f, 0.6f), 0.25f);
	}
	{
		TArray<FVector> Pts, Outs;
		for (float Y = -11.f; Y <= 11.01f; Y += 2.75f) { Pts.Add(FVector(JX(41, Y) + 0.9f, Y, 41)); Outs.Add(FVector(1, 0, 0)); }
		Tube(At(BODY, EMat::Gear), Pts, Outs, Fill(Pts.Num(), 0.3f), Fill(Pts.Num(), 1.0f), 4.f, 10);
		RoundBox(At(BODY, EMat::Metal), FVector(JX(41, 0) + 1.3f, 0, 41), FVector(0.5f, 1.8f, 1.3f), 0.4f);
	}

	// Jetpack: pack body, lid, tanks, nozzles, vents and a status light
	GearBegin();
	{
		RoundBox(At(BODY, EMat::Gear), FVector(-16.3f, 0, 33), FVector(5.5f, 11.f, 14.f), 3.f);
		RoundBox(At(BODY, EMat::Jacket), FVector(-16.6f, 0, 47.3f), FVector(5.7f, 11.3f, 1.9f), 1.6f);
		RoundBox(At(BODY, EMat::JacketDark), FVector(-16.4f, 0, 19.8f), FVector(5.6f, 11.1f, 1.4f), 1.2f);
		const float TX = NozzleX, TY = NozzleY;
		for (int32 i = 0; i < 2; ++i)
		{
			const float Y = i == 0 ? TY : -TY;
			Capsule(At(BODY, EMat::Metal), FVector(TX, Y, 22.f), FVector(TX, Y, 44.f), 3.6f, 3.6f, 20);
			for (const float BZ : { 26.5f, 39.5f })
			{
				Loft(At(BODY, EMat::Gear), { KR(TX, Y, BZ - 1.1f, 3.4f), KR(TX, Y, BZ - 0.9f, 3.85f), KR(TX, Y, BZ + 0.9f, 3.85f), KR(TX, Y, BZ + 1.1f, 3.4f) }, 20, 2);
			}
			// Bell nozzle (outer wall, rim, inner wall)
			Loft(At(BODY, EMat::Metal), {
				KR(TX, Y, 20.5f, 0), KR(TX, Y, 20.f, 2.6f), KR(TX, Y, 17.5f, 2.0f), KR(TX, Y, 14.5f, 2.6f), KR(TX, Y, 12.f, 3.3f),
				KR(TX, Y, NozzleZ, 3.0f), KR(TX, Y, 13.5f, 2.4f), KR(TX, Y, 16.f, 1.4f), KR(TX, Y, 16.5f, 0) }, 20, 3);
		}
		for (const float VZ : { 24.5f, 27.f, 29.5f })
		{
			RoundBox(At(BODY, EMat::Metal), FVector(-21.8f, 0, VZ), FVector(0.3f, 6.5f, 0.45f), 0.2f);
		}
		RoundBox(At(BODY, EMat::Screen), FVector(-21.85f, 0, 41.f), FVector(0.25f, 4.f, 0.55f), 0.2f);
	}
	GearEnd();

	// ===================== Head (HeadPivot space: chin at Z = 0, face towards +X) =====================
	const float HN = 2.2f;
	const TArray<FSKey> Head = {
		// the jaw tapers to a narrower chin, and the lower face is kept short so the features sit mid-face
		K(5.5f, 0, 0.6f, 0, 0, 0, HN),
		K(4.6f, 0, 1.5f, 2.5f, 2.4f, 2.9f, 2.4f),
		K(3.1f, 0, 3.3f, 4.5f, 4.5f, 4.5f, 2.3f),
		K(1.8f, 0, 5.5f, 6.3f, 6.2f, 5.9f, HN),
		K(1.2f, 0, 8.f, 7.5f, 7.6f, 7.0f, HN),
		K(0.8f, 0, 11.f, 8.0f, 8.8f, 7.7f, HN),
		K(0.5f, 0, 14.f, 8.1f, 9.6f, 7.95f, HN),
		K(0.3f, 0, 17.f, 8.0f, 9.9f, 7.8f, HN),
		K(0.f, 0, 20.f, 7.2f, 9.4f, 7.4f, HN),
		K(-0.5f, 0, 22.5f, 5.6f, 7.8f, 6.0f, HN),
		K(-1.f, 0, 24.2f, 2.8f, 4.2f, 3.2f, HN),
		K(-1.2f, 0, 24.8f, 0, 0, 0, HN),
	};
	Loft(At(HEAD, EMat::Skin), Head, 40, 4);
	auto HX = [&](float Z, float Y) { return SurfX(ProfileAt(Head, Z), Y); };

	// Nose: low bridge, rounded tip, wide nostril wings
	Loft(At(HEAD, EMat::SkinSoft), {
		K(7.9f, 0, 14.6f, 0, 0, 0), K(8.15f, 0, 14.f, 0.4f, 0.6f, 0.6f), K(8.5f, 0, 12.8f, 0.6f, 0.9f, 0.75f),
		K(9.f, 0, 11.6f, 0.8f, 1.f, 0.9f), K(9.45f, 0, 10.6f, 0.95f, 1.1f, 1.2f), K(9.35f, 0, 9.95f, 0.75f, 1.1f, 1.7f),
		K(8.95f, 0, 9.5f, 0.5f, 0.9f, 1.45f), K(8.85f, 0, 9.2f, 0, 0, 0) }, 16, 3);

	// Lips
	for (const float LZ : { 7.45f, 6.6f })
	{
		const bool bUpper = LZ > 7.f;
		TArray<FVector> Pts, Outs;
		TArray<float> HT, HW;
		for (int32 j = -2; j <= 2; ++j)
		{
			const float Y = j * (bUpper ? 1.15f : 1.0f);
			Pts.Add(FVector(HX(LZ, Y) - 0.05f, Y, LZ + (bUpper ? 0.f : 0.08f * FMath::Abs(j))));
			Outs.Add(FVector(1, -0.15f * j, 0));
			const float W = 1.f - 0.18f * FMath::Abs(j) * FMath::Abs(j);
			HT.Add(0.5f * W + 0.05f);
			HW.Add((bUpper ? 0.38f : 0.45f) * W + 0.05f);
		}
		Tube(At(HEAD, EMat::Lips), Pts, Outs, HT, HW, 2.f, 10);
	}

	// Eyes, eyelids, brows, ears
	for (int32 i = 0; i < 2; ++i)
	{
		const float s = i == 0 ? 1.f : -1.f;
		const float Y = 3.15f * s, Z = 14.f;
		const float EX = HX(Z, Y);
		// Eyeball: a flattened white set into the socket, a large dark iris, pupil and a catchlight
		Ellipsoid(At(HEAD, EMat::EyeWhite), FVector(EX - 0.62f, Y, Z), FVector(0.98f, 1.95f, 1.2f), FRotator::ZeroRotator, 20, 10);
		Ellipsoid(At(HEAD, EMat::Iris), FVector(EX + 0.15f, Y - 0.08f * s, Z + 0.02f), FVector(0.2f, 0.76f, 0.76f), FRotator::ZeroRotator, 20, 8);
		Ellipsoid(At(HEAD, EMat::Pupil), FVector(EX + 0.27f, Y - 0.08f * s, Z + 0.02f), FVector(0.1f, 0.36f, 0.36f), FRotator::ZeroRotator, 14, 6);
		Ellipsoid(At(HEAD, EMat::EyeWhite), FVector(EX + 0.35f, Y - 0.08f * s + 0.22f, Z + 0.26f), FVector(0.04f, 0.12f, 0.12f), FRotator::ZeroRotator, 8, 4);
		// Upper lid (with the fold above it), lower lid, inner corner
		Ellipsoid(At(HEAD, EMat::SkinSoft), FVector(EX - 0.42f, Y, 15.3f), FVector(0.98f, 2.1f, 0.6f), FRotator(0, 0, -6.f * s), 20, 8);
		Ellipsoid(At(HEAD, EMat::SkinSoft), FVector(EX - 0.6f, Y, 13.02f), FVector(0.82f, 1.8f, 0.36f), FRotator(0, 0, -3.f * s), 16, 6);
		Ellipsoid(At(HEAD, EMat::SkinSoft), FVector(EX - 0.42f, Y - 1.68f * s, 14.1f), FVector(0.55f, 0.42f, 0.6f), FRotator::ZeroRotator, 10, 6);
		// Lash line along the edge of the upper lid, rising a little towards the outer corner
		{
			const TArray<FVector> Lash = {
				FVector(EX + 0.22f, Y - 1.45f * s, 14.3f), FVector(EX + 0.52f, Y - 0.5f * s, 14.72f),
				FVector(EX + 0.5f, Y + 0.55f * s, 14.74f), FVector(EX + 0.12f, Y + 1.7f * s, 14.46f) };
			Tube(At(HEAD, EMat::Brow), Lash, { FVector(1, -0.2f * s, 0), FVector(1, 0, 0), FVector(1, 0.1f * s, 0), FVector(0.8f, 0.5f * s, 0) },
				{ 0.09f, 0.12f, 0.12f, 0.08f }, { 0.1f, 0.14f, 0.14f, 0.09f }, 2.f, 8);
		}

		const TArray<FVector> Brow = {
			FVector(HX(16.6f, 1.3f * s) + 0.15f, 1.3f * s, 16.6f), FVector(HX(17.f, 3.2f * s) + 0.15f, 3.2f * s, 17.f), FVector(HX(16.7f, 5.1f * s) + 0.1f, 5.1f * s, 16.7f) };
		Tube(At(HEAD, EMat::Brow), Brow, { FVector(1, 0, 0), FVector(0.9f, 0.3f * s, 0), FVector(0.7f, 0.6f * s, 0) }, { 0.28f, 0.3f, 0.22f }, { 0.38f, 0.45f, 0.25f }, 2.f, 10);

		Ellipsoid(At(HEAD, EMat::Skin), FVector(-0.4f, 7.75f * s, 12.6f), FVector(1.8f, 0.7f, 2.9f), FRotator(-6.f, -14.f * s, 0), 16, 8);
		Ellipsoid(At(HEAD, EMat::Skin), FVector(-0.7f, 8.15f * s, 12.4f), FVector(1.0f, 0.45f, 1.7f), FRotator(-6.f, -14.f * s, 0), 12, 6);
	}

	// Hair: a shell that follows the skull from the hairline up, with soft strand ridges and a fringe
	{
		const int32 HU = 56, HV = 14;
		const TArray<FVector2D> Hairline = {
			{ 0, 21.3f }, { 20, 21.6f }, { 40, 20.6f }, { 55, 18.6f }, { 70, 16.4f }, { 85, 15.2f }, { 100, 15.f },
			{ 118, 12.6f }, { 140, 9.2f }, { 162, 7.4f }, { 180, 7.f } };
		const float PartA = 0.65f;   // side parting, on the left
		TArray<FVector> G;
		for (int32 v = 0; v <= HV; ++v)
		{
			const float s = float(v) / HV;
			for (int32 u = 0; u < HU; ++u)
			{
				const float A = 2.f * PI * u / HU;
				if (v == HV) { G.Add(FVector(-1.2f, 0.2f, 26.75f)); continue; }
				const float Deg = FMath::RadiansToDegrees(FMath::Abs(FMath::UnwindRadians(A)));
				const float H = Piecewise(Hairline, Deg);
				const float Z = FMath::Lerp(H, 24.6f, 1.f - FMath::Square(1.f - s));
				const FSKey Ring = ProfileAt(Head, Z);
				const FVector Pt = RingPoint(Ring, A);
				const FVector Side = (Pt - Ring.C).GetSafeNormal2D();
				const float Up = s * s;
				const FVector Dir = (Side * (1.f - Up) + FVector(0, 0, 1) * Up).GetSafeNormal();
				float T = -0.15f;
				if (v > 0)
				{
					// Fuller on top, thinner over the ears and nape; soft strand ridges; a groove at the parting
					const float Top = FMath::Clamp(FMath::Cos(A) * 0.5f + 0.5f, 0.f, 1.f);
					T = 0.75f + (0.9f + 0.6f * Top) * FMath::Sin(0.5f * PI * FMath::Min(1.f, s * 2.5f)) * FMath::Min(1.f, s * 3.f + 0.35f);
					T += 0.3f * FMath::Sin(A * 13.f + s * 7.f) * FMath::Min(1.f, s * 3.f) * (1.f - FMath::SmoothStep(0.6f, 0.95f, s));   // ridges fade out at the crown
					const float dA = FMath::UnwindRadians(A - PartA);
					T -= 0.7f * FMath::Exp(-FMath::Square(dA / 0.1f)) * FMath::SmoothStep(0.1f, 0.35f, s) * (1.f - FMath::SmoothStep(0.75f, 0.95f, s));
				}
				FVector Q = Pt + Dir * T;
				// Fringe: the front sweeps forward and over to the right
				const float Front = FMath::Max(0.f, FMath::Cos(A) - 0.5f) / 0.5f;
				if (v > 0) Q += FVector(1.0f, -0.7f, -1.1f) * Front * (1.f - s) * 1.3f;
				G.Add(Q);
			}
		}
		Surface(At(HEAD, EMat::Hair), G, HU, HV + 1);
	}

	// ===================== Legs =====================
	const TArray<FSKey> Thigh = {
		KR(0, 0, 7, 0), KR(0, 0, 5, 5.5f), K(0, 0, 2, 8.2f, 8.6f, 8.4f, 2.2f), K(0, 0, -6, 8.4f, 8.9f, 8.3f, 2.2f),
		K(0, 0, -18, 7.6f, 7.8f, 7.3f, 2.2f), K(0, 0, -30, 6.6f, 6.6f, 6.4f, 2.2f), K(0, 0, -40, 6.f, 6.f, 5.9f, 2.2f),
		KR(0, 0, -46, 5.4f), KR(0, 0, -49, 3.5f), KR(0, 0, -50, 0) };
	const TArray<FSKey> Shin = {
		KR(0, 0, 4, 0), KR(0, 0, 3, 4.f), K(0, 0, 1, 5.9f, 6.f, 5.8f, 2.2f), K(0, 0, -6, 5.9f, 6.6f, 5.7f, 2.2f),
		K(0, 0, -13, 5.6f, 7.f, 5.6f, 2.2f), K(0, 0, -22, 5.3f, 6.f, 5.3f, 2.2f), K(0, 0, -30, 5.2f, 5.3f, 5.2f, 2.2f),
		KR(0, 0, -35, 5.6f), KR(0, 0, -36.5f, 5.4f), KR(0, 0, -37, 0) };
	const TArray<FSKey> Foot = {
		KF(-8.3f, -40.5f, 0, 0, 0), KF(-7.6f, -40.8f, 3.6f, 3.6f, 3.4f), KF(-6.4f, -41.f, 5.4f, 5.f, 4.6f),
		KF(-3.f, -40.4f, 6.6f, 5.6f, 5.1f), KF(2.f, -41.4f, 5.4f, 4.6f, 5.2f), KF(8.f, -42.4f, 4.f, 3.6f, 5.5f),
		KF(13.5f, -43.1f, 3.1f, 2.9f, 5.6f), KF(18.f, -43.5f, 2.6f, 2.5f, 5.f), KF(21.f, -43.7f, 1.9f, 2.1f, 3.6f),
		KF(22.4f, -43.8f, 0, 0, 0) };
	const float SN = 5.f;
	const TArray<FSKey> Sole = {
		KF(-8.6f, -46.9f, 0, 0, 0, SN), KF(-8.f, -46.9f, 1.15f, 1.1f, 3.4f, SN), KF(-6.6f, -46.9f, 1.15f, 1.1f, 4.8f, SN),
		KF(-2.f, -46.9f, 1.15f, 1.1f, 5.3f, SN), KF(3.5f, -46.9f, 1.15f, 1.1f, 4.9f, SN), KF(9.f, -46.9f, 1.15f, 1.1f, 5.8f, SN),
		KF(14.f, -46.9f, 1.15f, 1.1f, 6.f, SN), KF(18.5f, -46.9f, 1.15f, 1.1f, 5.4f, SN), KF(21.6f, -46.9f, 1.15f, 1.1f, 3.9f, SN),
		KF(23.f, -46.9f, 0, 0, 0, SN) };

	for (int32 i = 0; i < 2; ++i)
	{
		const float s = i == 0 ? 1.f : -1.f;
		const int32 H = HIP + i, Kn = KNEE + i, An = ANK + i;   // the foot is modelled in knee space, then moved to the ankle
		Loft(At(H, EMat::Pants), Thigh, 28, 3);
		// Cargo pocket and flap on the outside of the thigh
		const float PY = ProfileAt(Thigh, -21.f).RS;
		RoundBox(At(H, EMat::Pants), FVector(0, s * (PY + 0.2f), -21.f), FVector(4.0f, 0.9f, 4.6f), 0.8f);
		RoundBox(At(H, EMat::JacketDark), FVector(0.1f, s * (PY + 0.65f), -16.f), FVector(4.3f, 0.7f, 1.1f), 0.5f);

		Loft(At(Kn, EMat::Pants), Shin, 28, 3);
		// Knee pad with a strap
		RoundBox(At(Kn, EMat::Gear), FVector(6.1f, 0, -3.5f), FVector(1.3f, 4.2f, 5.2f), 1.2f);
		Band(At(Kn, EMat::Gear), Shin, -8.6f, -10.f, 1.04f, 24);

		// Boot: shaft, foot, sole, laces, heel tab
		Loft(At(Kn, EMat::Boot), {
			KR(0, 0, -29, 0), KR(0, 0, -30, 4.6f), K(0.2f, 0, -31, 5.1f, 5.3f, 5.f), K(0.3f, 0, -35, 4.9f, 5.4f, 4.7f),
			K(0, 0, -38.5f, 5.2f, 5.9f, 4.9f), KR(-0.5f, 0, -41, 4.5f), KR(-0.5f, 0, -42, 0) }, 24, 3);
		Loft(At(An, EMat::Boot), Foot, 24, 4);
		Loft(At(An, EMat::Sole), Sole, 28, 3);
		for (const float LX : { 1.5f, 4.3f, 7.1f, 9.8f })
		{
			const FSKey R = ProfileAt(Foot, LX, 0);
			const float Top = R.C.Z + R.RF;
			RoundBox(At(An, EMat::Lace), FVector(LX, 0, Top + 0.1f), FVector(0.35f, 2.5f, 0.3f), 0.15f, FRotator(-14.f, 0, 0), 2.f, 10);
		}
		RoundBox(At(An, EMat::Sole), FVector(-7.4f, 0, -40.5f), FVector(0.5f, 1.4f, 2.6f), 0.4f);
	}

	// ===================== Arms =====================
	const TArray<FSKey> Fore = {
		KR(0, 0, 4.5f, 0), KR(0, 0, 3.5f, 3.8f), K(0, 0, 1.5f, 5.f, 5.f, 4.9f), K(0.2f, 0, -5, 5.1f, 5.f, 5.2f),
		K(0.2f, 0, -12, 4.6f, 4.5f, 4.6f), K(0, 0, -19, 4.2f, 4.1f, 4.2f), KR(0, 0, -22, 4.f), KR(0, 0, -23.2f, 3.f), KR(0, 0, -23.6f, 0) };

	for (int32 i = 0; i < 2; ++i)
	{
		const float s = i == 0 ? 1.f : -1.f;
		const int32 Sh = SHO + i, El = ELB + i;

		const TArray<FSKey> Upper = {
			KR(0, s * 0.4f, 5.2f, 0), KR(0, s * 0.6f, 4.5f, 3.4f), K(0, s * 0.8f, 2.8f, 5.9f, 5.9f, 5.8f, 2.2f), K(0, s * 0.8f, 0.f, 6.7f, 6.6f, 6.7f, 2.2f),
			K(0.2f, s * 0.6f, -5, 6.5f, 6.4f, 6.4f, 2.2f), K(0.3f, 0, -13, 5.9f, 5.8f, 5.6f, 2.2f), K(0.2f, 0, -21, 5.4f, 5.3f, 5.2f, 2.2f),
			K(0, 0, -27, 5.1f, 5.f, 5.f, 2.2f), KR(0, 0, -31, 3.8f), KR(0, 0, -32.5f, 0) };
		Loft(At(Sh, EMat::Jacket), Upper, 28, 3);
		Band(At(Sh, EMat::Stripe), Upper, -9.f, -11.2f, 1.03f, 28);
		Band(At(Sh, EMat::JacketDark), Upper, -12.f, -12.6f, 1.025f, 28);

		Loft(At(El, EMat::Jacket), Fore, 24, 3);
		Band(At(El, EMat::JacketDark), Fore, -18.6f, -22.4f, 1.07f, 24);
		Capsule(At(El, EMat::Skin), FVector(0, 0, -21.f), FVector(0, 0, -26.f), 2.6f, 2.5f, 16);

		// Hand: palm faces the body (-s * Y), fingers curl towards it
		Loft(At(El, EMat::Skin), {
			K(0.2f, 0, -25.f, 0, 0, 0, 2.4f), K(0.2f, 0, -25.6f, 2.2f, 2.1f, 1.1f, 2.4f), K(0.3f, 0, -27.f, 3.f, 2.9f, 1.45f, 2.4f),
			K(0.4f, -s * 0.1f, -30.f, 3.6f, 3.4f, 1.6f, 2.4f), K(0.4f, -s * 0.2f, -33.f, 3.7f, 3.5f, 1.4f, 2.4f),
			K(0.4f, -s * 0.3f, -34.6f, 3.3f, 3.2f, 1.15f, 2.4f), K(0.4f, -s * 0.3f, -35.3f, 0, 0, 0, 2.4f) }, 20, 3);
		static const float FingerX[4] = { 2.6f, 0.85f, -0.9f, -2.55f };
		static const float FingerL[4] = { 0.95f, 1.f, 0.95f, 0.78f };
		static const float FingerR[4] = { 0.78f, 0.8f, 0.76f, 0.66f };
		for (int32 f = 0; f < 4; ++f)
		{
			const float L = FingerL[f], R = FingerR[f];
			const FVector P0(FingerX[f] + 0.4f, -s * 0.3f, -33.6f);
			const FVector P1 = P0 + FVector(0, -s * 1.2f, -3.7f) * L;
			const FVector P2 = P1 + FVector(0, -s * 1.9f, -2.5f) * L;
			Capsule(At(El, EMat::Skin), P0, P1, R, R * 0.93f, 10);
			Capsule(At(El, EMat::Skin), P1, P2, R * 0.93f, R * 0.82f, 10);
		}
		Capsule(At(El, EMat::Skin), FVector(2.9f, -s * 0.6f, -27.2f), FVector(4.4f, -s * 1.6f, -29.8f), 1.05f, 0.95f, 10);
		Capsule(At(El, EMat::Skin), FVector(4.4f, -s * 1.6f, -29.8f), FVector(4.7f, -s * 2.4f, -32.2f), 0.95f, 0.82f, 10);

		// Wrist computer on the left forearm
		if (i == 0)
		{
			GearBegin();
			Band(At(El, EMat::Gear), Fore, -12.8f, -17.6f, 1.09f, 24);
			RoundBox(At(El, EMat::Gear), FVector(0, s * 4.9f, -15.2f), FVector(2.2f, 0.7f, 2.6f), 0.6f);
			RoundBox(At(El, EMat::Screen), FVector(0, s * 5.55f, -15.2f), FVector(1.7f, 0.12f, 2.0f), 0.3f);
			GearEnd();
		}
	}

	// The head is modelled a little tall; squash it to adult proportions (normals use the inverse scale)
	{
		const FVector3f HS(1.f, 1.04f, 0.88f);
		for (int32 m = 0; m < NM; ++m)
		{
			for (FB::FTri& T : At(HEAD, EMat(m)).Tris)
			{
				for (int32 k = 0; k < 3; ++k)
				{
					T.P[k] *= HS;
					T.N[k] = (T.N[k] / HS).GetSafeNormal();
				}
			}
		}
	}

	// Feet: from knee space into ankle space
	for (int32 Pi : { int32(ANK), int32(ANK + 1) })
	{
		for (int32 m = 0; m < NM; ++m)
		{
			for (FB::FTri& T : At(Pi, EMat(m)).Tris)
			{
				for (int32 k = 0; k < 3; ++k) T.P[k].Z -= AnkleZ;
			}
		}
	}

	if (bGearOnly)
	{
		for (int32 k = 0; k < Bs.Num(); ++k)
		{
			TArray<FB::FTri> Kept;
			for (const FIntPoint& Rg : GearRanges[k]) for (int32 t = Rg.X; t < Rg.Y; ++t) Kept.Add(Bs[k].Tris[t]);
			// the skinned body's back sits a little further out than the sculpted jacket's
			if (k / NM == BODY) for (FB::FTri& T : Kept) for (FVector3f& V : T.P) V.X -= GearBackShift;
			Bs[k].Tris = MoveTemp(Kept);
			Bs[k].SectionMarks.Reset();
		}
	}

	// ===================== Build one mesh per (joint, material) =====================
	for (int32 Pi = 0; Pi < NPIV; ++Pi)
	{
		if (!Piv[Pi]) continue;
		for (int32 m = 0; m < NM; ++m)
		{
			const FB& B = Bs[Pi * NM + m];
			if (B.Tris.Num() == 0) continue;
			FPart Part;
			Part.Pivot = Piv[Pi];
			Part.Mat = EMat(m);
			Part.Mesh = B.Build(Outer, MakeUniqueObjectName(Outer, UStaticMesh::StaticClass(), TEXT("HumanMesh")), nullptr, false);
			Out.Add(Part);
		}
	}
}
} // namespace HumanBody

