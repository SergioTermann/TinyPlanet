// What the world does when you talk to it (see PlanetGod.h): plant and place things, clear an area, raise
// hills or dig lakes. Every edit is kept in Saved/World/GodEdits.json and replayed after the planet is
// generated, so the changes stay; "undo" takes back the newest batch by rebuilding from the rest.
//
// Ground edits are smooth bumps added on top of HeightAt (after the planning: the villa, dock and channels were
// placed on the untouched planet), faded out around buildings so nothing ends up buried or hanging. Everything
// standing on the ground in the area is moved up or down with it.

#include "PlanetWorld.h"
#include "PlanetOnline.h"
#include "PlanetUser.h"
#include "Algo/Unique.h"
#include "PlanetGod.h"
#include "PlanetInteract.h"
#include "PlanetRocket.h"
#include "PlanetSkyDeck.h"
#include "PlanetWaypoint.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "HAL/FileManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace PlanetGodWorldDetail
{
	static FString EditsPath() { return PlanetUser::WorldDir() / TEXT("GodEdits.json"); }   // per planet (PlanetUser::WorldDir)

	static void Basis(const FVector& D, FVector& T1, FVector& T2)
	{
		T1 = FVector::CrossProduct(D, FMath::Abs(D.Z) < 0.9f ? FVector::UpVector : FVector::ForwardVector).GetSafeNormal();
		T2 = FVector::CrossProduct(D, T1);
	}

	/** A point within RadiusCm of Dir on the surface (uniform over the disc). */
	static FVector Scatter(const FVector& Dir, float RadiusCm, float PlanetR, FRandomStream& R)
	{
		FVector T1, T2;
		Basis(Dir, T1, T2);
		const float A = R.FRandRange(0.f, 2.f * PI), Rr = RadiusCm * FMath::Sqrt(R.FRand());
		return (Dir * PlanetR + T1 * FMath::Cos(A) * Rr + T2 * FMath::Sin(A) * Rr).GetSafeNormal();
	}

	static float SurfDist(const FVector& A, const FVector& B, float PlanetR)
	{
		return FMath::Acos(FMath::Clamp(float(FVector::DotProduct(A, B)), -1.f, 1.f)) * PlanetR;
	}

	static bool IsMadeKind(const FString& K)
	{
		return K == TEXT("rock") || K.StartsWith(TEXT("flower")) || K == TEXT("block") || K == TEXT("ball") || K == TEXT("pillar")
			|| K == TEXT("cone") || K == TEXT("lamp") || K == TEXT("hut");
	}

	static const TCHAR* KindName(const FString& K)
	{
		if (K == TEXT("tree")) return TEXT("棵树");
		if (K == TEXT("oak")) return TEXT("棵橡树");
		if (K == TEXT("pine")) return TEXT("棵松树");
		if (K == TEXT("palm")) return TEXT("棵棕榈");
		if (K == TEXT("eucalyptus")) return TEXT("棵桉树");
		if (K == TEXT("bush")) return TEXT("丛灌木");
		if (K == TEXT("rock")) return TEXT("块大石头");
		if (K == TEXT("flower")) return TEXT("朵花");
		if (K == TEXT("block")) return TEXT("个方块");
		if (K == TEXT("ball")) return TEXT("个球");
		if (K == TEXT("pillar")) return TEXT("根柱子");
		if (K == TEXT("cone")) return TEXT("个圆锥");
		if (K == TEXT("lamp")) return TEXT("盏路灯");
		if (K == TEXT("hut")) return TEXT("座小屋");
		return TEXT("样东西");
	}
}

using namespace PlanetGodWorldDetail;

// ------------------------------------------------------------------------------------------
// Ground
// ------------------------------------------------------------------------------------------

