// Glide wings: a pair of feathered wings that unfold from the jetpack while Space is held in mid-air.
//
// Each wing is two meshes built here from individual feathers, the way a bird's wing is laid out:
//   * the arm (shoulder to wrist): secondaries along the trailing edge, two rows of coverts over their roots
//     and a row of small marginal feathers rounding the leading edge;
//   * the hand (wrist outwards, its own joint so it can fold): primaries fanning out from straight back to
//     almost sideways, with their own coverts. The outer primaries carry the blue wing tip.
// Every feather is a cupped, drooping blade with a narrow outer vane and a wide inner one, a raised quill on
// top and its own underside, so the wing looks right from above, below and edge-on.

#include "PlanetCharacter.h"
#include "HumanBody.h"
#include "LowPolyMeshBuilder.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace PlanetWingDetail
{
	constexpr float ArmLen = 55.f;          // shoulder joint to wrist (cm)
	enum ESection : int32 { SecFeather = 0, SecTip = 1, SecQuill = 2 };

	struct FFeather
	{
		FVector2D Base;          // root of the quill in the wing plane (X forward, Y out towards the tip)
		float Angle;             // degrees from straight back (-X) towards the tip (+Y)
		float Len;
		float Width;
		float Z;                 // layer height: later rows lie on top
		float Droop = 0.05f;     // tip sags by this fraction of the length
		float TipFrom = 2.f;     // fraction of the length where the coloured tip starts (>1: none)
		bool bQuill = false;
	};

	/** Half-width multiplier along a feather: a narrow root, a long even vane and a rounded tip. */
	float Profile(float T)
	{
		float W = T < 0.1f ? 0.45f + 0.55f * T / 0.1f : 1.f;
		if (T > 0.68f)
		{
			const float K = (T - 0.68f) / 0.32f;
			W *= FMath::Sqrt(FMath::Max(0.f, 1.f - K * K));
		}
		return W * (1.f - 0.12f * T);
	}

	void AddFeather(FLowPolyMeshBuilder& B, const FFeather& F, float Side)
	{
		constexpr int32 NR = 10;
		constexpr int32 NC = 5;
		static const float Us[NC] = { -1.f, -0.5f, 0.f, 0.5f, 1.f };   // inner vane edge .. quill .. outer vane edge
		const float Rad = FMath::DegreesToRadians(F.Angle);
		const FVector2D Dir(-FMath::Cos(Rad), FMath::Sin(Rad));
		const FVector2D Perp(Dir.Y, -Dir.X);                            // towards the leading edge / wing tip

		auto At = [&](float T, float U)
		{
			const float Pr = Profile(T);
			const float Half = F.Width * Pr * (U > 0.f ? 0.36f : 0.64f);
			const FVector2D XY = F.Base + Dir * (F.Len * T) + Perp * (Half * U);
			const float Z = F.Z - F.Droop * F.Len * T * T - 0.06f * F.Width * U * U * Pr;
			return FVector(XY.X, XY.Y * Side, Z);
		};

		FVector G[NR + 1][NC];
		FVector N[NR + 1][NC];
		for (int32 k = 0; k <= NR; ++k)
		{
			for (int32 c = 0; c < NC; ++c) G[k][c] = At(float(k) / NR, Us[c]);
		}
		for (int32 k = 0; k <= NR; ++k)
		{
			// At the very tip the row collapses to a point: borrow the normals of the row before it
			const int32 kk = FMath::Min(k, NR - 1);
			for (int32 c = 0; c < NC; ++c)
			{
				const FVector DT = G[FMath::Min(kk + 1, NR)][c] - G[FMath::Max(kk - 1, 0)][c];
				const FVector DU = G[kk][FMath::Min(c + 1, NC - 1)] - G[kk][FMath::Max(c - 1, 0)];
				FVector Nm = FVector::CrossProduct(DT, DU).GetSafeNormal();
				if (Nm.IsNearlyZero()) Nm = FVector::UpVector;
				if (Nm.Z < 0.f) Nm = -Nm;
				N[k][c] = Nm;
			}
		}

		int32 Current = -1;
		auto Use = [&](int32 S) { if (S != Current) { B.SetSection(S); Current = S; } };

		// Upper and lower faces (the lower one a hair below, facing down)
		for (int32 Face = 0; Face < 2; ++Face)
		{
			const float Sg = Face == 0 ? 1.f : -1.f;
			const float Off = Face == 0 ? 0.f : -0.2f;
			for (int32 k = 0; k < NR; ++k)
			{
				Use((k + 0.5f) / NR >= F.TipFrom ? SecTip : SecFeather);
				for (int32 c = 0; c + 1 < NC; ++c)
				{
					const FVector P00 = G[k][c] + N[k][c] * Off, P01 = G[k][c + 1] + N[k][c + 1] * Off;
					const FVector P10 = G[k + 1][c] + N[k + 1][c] * Off, P11 = G[k + 1][c + 1] + N[k + 1][c + 1] * Off;
					const FVector N00 = N[k][c] * Sg, N01 = N[k][c + 1] * Sg, N10 = N[k + 1][c] * Sg, N11 = N[k + 1][c + 1] * Sg;
					B.AddTriN(P00, P10, P11, N00, N10, N11, FLinearColor::White);
					B.AddTriN(P00, P11, P01, N00, N11, N01, FLinearColor::White);
				}
			}
		}

		// The quill: a thin raised strip down the middle of the upper face
		if (F.bQuill)
		{
			Use(SecQuill);
			constexpr int32 Mid = NC / 2;
			for (int32 k = 0; k < NR - 1; ++k)
			{
				const float W0 = 0.45f * (1.f - 0.6f * k / NR), W1 = 0.45f * (1.f - 0.6f * (k + 1) / NR);
				const FVector S0(Perp.X, Perp.Y * Side, 0.f);
				const FVector A0 = G[k][Mid] + N[k][Mid] * 0.12f, A1 = G[k + 1][Mid] + N[k + 1][Mid] * 0.12f;
				const FVector P00 = A0 - S0 * W0, P01 = A0 + S0 * W0, P10 = A1 - S0 * W1, P11 = A1 + S0 * W1;
				B.AddTriN(P00, P10, P11, N[k][Mid], N[k + 1][Mid], N[k + 1][Mid], FLinearColor::White);
				B.AddTriN(P00, P11, P01, N[k][Mid], N[k + 1][Mid], N[k][Mid], FLinearColor::White);
			}
		}
	}

	/** The arm: shoulder (Y = 0) to wrist (Y = ArmLen). */
	void BuildArm(FLowPolyMeshBuilder& B, float Side)
	{
		// Secondaries along the trailing edge; the innermost (tertials) a little shorter
		for (int32 i = 0; i < 9; ++i)
		{
			const float T = i / 8.f;
			FFeather F;
			F.Base = FVector2D(0.f, 3.f + T * (ArmLen - 3.f));
			F.Angle = 4.f + 12.f * T;
			F.Len = i == 0 ? 34.f : i == 1 ? 38.f : 40.f + 6.f * T;
			F.Width = 12.5f;
			F.Z = 0.12f * i;
			F.TipFrom = 0.86f;
			F.bQuill = true;
			AddFeather(B, F, Side);
		}
		// Greater coverts over the roots of the secondaries
		for (int32 i = 0; i < 10; ++i)
		{
			const float T = i / 9.f;
			FFeather F;
			F.Base = FVector2D(5.f, 1.f + T * (ArmLen - 1.f));
			F.Angle = 6.f + 12.f * T;
			F.Len = 21.f;
			F.Width = 10.f;
			F.Z = 1.5f + 0.08f * i;
			F.Droop = 0.03f;
			AddFeather(B, F, Side);
		}
		// Lesser coverts
		for (int32 i = 0; i < 12; ++i)
		{
			const float T = i / 11.f;
			FFeather F;
			F.Base = FVector2D(9.f, T * ArmLen);
			F.Angle = 8.f + 12.f * T;
			F.Len = 12.f;
			F.Width = 8.f;
			F.Z = 2.7f + 0.06f * i;
			F.Droop = 0.02f;
			AddFeather(B, F, Side);
		}
		// Marginal coverts round off the leading edge
		for (int32 i = 0; i < 12; ++i)
		{
			const float T = i / 11.f;
			FFeather F;
			F.Base = FVector2D(12.5f, T * (ArmLen + 2.f));
			F.Angle = 10.f + 10.f * T;
			F.Len = 7.5f;
			F.Width = 7.f;
			F.Z = 3.6f + 0.05f * i;
			F.Droop = 0.f;
			AddFeather(B, F, Side);
		}
	}

	/** The hand: wrist (its origin) outwards. */
	void BuildHand(FLowPolyMeshBuilder& B, float Side)
	{
		// Primaries fan from nearly straight back to nearly sideways; the outermost is a little shorter
		for (int32 j = 0; j < 10; ++j)
		{
			FFeather F;
			F.Base = FVector2D(2.f - 0.2f * j, 3.2f * j);
			F.Angle = 16.f + 6.2f * j;
			F.Len = j == 9 ? 57.f : 44.f + 2.2f * j;
			F.Width = 11.f - 0.3f * j;
			F.Z = 1.1f + 0.12f * j;
			F.Droop = 0.06f;
			F.TipFrom = 0.62f - 0.015f * j;
			F.bQuill = true;
			AddFeather(B, F, Side);
		}
		// Primary coverts
		for (int32 j = 0; j < 9; ++j)
		{
			FFeather F;
			F.Base = FVector2D(6.f, 3.6f * j);
			F.Angle = 14.f + 6.5f * j;
			F.Len = 20.f + 0.6f * j;
			F.Width = 9.f;
			F.Z = 2.7f + 0.08f * j;
			F.Droop = 0.03f;
			AddFeather(B, F, Side);
		}
		// Small feathers along the leading edge of the hand
		for (int32 j = 0; j < 8; ++j)
		{
			FFeather F;
			F.Base = FVector2D(10.f - 0.4f * j, 4.f * j);
			F.Angle = 18.f + 6.f * j;
			F.Len = 10.f;
			F.Width = 7.f;
			F.Z = 3.7f + 0.05f * j;
			F.Droop = 0.f;
			AddFeather(B, F, Side);
		}
	}

	FQuat AboutX(float Deg) { return FQuat(FVector::ForwardVector, FMath::DegreesToRadians(Deg)); }
	FQuat AboutY(float Deg) { return FQuat(FVector::RightVector, FMath::DegreesToRadians(Deg)); }
	FQuat AboutZ(float Deg) { return FQuat(FVector::UpVector, FMath::DegreesToRadians(Deg)); }
}

