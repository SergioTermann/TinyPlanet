#include "LowPolyMeshBuilder.h"

#include "Engine/StaticMesh.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"
#include "Materials/MaterialInterface.h"

FLinearColor FLowPolyMeshBuilder::VC(const FLinearColor& Linear)
{
	// Static-mesh vertex colours are stored sRGB-encoded but read raw by the shader,
	// so pre-linearise once more to get the intended colour on screen.
	FLinearColor Out = FLinearColor::FromSRGBColor(Linear.ToFColor(false));
	Out.A = Linear.A;
	return Out;
}

FLinearColor FLowPolyMeshBuilder::VC(uint8 R, uint8 G, uint8 B, float Alpha)
{
	FLinearColor L = FLinearColor::FromSRGBColor(FColor(R, G, B));
	L.A = Alpha;
	return VC(L);
}

void FLowPolyMeshBuilder::AddTri(const FVector& A, const FVector& B, const FVector& C, const FLinearColor& Color, const FVector& Inside)
{
	FVector N = FVector::CrossProduct(C - A, B - A).GetSafeNormal();
	const FVector Centroid = (A + B + C) / 3.f;
	FTri T;
	// UE: front face when (P2-P0)x(P1-P0) points outward
	if (FVector::DotProduct(N, Centroid - Inside) >= 0.f)
	{
		T.P[0] = FVector3f(A); T.P[1] = FVector3f(B); T.P[2] = FVector3f(C);
	}
	else
	{
		T.P[0] = FVector3f(A); T.P[1] = FVector3f(C); T.P[2] = FVector3f(B);
		N = -N;
	}
	for (int32 i = 0; i < 3; ++i) { T.N[i] = FVector3f(N); T.C[i] = Color; }
	Tris.Add(T);
}

void FLowPolyMeshBuilder::AddTriSmooth(const FVector& A, const FVector& B, const FVector& C,
	const FLinearColor& CA, const FLinearColor& CB, const FLinearColor& CC, const FVector& NormalHint)
{
	FTri T;
	const FVector Face = FVector::CrossProduct(C - A, B - A);
	const bool bKeep = FVector::DotProduct(Face, NormalHint) >= 0.f;
	T.P[0] = FVector3f(A);
	T.P[1] = FVector3f(bKeep ? B : C);
	T.P[2] = FVector3f(bKeep ? C : B);
	T.C[0] = CA; T.C[1] = bKeep ? CB : CC; T.C[2] = bKeep ? CC : CB;
	for (int32 i = 0; i < 3; ++i) T.N[i] = FVector3f(NormalHint.GetSafeNormal());
	Tris.Add(T);
}

void FLowPolyMeshBuilder::AddTriN(const FVector& A, const FVector& B, const FVector& C,
	const FVector& NA, const FVector& NB, const FVector& NC, const FLinearColor& Color)
{
	const FVector Face = FVector::CrossProduct(C - A, B - A);
	if (Face.SizeSquared() < 1e-14) return;   // degenerate (e.g. at a pole)
	const bool bKeep = FVector::DotProduct(Face, NA + NB + NC) >= 0.f;
	FTri T;
	T.P[0] = FVector3f(A);                 T.N[0] = FVector3f(NA);
	T.P[1] = FVector3f(bKeep ? B : C);     T.N[1] = FVector3f(bKeep ? NB : NC);
	T.P[2] = FVector3f(bKeep ? C : B);     T.N[2] = FVector3f(bKeep ? NC : NB);
	for (int32 i = 0; i < 3; ++i) T.C[i] = Color;
	Tris.Add(T);
}

