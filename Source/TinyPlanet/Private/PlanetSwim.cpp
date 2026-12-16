// Swimming. Once the sea is deeper than about chest height the explorer floats at the surface:
//  - idle: treading water upright, hands sculling in front of the chest, legs doing an eggbeater kick;
//  - moving: front crawl lying flat, with the arm cycle driven by two-bone IK along a real stroke path
//    (entry, catch, pull, push, high-elbow recovery), body roll, a breath every cycle and a 6-beat kick.
// Ripples and foam are pooled flat meshes lying on the sea surface; splashes throw up drops (one instanced mesh).

#include "PlanetCharacter.h"
#include "PlanetMovementComponent.h"
#include "PlanetWorld.h"
#include "LowPolyMeshBuilder.h"
#include "Components/StaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace PlanetSwimDetail
{
	/** Sea-bed depth (cm) where the explorer starts swimming / stands up again (hysteresis). */
	constexpr float EnterDepth = 135.f;
	constexpr float ExitDepth = 115.f;
	constexpr float CapsuleHalf = 90.f;      // feet are this far below the capsule centre
	constexpr float UpperArm = 28.f;         // shoulder -> elbow
	constexpr float ForeArm = 31.f;          // elbow -> middle of the palm
	constexpr int32 NumFx = 18;

	/** One key of the front-crawl hand path, relative to the shoulder, for a swimmer lying face down:
	 *  F = towards the head, D = down into the water, O = outwards. */
	struct FStrokeKey { float P, F, D, O; };
	const FStrokeKey Stroke[] = {
		{ 0.00f,  40.f,   1.f,  7.f },   // hand enters in front of the shoulder, fingers first
		{ 0.10f,  54.f,   9.f,  7.f },   // reaches forward under the surface
		{ 0.24f,  46.f,  31.f,  9.f },   // catch: forearm drops, elbow stays high
		{ 0.38f,  20.f,  43.f,  3.f },   // pull under the chest
		{ 0.52f, -14.f,  39.f,  0.f },   // under the belly
		{ 0.61f, -42.f,  18.f,  8.f },   // push past the hip
		{ 0.68f, -44.f,  -7.f, 14.f },   // hand leaves the water at the thigh
		{ 0.80f,  -8.f, -13.f, 27.f },   // recovery: elbow high, hand low and close to the water
		{ 0.92f,  24.f, -10.f, 16.f },   // swings forward
	};
	constexpr int32 NumStroke = UE_ARRAY_COUNT(Stroke);

	/** Hand position along the stroke at phase P (0..1), smooth and periodic (Catmull-Rom). */
	FVector StrokeAt(float P)
	{
		P = FMath::Frac(P);
		int32 i = NumStroke - 1;
		for (int32 k = 0; k < NumStroke; ++k)
		{
			const float P1 = k + 1 < NumStroke ? Stroke[k + 1].P : 1.f;
			if (P >= Stroke[k].P && P < P1) { i = k; break; }
		}
		auto Key = [](int32 k) { const FStrokeKey& S = Stroke[(k + NumStroke) % NumStroke]; return FVector(S.F, S.D, S.O); };
		const float P0 = Stroke[i].P, P1 = i + 1 < NumStroke ? Stroke[i + 1].P : 1.f;
		const float T = (P - P0) / FMath::Max(P1 - P0, 1e-3f);
		const FVector A = Key(i - 1), B = Key(i), C = Key(i + 1), D = Key(i + 2);
		const float T2 = T * T, T3 = T2 * T;
		return 0.5f * ((2.f * B) + (C - A) * T + (2.f * A - 5.f * B + 4.f * C - D) * T2 + (3.f * B - A - 3.f * C + D) * T3);
	}

	/** Smooth 0..1..0 bump over [A, B]. */
	float Bump(float X, float A, float B)
	{
		const float T = FMath::Clamp((X - A) / (B - A), 0.f, 1.f);
		return FMath::Square(FMath::Sin(PI * T));
	}

	/** Did a looping 0..1 phase pass Mark between two frames? */
	bool Crossed(float Prev, float Now, float Mark)
	{
		if (Now >= Prev) return Prev < Mark && Now >= Mark;
		return Prev < Mark || Now >= Mark;   // wrapped
	}
}