void APlanetCharacter::BuildGlideWings(UMaterialInterface* Lit)
{
	using namespace PlanetWingDetail;
	auto Mat = [this, Lit](const FLinearColor& Color, float Rough)
	{
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Lit, this);
		MID->SetVectorParameterValue(TEXT("Color"), Color);
		MID->SetScalarParameterValue(TEXT("Roughness"), Rough);
		MID->SetScalarParameterValue(TEXT("Metallic"), 0.f);
		return MID;
	};
	// Off-white feathers, a blue wing tip that goes with the jacket, grey quills
	const TArray<UMaterialInterface*> Mats = {
		Mat(FLinearColor(0.80f, 0.81f, 0.82f), 0.75f),
		Mat(FLinearColor(0.10f, 0.25f, 0.46f), 0.65f),
		Mat(FLinearColor(0.42f, 0.45f, 0.50f), 0.6f) };

	for (int32 i = 0; i < WingMeshes.Num(); ++i)
	{
		const float Side = i < 2 ? 1.f : -1.f;
		const bool bHand = (i % 2) == 1;
		FLowPolyMeshBuilder B;
		if (bHand) BuildHand(B, Side); else BuildArm(B, Side);
		WingMeshes[i]->SetStaticMesh(B.Build(this, *FString::Printf(TEXT("GlideWing_%s_%s"), Side > 0.f ? TEXT("L") : TEXT("R"), bHand ? TEXT("Hand") : TEXT("Arm")), Mats, false));
		WingMeshes[i]->SetVisibility(false);
	}
	UpdateGlideWings(0.f, false);
}

