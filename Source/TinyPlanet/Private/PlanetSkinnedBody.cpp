// The explorer's visible body: a rigged, skinned human (Content/Character/SK_Explorer, generated with Blender + MPFB,
// see Tools/Character) posed every frame from the same joints the procedural animation already drives.
//
// Nothing about the animation changes: walking, swimming, sitting, driving and the daily-life poses all still write
// rotations into BodyPivot / LegL / KneeL / ... as before. Here each driven bone gets a "limb frame" measured once in
// the bind pose (limb axis along -Z, flexion towards +X, like the joints), and every frame the bone is moved so that
// frame coincides with its joint. That absorbs the bind pose (arms out, elbows bent) and the small differences in
// limb lengths without any retargeting data.

#include "PlanetCharacter.h"
#include "HumanBody.h"
#include "PlanetMovementComponent.h"
#include "PlanetWorld.h"
#include "Components/PoseableMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ReferenceSkeleton.h"

struct FPlanetSkinRig
{
	TArray<FTransform> RefLocal;   // bind pose, parent space
	TArray<FTransform> RefV;       // bind pose in visual-root space (character facing +X)
	TArray<int32> Parent;
	FTransform MeshRel;            // mesh component relative to the visual root
	FTransform BodyInv;            // inverse of the torso frame (origin between the hip joints)
	FVector NeckInBody = FVector::ZeroVector, HeadInBody = FVector::ZeroVector;   // joints in the torso frame
	int32 Pelvis = INDEX_NONE, Neck = INDEX_NONE, Head = INDEX_NONE;
	TArray<int32> Torso;           // bones that simply follow the torso
	int32 Upper[2], Lower[2], Hand[2], Thigh[2], Calf[2], Foot[2];
	FTransform UpperInv[2], LowerInv[2], HandInv[2], ThighInv[2], CalfInv[2], FootInv[2];
	float AnkleDrop = 0.f;         // the skeleton's ankle sits this much lower than the procedural one
	float WristZ = 24.f;           // wrist below the elbow joint
	TArray<FTransform> NewV;
	TArray<uint8> bDriven;
	TArray<FTransform> CS;
};

namespace
{
	FTransform FrameInv(const FQuat& Rot, const FVector& Origin) { return FTransform(Rot, Origin).Inverse(); }
	FTransform AboutPoint(const FQuat& Rot, const FVector& Point, const FVector& MovedTo)
	{
		return FTransform(-Point) * FTransform(Rot) * FTransform(MovedTo);
	}
}