// ------------------------------------------------------------------------------------------
// State
// ------------------------------------------------------------------------------------------

void APlanetCharacter::SetSwimming(bool bSwim)
{
	if (bSwimming == bSwim) return;
	UCharacterMovementComponent* M = GetCharacterMovement();
	const FVector Up = -M->GetGravityDirection();
	const float Vr = FVector::DotProduct(M->Velocity, Up);
	bSwimming = bSwim;
	bJetpackHold = false;
	if (bSwim)
	{
		// Splash down: the water soaks up most of the fall
		M->Velocity = FVector::VectorPlaneProject(M->Velocity, Up) * 0.5f + Up * Vr * 0.2f;
		M->SetMovementMode(MOVE_Flying);
		SwimBlend = FMath::Min(SwimBlend, 0.3f);
		if (Vr < -120.f)
		{
			const float Big = FMath::Clamp(-Vr / 900.f, 0.25f, 1.2f);
			SpawnWaterFx(GetActorLocation(), true, 20.f, 70.f + 50.f * Big, 1.1f, 0.6f);
			SpawnWaterFx(GetActorLocation(), false, 30.f, 130.f + 80.f * Big, 1.9f, 0.4f);
			SpawnSplash(GetActorLocation(), Big);
		}
	}
	else
	{
		M->SetMovementMode(MOVE_Falling);
		if (Vr > 250.f) SpawnSplash(GetActorLocation(), 0.3f);   // leaping out
	}
	ApplySpeeds();
}

void APlanetCharacter::UpdateSwimming(float DeltaSeconds)
{
	using namespace PlanetSwimDetail;
	UPlanetMovementComponent* M = GetPlanetMovement();
	const APlanetWorld* P = M ? M->GetPlanet() : nullptr;
	if (!P || DrivenCar)
	{
		bSwimming = false;
		TickWaterFx(DeltaSeconds);
		TickDrops(DeltaSeconds);
		return;
	}

	const FVector Center = P->GetPlanetCenter();
	const FVector Loc = GetActorLocation();
	const FVector Up = (Loc - Center).GetSafeNormal();
	const float H = (Loc - Center).Size() - P->GetRadius();   // capsule centre above sea level
	const float Depth = -P->GetGroundHeight(Loc);              // sea bed below sea level
	const float Vr = FVector::DotProduct(M->Velocity, Up);

	if (!bSwimming)
	{
		const bool bInWater = Depth > EnterDepth && H < SwimFloatHeight + 22.f;
		// A jetpack flight only ends in the sea when coming down into it
		// and a leap out of the water isn't caught again on its way up
		if (bInWater && Vr < 50.f && (!IsFlyingMode() || Vr < -50.f || VerticalInput < -0.1f)) SetSwimming(true);
	}
	else if (Depth < ExitDepth)
	{
		SetSwimming(false);   // feet touch the bottom: wade out
	}

	if (bSwimming)
	{
		// Float at the waterline: ease the height to the surface directly
		// (flying-mode braking would eat a velocity-based spring)
		const float Step = (SwimFloatHeight - H) * FMath::Clamp(DeltaSeconds * 4.f, 0.f, 1.f);
		AddActorWorldOffset(Up * Step, true);
		M->Velocity = FVector::VectorPlaneProject(M->Velocity, Up);
	}

	const bool bWading = !bSwimming && M->IsMovingOnGround() && Depth > 30.f && H - CapsuleHalf < -20.f;
	EmitSwimFx(DeltaSeconds, Depth, bWading);
	TickWaterFx(DeltaSeconds);
	TickDrops(DeltaSeconds);
}

// ------------------------------------------------------------------------------------------
// Animation
// ------------------------------------------------------------------------------------------