void APlanetCharacter::UpdateGlideWings(float DeltaSeconds, bool bGliding)
{
	using namespace PlanetWingDetail;
	// 0 = folded flat against the back and shrunk into the pack, 1 = spread
	const float A = FMath::SmoothStep(0.05f, 0.95f, GlideBlend);
	const bool bShow = A > 0.01f;
	const float Time = GetGameTimeSinceCreation();
	// A slow breathing of the feathers in the air stream, the hand a beat behind the arm
	const float Ripple = bGliding ? FMath::Sin(Time * 3.1f) : 0.f;
	const float RippleHand = bGliding ? FMath::Sin(Time * 3.1f - 0.7f) : 0.f;
	// Bank into turns: the wing on the outside of the turn lifts
	const float Yaw = GetActorRotation().Yaw;
	const float YawRate = DeltaSeconds > 0.f ? FMath::FindDeltaAngleDegrees(LastWingYaw, Yaw) / DeltaSeconds : 0.f;
	LastWingYaw = Yaw;
	WingBank = FMath::FInterpTo(WingBank, bGliding ? FMath::Clamp(YawRate / 90.f, -1.f, 1.f) : 0.f, DeltaSeconds, 3.f);

	USceneComponent* Roots[2] = { WingL, WingR };
	USceneComponent* Hands[2] = { WingHandL, WingHandR };
	for (int32 s = 0; s < 2; ++s)
	{
		const float Side = s == 0 ? 1.f : -1.f;
		const float Sweep = FMath::Lerp(78.f, 8.f, A);                     // back along the body .. nearly square
		const float Dihedral = FMath::Lerp(58.f, 9.f, A) + 2.5f * Ripple + 7.f * WingBank * Side;
		const float Attack = FMath::Lerp(0.f, -5.f, A);                    // leading edge up a little
		Roots[s]->SetRelativeRotation(AboutZ(Side * Sweep) * AboutX(Side * Dihedral) * AboutY(Attack));
		Roots[s]->SetRelativeScale3D(FVector(FMath::Lerp(0.3f, 1.f, A)));
		const float Fold = FMath::Lerp(165.f, -6.f, A);                    // hand tucked back under the arm .. spread
		Hands[s]->SetRelativeRotation(AboutZ(Side * Fold) * AboutX(Side * (FMath::Lerp(0.f, 7.f, A) + 3.5f * RippleHand)));
		for (int32 k = 0; k < 2; ++k)
		{
			UStaticMeshComponent* M = WingMeshes[s * 2 + k];
			if (M->IsVisible() != bShow) M->SetVisibility(bShow);
		}
	}
}
