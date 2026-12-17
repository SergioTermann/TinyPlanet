// The driver's body aboard open vehicles (sitting, pedalling, standing in a basket), and the view under water.

#include "PlanetCharacter.h"
#include "PlanetVehicle.h"
#include "PlanetWorld.h"
#include "PlanetMovementComponent.h"
#include "HumanBody.h"

#include "Camera/CameraComponent.h"
#include "Components/StaticMeshComponent.h"

void APlanetCharacter::PoseLeg(int32 Side, const FVector& WorldAnkle, const FQuat& FootWorld)
{
	const float s = Side == 0 ? 1.f : -1.f;
	USceneComponent* Leg = Side == 0 ? LegL : LegR;
	USceneComponent* Knee = Side == 0 ? KneeL : KneeR;
	USceneComponent* Ankle = Side == 0 ? AnkleL : AnkleR;
	if (!Leg || !Knee || !Ankle) return;
	const FVector T = BodyPivot->GetComponentTransform().InverseTransformPosition(WorldAnkle) - FVector(0.f, s * HumanBody::HipY, 0.f);
	const float L1 = -HumanBody::KneeZ, L2 = -HumanBody::AnkleZ;
	FVector N = T.GetSafeNormal();
	if (N.IsNearlyZero()) N = FVector(0.f, 0.f, -1.f);
	const float Dist = FMath::Clamp(T.Size(), FMath::Abs(L1 - L2) + 2.f, (L1 + L2) * 0.995f);

	// Knee on the circle of reach, forward and a touch outward
	const FVector Pole(1.f, s * 0.12f, 0.f);
	FVector Q = Pole - N * FVector::DotProduct(Pole, N);
	if (!Q.Normalize()) Q = FVector::ForwardVector;
	const float CosA = FMath::Clamp((L1 * L1 + Dist * Dist - L2 * L2) / (2.f * L1 * Dist), -1.f, 1.f);
	const float SinA = FMath::Sqrt(1.f - CosA * CosA);
	const FVector KneeP = (N * CosA + Q * SinA) * L1;
	const FVector D = KneeP / L1;                                  // thigh direction
	const FVector F = (N * Dist - KneeP).GetSafeNormal();          // shin direction
	const float Phi = FMath::Acos(FMath::Clamp(FVector::DotProduct(D, F), -1.f, 1.f));
	FVector B = F - D * FVector::DotProduct(F, D);
	if (!B.Normalize()) B = -FVector::ForwardVector;
	// The leg hangs along -Z of its joint and the knee folds the shin back (towards -X)
	Leg->SetRelativeRotation(FRotationMatrix::MakeFromZX(-D, -B).ToQuat());
	Knee->SetRelativeRotation(FRotator(-FMath::RadiansToDegrees(Phi), 0.f, 0.f));
	Ankle->SetWorldRotation(FootWorld);
}

void APlanetCharacter::PoseRiding(float DeltaSeconds)
{
	const APlanetVehicle* V = DrivenCar;
	if (!V) return;
	for (UStaticMeshComponent* Fl : Flames) Fl->SetVisibility(false);
	const ERiderPose Pose = V->GetRiderPose();
	if (Pose == ERiderPose::Hidden) return;

	FVector AL, AR, HL, HR;
	float Lean = 0.f;
	if (Pose == ERiderPose::Sit || !V->GetRiderTargets(AL, AR, HL, HR, Lean))
	{
		// Sitting at the helm: legs forward, hands on the wheel. Set outright: the walk cycle would otherwise pull the joints back
		LegL->SetRelativeRotation(FRotator(80.f, 0, -4.f));
		LegR->SetRelativeRotation(FRotator(80.f, 0, 4.f));
		KneeL->SetRelativeRotation(FRotator(-100.f, 0, 0));
		KneeR->SetRelativeRotation(FRotator(-100.f, 0, 0));
		ArmL->SetRelativeRotation(FRotator(46.f, 0, 7.f));
		ArmR->SetRelativeRotation(FRotator(46.f, 0, -7.f));
		ElbowL->SetRelativeRotation(FRotator(44.f, 0, 0));
		ElbowR->SetRelativeRotation(FRotator(44.f, 0, 0));
		return;
	}

	// Pedalling / standing: the hips stay put, the body leans, the feet and hands go where the vehicle says
	BodyPivot->SetRelativeLocation(FVector(0.f, 0.f, 92.f));
	BodyPivot->SetRelativeRotation(FRotator(Lean, 0.f, 0.f));
	const FQuat Base = V->GetSeatParent() ? V->GetSeatParent()->GetComponentQuat() : GetActorQuat();
	const FQuat Foot = Pose == ERiderPose::Pedal ? Base * FRotator(-10.f, 0.f, 0.f).Quaternion() : Base;
	PoseLeg(0, AL, Foot);
	PoseLeg(1, AR, Foot);
	PoseArm(0, HL, FVector(-0.3f, 1.f, -0.7f), 0.f, 1.f);
	PoseArm(1, HR, FVector(-0.3f, -1.f, -0.7f), 0.f, 1.f);
	// eyes on the road ahead, not on the handlebars
	if (HeadPivot) HeadPivot->SetRelativeRotation(FMath::RInterpTo(HeadPivot->GetRelativeRotation(), FRotator(-Lean * 0.75f, 0.f, 0.f), DeltaSeconds, 6.f));
}

void APlanetCharacter::UpdateUnderwaterView()
{
	if (!FollowCamera) return;
	const UPlanetMovementComponent* M = GetPlanetMovement();
	const APlanetWorld* P = M ? M->GetPlanet() : nullptr;
	float Amount = 0.f, Deep = 0.f;
	if (P)
	{
		const FVector Cam = FollowCamera->GetComponentLocation();
		const float H = (Cam - P->GetPlanetCenter()).Size() - P->GetRadius();   // camera height above sea level
		// under the surface and above the sea floor there
		if (H < 0.f && P->GetGroundHeight(Cam) < H)
		{
			Amount = FMath::Clamp(-H / 25.f, 0.f, 1.f);
			Deep = FMath::Clamp(-H / 1500.f, 0.f, 1.f);
		}
	}
	FPostProcessSettings& S = FollowCamera->PostProcessSettings;
	const bool bOn = Amount > 0.f;
	if (!bOn && !S.bOverride_SceneColorTint) return;
	S.bOverride_SceneColorTint = bOn;
	S.bOverride_VignetteIntensity = bOn;
	S.bOverride_ColorSaturation = bOn;
	if (!bOn) return;
	const FLinearColor Sea = FMath::Lerp(FLinearColor(0.55f, 0.85f, 0.95f), FLinearColor(0.22f, 0.45f, 0.62f), Deep);
	S.SceneColorTint = FMath::Lerp(FLinearColor::White, Sea, Amount);
	S.VignetteIntensity = FMath::Lerp(0.4f, 0.95f, Amount);
	S.ColorSaturation = FVector4(1.f, 1.f, 1.f, FMath::Lerp(1.f, 0.7f, Amount));
}