void APlanetCharacter::ArmIK(int32 Side, const FVector& Target, const FVector& Pole, FQuat& OutArm, FQuat& OutElbow) const
{
	using namespace PlanetSwimDetail;
	const float L1 = UpperArm, L2 = ForeArm;
	FVector N = Target.GetSafeNormal();
	if (N.IsNearlyZero()) N = FVector(0, 0, -1);
	const float Dist = FMath::Clamp(Target.Size(), FMath::Abs(L1 - L2) + 2.f, (L1 + L2) * 0.985f);

	// Elbow on the circle of reach, turned towards the pole
	FVector Q = Pole - N * FVector::DotProduct(Pole, N);
	if (!Q.Normalize()) Q = FVector::CrossProduct(N, FVector(0, 1, 0)).GetSafeNormal();
	const float CosA = FMath::Clamp((L1 * L1 + Dist * Dist - L2 * L2) / (2.f * L1 * Dist), -1.f, 1.f);
	const float SinA = FMath::Sqrt(1.f - CosA * CosA);
	const FVector Elbow = (N * CosA + Q * SinA) * L1;
	const FVector D = Elbow / L1;                                  // upper arm direction
	const FVector F = (N * Dist - Elbow).GetSafeNormal();          // forearm direction
	const float Phi = FMath::Acos(FMath::Clamp(FVector::DotProduct(D, F), -1.f, 1.f));
	FVector B = F - D * FVector::DotProduct(F, D);                 // the side the elbow bends towards
	if (!B.Normalize()) { B = Q - D * FVector::DotProduct(Q, D); B.Normalize(); }

	// The arm hangs along -Z of its joint and the elbow flexes towards +X: line those up with D and B
	OutArm = FRotationMatrix::MakeFromZX(-D, B).ToQuat();
	OutElbow = FRotator(FMath::RadiansToDegrees(Phi), 0.f, 0.f).Quaternion();
}

