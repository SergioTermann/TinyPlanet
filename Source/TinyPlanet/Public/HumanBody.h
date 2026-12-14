#pragma once

#include "CoreMinimal.h"

class USceneComponent;
class UStaticMesh;

/**
 * Builds the explorer's body as smooth, sculpted meshes in code (no imported assets):
 * lofted cross-sections for the torso, limbs, head and clothing, capsules for fingers,
 * and a hair shell that follows the skull. One mesh per (joint, material) pair.
 */
namespace HumanBody
{
	enum class EMat : uint8
	{
		Skin, Hair, Jacket, JacketDark, Pants, Boot, Sole, Gear, Metal,
		EyeWhite, Iris, Pupil, Lips, Stripe, Lace, Screen,
		SkinSoft, Brow,   // same look as Skin / Hair, but cast no shadow (small facial features)
		Count
	};

	/** Joints the meshes hang from. Index 0 = left (+Y), 1 = right (-Y). */
	struct FPivots
	{
		USceneComponent* Body = nullptr;
		USceneComponent* Head = nullptr;
		USceneComponent* Hip[2] = {};
		USceneComponent* Knee[2] = {};
		USceneComponent* Ankle[2] = {};
		USceneComponent* Shoulder[2] = {};
		USceneComponent* Elbow[2] = {};
	};

	struct FPart
	{
		USceneComponent* Pivot = nullptr;
		EMat Mat = EMat::Skin;
		UStaticMesh* Mesh = nullptr;
	};

	/** bGearOnly: build just the jetpack and the wrist computer (a skinned body replaces the rest). */
	void Build(UObject* Outer, const FPivots& Pivots, TArray<FPart>& OutParts, bool bGearOnly = false);

	// Joint layout (relative to the parent joint; BodyPivot sits at hip height, 92 cm)
	constexpr float HipY = 9.5f;
	constexpr float KneeZ = -44.f;
	constexpr float AnkleZ = -39.f;   // relative to the knee; the foot, sole and laces hang from it
	constexpr float ShoulderY = 18.5f;
	constexpr float ShoulderZ = 48.f;
	constexpr float ElbowZ = -28.f;
	constexpr float HeadZ = 62.f;

	// Jetpack nozzle exits in BodyPivot space (Y mirrored for the right one)
	constexpr float NozzleX = -17.8f;
	constexpr float NozzleY = 11.8f;
	constexpr float NozzleZ = 11.6f;
	/** With the skinned body the jetpack sits this much further back (its nozzles too). */
	constexpr float GearBackShift = 2.f;
}
