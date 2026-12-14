#pragma once

#include "CoreMinimal.h"

class UStaticMesh;
class UMaterialInterface;

/**
 * Tiny helper that builds flat-shaded, vertex-coloured low-poly meshes in code
 * and turns them into transient UStaticMeshes (usable with instanced components).
 */
struct FLowPolyMeshBuilder
{
	struct FTri
	{
		FVector3f P[3];
		FVector3f N[3];
		FLinearColor C[3];
		FVector2f UV[3] = { FVector2f::ZeroVector, FVector2f::ZeroVector, FVector2f::ZeroVector };
	};
	TArray<FTri> Tris;

	/** Material sections: triangles added after SetSection(k) use material slot k (see the multi-material Build). */
	TArray<TPair<int32, int32>> SectionMarks;   // (first triangle, section)
	void SetSection(int32 Section) { SectionMarks.Add(TPair<int32, int32>(Tris.Num(), Section)); }

	/** Adds a triangle; winding is fixed so the face points away from Inside. Colour is linear. */
	void AddTri(const FVector& A, const FVector& B, const FVector& C, const FLinearColor& Color, const FVector& Inside);

	/** Same, but with per-vertex colours/normals (used for grass blades). */
	void AddTriSmooth(const FVector& A, const FVector& B, const FVector& C,
		const FLinearColor& CA, const FLinearColor& CB, const FLinearColor& CC, const FVector& NormalHint);

	/** Smooth triangle with per-vertex normals; winding follows the normals. */
	void AddTriN(const FVector& A, const FVector& B, const FVector& C,
		const FVector& NA, const FVector& NB, const FVector& NC, const FLinearColor& Color);

	/** Flat quad A-B-C-D (counter-clockwise seen from the front) with texture coordinates, facing Normal. */
	void AddQuadUV(const FVector& A, const FVector& B, const FVector& C, const FVector& D,
		const FVector2f& UA, const FVector2f& UB, const FVector2f& UC, const FVector2f& UD, const FVector& Normal, const FLinearColor& Color);

	/** Jittered icosphere (subdiv 0..2). ShadeFn(normal) returns the linear colour per face. */
	void AddBlob(const FVector& Center, const FVector& Radii, int32 Subdiv, float Jitter, FRandomStream& Rng,
		TFunctionRef<FLinearColor(const FVector& FaceNormal)> ShadeFn);

	/** Frustum/prism along +Z (TopRadius 0 = cone). */
	void AddFrustum(const FVector& Base, float BottomRadius, float TopRadius, float Height, int32 Sides,
		const FLinearColor& Color, FRandomStream& Rng, float Jitter = 0.f, bool bCapBottom = false, const FQuat& Rot = FQuat::Identity);

	/** Builds a transient static mesh. bBoxCollision adds a single box from the bounds. */
	UStaticMesh* Build(UObject* Outer, FName Name, UMaterialInterface* Material, bool bBoxCollision) const;
	/** One material slot per section (SetSection). */
	UStaticMesh* Build(UObject* Outer, FName Name, const TArray<UMaterialInterface*>& Materials, bool bBoxCollision) const;

	/** Colour helper: desired sRGB colour -> value to store so the shader receives the right linear colour. */
	static FLinearColor VC(uint8 R, uint8 G, uint8 B, float Alpha = 1.f);
	static FLinearColor VC(const FLinearColor& Linear);
};