void APlanetCharacter::PoseSwimming(float DeltaSeconds, float GroundSpeed)
{
	using namespace PlanetSwimDetail;

	// 0 = treading water upright, 1 = front crawl lying flat
	SwimBlend = FMath::FInterpTo(SwimBlend, FMath::Clamp(GroundSpeed / (SwimSpeed * 0.55f), 0.f, 1.f), DeltaSeconds, 2.5f);
	const float A = SwimBlend;
	const float Effort = FMath::Clamp(GroundSpeed / SwimSpeed, 0.f, 1.6f);

	// Front crawl: about one arm cycle per 2.4 m swum (2.4 m/s -> 1 cycle/s)
	PrevCycle = SwimCycle;
	SwimCycle = FMath::Frac(SwimCycle + DeltaSeconds * FMath::Max(GroundSpeed / 240.f, A > 0.05f ? 0.35f : 0.f));
	TreadCycle = FMath::Frac(TreadCycle + DeltaSeconds * 0.8f);

	USceneComponent* Arm[2] = { ArmL, ArmR };
	USceneComponent* Elbow[2] = { ElbowL, ElbowR };
	USceneComponent* Leg[2] = { LegL, LegR };
	USceneComponent* Knee[2] = { KneeL, KneeR };
	USceneComponent* Ankle[2] = { AnkleL, AnkleR };

	const float Th = 2.f * PI * TreadCycle;
	for (int32 i = 0; i < 2; ++i)
	{
		const float s = i == 0 ? 1.f : -1.f;   // joint side: +1 on +Y

		// ---- Treading (BodyPivot upright: +X chest, +Z head) ----
		// Hands scull in a flat figure eight in front of the chest, palms down
		const float Sc = Th * 1.25f;
		FQuat TArm, TElbow;
		ArmIK(i, FVector(30.f + 4.f * FMath::Cos(Sc), s * (17.f + 11.f * FMath::Sin(Sc)), -26.f + 2.f * FMath::Sin(2.f * Sc)),
			FVector(-0.6f, s * 0.55f, -1.f), TArm, TElbow);
		TElbow = TElbow * FRotator(0.f, -s * (85.f + 28.f * FMath::Cos(Sc)), 0.f).Quaternion();   // palm pitch follows the sweep
		// Eggbeater: thighs forward and apart, lower legs circling in turn
		const float K = Th + (i == 0 ? 0.f : PI);
		const FQuat TLeg = FRotator(50.f + 7.f * FMath::Sin(K), 0.f, -s * (26.f + 5.f * FMath::Cos(K))).Quaternion();
		const FQuat TKnee = FRotator(-(86.f + 20.f * FMath::Cos(K)), 0.f, 0.f).Quaternion();
		const FQuat TAnkle = FRotator(-12.f + 16.f * FMath::Sin(K + 0.8f), 0.f, 0.f).Quaternion();

		// ---- Front crawl (BodyPivot face down: +X points to the sea bed, +Z ahead) ----
		const float Ph = FMath::Frac(SwimCycle + (i == 0 ? 0.f : 0.5f));
		const FVector H = StrokeAt(Ph);
		FQuat CArm, CElbow;
		// Elbow kept high and to the side: under water for the catch, above the hand in the recovery
		const float Rec = Bump(Ph, 0.64f, 1.0f);
		ArmIK(i, FVector(H.Y, s * H.Z, H.X), FVector(-1.f, s * FMath::Lerp(0.7f, 1.0f, Rec), FMath::Lerp(-0.15f, -0.4f, Rec)), CArm, CElbow);
		// Palm turns to face back through the pull, thumb leads out of the water
		const float Twist = 55.f + 30.f * Bump(Ph, 0.15f, 0.62f);
		CElbow = CElbow * FRotator(0.f, s * Twist, 0.f).Quaternion();
		// 6-beat flutter kick from the hips; knees bend as each downbeat starts, ankles whip through
		const float Kick = 2.f * PI * 3.f * SwimCycle + (i == 0 ? 0.f : PI);
		const float KickAmp = 8.f + 5.f * FMath::Clamp(Effort - 0.6f, 0.f, 1.f);
		const FQuat CLeg = FRotator(2.f + KickAmp * FMath::Sin(Kick), 0.f, s * 2.f).Quaternion();
		const FQuat CKnee = FRotator(-(5.f + 26.f * 0.5f * (1.f - FMath::Sin(Kick - 0.4f))), 0.f, 0.f).Quaternion();
		const FQuat CAnkle = FRotator(-62.f + 10.f * FMath::Sin(Kick - 1.2f), 0.f, 0.f).Quaternion();

		Arm[i]->SetRelativeRotation(FQuat::Slerp(TArm, CArm, A));
		Elbow[i]->SetRelativeRotation(FQuat::Slerp(TElbow, CElbow, A));
		Leg[i]->SetRelativeRotation(FQuat::Slerp(TLeg, CLeg, A));
		Knee[i]->SetRelativeRotation(FQuat::Slerp(TKnee, CKnee, A));
		Ankle[i]->SetRelativeRotation(FQuat::Slerp(TAnkle, CAnkle, A));
	}

	// ---- Body: upright and leaning a little forward / flat with the roll of the stroke ----
	const float Roll = -32.f * FMath::Cos(2.f * PI * (SwimCycle - 0.35f));   // towards the pulling arm
	const FQuat TBody = FRotator(-10.f, 0.f, 0.f).Quaternion();
	const FQuat CBody = FRotator(-86.f, 0.f, 0.f).Quaternion() * FRotator(0.f, Roll, 0.f).Quaternion();
	BodyPivot->SetRelativeRotation(FQuat::Slerp(TBody, CBody, A));
	const float TreadBob = 1.6f * FMath::Sin(2.f * Th);   // each kick lifts a little
	BodyPivot->SetRelativeLocation(FVector(-28.f * A, 0.f, 92.f + FMath::Lerp(-26.f + TreadBob, 11.f, A)));

	// ---- Head: level above the water / face down, turning to breathe as the +Y arm recovers ----
	const float Breath = Bump(SwimCycle, 0.58f, 0.97f);
	const FQuat THead = FRotator(10.f, 12.f * FMath::Sin(Th * 0.25f), 0.f).Quaternion();
	const FQuat CHead = FRotator(FMath::Lerp(20.f, 6.f, Breath), 72.f * Breath, 0.f).Quaternion();
	HeadPivot->SetRelativeRotation(FQuat::Slerp(THead, CHead, A));
}