float APlanetWorld::GodMask(const FVector& D) const
{
	float M = 1.f;
	// The villa and its garden: the ground there was levelled for it
	float X = 0.f, Y = 0.f;
	if (HomeLocal(D, X, Y))
	{
		const float Dist = FMath::Sqrt(X * X + Y * Y);
		M = FMath::Min(M, FMath::SmoothStep(2600.f, 4200.f, Dist));
		if (M <= 0.f) return 0.f;
	}
	if (IsNearDock(D, 5.f)) return 0.f;
	if (IsNearDock(D, 14.f)) M = FMath::Min(M, 0.4f);
	for (const FVector4& P : GodProtected)
	{
		const float Dist = SurfDist(D, FVector(P), Radius);
		M = FMath::Min(M, FMath::SmoothStep(float(P.W), float(P.W) * 2.2f, Dist));
		if (M <= 0.f) return 0.f;
	}
	return M;
}

float APlanetWorld::GodBumpAt(const FVector& D) const
{
	float Sum = 0.f;
	for (const FGodBump& B : GodBumps)
	{
		const float Dot = FVector::DotProduct(D, B.Dir);
		if (Dot < B.CosReach) continue;
		const float Dist = FMath::Acos(FMath::Min(Dot, 1.f)) * Radius;
		Sum += B.HeightCm * 0.5f * (1.f + FMath::Cos(PI * FMath::Min(Dist / B.RadiusCm, 1.f)));
	}
	if (Sum == 0.f) return 0.f;
	float M = GodMask(D);
	// Hills don't block the boat's channels
	if (Sum > 0.f && WaterCells.Num() > 0) M *= FMath::SmoothStep(WaterwayCutHalf * 0.6f, WaterwayCutHalf * 1.4f, WaterwayDistance(D));
	return Sum * M;
}

void APlanetWorld::GodCollectProtected()
{
	GodProtected.Reset();
	UWorld* W = GetWorld();
	if (!W) return;
	const FVector Ctr = GetActorLocation();
	auto Add = [&](const FVector& WorldPos, float RadiusCm)
	{
		const FVector Rel = WorldPos - Ctr;
		if (Rel.Size() > Radius * 1.6f) return;   // another planet's, or high in the sky
		GodProtected.Add(FVector4(Rel.GetSafeNormal(), RadiusCm));
	};
	for (TActorIterator<APlanetWaypoint> It(W); It; ++It) Add(It->GetActorLocation(), 1200.f);
	if (RocketStation) Add(RocketStation->GetActorLocation(), 1800.f);
	if (SkyDeck) Add(SkyDeck->GetPadGround(), 900.f);
	for (TActorIterator<APlanetInteractable> It(W); It; ++It)
	{
		// Loose things can be picked up anyway; fixed ones (screens, seats, switches outdoors) keep their ground
		if (Cast<APlanetProp>(*It)) continue;
		Add(It->GetActorLocation(), 500.f);
	}
}

TArray<UInstancedStaticMeshComponent*> APlanetWorld::GodGroundISMs() const
{
	TArray<UInstancedStaticMeshComponent*> L;
	for (UInstancedStaticMeshComponent* I : TreeISMs) if (I) L.Add(I);
	for (UInstancedStaticMeshComponent* I : { TreeCollision.Get(), Bushes.Get(), Pebbles.Get() }) if (I) L.Add(I);
	for (UInstancedStaticMeshComponent* I : GodISMs) if (I) L.Add(I);
	return L;
}