void FLowPolyMeshBuilder::AddBlob(const FVector& Center, const FVector& Radii, int32 Subdiv, float Jitter, FRandomStream& Rng,
	TFunctionRef<FLinearColor(const FVector& FaceNormal)> ShadeFn)
{
	// Icosahedron
	const float t = (1.f + FMath::Sqrt(5.f)) / 2.f;
	TArray<FVector> V = {
		{-1, t, 0}, {1, t, 0}, {-1, -t, 0}, {1, -t, 0},
		{0, -1, t}, {0, 1, t}, {0, -1, -t}, {0, 1, -t},
		{t, 0, -1}, {t, 0, 1}, {-t, 0, -1}, {-t, 0, 1} };
	for (FVector& P : V) P.Normalize();
	TArray<FIntVector> F = {
		{0,11,5},{0,5,1},{0,1,7},{0,7,10},{0,10,11},{1,5,9},{5,11,4},{11,10,2},{10,7,6},{7,1,8},
		{3,9,4},{3,4,2},{3,2,6},{3,6,8},{3,8,9},{4,9,5},{2,4,11},{6,2,10},{8,6,7},{9,8,1} };

	for (int32 s = 0; s < Subdiv; ++s)
	{
		TMap<uint64, int32> Mid;
		auto GetMid = [&](int32 a, int32 b)
		{
			const uint64 Key = a < b ? (uint64(a) << 32 | uint32(b)) : (uint64(b) << 32 | uint32(a));
			if (int32* Found = Mid.Find(Key)) return *Found;
			const int32 Idx = V.Add(((V[a] + V[b]) * 0.5f).GetSafeNormal());
			Mid.Add(Key, Idx);
			return Idx;
		};
		TArray<FIntVector> NF;
		for (const FIntVector& Tri : F)
		{
			const int32 a = GetMid(Tri.X, Tri.Y), b = GetMid(Tri.Y, Tri.Z), c = GetMid(Tri.Z, Tri.X);
			NF.Append({ {Tri.X, a, c}, {Tri.Y, b, a}, {Tri.Z, c, b}, {a, b, c} });
		}
		F = MoveTemp(NF);
	}

	TArray<FVector> P;
	P.Reserve(V.Num());
	for (const FVector& D : V)
	{
		const float J = 1.f + Rng.FRandRange(-Jitter, Jitter);
		P.Add(Center + D * Radii * J);
	}
	for (const FIntVector& Tri : F)
	{
		const FVector A = P[Tri.X], B = P[Tri.Y], C = P[Tri.Z];
		FVector N = FVector::CrossProduct(B - A, C - A).GetSafeNormal();
		if (FVector::DotProduct(N, (A + B + C) / 3.f - Center) < 0.f) N = -N;
		AddTri(A, B, C, ShadeFn(N), Center);
	}
}

void FLowPolyMeshBuilder::AddFrustum(const FVector& Base, float BottomRadius, float TopRadius, float Height, int32 Sides,
	const FLinearColor& Color, FRandomStream& Rng, float Jitter, bool bCapBottom, const FQuat& Rot)
{
	TArray<FVector> Bot, Top;
	const float Phase = Rng.FRandRange(0.f, 2.f * PI);
	for (int32 i = 0; i < Sides; ++i)
	{
		const float A = Phase + 2.f * PI * i / Sides;
		const FVector Dir(FMath::Cos(A), FMath::Sin(A), 0.f);
		const float J = 1.f + Rng.FRandRange(-Jitter, Jitter);
		Bot.Add(Base + Rot.RotateVector(Dir * BottomRadius * J));
		Top.Add(Base + Rot.RotateVector(Dir * TopRadius * J + FVector(0, 0, Height)));
	}
	const FVector Axis = Rot.RotateVector(FVector::UpVector);
	const FVector Mid = Base + Axis * Height * 0.4f;
	const FVector Tip = Base + Axis * Height;
	for (int32 i = 0; i < Sides; ++i)
	{
		const int32 j = (i + 1) % Sides;
		if (TopRadius <= KINDA_SMALL_NUMBER)
		{
			AddTri(Bot[i], Bot[j], Tip, Color, Base + Axis * Height * 0.25f);
		}
		else
		{
			AddTri(Bot[i], Bot[j], Top[j], Color, Mid);
			AddTri(Bot[i], Top[j], Top[i], Color, Mid);
			AddTri(Top[i], Top[j], Tip + Axis * 0.f, Color, Mid - Axis * Height); // top cap (flat)
		}
		if (bCapBottom)
		{
			AddTri(Bot[i], Bot[j], Base, Color, Base + Axis * Height);
		}
	}
}

void FLowPolyMeshBuilder::AddQuadUV(const FVector& A, const FVector& B, const FVector& C, const FVector& D,
	const FVector2f& UA, const FVector2f& UB, const FVector2f& UC, const FVector2f& UD, const FVector& Normal, const FLinearColor& Color)
{
	auto Tri = [&](const FVector& P0, const FVector& P1, const FVector& P2, const FVector2f& U0, const FVector2f& U1, const FVector2f& U2)
	{
		FTri T;
		// UE treats (P2-P0)x(P1-P0) along the normal as front-facing; flip the winding to match
		const bool bFlip = FVector::DotProduct(FVector::CrossProduct(P2 - P0, P1 - P0), Normal) < 0.f;
		const FVector P[3] = { P0, bFlip ? P2 : P1, bFlip ? P1 : P2 };
		const FVector2f U[3] = { U0, bFlip ? U2 : U1, bFlip ? U1 : U2 };
		for (int32 i = 0; i < 3; ++i)
		{
			T.P[i] = FVector3f(P[i]);
			T.N[i] = FVector3f(Normal.GetSafeNormal());
			T.C[i] = Color;
			T.UV[i] = U[i];
		}
		Tris.Add(T);
	};
	Tri(A, B, C, UA, UB, UC);
	Tri(A, C, D, UA, UC, UD);
}

UStaticMesh* FLowPolyMeshBuilder::Build(UObject* Outer, FName Name, UMaterialInterface* Material, bool bBoxCollision) const
{
	return Build(Outer, Name, TArray<UMaterialInterface*>{ Material }, bBoxCollision);
}