// ------------------------------------------------------------------------------------------
// Ripples and splashes
// ------------------------------------------------------------------------------------------

void APlanetCharacter::BuildWaterFx()
{
	using namespace PlanetSwimDetail;
	UMaterialInterface* Glass = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Glass.M_Glass"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!Glass) return;
	const FVector Up = FVector::UpVector;
	const FLinearColor W = FLinearColor::White;

	// Ripple: a thin ring of radius 1 (scaled per instance)
	{
		FLowPolyMeshBuilder B;
		const int32 N = 64;
		for (int32 i = 0; i < N; ++i)
		{
			const float A0 = 2.f * PI * i / N, A1 = 2.f * PI * (i + 1) / N;
			const FVector I0(FMath::Cos(A0) * 0.88f, FMath::Sin(A0) * 0.88f, 0), I1(FMath::Cos(A1) * 0.88f, FMath::Sin(A1) * 0.88f, 0);
			const FVector O0(FMath::Cos(A0), FMath::Sin(A0), 0), O1(FMath::Cos(A1), FMath::Sin(A1), 0);
			B.AddTriN(I0, O0, O1, Up, Up, Up, W);
			B.AddTriN(I0, O1, I1, Up, Up, Up, W);
		}
		RippleMesh = B.Build(this, MakeUniqueObjectName(this, UStaticMesh::StaticClass(), TEXT("RippleMesh")), Glass, false);
	}
	// Foam: an irregular blob of broken white water
	{
		FLowPolyMeshBuilder B;
		const int32 N = 28;
		FRandomStream Rng(91);
		TArray<float> R;
		for (int32 i = 0; i < N; ++i) R.Add(Rng.FRandRange(0.7f, 1.f));
		for (int32 i = 0; i < N; ++i)
		{
			const float A0 = 2.f * PI * i / N, A1 = 2.f * PI * (i + 1) / N;
			const float R0 = R[i], R1 = R[(i + 1) % N];
			B.AddTriN(FVector::ZeroVector, FVector(FMath::Cos(A0) * R0, FMath::Sin(A0) * R0, 0), FVector(FMath::Cos(A1) * R1, FMath::Sin(A1) * R1, 0), Up, Up, Up, W);
		}
		FoamMesh = B.Build(this, MakeUniqueObjectName(this, UStaticMesh::StaticClass(), TEXT("FoamMesh")), Glass, false);
	}

	// Drop: a small smooth ball (stretched along its flight per instance)
	{
		FLowPolyMeshBuilder B;
		const int32 Seg = 8, Ring = 5;
		auto Pt = [&](int32 i, int32 j)
		{
			const float Th = PI * j / Ring, Ph = 2.f * PI * i / Seg;
			return FVector(FMath::Sin(Th) * FMath::Cos(Ph), FMath::Sin(Th) * FMath::Sin(Ph), FMath::Cos(Th));
		};
		for (int32 j = 0; j < Ring; ++j)
		{
			for (int32 i = 0; i < Seg; ++i)
			{
				const FVector A = Pt(i, j), Bv = Pt(i + 1, j), C = Pt(i + 1, j + 1), D = Pt(i, j + 1);
				if (j > 0) B.AddTriN(A, D, Bv, A, D, Bv, W);
				if (j < Ring - 1) B.AddTriN(Bv, D, C, Bv, D, C, W);
			}
		}
		UStaticMesh* DropMesh = B.Build(this, MakeUniqueObjectName(this, UStaticMesh::StaticClass(), TEXT("DropMesh")), Glass, false);
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Glass, this);
		MID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.97f, 0.99f, 1.f));
		MID->SetScalarParameterValue(TEXT("Roughness"), 0.35f);
		MID->SetScalarParameterValue(TEXT("Specular"), 0.6f);
		MID->SetScalarParameterValue(TEXT("Opacity"), 0.92f);
		DropsMesh = NewObject<UInstancedStaticMeshComponent>(this);
		DropsMesh->SetStaticMesh(DropMesh);
		DropsMesh->SetMaterial(0, MID);
		DropsMID = MID;
		DropsMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		DropsMesh->SetCastShadow(false);
		DropsMesh->SetCanEverAffectNavigation(false);
		DropsMesh->SetUsingAbsoluteLocation(true);
		DropsMesh->SetUsingAbsoluteRotation(true);
		DropsMesh->SetUsingAbsoluteScale(true);
		DropsMesh->SetupAttachment(GetRootComponent());
		DropsMesh->SetWorldTransform(FTransform::Identity);
		DropsMesh->RegisterComponent();
	}

	WaterFx.SetNum(NumFx);
	for (int32 i = 0; i < NumFx; ++i)
	{
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Glass, this);
		MID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.9f, 0.96f, 0.97f));
		MID->SetScalarParameterValue(TEXT("Roughness"), 0.6f);
		MID->SetScalarParameterValue(TEXT("Specular"), 0.3f);
		MID->SetScalarParameterValue(TEXT("Opacity"), 0.f);
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
		C->SetStaticMesh(RippleMesh);
		C->SetMaterial(0, MID);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCastShadow(false);
		C->SetCanEverAffectNavigation(false);
		C->SetUsingAbsoluteLocation(true);
		C->SetUsingAbsoluteRotation(true);
		C->SetUsingAbsoluteScale(true);
		C->SetupAttachment(GetRootComponent());
		C->SetVisibility(false);
		C->RegisterComponent();
		WaterFxComps.Add(C);
		WaterFxMIDs.Add(MID);
	}
}