bool APlanetWorld::GodTerrain(const FGodEdit& E, FString& OutDone)
{
	if (FMath::IsNearlyZero(E.HeightCm) || E.RadiusCm < 100.f) return false;
	FGodBump B;
	B.Dir = E.Dir;
	B.RadiusCm = E.RadiusCm;
	B.HeightCm = E.HeightCm;
	B.CosReach = FMath::Cos(E.RadiusCm / Radius);

	// What stands on the ground there, and the ground under it before the change
	struct FOn { UInstancedStaticMeshComponent* ISM; int32 Index; float H0; };
	TArray<FOn> On;
	const FVector Ctr = GetActorLocation();
	for (UInstancedStaticMeshComponent* ISM : GodGroundISMs())
	{
		for (int32 i = 0; i < ISM->GetInstanceCount(); ++i)
		{
			FTransform T;
			ISM->GetInstanceTransform(i, T, true);
			const FVector D = (T.GetLocation() - Ctr).GetSafeNormal();
			if (FVector::DotProduct(D, B.Dir) < B.CosReach) continue;
			On.Add({ ISM, i, HeightAt(D) });
		}
	}
	TArray<TPair<UPointLightComponent*, float>> Lit;
	for (UPointLightComponent* L : GodLights)
	{
		const FVector D = (L->GetComponentLocation() - Ctr).GetSafeNormal();
		if (FVector::DotProduct(D, B.Dir) >= B.CosReach) Lit.Add({ L, HeightAt(D) });
	}
	const float Before = HeightAt(B.Dir);

	GodBumps.Add(B);

	// Move them with the ground; trees and flowers that are now under water drown
	TMap<UInstancedStaticMeshComponent*, TArray<int32>> Drowned;
	for (const FOn& O : On)
	{
		FTransform T;
		O.ISM->GetInstanceTransform(O.Index, T, true);
		const FVector D = (T.GetLocation() - Ctr).GetSafeNormal();
		const float H1 = HeightAt(D);
		T.AddToTranslation(D * (H1 - O.H0));
		O.ISM->UpdateInstanceTransform(O.Index, T, true, false, true);
		const bool bPlant = TreeISMs.Contains(O.ISM) || O.ISM == TreeCollision || O.ISM == Bushes || GodISMKinds.FindRef(O.ISM).StartsWith(TEXT("flower"));
		if (bPlant && H1 < 10.f) Drowned.FindOrAdd(O.ISM).Add(O.Index);
	}
	for (TPair<UInstancedStaticMeshComponent*, TArray<int32>>& P : Drowned)
	{
		P.Value.Sort([](int32 A, int32 Bi) { return A > Bi; });
		P.Value.SetNum(Algo::Unique(P.Value));
		P.Key->RemoveInstances(P.Value);
	}
	for (const TPair<UPointLightComponent*, float>& L : Lit)
	{
		const FVector D = (L.Key->GetComponentLocation() - Ctr).GetSafeNormal();
		L.Key->AddWorldOffset(D * (HeightAt(D) - L.Value));
	}
	for (UInstancedStaticMeshComponent* ISM : GodGroundISMs()) ISM->MarkRenderStateDirty();

	if (!bGodDefer) GodRebuildGround();
	const float After = HeightAt(B.Dir);
	const float Moved = (After - Before) / 100.f;
	if (FMath::Abs(Moved) < 0.2f)
	{
		OutDone = TEXT("那里靠着建筑，地面没动");
		return true;
	}
	if (Moved > 0.f) OutDone = FString::Printf(TEXT("地面隆起了 %.0f 米"), Moved);
	else OutDone = After < 0.f ? FString::Printf(TEXT("挖下去 %.0f 米，积成了水"), -Moved) : FString::Printf(TEXT("地面陷下去 %.0f 米"), -Moved);
	return true;
}

void APlanetWorld::GodRebuildGround()
{
	BuildTerrain();
	BuildOcean();
	UpdateGrass(true);
}

// ------------------------------------------------------------------------------------------
// Things
// ------------------------------------------------------------------------------------------

UInstancedStaticMeshComponent* APlanetWorld::GodISM(const FString& Key, UStaticMesh* Mesh, UMaterialInterface* Mat, bool bCollide)
{
	if (const int32* Found = GodISMIndex.Find(Key)) return GodISMs[*Found];
	UInstancedStaticMeshComponent* C = NewObject<UInstancedStaticMeshComponent>(this, MakeUniqueObjectName(this, UInstancedStaticMeshComponent::StaticClass(), TEXT("God")), RF_Transient);
	C->SetupAttachment(RootComponent);
	C->SetMobility(EComponentMobility::Movable);
	C->SetCanEverAffectNavigation(false);
	if (bCollide) C->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	else C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetStaticMesh(Mesh);
	if (Mat) C->SetMaterial(0, Mat);
	C->RegisterComponent();
	GodISMIndex.Add(Key, GodISMs.Add(C));
	GodISMKinds.Add(C, Key);
	return C;
}