UStaticMesh* FLowPolyMeshBuilder::Build(UObject* Outer, FName Name, const TArray<UMaterialInterface*>& Materials, bool bBoxCollision) const
{
	FMeshDescription Desc;
	FStaticMeshAttributes Attr(Desc);
	Attr.Register();

	TVertexAttributesRef<FVector3f> Positions = Attr.GetVertexPositions();
	TVertexInstanceAttributesRef<FVector3f> Normals = Attr.GetVertexInstanceNormals();
	TVertexInstanceAttributesRef<FVector3f> Tangents = Attr.GetVertexInstanceTangents();
	TVertexInstanceAttributesRef<float> Signs = Attr.GetVertexInstanceBinormalSigns();
	TVertexInstanceAttributesRef<FVector4f> Colors = Attr.GetVertexInstanceColors();
	TVertexInstanceAttributesRef<FVector2f> UVs = Attr.GetVertexInstanceUVs();
	TPolygonGroupAttributesRef<FName> SlotNames = Attr.GetPolygonGroupMaterialSlotNames();

	const int32 NumSlots = FMath::Max(1, Materials.Num());
	TArray<FPolygonGroupID> Groups;
	TArray<FName> Slots;
	for (int32 k = 0; k < NumSlots; ++k)
	{
		Slots.Add(k == 0 ? FName(TEXT("Mat")) : FName(*FString::Printf(TEXT("Mat%d"), k)));
		Groups.Add(Desc.CreatePolygonGroup());
		SlotNames[Groups.Last()] = Slots.Last();
	}
	int32 Mark = 0, Section = 0;

	Desc.ReserveNewVertices(Tris.Num() * 3);
	Desc.ReserveNewVertexInstances(Tris.Num() * 3);
	Desc.ReserveNewTriangles(Tris.Num());

	int32 Bad = 0;
	for (int32 TriIndex = 0; TriIndex < Tris.Num(); ++TriIndex)
	{
		const FTri& T = Tris[TriIndex];
		while (Mark < SectionMarks.Num() && SectionMarks[Mark].Key <= TriIndex) Section = FMath::Clamp(SectionMarks[Mark++].Value, 0, NumSlots - 1);
		// Skip triangles with non-finite data rather than poisoning the whole mesh's bounds
		if (T.P[0].ContainsNaN() || T.P[1].ContainsNaN() || T.P[2].ContainsNaN()
			|| T.N[0].ContainsNaN() || T.N[1].ContainsNaN() || T.N[2].ContainsNaN())
		{
			++Bad;
			continue;
		}
		TArray<FVertexInstanceID, TInlineAllocator<3>> Inst;
		for (int32 i = 0; i < 3; ++i)
		{
			const FVertexID V = Desc.CreateVertex();
			Positions[V] = T.P[i];
			const FVertexInstanceID VI = Desc.CreateVertexInstance(V);
			const FVector3f N = T.N[i];
			FVector3f Tan = FVector3f::CrossProduct(N, FMath::Abs(N.Z) < 0.9f ? FVector3f::UpVector : FVector3f::ForwardVector).GetSafeNormal();
			Normals[VI] = N;
			Tangents[VI] = Tan;
			Signs[VI] = 1.f;
			Colors[VI] = FVector4f(T.C[i].R, T.C[i].G, T.C[i].B, T.C[i].A);
			UVs[VI] = T.UV[i];
			Inst.Add(VI);
		}
		Desc.CreateTriangle(Groups[Section], Inst);
	}

	if (Bad > 0) UE_LOG(LogTemp, Warning, TEXT("TinyPlanet: %s dropped %d of %d triangles with NaN data"), *Name.ToString(), Bad, Tris.Num());

	UStaticMesh* Mesh = NewObject<UStaticMesh>(Outer, Name, RF_Transient);
	for (int32 k = 0; k < NumSlots; ++k)
	{
#if WITH_EDITORONLY_DATA
		Mesh->GetStaticMaterials().Add(FStaticMaterial(Materials.IsValidIndex(k) ? Materials[k] : nullptr, Slots[k], Slots[k]));
#else
		Mesh->GetStaticMaterials().Add(FStaticMaterial(Materials.IsValidIndex(k) ? Materials[k] : nullptr, Slots[k]));   // (no imported slot name in a cooked game)
#endif
	}

	UStaticMesh::FBuildMeshDescriptionsParams Params;
	Params.bFastBuild = true;
	Params.bBuildSimpleCollision = bBoxCollision;
	Params.bAllowCpuAccess = false;
	Params.bMarkPackageDirty = false;
	Params.bCommitMeshDescription = false;
	Mesh->BuildFromMeshDescriptions({ &Desc }, Params);
	return Mesh;
}