void APlanetCharacter::SpawnWaterFx(const FVector& WorldPos, bool bFoam, float R0, float R1, float Life, float Alpha)
{
	if (WaterFx.Num() == 0) return;
	// Reuse a free slot, or the oldest one
	int32 Slot = 0;
	float Oldest = -1.f;
	for (int32 i = 0; i < WaterFx.Num(); ++i)
	{
		if (!WaterFx[i].bActive) { Slot = i; Oldest = BIG_NUMBER; break; }
		const float Rel = WaterFx[i].Age / WaterFx[i].Life;
		if (Rel > Oldest) { Oldest = Rel; Slot = i; }
	}
	FWaterFx& F = WaterFx[Slot];
	F.bActive = true;
	F.bFoam = bFoam;
	F.Pos = WorldPos;
	F.Age = 0.f;
	F.Life = Life;
	F.R0 = R0;
	F.R1 = R1;
	F.Alpha = Alpha;
	F.Spin = FMath::FRandRange(0.f, 360.f);
	WaterFxComps[Slot]->SetStaticMesh(bFoam ? FoamMesh : RippleMesh);
}

void APlanetCharacter::TickWaterFx(float DeltaSeconds)
{
	const UPlanetMovementComponent* M = GetPlanetMovement();
	const APlanetWorld* P = M ? M->GetPlanet() : nullptr;
	for (int32 i = 0; i < WaterFx.Num(); ++i)
	{
		FWaterFx& F = WaterFx[i];
		UStaticMeshComponent* C = WaterFxComps[i];
		if (!F.bActive || !P)
		{
			if (C->IsVisible()) C->SetVisibility(false);
			continue;
		}
		F.Age += DeltaSeconds;
		const float T = F.Age / F.Life;
		if (T >= 1.f)
		{
			F.bActive = false;
			C->SetVisibility(false);
			continue;
		}
		// Rings race out then slow; foam spreads and thins out
		const float Grow = 1.f - FMath::Square(1.f - T);
		const float R = FMath::Lerp(F.R0, F.R1, Grow);
		const float Fade = F.bFoam ? FMath::Square(1.f - T) : (1.f - T) * FMath::Min(1.f, T * 8.f);
		const FVector Up = (F.Pos - P->GetPlanetCenter()).GetSafeNormal();
		const FVector Surf = P->GetPlanetCenter() + Up * (P->GetRadius() + (F.bFoam ? 1.2f : 0.8f));
		C->SetWorldLocationAndRotation(Surf, FRotationMatrix::MakeFromZ(Up).ToQuat() * FRotator(0.f, F.Spin + T * 25.f, 0.f).Quaternion());
		C->SetWorldScale3D(FVector(R, R, 1.f));
		WaterFxMIDs[i]->SetScalarParameterValue(TEXT("Opacity"), F.Alpha * Fade);
		if (!C->IsVisible()) C->SetVisibility(true);
	}
}