void APlanetCharacter::BuildSkinnedBody(USkeletalMesh* BodyAsset)
{
	if (!BodyAsset || !VisualRoot) return;
	SkinMesh = NewObject<UPoseableMeshComponent>(this, MakeUniqueObjectName(this, UPoseableMeshComponent::StaticClass(), TEXT("SkinMesh")));
	SkinMesh->SetupAttachment(VisualRoot);
	// The imported mesh faces +Y; the character faces +X
	SkinMesh->SetRelativeRotation(FRotator(0.f, -90.f, 0.f));
	SkinMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SkinMesh->SetGenerateOverlapEvents(false);
	SkinMesh->CanCharacterStepUpOn = ECB_No;
	SkinMesh->LightingChannels.bChannel1 = true;   // also lit by the villa's interior fill lights
	SkinMesh->SetBoundsScale(3.f);                 // the pose leaves the bind-pose bounds (lying down, swimming flat)
	SkinMesh->SetSkinnedAssetAndUpdate(BodyAsset);
	SkinMesh->RegisterComponent();

	// Per-instance materials, so the game can tint them (hair colour) and fill their shadows by day
	SkinMIDs.Reset();
	SkinAmbient.Reset();
	SkinAmbientDay = -1.f;
	for (int32 i = 0; i < SkinMesh->GetNumMaterials(); ++i)
	{
		UMaterialInstanceDynamic* MID = SkinMesh->CreateAndSetMaterialInstanceDynamic(i);
		if (!MID) continue;
		SkinMIDs.Add(MID);
		// How much self-light each material gets by day. With no GI, anything the sun doesn't reach (eyes under
		// the lids, teeth, the shaded side of the face) would otherwise be lit by the blue sky alone.
		const FString Base = MID->Parent ? MID->Parent->GetName() : FString();
		if (Base.StartsWith(TEXT("M_Tn")))
		{
			// The cartoon body: skin keeps its warm colour on the shaded side (sky light alone turns it grey), the drawn eyes stay bright
			SkinAmbient.Add(Base.Contains(TEXT("Face")) ? 0.45f : Base.Contains(TEXT("Skin")) ? 0.3f : 0.08f);
			continue;
		}
		SkinAmbient.Add(Base.Contains(TEXT("Eyes")) ? 0.12f : Base.Contains(TEXT("Teeth")) ? 0.15f : Base.Contains(TEXT("Skin")) ? 0.13f : 0.03f);
	}

	const FReferenceSkeleton& Ref = BodyAsset->GetRefSkeleton();
	const int32 N = Ref.GetNum();
	TSharedPtr<FPlanetSkinRig> R = MakeShared<FPlanetSkinRig>();
	R->MeshRel = FTransform(SkinMesh->GetRelativeRotation());
	R->RefLocal = Ref.GetRefBonePose();
	R->Parent.SetNum(N);
	R->RefV.SetNum(N);
	TArray<FTransform> RefCS;
	RefCS.SetNum(N);
	for (int32 b = 0; b < N; ++b)
	{
		R->Parent[b] = Ref.GetParentIndex(b);
		RefCS[b] = R->Parent[b] >= 0 ? R->RefLocal[b] * RefCS[R->Parent[b]] : R->RefLocal[b];
		R->RefV[b] = RefCS[b] * R->MeshRel;
	}
	auto Find = [&](const TCHAR* Name) { return Ref.FindBoneIndex(FName(Name)); };
	auto Pos = [&](int32 b) { return R->RefV[b].GetLocation(); };

	// Sides: joint index 0 is the +Y side. Pick the bone suffix that is on that side in the bind pose.
	const int32 UL = Find(TEXT("upperarm_l")), UR = Find(TEXT("upperarm_r"));
	if (UL < 0 || UR < 0) { UE_LOG(LogTemp, Warning, TEXT("Skinned body: unexpected skeleton, keeping the procedural body")); SkinMesh->DestroyComponent(); SkinMesh = nullptr; return; }
	const bool bLeftIsPlusY = Pos(UL).Y > 0.f;
	auto Side = [&](const TCHAR* Base, int32 i)
	{
		const bool bL = (i == 0) == bLeftIsPlusY;
		return Find(*FString::Printf(TEXT("%s_%s"), Base, bL ? TEXT("l") : TEXT("r")));
	};

	R->Pelvis = Find(TEXT("pelvis"));
	R->Neck = Find(TEXT("neck_01"));
	R->Head = Find(TEXT("head"));
	for (const TCHAR* Nm : { TEXT("Root"), TEXT("pelvis"), TEXT("spine_01"), TEXT("spine_02"), TEXT("spine_03"), TEXT("clavicle_l"), TEXT("clavicle_r") })
	{
		const int32 b = Find(Nm);
		if (b >= 0) R->Torso.Add(b);
	}
	const FVector Fwd(1, 0, 0);
	bool bOk = R->Pelvis >= 0 && R->Neck >= 0 && R->Head >= 0;
	for (int32 i = 0; i < 2 && bOk; ++i)
	{
		R->Upper[i] = Side(TEXT("upperarm"), i); R->Lower[i] = Side(TEXT("lowerarm"), i); R->Hand[i] = Side(TEXT("hand"), i);
		R->Thigh[i] = Side(TEXT("thigh"), i); R->Calf[i] = Side(TEXT("calf"), i); R->Foot[i] = Side(TEXT("foot"), i);
		const int32 Ball = Side(TEXT("ball"), i), Mid = Side(TEXT("middle_01"), i), Idx = Side(TEXT("index_01"), i), Pinky = Side(TEXT("pinky_01"), i);
		bOk = R->Upper[i] >= 0 && R->Lower[i] >= 0 && R->Hand[i] >= 0 && R->Thigh[i] >= 0 && R->Calf[i] >= 0 && R->Foot[i] >= 0
			&& Ball >= 0 && Mid >= 0 && Idx >= 0 && Pinky >= 0;
		if (!bOk) break;

		// Legs: limb axis down the bone, knee flexing in the sagittal plane
		const FVector T1 = (Pos(R->Calf[i]) - Pos(R->Thigh[i])).GetSafeNormal();
		const FVector T2 = (Pos(R->Foot[i]) - Pos(R->Calf[i])).GetSafeNormal();
		R->ThighInv[i] = FrameInv(FRotationMatrix::MakeFromZX(-T1, Fwd).ToQuat(), Pos(R->Thigh[i]));
		R->CalfInv[i] = FrameInv(FRotationMatrix::MakeFromZX(-T2, Fwd).ToQuat(), Pos(R->Calf[i]));
		// Feet: flat on the ground in the bind pose, toes straight ahead
		const FVector Toe = FVector::VectorPlaneProject(Pos(Ball) - Pos(R->Foot[i]), FVector::UpVector).GetSafeNormal();
		R->FootInv[i] = FrameInv(FRotationMatrix::MakeFromZX(FVector::UpVector, Toe).ToQuat(), Pos(R->Foot[i]));

		// Arms: the bind pose has the elbow bent, which gives the hinge. Flexion (towards the forearm) is the joint's +X.
		const FVector A1 = (Pos(R->Lower[i]) - Pos(R->Upper[i])).GetSafeNormal();
		const FVector A2 = (Pos(R->Hand[i]) - Pos(R->Lower[i])).GetSafeNormal();
		FVector Flex = (A2 - A1 * FVector::DotProduct(A2, A1)).GetSafeNormal();
		if (Flex.IsNearlyZero()) Flex = Fwd;
		const FQuat UpperQ = FRotationMatrix::MakeFromZX(-A1, Flex).ToQuat();
		const FVector Hinge = UpperQ.GetAxisY();
		R->UpperInv[i] = FrameInv(UpperQ, Pos(R->Upper[i]));
		R->LowerInv[i] = FrameInv(FRotationMatrix::MakeFromZY(-A2, Hinge).ToQuat(), Pos(R->Lower[i]));
		// Hands: fingers along -Z, index side forward: with the arm hanging, the palm then faces the body
		const FVector Fingers = (Pos(Mid) - Pos(R->Hand[i])).GetSafeNormal();
		R->HandInv[i] = FrameInv(FRotationMatrix::MakeFromZX(-Fingers, Pos(Idx) - Pos(Pinky)).ToQuat(), Pos(R->Hand[i]));
		if (i == 0)
		{
			// The joints put the middle of the palm 31 cm below the elbow
			R->WristZ = FMath::Clamp(31.f - 0.6f * FVector::Dist(Pos(Mid), Pos(R->Hand[i])), 20.f, 28.f);
			const float ProcAnkle = -(HumanBody::KneeZ + HumanBody::AnkleZ);   // hip height minus leg joints = ankle above the sole
			R->AnkleDrop = (92.f - ProcAnkle) - Pos(R->Foot[i]).Z;
		}
	}
	if (!bOk) { UE_LOG(LogTemp, Warning, TEXT("Skinned body: bones missing, keeping the procedural body")); SkinMesh->DestroyComponent(); SkinMesh = nullptr; return; }

	// Relaxed hands: curl the fingers a little more than the flat bind pose, each around its own bend axis
	for (int32 i = 0; i < 2; ++i)
	{
		for (const TCHAR* Finger : { TEXT("index"), TEXT("middle"), TEXT("ring"), TEXT("pinky") })
		{
			const int32 B1 = Side(*FString::Printf(TEXT("%s_01"), Finger), i), B2 = Side(*FString::Printf(TEXT("%s_02"), Finger), i), B3 = Side(*FString::Printf(TEXT("%s_03"), Finger), i);
			if (B1 < 0 || B2 < 0 || B3 < 0) continue;
			const FVector D1 = (Pos(B2) - Pos(B1)).GetSafeNormal(), D0 = (Pos(B1) - Pos(R->Hand[i])).GetSafeNormal();
			// towards the palm: the way the finger already bends away from the back of the hand
			FVector Axis = FVector::CrossProduct(D0, D1);
			if (!Axis.Normalize()) Axis = FVector::CrossProduct(D1, (Pos(Side(TEXT("index_01"), i)) - Pos(Side(TEXT("pinky_01"), i))).GetSafeNormal()).GetSafeNormal();
			const float Curl[3] = { 16.f, 24.f, 16.f };
			const int32 Bones[3] = { B1, B2, B3 };
			for (int32 k = 0; k < 3; ++k)
			{
				const int32 b = Bones[k];
				const FQuat ParentQ = R->RefV[R->Parent[b]].GetRotation();
				const FQuat Q(Axis, FMath::DegreesToRadians(Curl[k]));
				R->RefLocal[b].SetRotation((ParentQ.Inverse() * Q * ParentQ * R->RefLocal[b].GetRotation()).GetNormalized());
			}
		}
	}

	const FVector MidHip = (Pos(R->Thigh[0]) + Pos(R->Thigh[1])) * 0.5f;
	R->BodyInv = FTransform(FQuat::Identity, MidHip).Inverse();
	R->NeckInBody = R->BodyInv.TransformPosition(Pos(R->Neck));
	R->HeadInBody = R->BodyInv.TransformPosition(Pos(R->Head));
	R->NewV.SetNum(N);
	R->bDriven.SetNumZeroed(N);
	R->CS.SetNum(N);
	SkinRig = R;
	UE_LOG(LogTemp, Log, TEXT("Skinned body: %d bones, hips %s, ankle drop %.1f, wrist %.1f, +Y side is %s"),
		N, *MidHip.ToString(), R->AnkleDrop, R->WristZ, bLeftIsPlusY ? TEXT("_l") : TEXT("_r"));
	UpdateSkinnedBody();
}