bool APlanetWorld::GodPlace(const FGodEdit& E, FString& OutDone)
{
	FRandomStream R(E.Seed);
	const FString& K = E.Kind;
	const int32 Count = FMath::Clamp(E.Count, 1, 40);
	const float Size = FMath::Clamp(E.Size, 0.3f, 4.f);
	FLinearColor Col;
	const bool bColor = PlanetGod::ParseColor(E.Color, Col);

	UMaterialInterface* LitMat = LoadMat(TEXT("/Game/Materials/M_Lit.M_Lit"), TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	auto Shape = [](const TCHAR* Name) { return LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Engine/BasicShapes/%s.%s"), Name, Name)); };
	auto Painted = [&](const TCHAR* Name, const FLinearColor& C, float Rough = 0.6f, const FLinearColor& Glow = FLinearColor::Black) -> UInstancedStaticMeshComponent*
	{
		const FString Key = FString::Printf(TEXT("%s|%s|%s"), Name, *C.ToFColor(true).ToHex(), *Glow.ToFColor(true).ToHex());
		if (const int32* Found = GodISMIndex.Find(Key)) return GodISMs[*Found];
		return GodISM(Key, Shape(Name), MakeLitMID(LitMat, C, Rough, 0.f, Glow), true);
	};

	const bool bBig = K == TEXT("hut") || K == TEXT("rock") || K == TEXT("block") || K == TEXT("pillar") || K == TEXT("cone") || K == TEXT("ball") || K.Contains(TEXT("tree"))
		|| K == TEXT("oak") || K == TEXT("pine") || K == TEXT("palm") || K == TEXT("eucalyptus");
	// How far apart: trees need room for their crowns
	const float Spacing = (K == TEXT("flower") ? 90.f : K == TEXT("bush") ? 220.f : K == TEXT("hut") ? 650.f : bBig ? 420.f : 300.f) * FMath::Max(1.f, Size);
	const float AutoR = Count <= 1 ? 0.f : Spacing * FMath::Sqrt(float(Count)) * 0.62f;
	const float Spread = E.RadiusCm > 0.f ? FMath::Max(E.RadiusCm, Count > 1 ? Spacing : 0.f) : AutoR;

	TArray<FVector> Spots;
	for (int32 Try = 0; Try < Count * 12 && Spots.Num() < Count; ++Try)
	{
		const FVector D = Spots.Num() == 0 && Try < 3 && Count == 1 ? E.Dir : Scatter(E.Dir, Spread, Radius, R);
		const float H = HeightAt(D);
		if (H < 8.f) continue;                                          // not in the water
		if (IsNearHome(D, bBig ? 13.f : 7.f) || IsNearDock(D, bBig ? 3.f : 1.f) || IsOnHomePath(D, 1.5f)) continue;
		bool bRoom = true;
		for (const FVector& S : Spots) if (SurfDist(S, D, Radius) < Spacing * 0.7f) { bRoom = false; break; }
		if (!bRoom) continue;
		Spots.Add(D);
	}
	if (Spots.Num() == 0)
	{
		OutDone = TEXT("那里放不下（水里、别墅或码头太近）");
		return false;
	}

	for (const FVector& D : Spots)
	{
		const float Yaw = R.FRandRange(0.f, 360.f);
		const float S = Size * R.FRandRange(0.85f, 1.15f);
		int32 Tree = INDEX_NONE;
		if (K == TEXT("oak")) Tree = R.FRand() < 0.6f ? 0 : 4;
		else if (K == TEXT("pine")) Tree = 1;
		else if (K == TEXT("palm")) Tree = 2;
		else if (K == TEXT("eucalyptus")) Tree = 3;
		else if (K == TEXT("tree") || K == TEXT("forest")) { const float P = R.FRand(); Tree = P < 0.5f ? 0 : P < 0.75f ? 4 : 3; }
		if (Tree != INDEX_NONE && TreeISMs.IsValidIndex(Tree))
		{
			const FVector Lean(R.FRandRange(-4.f, 4.f), 0.f, R.FRandRange(-4.f, 4.f));
			PlaceOnSurface(TreeISMs[Tree], D, Yaw, FVector(S), 15.f, Lean);
			PlaceOnSurface(TreeCollision, D, Yaw, FVector(0.45f * S, 0.45f * S, 2.6f * S), 15.f, Lean);
		}
		else if (K == TEXT("bush"))
		{
			PlaceOnSurface(Bushes, D, Yaw, FVector(S, S, S * R.FRandRange(0.8f, 1.2f)), 12.f);
		}
		else if (K == TEXT("rock"))
		{
			UInstancedStaticMeshComponent* I = GodISM(TEXT("rock"), PebbleMesh, nullptr, true);
			const float RS = 14.f * S;
			PlaceOnSurface(I, D, Yaw, FVector(RS * R.FRandRange(0.9f, 1.2f), RS, RS * R.FRandRange(0.7f, 1.f)), RS * 2.5f,
				FVector(R.FRandRange(-8.f, 8.f), 0.f, R.FRandRange(-8.f, 8.f)));
		}
		else if (K == TEXT("flower") && FlowerMeshes.Num() > 0)
		{
			const int32 F = R.RandRange(0, FlowerMeshes.Num() - 1);
			UInstancedStaticMeshComponent* I = GodISM(FString::Printf(TEXT("flower%d"), F), FlowerMeshes[F], nullptr, false);
			I->SetCastShadow(false);
			PlaceOnSurface(I, D, Yaw, FVector(S * 1.3f), 2.f);
		}
		else if (K == TEXT("block") || K == TEXT("ball") || K == TEXT("pillar") || K == TEXT("cone"))
		{
			static const FLinearColor Defaults[] = { FLinearColor(0.75f, 0.32f, 0.22f), FLinearColor(0.22f, 0.45f, 0.8f), FLinearColor(0.9f, 0.75f, 0.25f), FLinearColor(0.35f, 0.65f, 0.35f) };
			const FLinearColor C = bColor ? Col : Defaults[R.RandRange(0, 3)];
			const TCHAR* Mesh = K == TEXT("block") ? TEXT("Cube") : K == TEXT("ball") ? TEXT("Sphere") : K == TEXT("pillar") ? TEXT("Cylinder") : TEXT("Cone");
			const FVector Sc = K == TEXT("pillar") ? FVector(0.6f, 0.6f, 4.f) * S : FVector(1.5f) * S;
			PlaceOnSurface(Painted(Mesh, C), D, Yaw, Sc, K == TEXT("ball") ? 20.f * S : 3.f);
		}
		else if (K == TEXT("lamp"))
		{
			const float H = 330.f * S;
			PlaceOnSurface(Painted(TEXT("Cylinder"), FLinearColor(0.08f, 0.08f, 0.09f), 0.4f), D, Yaw, FVector(0.12f * S, 0.12f * S, H / 100.f), 5.f);
			const FLinearColor Warm = bColor ? Col : FLinearColor(1.f, 0.78f, 0.45f);
			const FVector Top = GetActorLocation() + D * (Radius + HeightAt(D) + H + 18.f * S);
			UInstancedStaticMeshComponent* Head = Painted(TEXT("Sphere"), Warm, 0.3f, Warm * 6.f);
			Head->AddInstance(FTransform(FRotationMatrix::MakeFromZ(D).ToQuat(), Top, FVector(0.42f * S)), true);
			if (GodLights.Num() < 16)
			{
				UPointLightComponent* L = NewObject<UPointLightComponent>(this, MakeUniqueObjectName(this, UPointLightComponent::StaticClass(), TEXT("GodLamp")), RF_Transient);
				L->SetupAttachment(RootComponent);
				L->SetMobility(EComponentMobility::Movable);
				L->SetIntensityUnits(ELightUnits::Lumens);
				L->SetIntensity(1500.f * S);
				L->SetLightColor(Warm);
				L->SetAttenuationRadius(1400.f * S);
				L->SetSourceRadius(20.f);
				L->SetCastShadows(false);
				L->RegisterComponent();
				L->SetWorldLocation(Top - D * 30.f * S);
				GodLights.Add(L);
			}
		}
		else if (K == TEXT("hut"))
		{
			const FLinearColor Wall = bColor ? Col : FLinearColor(0.62f, 0.42f, 0.26f);
			PlaceOnSurface(Painted(TEXT("Cylinder"), Wall, 0.8f), D, Yaw, FVector(3.6f, 3.6f, 2.5f) * S, 10.f);
			// The roof: a round cone on top, a little wider than the walls
			const FVector Up = D;
			const FVector Base = GetActorLocation() + D * (Radius + HeightAt(D) - 10.f + 250.f * S);
			UInstancedStaticMeshComponent* Roof = Painted(TEXT("Cone"), FLinearColor(0.55f, 0.18f, 0.12f), 0.7f);
			const FVector RS = FVector(4.6f, 4.6f, 2.f) * S;
			Roof->AddInstance(FTransform(FRotationMatrix::MakeFromZ(Up).ToQuat() * FQuat(FRotator(0.f, Yaw, 0.f)), Base + Up * 50.f * RS.Z, RS), true);
		}
	}
	OutDone = FString::Printf(TEXT("%d %s"), Spots.Num(), KindName(K));
	return true;
}

bool APlanetWorld::GodRemove(const FGodEdit& E, FString& OutDone)
{
	const FString& K = E.Kind;
	const float R = FMath::Clamp(E.RadiusCm > 0.f ? E.RadiusCm : 1000.f, 100.f, 8000.f);
	const FVector Ctr = GetActorLocation();
	const bool bAll = K == TEXT("all") || K.IsEmpty();
	const bool bTrees = bAll || K == TEXT("tree") || K == TEXT("oak") || K == TEXT("pine") || K == TEXT("palm") || K == TEXT("eucalyptus");
	TArray<UInstancedStaticMeshComponent*> From;
	if (bTrees) { for (UInstancedStaticMeshComponent* I : TreeISMs) From.Add(I); From.Add(TreeCollision); }
	if (bAll || K == TEXT("bush")) From.Add(Bushes);
	if (bAll || K == TEXT("rock")) From.Add(Pebbles);
	for (UInstancedStaticMeshComponent* I : GodISMs)
	{
		const FString& Key = GodISMKinds.FindRef(I);
		const bool bFlower = Key.StartsWith(TEXT("flower"));
		const bool bRock = Key == TEXT("rock");
		if (bAll || (K == TEXT("made") && !bFlower) || (K == TEXT("flower") && bFlower) || (K == TEXT("rock") && bRock)) From.Add(I);
	}
	int32 Gone = 0;
	for (UInstancedStaticMeshComponent* I : From)
	{
		if (!I) continue;
		TArray<int32> Kill;
		for (int32 i = 0; i < I->GetInstanceCount(); ++i)
		{
			FTransform T;
			I->GetInstanceTransform(i, T, true);
			if (SurfDist((T.GetLocation() - Ctr).GetSafeNormal(), E.Dir, Radius) < R) Kill.Add(i);
		}
		if (Kill.Num() == 0) continue;
		Kill.Sort([](int32 A, int32 B) { return A > B; });
		I->RemoveInstances(Kill);
		if (I != TreeCollision) Gone += Kill.Num();
	}
	if (bAll || K == TEXT("made"))
	{
		for (int32 i = GodLights.Num() - 1; i >= 0; --i)
		{
			if (SurfDist((GodLights[i]->GetComponentLocation() - Ctr).GetSafeNormal(), E.Dir, Radius) >= R) continue;
			GodLights[i]->DestroyComponent();
			GodLights.RemoveAt(i);
		}
	}
	OutDone = Gone > 0 ? FString::Printf(TEXT("清掉了 %d 样"), Gone) : FString(TEXT("那里没有要清的东西"));
	return Gone > 0;
}

APlanetWorld::FGodCount APlanetWorld::GodCount(const FVector& Dir, float RadiusCm) const
{
	FGodCount N;
	const FVector Ctr = GetActorLocation();
	const float R = FMath::Clamp(RadiusCm, 100.f, 8000.f);
	auto Count = [&](const UInstancedStaticMeshComponent* I)
	{
		int32 C = 0;
		if (!I) return C;
		for (int32 i = 0; i < I->GetInstanceCount(); ++i)
		{
			FTransform T;
			I->GetInstanceTransform(i, T, true);
			if (SurfDist((T.GetLocation() - Ctr).GetSafeNormal(), Dir, Radius) < R) ++C;
		}
		return C;
	};
	for (const UInstancedStaticMeshComponent* I : TreeISMs) N.Trees += Count(I);
	N.Bushes = Count(Bushes);
	N.Rocks = Count(Pebbles);
	for (UInstancedStaticMeshComponent* I : GodISMs)
	{
		const FString& Key = GodISMKinds.FindRef(I);
		const int32 C = Count(I);
		if (Key.StartsWith(TEXT("flower"))) N.Flowers += C;
		else if (Key == TEXT("rock")) N.Rocks += C;
		else if (IsMadeKind(Key) || !Key.IsEmpty()) N.Made += C;
	}
	for (const UPointLightComponent* L : GodLights) if (L && SurfDist((L->GetComponentLocation() - Ctr).GetSafeNormal(), Dir, Radius) < R) ++N.Lamps;
	N.Slope = SlopeAt(Dir);
	N.bNearHome = IsNearHome(Dir, 8.f + R / 100.f);
	N.bNearDock = IsNearDock(Dir, 2.f + R / 100.f);
	return N;
}

// ------------------------------------------------------------------------------------------
// Batches, saving, replaying
// ------------------------------------------------------------------------------------------

bool APlanetWorld::GodApply(const FGodEdit& E, FString& OutDone)
{
	if (bSatellite || !bHasGenerated) { OutDone = TEXT("这颗星球还不听你的"); return false; }
	WaitForGroundReaders();   // the minimap painter reads the ground on a worker thread
	if (GodProtected.Num() == 0) GodCollectProtected();
	bool bOk = false;
	if (E.Op == TEXT("place")) bOk = GodPlace(E, OutDone);
	else if (E.Op == TEXT("remove")) bOk = GodRemove(E, OutDone);
	else if (E.Op == TEXT("terrain")) bOk = GodTerrain(E, OutDone);
	if (bOk && !bGodReplaying) GodEdits.Add(E);
	return bOk;
}

int32 APlanetWorld::GodNewBatch() const
{
	int32 B = 0;
	for (const FGodEdit& E : GodEdits) B = FMath::Max(B, E.Batch);
	return B + 1;
}

void APlanetWorld::GodClearMade()
{
	GodBumps.Reset();
	for (UInstancedStaticMeshComponent* I : GodISMs) if (I) I->ClearInstances();
	for (UPointLightComponent* L : GodLights) if (L) L->DestroyComponent();
	GodLights.Reset();
}

void APlanetWorld::GodReplay(bool bRescatter)
{
	GodClearMade();
	if (bRescatter) ScatterProps();   // the trees and stones that were there before any edit
	GodCollectProtected();
	bool bGround = bRescatter;
	{
		TGuardValue<bool> Defer(bGodDefer, true), Replaying(bGodReplaying, true);
		for (const FGodEdit& E : GodEdits)
		{
			FString Done;
			GodApply(E, Done);
			bGround |= E.Op == TEXT("terrain");
		}
	}
	if (bGround) GodRebuildGround();
}

int32 APlanetWorld::GodUndo()
{
	const int32 Last = GodNewBatch() - 1;
	if (Last <= 0) return 0;
	WaitForGroundReaders();
	const int32 Before = GodEdits.Num();
	GodEdits.RemoveAll([Last](const FGodEdit& E) { return E.Batch == Last; });
	const int32 Removed = Before - GodEdits.Num();
	GodReplay(true);
	GodSave();
	return Removed;
}

void APlanetWorld::GodSave() const
{
	TSharedRef<FJsonObject> JRoot = MakeShared<FJsonObject>();
	JRoot->SetNumberField(TEXT("seed"), Seed);
	TArray<TSharedPtr<FJsonValue>> Arr;
	for (const FGodEdit& E : GodEdits)
	{
		TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetNumberField(TEXT("batch"), E.Batch);
		O->SetStringField(TEXT("op"), E.Op);
		O->SetStringField(TEXT("kind"), E.Kind);
		O->SetStringField(TEXT("color"), E.Color);
		O->SetArrayField(TEXT("dir"), { MakeShared<FJsonValueNumber>(E.Dir.X), MakeShared<FJsonValueNumber>(E.Dir.Y), MakeShared<FJsonValueNumber>(E.Dir.Z) });
		O->SetNumberField(TEXT("radius_cm"), E.RadiusCm);
		O->SetNumberField(TEXT("height_cm"), E.HeightCm);
		O->SetNumberField(TEXT("size"), E.Size);
		O->SetNumberField(TEXT("count"), E.Count);
		O->SetNumberField(TEXT("seed"), E.Seed);
		if (!E.Said.IsEmpty()) O->SetStringField(TEXT("said"), E.Said);
		Arr.Add(MakeShared<FJsonValueObject>(O));
	}
	JRoot->SetArrayField(TEXT("edits"), Arr);
	FString S;
	TSharedRef<TJsonWriter<>> W = TJsonWriterFactory<>::Create(&S);
	FJsonSerializer::Serialize(JRoot, W);
	PlanetOnline::UploadSoon();   // online: the others on this planet see it within a few seconds
	if (GodEdits.Num() == 0) { IFileManager::Get().Delete(*EditsPath(), false, true, true); return; }
	FFileHelper::SaveStringToFile(S, *EditsPath(), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}

void APlanetWorld::GodReloadLive()
{
	// The owner's newest edits, fetched into this (visited) planet's folder: show them without loading the level again
	WaitForGroundReaders();
	const int32 Before = GodEdits.Num();
	GodLoadAndReplay();
	if (GodEdits.Num() < Before) GodReplay(true);   // something was taken back: the trees it had cleared grow again
}

FString APlanetWorld::GodLastSaid() const
{
	int32 Best = -1;
	FString Said;
	for (const FGodEdit& E : GodEdits)
	{
		if (E.Batch >= Best && !E.Said.IsEmpty()) { Best = E.Batch; Said = E.Said; }
	}
	return Said;
}

void APlanetWorld::GodLoadAndReplay()
{
	GodEdits.Reset();
	FString S;
	if (!FFileHelper::LoadFileToString(S, *EditsPath())) return;
	TSharedPtr<FJsonObject> JRoot;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(S), JRoot) || !JRoot.IsValid()) return;
	int32 FileSeed = 0;
	if (JRoot->TryGetNumberField(TEXT("seed"), FileSeed) && FileSeed != Seed)
	{
		UE_LOG(LogTemp, Log, TEXT("TinyPlanet: god edits are for another planet (seed %d), left alone"), FileSeed);
		return;
	}
	const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
	if (!JRoot->TryGetArrayField(TEXT("edits"), Arr)) return;
	for (const TSharedPtr<FJsonValue>& V : *Arr)
	{
		const TSharedPtr<FJsonObject>* O = nullptr;
		if (!V->TryGetObject(O)) continue;
		FGodEdit E;
		(*O)->TryGetNumberField(TEXT("batch"), E.Batch);
		(*O)->TryGetStringField(TEXT("op"), E.Op);
		(*O)->TryGetStringField(TEXT("kind"), E.Kind);
		(*O)->TryGetStringField(TEXT("color"), E.Color);
		(*O)->TryGetStringField(TEXT("said"), E.Said);
		const TArray<TSharedPtr<FJsonValue>>* Dir = nullptr;
		if ((*O)->TryGetArrayField(TEXT("dir"), Dir) && Dir->Num() == 3) E.Dir = FVector((*Dir)[0]->AsNumber(), (*Dir)[1]->AsNumber(), (*Dir)[2]->AsNumber()).GetSafeNormal();
		double Num = 0.0;
		if ((*O)->TryGetNumberField(TEXT("radius_cm"), Num)) E.RadiusCm = float(Num);
		if ((*O)->TryGetNumberField(TEXT("height_cm"), Num)) E.HeightCm = float(Num);
		if ((*O)->TryGetNumberField(TEXT("size"), Num)) E.Size = float(Num);
		(*O)->TryGetNumberField(TEXT("count"), E.Count);
		(*O)->TryGetNumberField(TEXT("seed"), E.Seed);
		GodEdits.Add(E);
	}
	const double T0 = FPlatformTime::Seconds();
	GodReplay(false);
	UE_LOG(LogTemp, Log, TEXT("TinyPlanet: replayed %d god edits in %d batches; %.0f ms"), GodEdits.Num(), GodNewBatch() - 1, (FPlatformTime::Seconds() - T0) * 1000.0);
}