void APlanetCharacter::SpawnSplash(const FVector& At, float Strength)
{
	const UPlanetMovementComponent* M = GetPlanetMovement();
	const APlanetWorld* P = M ? M->GetPlanet() : nullptr;
	if (!P || !DropsMesh) return;
	const float S = FMath::Clamp(Strength, 0.15f, 1.4f);
	const FVector Center = P->GetPlanetCenter();
	const FVector Up = (At - Center).GetSafeNormal();
	const FVector T1 = FVector::CrossProduct(Up, FMath::Abs(Up.Z) < 0.9f ? FVector::UpVector : FVector::ForwardVector).GetSafeNormal();
	const FVector T2 = FVector::CrossProduct(Up, T1);
	const FVector Surf = Center + Up * (P->GetRadius() + 3.f);
	const int32 Count = FMath::RoundToInt(20.f + 60.f * S);
	// spray catches the light: a little glow of its own by day so it reads as white water, not grey pebbles
	if (DropsMID) DropsMID->SetVectorParameterValue(TEXT("Emissive"), FLinearColor::White * (0.45f * (1.f - 0.85f * P->GetNightAt(At))));
	if (Drops.Num() + Count > 200) Drops.RemoveAt(0, FMath::Min(Drops.Num(), Drops.Num() + Count - 200));
	for (int32 k = 0; k < Count; ++k)
	{
		// most drops go out in a crown; every fourth shoots up the middle
		const bool bColumn = k % 4 == 0;
		const float A = FMath::FRandRange(0.f, 2.f * PI);
		const FVector Out = T1 * FMath::Cos(A) + T2 * FMath::Sin(A);
		FWaterDrop D;
		D.Pos = Surf + Out * FMath::FRandRange(bColumn ? 0.f : 18.f, bColumn ? 15.f : 40.f);
		D.Vel = Out * FMath::FRandRange(bColumn ? 10.f : 120.f, bColumn ? 70.f : 300.f) * (0.6f + 0.5f * S)
			+ Up * FMath::FRandRange(bColumn ? 420.f : 240.f, bColumn ? 820.f : 520.f) * (0.55f + 0.45f * S);
		D.Size = FMath::FRandRange(2.f, 5.5f) * (0.75f + 0.4f * S);
		D.Life = 2.5f;
		Drops.Add(D);
	}
}

void APlanetCharacter::TickDrops(float DeltaSeconds)
{
	if (!DropsMesh) return;
	if (Drops.Num() == 0)
	{
		if (DropsMesh->GetInstanceCount() > 0) DropsMesh->ClearInstances();
		return;
	}
	const UPlanetMovementComponent* M = GetPlanetMovement();
	const APlanetWorld* P = M ? M->GetPlanet() : nullptr;
	TArray<FTransform> Xfs;
	Xfs.Reserve(Drops.Num());
	for (int32 i = Drops.Num() - 1; i >= 0; --i)
	{
		FWaterDrop& D = Drops[i];
		D.Age += DeltaSeconds;
		const FVector Up = P ? (D.Pos - P->GetPlanetCenter()).GetSafeNormal() : FVector::UpVector;
		D.Vel += -Up * 980.f * DeltaSeconds;
		D.Vel *= 1.f - FMath::Min(1.f, 0.6f * DeltaSeconds);   // a little air drag
		D.Pos += D.Vel * DeltaSeconds;
		const float H = P ? (D.Pos - P->GetPlanetCenter()).Size() - P->GetRadius() : 1.f;
		if (D.Age >= D.Life || (H < 0.f && FVector::DotProduct(D.Vel, Up) < 0.f))
		{
			// back in the sea: a tiny ring where it lands, now and then
			if (P && H < 0.f && FMath::FRand() < 0.15f) SpawnWaterFx(D.Pos, false, 3.f, 16.f, 0.6f, 0.2f);
			Drops.RemoveAtSwap(i);
			continue;
		}
		// stretched along the flight, shrinking a little as it goes
		const float Speed = D.Vel.Size();
		const float Stretch = 1.f + FMath::Min(Speed / 450.f, 1.6f);
		const float Sz = D.Size * (1.f - 0.35f * D.Age / D.Life);
		const FQuat Q = Speed > 1.f ? FRotationMatrix::MakeFromZ(D.Vel / Speed).ToQuat() : FQuat::Identity;
		Xfs.Add(FTransform(Q, D.Pos, FVector(Sz, Sz, Sz * Stretch)));
	}
	DropsMesh->ClearInstances();
	DropsMesh->AddInstances(Xfs, false, true);
}