void APlanetCharacter::RefreshSkinStyle()
{
	if (!SkinMesh || !SkinAssetReal || !SkinAssetToon) return;
	const UPlanetMovementComponent* M = GetPlanetMovement();
	const APlanetWorld* Planet = M ? M->GetHomePlanet() : nullptr;
	if (!Planet || Planet->IsToonStyle() == bSkinToon) return;
	bSkinToon = Planet->IsToonStyle();
	const bool bVisible = SkinMesh->IsVisible();
	SkinMesh->DestroyComponent();
	SkinMesh = nullptr;
	SkinRig.Reset();
	BuildSkinnedBody(bSkinToon ? SkinAssetToon.Get() : SkinAssetReal.Get());
	if (SkinMesh) SkinMesh->SetVisibility(bVisible, false);
}

void APlanetCharacter::UpdateSkinnedBody()
{
	RefreshSkinStyle();
	if (!SkinMesh || !SkinRig.IsValid() || !VisualRoot) return;
	FPlanetSkinRig& R = *SkinRig;
	const int32 N = R.RefV.Num();
	if (SkinMesh->BoneSpaceTransforms.Num() != N) return;
	const FTransform VW = VisualRoot->GetComponentTransform();
	auto PV = [&](const USceneComponent* C) { FTransform T = C->GetComponentTransform().GetRelativeTransform(VW); T.SetScale3D(FVector::OneVector); return T; };
	FMemory::Memzero(R.bDriven.GetData(), N);
	auto Drive = [&](int32 b, const FTransform& Delta) { R.NewV[b] = R.RefV[b] * Delta; R.bDriven[b] = 1; };

	// Torso
	const FTransform Body = PV(BodyPivot);
	const FTransform BodyDelta = R.BodyInv * Body;
	for (int32 b : R.Torso) Drive(b, BodyDelta);
	// Neck and head share the head joint's turn, half each
	const FQuat HeadRel = HeadPivot->GetRelativeRotation().Quaternion();
	const FQuat HalfTurn = FQuat::Slerp(FQuat::Identity, HeadRel, 0.5f);
	const FTransform NeckLocal = AboutPoint(HalfTurn, R.NeckInBody, R.NeckInBody);
	Drive(R.Neck, R.BodyInv * NeckLocal * Body);
	Drive(R.Head, R.BodyInv * AboutPoint(HeadRel, R.HeadInBody, NeckLocal.TransformPosition(R.HeadInBody)) * Body);
	if (bSkinHeadHidden) R.NewV[R.Head].SetScale3D(FVector(0.001f));

	const USceneComponent* Hips[2] = { LegL, LegR };
	const USceneComponent* Knees[2] = { KneeL, KneeR };
	const USceneComponent* Ankles[2] = { AnkleL, AnkleR };
	const USceneComponent* Shoulders[2] = { ArmL, ArmR };
	const USceneComponent* Elbows[2] = { ElbowL, ElbowR };
	for (int32 i = 0; i < 2; ++i)
	{
		Drive(R.Thigh[i], R.ThighInv[i] * PV(Hips[i]));
		Drive(R.Calf[i], R.CalfInv[i] * PV(Knees[i]));
		const FTransform Ankle = PV(Ankles[i]);
		Drive(R.Foot[i], R.FootInv[i] * FTransform(Ankle.GetRotation(), Ankle.TransformPosition(FVector(0, 0, -R.AnkleDrop))));

		Drive(R.Upper[i], R.UpperInv[i] * PV(Shoulders[i]));
		const FTransform Elbow = PV(Elbows[i]);
		const FTransform Wrist(Elbow.GetRotation(), Elbow.TransformPosition(FVector(0, 0, -R.WristZ)));
		const FTransform ForeDelta = R.LowerInv[i] * Elbow;
		const FTransform HandDelta = R.HandInv[i] * Wrist;
		// The hand is turned relative to the bind pose (palm to the body). Without twist bones, let the forearm
		// take half of that turn so the wrist doesn't pinch.
		const FVector Axis = Elbow.GetRotation().GetAxisZ();
		FQuat SwingQ, Twist;
		(HandDelta.GetRotation() * ForeDelta.GetRotation().Inverse()).ToSwingTwist(Axis, SwingQ, Twist);
		const FQuat HalfTwist = FQuat::Slerp(FQuat::Identity, Twist, 0.5f);
		Drive(R.Lower[i], ForeDelta * AboutPoint(HalfTwist, Elbow.GetLocation(), Elbow.GetLocation()));
		Drive(R.Hand[i], HandDelta);
	}

	// Component space for every bone (bones that aren't driven keep their bind pose relative to the parent),
	// then back to parent space for the poseable mesh
	const FTransform ToCS = R.MeshRel.Inverse();
	for (int32 b = 0; b < N; ++b)
	{
		const int32 P = R.Parent[b];
		R.CS[b] = R.bDriven[b] ? R.NewV[b] * ToCS : (P >= 0 ? R.RefLocal[b] * R.CS[P] : R.RefLocal[b]);
		SkinMesh->BoneSpaceTransforms[b] = P >= 0 ? R.CS[b].GetRelativeTransform(R.CS[P]) : R.CS[b];
	}
	SkinMesh->RefreshBoneTransforms();

	if (const UPlanetMovementComponent* M = GetPlanetMovement())
	{
		if (const APlanetWorld* Planet = M->GetHomePlanet())
		{
			const float Day = Planet->GetDayFactor();
			if (!FMath::IsNearlyEqual(Day, SkinAmbientDay, 0.01f))
			{
				SkinAmbientDay = Day;
				for (int32 i = 0; i < SkinMIDs.Num() && i < SkinAmbient.Num(); ++i)
				{
					if (SkinMIDs[i]) SkinMIDs[i]->SetScalarParameterValue(TEXT("Ambient"), SkinAmbient[i] * Day);
				}
			}
		}
	}
}