void APlanetCharacter::EmitSwimFx(float DeltaSeconds, float Depth, bool bWading)
{
	using namespace PlanetSwimDetail;
	const UPlanetMovementComponent* M = GetPlanetMovement();
	const APlanetWorld* P = M ? M->GetPlanet() : nullptr;
	if (!P || WaterFx.Num() == 0) return;
	const FVector Center = P->GetPlanetCenter();
	auto Height = [&](const FVector& W) { return (W - Center).Size() - P->GetRadius(); };
	const float Speed = FVector::VectorPlaneProject(M->Velocity, -M->GetGravityDirection()).Size();
	RippleTimer += DeltaSeconds;

	if (bSwimming)
	{
		const float A = SwimBlend;
		if (A > 0.5f)
		{
			// Hands: a splash as each one goes in, a little one as it comes out
			USceneComponent* Elbow[2] = { ElbowL, ElbowR };
			for (int32 i = 0; i < 2; ++i)
			{
				const float Off = i == 0 ? 0.f : 0.5f;
				const FVector Hand = Elbow[i]->GetComponentTransform().TransformPosition(FVector(0, 0, -ForeArm));
				if (Crossed(FMath::Frac(PrevCycle + Off), FMath::Frac(SwimCycle + Off), 0.02f))
				{
					SpawnWaterFx(Hand, true, 6.f, 26.f, 0.8f, 0.42f);
					SpawnWaterFx(Hand, false, 10.f, 55.f, 1.1f, 0.26f);
				}
				if (Crossed(FMath::Frac(PrevCycle + Off), FMath::Frac(SwimCycle + Off), 0.68f))
				{
					SpawnWaterFx(Hand, true, 5.f, 16.f, 0.45f, 0.3f);
				}
			}
			// Feet: white water from each downbeat that breaks the surface
			USceneComponent* Ankle[2] = { AnkleL, AnkleR };
			for (int32 k = 0; k < 6; ++k)
			{
				if (!Crossed(PrevCycle, SwimCycle, (k + 0.25f) / 6.f)) continue;
				const FVector Foot = Ankle[k % 2]->GetComponentLocation();
				if (Height(Foot) > -30.f) SpawnWaterFx(Foot, true, 5.f, 18.f, 0.5f, 0.28f * FMath::Min(1.f, Speed / SwimSpeed));
			}
			// Bow wave: rings shed from the head and shoulders, which trail behind as a wake
			if (RippleTimer > 0.26f)
			{
				RippleTimer = 0.f;
				SpawnWaterFx(HeadPivot->GetComponentLocation(), false, 14.f, 75.f, 1.1f, 0.15f * FMath::Min(1.f, Speed / SwimSpeed));
			}
		}
		else if (RippleTimer > 1.f)
		{
			// Treading water: slow rings spreading from the shoulders
			RippleTimer = 0.f;
			SpawnWaterFx(GetActorLocation(), false, 26.f, 105.f, 2.f, 0.17f);
		}
	}
	else if (bWading)
	{
		const float Every = Speed > 100.f ? 0.4f : 1.3f;
		if (RippleTimer > Every)
		{
			RippleTimer = 0.f;
			SpawnWaterFx(GetActorLocation(), false, 18.f, Speed > 100.f ? 65.f : 85.f, 1.6f, 0.16f);
		}
	}
}
