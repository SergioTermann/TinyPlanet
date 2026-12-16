// The player's home: a modern two-storey villa (~200 m2) with a rooftop terrace and a beach terrace,
// built in code like the rest of the planet. One vertex-coloured mesh for the building, one for
// glass, one for warm light sources, plus hidden box instances for collision.
//
// Floor area: ground floor 15 x 8 m = 120 m2, upper floor 10 x 8 m = 80 m2,
// plus a 5 x 8 m roof terrace above the living room.

#include "PlanetWorld.h"
#include "PlanetCar.h"

#include "LowPolyMeshBuilder.h"
#include "Components/StaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/StaticMesh.h"
#include "Engine/CollisionProfile.h"

#include "PlanetHomeKit.h"
#include "PlanetMeshShapes.h"
#include "PlanetHomeFurniture.h"

// ==========================================================================================

void APlanetWorld::CreateHomeComponents()
{
	auto NewSM = [this](const TCHAR* Name, USceneComponent* Parent)
	{
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this, MakeUniqueObjectName(this, UStaticMeshComponent::StaticClass(), Name), RF_Transient);
		C->SetupAttachment(Parent);
		C->SetMobility(EComponentMobility::Movable);
		C->SetCanEverAffectNavigation(false);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->RegisterComponent();
		return C;
	};
	HomeMesh = NewSM(TEXT("Home"), Root);
	HomeGreen = NewSM(TEXT("HomeGreen"), HomeMesh);
	HomeGlass = NewSM(TEXT("HomeGlass"), HomeMesh);
	HomeGlass->SetCastShadow(false);   // let interior light shine out of the windows
	HomeGlow = NewSM(TEXT("HomeGlow"), HomeMesh);
	HomeGlow->SetCastShadow(false);
	GarageMesh = NewSM(TEXT("Garage"), HomeMesh);
	GarageGlass = NewSM(TEXT("GarageGlass"), GarageMesh);
	GarageGlass->SetCastShadow(false);
	GarageGlow = NewSM(TEXT("GarageGlow"), GarageMesh);
	GarageGlow->SetCastShadow(false);
	HomeInterior = NewSM(TEXT("HomeInterior"), HomeMesh);
	HomeInterior->SetLightingChannels(true, true, false);
	GarageInterior = NewSM(TEXT("GarageInterior"), GarageMesh);
	GarageInterior->SetLightingChannels(true, true, false);
	ParkedCar = NewSM(TEXT("ParkedCar"), GarageMesh);
	for (int32 w = 0; w < 4; ++w) ParkedWheels.Add(NewSM(TEXT("ParkedCarWheel"), ParkedCar));
	HomeGlassIn = NewSM(TEXT("HomeGlassIn"), HomeMesh);
	HomeGlassIn->SetCastShadow(false);
	GarageGlassIn = NewSM(TEXT("GarageGlassIn"), GarageMesh);
	GarageGlassIn->SetCastShadow(false);
	for (int32 z = 0; z < 3; ++z)
	{
		UStaticMeshComponent* C = NewSM(TEXT("HomeZoneGlow"), HomeMesh);
		C->SetCastShadow(false);
		ZoneGlow.Add(C);
	}

	HomeCollision = NewObject<UInstancedStaticMeshComponent>(this, MakeUniqueObjectName(this, UInstancedStaticMeshComponent::StaticClass(), TEXT("HomeCollision")), RF_Transient);
	HomeCollision->SetupAttachment(HomeMesh);
	HomeCollision->SetMobility(EComponentMobility::Movable);
	HomeCollision->SetCanEverAffectNavigation(false);
	HomeCollision->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	HomeCollision->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
	HomeCollision->SetVisibility(false);
	HomeCollision->RegisterComponent();

	HomePath = NewObject<UInstancedStaticMeshComponent>(this, MakeUniqueObjectName(this, UInstancedStaticMeshComponent::StaticClass(), TEXT("HomePath")), RF_Transient);
	HomePath->SetupAttachment(Root);
	HomePath->SetMobility(EComponentMobility::Movable);
	HomePath->SetCanEverAffectNavigation(false);
	HomePath->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	HomePath->RegisterComponent();

	auto NewLight = [this](const TCHAR* Name, float AttRadius, bool bShadows)
	{
		UPointLightComponent* L = NewObject<UPointLightComponent>(this, MakeUniqueObjectName(this, UPointLightComponent::StaticClass(), Name), RF_Transient);
		L->SetupAttachment(HomeMesh);
		L->SetMobility(EComponentMobility::Movable);
		L->SetIntensityUnits(ELightUnits::Lumens);
		L->SetLightColor(FLinearColor(1.f, 0.74f, 0.46f));
		L->SetAttenuationRadius(AttRadius);
		L->SetSourceRadius(8.f);
		L->SetCastShadows(bShadows);
		L->RegisterComponent();
		return L;
	};
	HomeLights.Add(NewLight(TEXT("HomeLightKitchen"), 1000.f, true));
	HomeLights.Add(NewLight(TEXT("HomeLightLiving"), 1000.f, true));
	HomeLights.Add(NewLight(TEXT("HomeLightUpstairs"), 1000.f, true));
	HomeLights.Add(NewLight(TEXT("GarageLight"), 800.f, true));
	PorchLight = NewLight(TEXT("EntranceLight"), 700.f, false);
	// Fill lights: no shadows, but only reach the interior meshes, so nothing leaks outside
	for (int32 i = 0; i < 8; ++i)
	{
		UPointLightComponent* L = NewLight(TEXT("HomeFill"), 650.f, false);
		L->SetLightingChannels(false, true, false);
		L->SetSourceRadius(60.f);
		L->SetSpecularScale(0.2f);
		FillLights.Add(L);
	}
}

void APlanetWorld::FindHomeSite(const FVector& SpawnDir)
{
	using namespace PlanetHomeDetail;
	auto Meters = [this](float M) { return M * 100.f / Radius; };
	// Three spots near the spawn point the villa keeps clear of (where ore veins and crystals used to be): the
	// search stays as it was, so the villa doesn't move.
	const FVector Avoid[3] = { OffsetDir(SpawnDir, 0.6f, Meters(8.f)), OffsetDir(SpawnDir, 2.6f, Meters(9.f)), OffsetDir(SpawnDir, 4.4f, Meters(10.f)) };
	// the same contour on the coast as when the land stood higher (SitePlateauFrac), so lowering it doesn't move the house
	const float Flat = 445.f * LandPlateau() / (SitePlateauFrac * TerrainHeight);

	FVector Best = OffsetDir(SpawnDir, 0.13f, Meters(22.f));
	float BestScore = -BIG_NUMBER;
	bool bFound = false;
	for (const float DistM : { 18.f, 20.f, 23.f, 26.f, 29.f, 33.f, 38.f, 44.f, 52.f })
	{
		for (int32 a = 0; a < 24 && !bFound; ++a)
		{
			const FVector D = OffsetDir(SpawnDir, a * (2.f * PI / 24.f) + 0.13f, Meters(DistM));
			float MinH = NormH(HeightAt(D));
			for (int32 k = 0; k < 40; ++k)
			{
				const float RingM = k < 16 ? 9.f : 18.f;
				const float Ang = k < 16 ? k * (2.f * PI / 16.f) : (k - 16) * (2.f * PI / 24.f);
				MinH = FMath::Min(MinH, NormH(HeightAt(OffsetDir(D, Ang, Meters(RingM)))));
			}
			float AvoidM = BIG_NUMBER;
			for (const FVector& V : Avoid)
			{
				AvoidM = FMath::Min(AvoidM, FMath::Acos(FMath::Clamp(FVector::DotProduct(D, V), -1.f, 1.f)) * Radius / 100.f);
			}
			const float Score = (MinH >= Flat ? 1000.f : MinH) - DistM * 2.f - (AvoidM < 20.f ? 2000.f : 0.f);
			if (Score > BestScore)
			{
				BestScore = Score;
				Best = D;
			}
			bFound = MinH >= Flat && AvoidM >= 20.f;
		}
		if (bFound) break;
	}

	HomeDir = Best;
	const FVector Fwd = (SpawnDir - HomeDir * FVector::DotProduct(SpawnDir, HomeDir)).GetSafeNormal();
	const FMatrix Frame = FRotationMatrix::MakeFromXZ(Fwd, HomeDir);
	HomeF = Frame.GetScaledAxis(EAxis::X);
	HomeR = Frame.GetScaledAxis(EAxis::Y);
	HomeOrigin = HomeDir * (Radius + HeightAt(HomeDir));
	const float DistCm = FMath::Acos(FMath::Clamp(FVector::DotProduct(SpawnDir, HomeDir), -1.f, 1.f)) * Radius;
	HomePathA = FVector2D(PathStartX, EntryY);
	HomePathB = FVector2D(FMath::Max(PathStartX + 100.f, DistCm - 150.f), 0.f);
	bHasHome = true;
}

bool APlanetWorld::HomeLocal(const FVector& D, float& X, float& Y) const
{
	if (!bHasHome || FVector::DotProduct(D, HomeDir) < 0.9f) return false;
	X = FVector::DotProduct(D, HomeF) * Radius;
	Y = FVector::DotProduct(D, HomeR) * Radius;
	return true;
}

bool APlanetWorld::IsOnHomePath(const FVector& D, float HalfWidthM) const
{
	float X, Y;
	if (!HomeLocal(D, X, Y)) return false;
	const FVector2D P(X, Y);
	const FVector2D AB = HomePathB - HomePathA;
	const float T = FMath::Clamp(FVector2D::DotProduct(P - HomePathA, AB) / FMath::Max(AB.SizeSquared(), 1.f), 0.f, 1.f);
	return FVector2D::Distance(P, HomePathA + AB * T) < HalfWidthM * 100.f;
}

bool APlanetWorld::IsHomeGround(const FVector& D) const
{
	using namespace PlanetHomeDetail;
	float X, Y;
	if (!HomeLocal(D, X, Y)) return false;
	if (X > -GX - 40.f && X < PathStartX && Y > -GY - 40.f && Y < GY + 40.f) return true;   // villa + entrance
	if (X > DX0 - 10.f && X < DX1 + 30.f && Y > DY0 - 20.f && Y < DY1 + 30.f) return true;  // beach terrace
	if (X > GarX - GarDepth - 40.f && X < GarX + 720.f && Y > GarY - GarHalfW - 40.f && Y < GarY + GarHalfW + 40.f) return true; // garage + driveway
	return IsOnHomePath(D, 0.6f);
}

bool APlanetWorld::IsNearHome(const FVector& D, float MeterRadius) const
{
	return bHasHome && FVector::DotProduct(D, HomeDir) > FMath::Cos(MeterRadius * 100.f / Radius);
}

FVector APlanetWorld::GetHomeLocation() const
{
	return GetActorLocation() + HomeOrigin;
}

FVector APlanetWorld::GetPlayerStart() const
{
	// ~11 m in front of the facade (15 m from the house centre), on the stepping-stone path.
	const float X = FMath::Min(1750.f, HomePathB.X);
	const float T = (X - HomePathA.X) / FMath::Max(HomePathB.X - HomePathA.X, 1.f);
	const float Y = FMath::Lerp(HomePathA.Y, HomePathB.Y, FMath::Clamp(T, 0.f, 1.f));
	const FVector D = (HomeDir * Radius + HomeF * X + HomeR * Y).GetSafeNormal();
	return GetSurfacePoint(D) + D * 250.f;
}

FVector APlanetWorld::GetHomeViewTarget() const
{
	return GetActorLocation() + HomeOrigin + HomeR * -380.f + HomeDir * 200.f;
}

FVector APlanetWorld::GetHomeDoorstep() const
{
	using namespace PlanetHomeDetail;
	return GetActorLocation() + HomeOrigin + HomeF * (PathStartX + 80.f) + HomeR * EntryY + HomeDir * 140.f;
}

// ==========================================================================================

void APlanetWorld::BuildHome()
{
	using namespace PlanetHomeDetail;
	if (!HomeMesh) return;
	HomeCollision->ClearInstances();
	HomePath->ClearInstances();
	if (!bHasHome) return;

	FKit K;
	B& Body = K.Body;
	const FBox2D NoHole(ForceInit);
	const FBox2D StairHole(FVector2D(StX0, StY0), FVector2D(StX1 + 3.f, StY1));

	// ---------------- Structure ----------------
	K.Box(Body, FVector(-GX - 15.f, -GY - 15.f, -110.f), FVector(GX + 15.f, GY + 15.f, FT), K.Stone, true);   // plinth
	K.Planks(-IX, IX, -IY, IY, FT, NoHole, K.Oak, K.OakAlt);

	// Ground floor walls
	const TArray<FOpening> GFront = {
		{ DoorY0, DoorY1, FT, FT + 250.f, true },                // entrance (doors stand open)
		{ -690.f, -450.f, FT + 100.f, FT + 240.f },              // kitchen
		{ -60.f, 250.f, FT, FT + 290.f },                        // living room glass wall...
		{ 250.f, 400.f, FT, FT + 290.f, true },                  // ...with one slider open to the terrace
		{ 400.f, 700.f, FT, FT + 290.f } };
	const TArray<FOpening> GBack = { { -540.f, -110.f, FT + 150.f, FT + 300.f }, { 100.f, 400.f, FT + 90.f, FT + 260.f } };
	const TArray<FOpening> GLeft = { { -200.f, 200.f, FT + 100.f, FT + 240.f } };
	const TArray<FOpening> GRight = { { -250.f, 250.f, FT, FT + 290.f } };
	K.Wall(true, GX, 1.f, -GY, GY, FT, SlabZ, GFront, K.Plaster);
	K.Wall(true, -GX, -1.f, -GY, GY, FT, SlabZ, GBack, K.Plaster);
	K.Wall(false, -GY, -1.f, -IX, IX, FT, SlabZ, GLeft, K.Plaster);
	K.Wall(false, GY, 1.f, -IX, IX, FT, SlabZ, GRight, K.Plaster);
	for (const FOpening& O : GFront) K.Window(true, GX, 1.f, O, 150.f);
	for (const FOpening& O : GBack)  K.Window(true, -GX, -1.f, O);
	for (const FOpening& O : GLeft)  K.Window(false, -GY, -1.f, O);
	for (const FOpening& O : GRight) K.Window(false, GY, 1.f, O, 125.f);
	K.Box(K.Glass, FVector(GX - WT - 6.f, 400.f, FT), FVector(GX - WT - 3.f, 560.f, FT + 284.f), K.Plain);   // parked slider
	K.Cladding(true, GX, 1.f, -460.f, -80.f, FT, SlabZ, { GFront[0] });                                      // timber around the entrance

	// Slab between the floors (with the stair opening) and its dark fascia
	K.Box(Body, FVector(-GX, -GY, SlabZ), FVector(GX, StY0, F2), K.Ceiling, true);
	K.Box(Body, FVector(-GX, StY1, SlabZ), FVector(GX, GY, F2), K.Ceiling, true);
	K.Box(Body, FVector(StX1 + 3.f, StY0, SlabZ), FVector(GX, StY1, F2), K.Ceiling, true);
	K.Box(Body, FVector(-GX, StY0, SlabZ), FVector(StX0, StY1, F2), K.Ceiling, true);
	K.Box(Body, FVector(GX, -GY - 4.f, SlabZ - 8.f), FVector(GX + 4.f, GY + 4.f, F2 + 4.f), K.Frame);
	K.Box(Body, FVector(-GX - 4.f, -GY - 4.f, SlabZ - 8.f), FVector(-GX, GY + 4.f, F2 + 4.f), K.Frame);
	K.Box(Body, FVector(-GX, -GY - 4.f, SlabZ - 8.f), FVector(GX, -GY, F2 + 4.f), K.Frame);
	K.Box(Body, FVector(-GX, GY, SlabZ - 8.f), FVector(GX, GY + 4.f, F2 + 4.f), K.Frame);

	// Upper floor walls
	const TArray<FOpening> UFront = { { -650.f, -350.f, F2 + 60.f, F2 + 250.f }, { -150.f, 150.f, F2 + 30.f, F2 + 260.f } };
	const TArray<FOpening> UBack = { { -520.f, -180.f, F2 + 60.f, F2 + 250.f } };
	const TArray<FOpening> ULeft = { { -150.f, 150.f, F2 + 90.f, F2 + 250.f } };
	const TArray<FOpening> URight = { { -300.f, -20.f, F2 + 60.f, F2 + 250.f }, { 100.f, 260.f, F2, F2 + 240.f, true } };
	K.Wall(true, GX, 1.f, -GY, UY1, F2, RoofZ, UFront, K.Plaster);
	K.Wall(true, -GX, -1.f, -GY, UY1, F2, RoofZ, UBack, K.Plaster);
	K.Wall(false, -GY, -1.f, -IX, IX, F2, RoofZ, ULeft, K.Plaster);
	K.Wall(false, UY1, 1.f, -IX, IX, F2, RoofZ, URight, K.Plaster);
	for (const FOpening& O : UFront) K.Window(true, GX, 1.f, O);
	for (const FOpening& O : UBack)  K.Window(true, -GX, -1.f, O);
	for (const FOpening& O : ULeft)  K.Window(false, -GY, -1.f, O);
	for (const FOpening& O : URight) K.Window(false, UY1, 1.f, O);
	K.Cladding(false, -GY, -1.f, -GX, GX, F2, RoofZ, ULeft);                 // timber-clad left end
	K.Cladding(true, GX, 1.f, -GY, -300.f, F2, RoofZ, UFront);              // and the front of the study
	K.Planks(-IX, IX, -IY, UY1 - WT, F2, StairHole, K.Oak, K.OakAlt);

	// Roof with overhang, fascia and solar panels
	K.Box(Body, FVector(-IX, -IY, RoofZ - 1.f), FVector(IX, UY1 - WT, RoofZ), K.Ceiling);
	K.Box(Body, FVector(-GX - 60.f, -GY - 50.f, RoofZ), FVector(GX + 60.f, UY1 + 60.f, RoofZ + 26.f), K.White, true);
	K.Box(Body, FVector(-GX - 62.f, -GY - 52.f, RoofZ + 4.f), FVector(GX + 62.f, -GY - 50.f, RoofZ + 26.f), K.Frame);
	K.Box(Body, FVector(-GX - 62.f, UY1 + 60.f, RoofZ + 4.f), FVector(GX + 62.f, UY1 + 62.f, RoofZ + 26.f), K.Frame);
	K.Box(Body, FVector(GX + 60.f, -GY - 50.f, RoofZ + 4.f), FVector(GX + 62.f, UY1 + 60.f, RoofZ + 26.f), K.Frame);
	K.Box(Body, FVector(-GX - 62.f, -GY - 50.f, RoofZ + 4.f), FVector(-GX - 60.f, UY1 + 60.f, RoofZ + 26.f), K.Frame);
	{
		const FQuat Tilt(FVector::YAxisVector, FMath::DegreesToRadians(14.f));
		const FLinearColor Cell = B::VC(30, 46, 96), CellLine = B::VC(70, 90, 140);
		for (const float cx : { -190.f, 110.f })
		{
			for (float cy = -640.f; cy < 200.f; cy += 175.f)
			{
				const FVector C(cx, cy, RoofZ + 26.f + 38.f);
				K.OBox(Body, C, FVector(82.f, 84.f, 2.5f), Tilt, K.Steel);
				K.OBox(Body, C + Tilt.RotateVector(FVector(0, 0, 2.5f)), FVector(79.f, 81.f, 1.f), Tilt, Cell);
				for (float u = -52.f; u < 60.f; u += 26.f)
				{
					K.OBox(Body, C + Tilt.RotateVector(FVector(u, 0, 3.6f)), FVector(0.6f, 81.f, 0.3f), Tilt, CellLine);
				}
				K.Box(Body, FVector(cx - 70.f, cy - 60.f, RoofZ + 26.f), FVector(cx - 64.f, cy - 54.f, RoofZ + 26.f + 56.f), K.Steel);
				K.Box(Body, FVector(cx - 70.f, cy + 54.f, RoofZ + 26.f), FVector(cx - 64.f, cy + 60.f, RoofZ + 26.f + 56.f), K.Steel);
				K.Box(Body, FVector(cx + 64.f, cy - 60.f, RoofZ + 26.f), FVector(cx + 70.f, cy - 54.f, RoofZ + 26.f + 20.f), K.Steel);
				K.Box(Body, FVector(cx + 64.f, cy + 54.f, RoofZ + 26.f), FVector(cx + 70.f, cy + 60.f, RoofZ + 26.f + 20.f), K.Steel);
			}
		}
	}

	// Roof terrace over the living room: decking, glass balustrade, furniture
	{
		int32 i = 0;
		for (float x = -GX; x < GX; x += 20.f, ++i)
		{
			K.Box(Body, FVector(x, UY1, F2), FVector(FMath::Min(x + 19.f, GX), GY, F2 + 3.f), (i % 2) ? K.Walnut : B::VC(132, 92, 60));
		}
		const float RZ0 = F2 + 3.f, RZ1 = F2 + 108.f;
		K.Box(Body, FVector(GX - 8.f, UY1, RZ0), FVector(GX - 6.f, GY - 8.f, RZ1), K.Frosted);
		K.Box(Body, FVector(-GX + 6.f, UY1, RZ0), FVector(-GX + 8.f, GY - 8.f, RZ1), K.Frosted);
		K.Box(Body, FVector(-GX + 6.f, GY - 8.f, RZ0), FVector(GX - 6.f, GY - 6.f, RZ1), K.Frosted);
		K.Box(Body, FVector(GX - 9.f, UY1, RZ1), FVector(GX - 5.f, GY - 5.f, RZ1 + 4.f), K.Frame);
		K.Box(Body, FVector(-GX + 5.f, UY1, RZ1), FVector(-GX + 9.f, GY - 5.f, RZ1 + 4.f), K.Frame);
		K.Box(Body, FVector(-GX + 5.f, GY - 9.f, RZ1), FVector(GX - 5.f, GY - 5.f, RZ1 + 4.f), K.Frame);
		K.CollOnly(FVector(GX - 10.f, UY1, RZ0), FVector(GX - 4.f, GY, RZ1 + 4.f));
		K.CollOnly(FVector(-GX + 4.f, UY1, RZ0), FVector(-GX + 10.f, GY, RZ1 + 4.f));
		K.CollOnly(FVector(-GX, GY - 10.f, RZ0), FVector(GX, GY - 4.f, RZ1 + 4.f));
		PlanetHomeFurniture::Lounger(K, -240.f, 420.f, F2 + 3.f);
		PlanetHomeFurniture::Lounger(K, -140.f, 420.f, F2 + 3.f);
		K.Body.AddFrustum(FVector(170.f, 520.f, F2 + 3.f), 30.f, 30.f, 72.f, 10, K.White, K.Rng, 0.f, true);
		K.CollOnly(FVector(146.f, 496.f, F2 + 3.f), FVector(194.f, 544.f, F2 + 75.f));                          // terrace table
		K.Planter(FVector(GX - 50.f, GY - 50.f, F2 + 3.f), 28.f, 45.f);
		K.Planter(FVector(-GX + 50.f, GY - 50.f, F2 + 3.f), 28.f, 45.f);
	}

	// ---------------- Staircase ----------------
	{
		const FLinearColor Tread = B::VC(186, 140, 94);
		for (int32 i = 0; i < StSteps; ++i)
		{
			const float y0 = StY0 + i * StRun;
			K.Box(Body, FVector(StX0, y0, FT), FVector(StX1, y0 + StRun, FT + StRise * (i + 1) - 4.f), K.Plaster, true);
			K.Box(Body, FVector(StX0, y0 - 1.f, FT + StRise * (i + 1) - 4.f), FVector(StX1 + 2.f, y0 + StRun, FT + StRise * (i + 1)), Tread, true);
			K.Box(Body, FVector(StX1 + 2.f, y0, FT + StRise * (i + 1)), FVector(StX1 + 4.f, y0 + StRun, FT + StRise * (i + 1) + 90.f), K.Frosted);
			K.CollOnly(FVector(StX1 + 1.f, y0, FT + StRise * (i + 1)), FVector(StX1 + 5.f, y0 + StRun, FT + StRise * (i + 1) + 90.f));
		}
		const float A = FMath::Atan2(F2 - FT, StY1 - StY0);
		const float L = FMath::Sqrt(FMath::Square(F2 - FT) + FMath::Square(StY1 - StY0));
		K.OBox(Body, FVector(StX1 + 3.f, (StY0 + StY1) * 0.5f, FT + (F2 - FT) * 0.5f + 96.f), FVector(2.5f, L * 0.5f, 2.5f), FQuat(FVector::XAxisVector, A), K.Frame);
		// Glass guard around the opening upstairs
		K.Box(Body, FVector(StX1 + 3.f, StY0, F2 + 2.f), FVector(StX1 + 5.f, StY1, F2 + 100.f), K.Frosted);
		K.Box(Body, FVector(StX0, StY0 - 4.f, F2 + 2.f), FVector(StX1 + 5.f, StY0 - 2.f, F2 + 100.f), K.Frosted);
		K.Box(Body, FVector(StX1 + 2.f, StY0 - 5.f, F2 + 100.f), FVector(StX1 + 6.f, StY1, F2 + 104.f), K.Frame);
		K.Box(Body, FVector(StX0, StY0 - 5.f, F2 + 100.f), FVector(StX1 + 6.f, StY0 - 1.f, F2 + 104.f), K.Frame);
		K.CollOnly(FVector(StX1 + 2.f, StY0, F2), FVector(StX1 + 6.f, StY1, F2 + 104.f));
		K.CollOnly(FVector(StX0, StY0 - 5.f, F2), FVector(StX1 + 6.f, StY0 - 1.f, F2 + 104.f));
	}

	// ---------------- Ground floor interior ----------------
	// Kitchen: counter under the side window, fridge, island with stools and pendants
	{
		const FLinearColor Cab = B::VC(238, 238, 234), Top = B::VC(60, 62, 66);
		PlanetHomeFurniture::CounterWithSink(K, Cab, Top, -110.f, -40.f, -IY + 14.f, -IY + 52.f, FT + 70.f);
		for (float x = -IX + 60.f; x < 180.f; x += 60.f)
		{
			K.Box(Body, FVector(x - 0.5f, -IY + 62.f, FT + 8.f), FVector(x + 0.5f, -IY + 63.f, FT + 84.f), B::VC(150, 150, 150));
			K.Box(Body, FVector(x - 14.f, -IY + 62.f, FT + 74.f), FVector(x - 6.f, -IY + 65.f, FT + 76.f), K.Steel);
		}
		K.Box(Body, FVector(40.f, -IY + 10.f, FT + 90.f), FVector(110.f, -IY + 52.f, FT + 91.f), K.Black);
		PlanetHomeFurniture::KitchenTap(K, FVector(-75.f, -IY + 8.f, FT + 90.f), FVector(-75.f, -IY + 30.f, FT + 119.f));   // its water is an APlanetAppliance
		// Fridge at the window end of the counter, so the foot of the stairs stays clear
		{
			const float X0 = 186.f, X1 = 262.f, Y0 = -IY, Y1 = -IY + 70.f, Z0 = FT, Z1 = FT + 205.f;
			const FLinearColor Liner = B::VC(236, 240, 242);
			K.Box(Body, FVector(X0, Y0, Z0), FVector(X0 + 3.f, Y1, Z1), K.Steel, true);             // sides, back, top, bottom
			K.Box(Body, FVector(X1 - 3.f, Y0, Z0), FVector(X1, Y1, Z1), K.Steel, true);
			K.Box(Body, FVector(X0, Y0, Z0), FVector(X1, Y0 + 3.f, Z1), K.Steel, true);
			K.Box(Body, FVector(X0, Y0, Z1 - 3.f), FVector(X1, Y1, Z1), K.Steel, true);
			K.Box(Body, FVector(X0, Y0, Z0), FVector(X1, Y1, Z0 + 12.f), K.Steel, true);
			K.Box(Body, FVector(X0 + 3.f, Y0 + 3.f, Z0 + 12.f), FVector(X0 + 3.2f, Y1, Z1 - 3.f), Liner);
			K.Box(Body, FVector(X1 - 3.2f, Y0 + 3.f, Z0 + 12.f), FVector(X1 - 3.f, Y1, Z1 - 3.f), Liner);
			K.Box(Body, FVector(X0 + 3.f, Y0 + 3.f, Z0 + 12.f), FVector(X1 - 3.f, Y0 + 3.2f, Z1 - 3.f), Liner);
			for (const float z : { 60.f, 100.f, 140.f })                                                 // glass shelves
			{
				K.Box(Body, FVector(X0 + 3.f, Y0 + 3.f, FT + z), FVector(X1 - 3.f, Y1 - 4.f, FT + z + 1.f), B::VC(200, 214, 220), true);
			}
			K.Box(Body, FVector(X0 + 3.f, Y0 + 3.f, FT + 150.f), FVector(X1 - 3.f, Y0 + 30.f, FT + 151.f), Liner);   // freezer divider hint
			K.Box(K.Glow, FVector(X0 + 20.f, Y0 + 3.2f, FT + 185.f), FVector(X1 - 20.f, Y0 + 3.6f, FT + 190.f), K.Plain);   // fridge light
		}
		K.Box(Body, FVector(-120.f, -520.f, FT), FVector(120.f, -430.f, FT + 88.f), K.Walnut, true);              // island
		K.Box(Body, FVector(-126.f, -526.f, FT + 88.f), FVector(126.f, -424.f, FT + 92.f), K.White, true);
		for (const float x : { -80.f, 0.f, 80.f })
		{
			K.Box(Body, FVector(x - 0.7f, -475.7f, 286.f), FVector(x + 0.7f, -474.3f, SlabZ), K.Black);
			K.Body.AddFrustum(FVector(x, -475.f, 268.f), 13.f, 5.f, 20.f, 8, K.Frame, K.Rng);
			K.Blob(K.Glow, FVector(x, -475.f, 270.f), FVector(6.f), K.Plain, 1, 0.f);
		}
		K.Body.AddFrustum(FVector(60.f, -470.f, FT + 92.f), 10.f, 16.f, 8.f, 8, K.White, K.Rng, 0.f, true);
		K.CollOnly(FVector(48.f, -482.f, FT + 92.f), FVector(72.f, -458.f, FT + 99.f));                         // fruit bowl
	}

	// Entrance: doors open inward, door mat
	{
		const FLinearColor Door = B::VC(92, 62, 42);
		(void)Door;   // the two leaves are APlanetMovers (PlanetHomeProps.cpp)
		K.Box(Body, FVector(GX - WT - 110.f, DoorY0 + 20.f, FT), FVector(GX - WT - 30.f, DoorY1 - 20.f, FT + 3.5f), B::VC(80, 80, 84));
	}

	// Dining: table for six with a linear pendant
	{
		const float TX0 = -280.f, TX1 = -160.f, TY0 = 110.f, TY1 = 350.f;
		K.Box(Body, FVector(TX0, TY0, FT + 72.f), FVector(TX1, TY1, FT + 77.f), K.Oak);
		for (const float x : { TX0 + 6.f, TX1 - 12.f }) for (const float y : { TY0 + 8.f, TY1 - 14.f })
		{
			K.Box(Body, FVector(x, y, FT), FVector(x + 6.f, y + 6.f, FT + 72.f), K.Walnut);
		}
		K.CollOnly(FVector(TX0, TY0, FT), FVector(TX1, TY1, FT + 77.f));
		K.Box(Body, FVector(-221.f, 150.f, 266.f), FVector(-219.f, 310.f, 272.f), K.Frame);
		K.Box(K.Glow, FVector(-222.f, 152.f, 263.f), FVector(-218.f, 308.f, 266.f), K.Plain);
		K.Box(Body, FVector(-220.7f, 160.f, 272.f), FVector(-219.3f, 161.4f, SlabZ), K.Black);
		K.Box(Body, FVector(-220.7f, 300.f, 272.f), FVector(-219.3f, 301.4f, SlabZ), K.Black);
	}

	// Living: L-sofa facing the TV wall, coffee table, rug, floor lamp, big plants
	{
		PlanetHomeFurniture::TVWall(K);
		K.Box(Body, FVector(-200.f, 440.f, FT + 2.f), FVector(170.f, 722.f, FT + 3.f), B::VC(214, 204, 184));
		K.Box(Body, FVector(-190.f, 450.f, FT + 2.f), FVector(160.f, 712.f, FT + 3.4f), B::VC(196, 184, 160));
		PlanetHomeFurniture::Sofa(K);
		PlanetHomeFurniture::CoffeeTable(K);
		PlanetHomeFurniture::FloorLamp(K, FVector(170.f, 430.f, FT));
		K.Body.AddFrustum(FVector(330.f, 690.f, FT), 22.f, 26.f, 45.f, 8, B::VC(60, 62, 66), K.Rng, 0.f, true);
		K.Leaves(FVector(330.f, 690.f, FT + 92.f), FVector(34.f, 34.f, 52.f), 40, 34.f);
		K.Leaves(FVector(322.f, 700.f, FT + 138.f), FVector(24.f), 16, 28.f, false);
		K.Body.AddFrustum(FVector(-IX + 40.f, -40.f, FT), 18.f, 22.f, 40.f, 8, B::VC(196, 104, 70), K.Rng, 0.f, true);
		K.Leaves(FVector(-IX + 40.f, -40.f, FT + 72.f), FVector(28.f, 28.f, 38.f), 34, 30.f);
	}

	// Recessed ceiling downlights: they go dark with their room's light switch
	{
		auto Downlight = [&](float X, float Y, float CeilZ)
		{
			K.Body.AddFrustum(FVector(X, Y, CeilZ - 1.5f), 9.f, 9.f, 1.5f, 12, K.Frame, K.Rng, 0.f, true);
			K.Glow.AddFrustum(FVector(X, Y, CeilZ - 2.f), 6.5f, 6.5f, 0.6f, 12, K.Plain, K.Rng, 0.f, true);
		};
		for (const FVector2D& P : { FVector2D(250.f, -270.f), FVector2D(-200.f, -270.f), FVector2D(-250.f, -470.f) }) Downlight(P.X, P.Y, SlabZ);
		for (const FVector2D& P : { FVector2D(0.f, 480.f), FVector2D(0.f, 660.f), FVector2D(250.f, 560.f), FVector2D(160.f, 50.f) }) Downlight(P.X, P.Y, SlabZ);
		for (const FVector2D& P : { FVector2D(-210.f, 130.f), FVector2D(100.f, 80.f), FVector2D(100.f, -420.f), FVector2D(0.f, -620.f), FVector2D(-250.f, -300.f) }) Downlight(P.X, P.Y, RoofZ);
	}

	// ---------------- Upper floor interior ----------------
	{
		// Bedroom: bed with its headboard on the terrace-side wall, leaving a clear landing at the top of the stairs
		{
			PlanetHomeFurniture::Bed(K);   // with its bedside tables and globe lamps
			K.Box(Body, FVector(-340.f, 0.f, F2 + 2.f), FVector(-80.f, 210.f, F2 + 3.f), B::VC(176, 160, 140));
		}
		// Study: desk under the side window, chair, bookshelf, reading chair
		K.Box(Body, FVector(-130.f, -IY, F2 + 72.f), FVector(130.f, -IY + 66.f, F2 + 76.f), K.Oak);
		K.Box(Body, FVector(-130.f, -IY, F2), FVector(-124.f, -IY + 66.f, F2 + 72.f), K.Walnut);
		K.Box(Body, FVector(124.f, -IY, F2), FVector(130.f, -IY + 66.f, F2 + 72.f), K.Walnut);
		K.CollOnly(FVector(-130.f, -IY, F2), FVector(130.f, -IY + 66.f, F2 + 76.f));
		K.Box(Body, FVector(-45.f, -IY + 14.f, F2 + 86.f), FVector(45.f, -IY + 17.f, F2 + 136.f), K.Black);
		K.Box(K.Glow, FVector(-42.f, -IY + 17.f, F2 + 89.f), FVector(42.f, -IY + 17.5f, F2 + 133.f), K.Plain);
		K.Box(Body, FVector(-3.f, -IY + 8.f, F2 + 76.f), FVector(3.f, -IY + 14.f, F2 + 90.f), K.Black);
		K.Box(Body, FVector(-25.f, -IY + 18.f, F2 + 76.f), FVector(25.f, -IY + 30.f, F2 + 78.f), B::VC(60, 60, 64));
		PlanetHomeFurniture::OfficeChair(K, -630.f);   // pulled in to the desk
		PlanetHomeFurniture::DeskLamp(K, FVector(100.f, -IY + 20.f, F2 + 76.f), FVector(100.f, -IY + 50.f, F2 + 106.f));   // its bulb is an APlanetAppliance
		K.Books(-IX, -IX + 34.f, -IY + 10.f, -IY + 150.f, F2, F2 + 205.f, 5);
		PlanetHomeFurniture::ReadingChair(K);
		K.Body.AddFrustum(FVector(200.f, -660.f, F2), 18.f, 22.f, 40.f, 8, B::VC(196, 104, 70), K.Rng, 0.f, true);
		K.Leaves(FVector(200.f, -660.f, F2 + 72.f), FVector(28.f, 28.f, 38.f), 34, 30.f);
		// Low shelf between bedroom and study
		K.Box(Body, FVector(-150.f, -300.f, F2), FVector(IX - 60.f, -264.f, F2 + 100.f), K.Oak, true);
		for (float x = -140.f; x < IX - 80.f; x += 70.f)
		{
			K.Box(Body, FVector(x, -301.f, F2 + 10.f), FVector(x + 60.f, -299.f, F2 + 45.f), K.Walnut);
			K.Box(Body, FVector(x, -301.f, F2 + 55.f), FVector(x + 60.f, -299.f, F2 + 90.f), K.Walnut);
		}
		K.Body.AddFrustum(FVector(120.f, -282.f, F2 + 100.f), 9.f, 6.f, 26.f, 8, B::VC(220, 216, 206), K.Rng, 0.f, true);
	}

	// ---------------- Outside: entrance ----------------
	{
		const float EX1 = GX + 150.f;
		K.Box(Body, FVector(GX, -420.f, -70.f), FVector(EX1, -120.f, FT - 1.f), K.Stone, true);
		K.Box(Body, FVector(GX, -420.f, FT - 1.f), FVector(EX1, -120.f, FT), K.Tile);
		K.Box(Body, FVector(EX1, EntryY - 70.f, -60.f), FVector(EX1 + 40.f, EntryY + 70.f, FT - 13.f), K.Stone, true);
		K.Box(Body, FVector(EX1 + 40.f, EntryY - 70.f, -60.f), FVector(EX1 + 80.f, EntryY + 70.f, FT - 26.f), K.Stone, true);
		K.Box(Body, FVector(GX, -460.f, 302.f), FVector(GX + 180.f, -80.f, 318.f), K.White, true);           // cantilevered canopy
		K.Box(Body, FVector(GX + 180.f, -462.f, 300.f), FVector(GX + 182.f, -78.f, 320.f), K.Frame);
		for (const float y : { DoorY0 - 26.f, DoorY1 + 16.f })                                              // wall lights
		{
			K.Box(Body, FVector(GX + 2.5f, y, FT + 180.f), FVector(GX + 12.f, y + 10.f, FT + 214.f), K.Frame);
			K.Box(K.Glow, FVector(GX + 12.f, y + 1.f, FT + 182.f), FVector(GX + 13.f, y + 9.f, FT + 212.f), K.Plain);
		}
		K.Box(Body, FVector(GX + 2.5f, -440.f, FT + 150.f), FVector(GX + 4.f, -400.f, FT + 170.f), K.Frame);   // house number
		K.Planter(FVector(EX1 - 35.f, -385.f, FT), 26.f, 50.f);
		K.Planter(FVector(EX1 - 35.f, -155.f, FT), 26.f, 50.f);
		PorchLight->SetRelativeLocation(FVector(GX + 100.f, EntryY, 280.f));
		// Mailbox by the path
		K.Box(Body, FVector(EX1 + 120.f, -150.f, -40.f), FVector(EX1 + 128.f, -142.f, 100.f), K.Frame, true);
		K.Box(Body, FVector(EX1 + 104.f, -162.f, 100.f), FVector(EX1 + 144.f, -130.f, 130.f), K.Frame);
		K.Box(Body, FVector(EX1 + 144.f, -150.f, 110.f), FVector(EX1 + 145.f, -142.f, 118.f), K.Steel);
	}

	// ---------------- Outside: resort terrace ----------------
	{
		const float DZ = -140.f;
		K.Box(Body, FVector(DX0, DY0, DZ), FVector(DX1, DY1, FT - 1.f), K.Stone, true);
		int32 i = 0;
		for (float x = DX0; x < DX1 - 1.f; x += 70.f)
		{
			for (float y = DY0; y < DY1 - 1.f; y += 70.f, ++i)
			{
				const bool bSandInset = x >= PX0 && x < PX1 && y >= PY0 && y < PY1;
				const FLinearColor Tile = bSandInset
					? ((i % 3) ? B::VC(232, 207, 158) : B::VC(240, 218, 174))
					: (((i + int32(x / 70.f)) % 2) ? K.Tile : K.TileAlt);
				K.Box(Body, FVector(x + 1.f, y + 1.f, FT - 1.f), FVector(x + 69.f, y + 69.f, FT), Tile);
			}
		}
		// Pale stone edging around the sandy sunbathing court.
		K.Box(Body, FVector(PX0 - 14.f, PY0 - 14.f, FT), FVector(PX1 + 14.f, PY0, FT + 3.f), K.White);
		K.Box(Body, FVector(PX0 - 14.f, PY1, FT), FVector(PX1 + 14.f, PY1 + 14.f, FT + 3.f), K.White);
		K.Box(Body, FVector(PX0 - 14.f, PY0, FT), FVector(PX0, PY1, FT + 3.f), K.White);
		K.Box(Body, FVector(PX1, PY0, FT), FVector(PX1 + 14.f, PY1, FT + 3.f), K.White);
		// Loungers and towels on the sandy inset, and a small side table.
		for (const float x : { 570.f, 690.f, 810.f }) PlanetHomeFurniture::Lounger(K, x, 700.f, FT);
		PlanetHomeFurniture::Lounger(K, 595.f, 390.f, FT);
		PlanetHomeFurniture::Lounger(K, 735.f, 390.f, FT);
		K.Box(Body, FVector(684.f, 712.f, FT + 37.f), FVector(696.f, 780.f, FT + 39.f), B::VC(238, 110, 78));
		K.Box(Body, FVector(586.f, 405.f, FT + 37.f), FVector(598.f, 475.f, FT + 39.f), B::VC(62, 150, 174));
		K.Body.AddFrustum(FVector(872.f, 452.f, FT), 4.f, 4.f, 36.f, 8, K.Frame, K.Rng);
		K.Box(Body, FVector(846.f, 426.f, FT + 36.f), FVector(898.f, 478.f, FT + 42.f), K.Oak, true);
		// Low hedge around the deck
		for (float y = DY0 + 20.f; y < DY1 + 20.f; y += 42.f)
		{
			K.Leaves(FVector(DX1 + 26.f, y, -6.f), FVector(32.f, 30.f, 40.f), 26, 34.f);
		}
		for (float x = DX0 + 20.f; x < DX1; x += 42.f)
		{
			K.Leaves(FVector(x, DY1 + 26.f, -6.f), FVector(30.f, 32.f, 40.f), 26, 34.f);
		}
	}

	// A few garden trees around the villa
	{
		const FVector2D Spots[4] = { { -720.f, -950.f }, { -760.f, 640.f }, { -650.f, -1600.f }, { -760.f, -150.f } };
		for (const FVector2D& S : Spots)
		{
			// an ornamental tree: the same builder as the planet's broadleaf trees, a little smaller
			B Tree;
			PlanetFlora::FTreeStyle St;
			St.TrunkH = 230.f; St.TrunkR = 15.f; St.Limbs = 5; St.LimbLen = 105.f; St.LimbRise = 0.7f; St.LimbFrom = 0.55f;
			St.BarkDark = FLinearColor(0.04f, 0.026f, 0.016f); St.BarkLight = FLinearColor(0.16f, 0.1f, 0.06f);
			St.LeafDark = FLinearColor(0.035f, 0.14f, 0.03f); St.LeafLight = FLinearColor(0.2f, 0.45f, 0.08f);
			St.LeafAccent = FLinearColor(0.42f, 0.56f, 0.1f); St.AccentChance = 0.08f;
			St.CellA = 0; St.CellB = 1; St.CardLen = 56.f; St.Cards = 34; St.ClusterR = FVector(74.f, 74.f, 60.f);
			PlanetFlora::Broadleaf(Tree, St, K.Rng);
			const int32 First = K.Green.Tris.Num();
			for (const TPair<int32, int32>& Mk : Tree.SectionMarks) K.Green.SectionMarks.Add(TPair<int32, int32>(First + Mk.Key, Mk.Value));
			for (B::FTri T : Tree.Tris)
			{
				for (FVector3f& V : T.P) V += FVector3f(S.X, S.Y, -72.f);
				K.Green.Tris.Add(T);
			}
			K.CollOnly(FVector(S.X - 15.f, S.Y - 15.f, -70.f), FVector(S.X + 15.f, S.Y + 15.f, 230.f));
		}
	}

	// A pair of tall fan palms frame the resort terrace (the same builder as the planet's palms).
	{
		auto AddPalm = [&](float X, float Y, float Height)
		{
			B Tree;
			PlanetFlora::FTreeStyle St;
			St.TrunkR = 15.f;
			// (linear colours: the builder converts them to vertex colours itself)
			St.BarkDark = FLinearColor(FColor(92, 76, 58)); St.BarkLight = FLinearColor(FColor(150, 130, 104));
			St.LeafDark = FLinearColor(FColor(52, 96, 40)); St.LeafLight = FLinearColor(FColor(132, 170, 70));
			St.CellA = 1; St.CellB = 1;
			PlanetFlora::Palm(Tree, St, K.Rng, Height, 205.f);
			const int32 First = K.Green.Tris.Num();
			for (const TPair<int32, int32>& Mk : Tree.SectionMarks) K.Green.SectionMarks.Add(TPair<int32, int32>(First + Mk.Key, Mk.Value));
			for (B::FTri T : Tree.Tris)
			{
				for (FVector3f& V : T.P) V += FVector3f(X, Y, -72.f);
				K.Green.Tris.Add(T);
			}
		};
		AddPalm(1220.f, 140.f, 560.f);
		AddPalm(1220.f, 1010.f, 620.f);
	}

	// ---------------- Garage, driveway and car ----------------
	// Built in their own frame (origin on the ground in front of the garage door), tilted so the
	// floor follows the curved ground ~11 m from the house centre.
	FKit G;
	B CarBody, CarWheel;
	FTransform CarParkLocal;
	const float Rp = Radius + HeightAt(HomeDir);
	auto Drop = [Rp](float x, float y) { return (x * x + y * y) / (2.f * Rp); };
	auto GroundQ = [Rp](float x, float y) { return FQuat::FindBetweenNormals(FVector::UpVector, FVector(x, y, Rp).GetSafeNormal()); };
	const FTransform GarageXf(GroundQ(GarX, GarY), FVector(GarX, GarY, -Drop(GarX, GarY)));
	{
		B& GB = G.Body;
		const float X0 = -GarDepth, HW = GarHalfW, Fl = 12.f, Top = GarWallTop;
		const FLinearColor Concrete = B::VC(176, 174, 170), ConcreteDk = B::VC(150, 148, 144);

		// Slab, walls, roof
		G.Box(GB, FVector(X0 - 10.f, -HW - 10.f, -70.f), FVector(10.f, HW + 10.f, Fl), K.Stone, true);
		G.Box(GB, FVector(X0 + WT, -HW + WT, Fl), FVector(-WT, HW - WT, Fl + 1.f), Concrete);
		const FOpening Door{ -160.f, 160.f, Fl, Fl + 240.f, true };
		const TArray<FOpening> Front = { Door };
		const TArray<FOpening> Right = { { -460.f, -260.f, 130.f, 220.f } };                                   // -Y side
		const TArray<FOpening> Left = { { -620.f, -530.f, Fl, Fl + 210.f, true }, { -360.f, -200.f, 130.f, 220.f } }; // house side
		G.Wall(true, 0.f, 1.f, -HW, HW, Fl, Top, Front, K.Plaster);
		G.Wall(true, X0, -1.f, -HW, HW, Fl, Top, {}, K.Plaster);
		G.Wall(false, -HW, -1.f, X0 + WT, -WT, Fl, Top, Right, K.Plaster);
		G.Wall(false, HW, 1.f, X0 + WT, -WT, Fl, Top, Left, K.Plaster);
		G.Window(true, 0.f, 1.f, Door);
		for (const FOpening& O : Right) G.Window(false, -HW, -1.f, O);
		for (const FOpening& O : Left) G.Window(false, HW, 1.f, O);
		G.Cladding(true, 0.f, 1.f, -HW, HW, Fl, Top, Front);
		G.Box(GB, FVector(X0 - 30.f, -HW - 30.f, Top), FVector(40.f, HW + 30.f, Top + 22.f), K.White, true);
		G.Box(GB, FVector(40.f, -HW - 32.f, Top + 3.f), FVector(42.f, HW + 32.f, Top + 22.f), K.Frame);
		G.Box(GB, FVector(X0 - 32.f, -HW - 32.f, Top + 3.f), FVector(X0 - 30.f, HW + 32.f, Top + 22.f), K.Frame);
		G.Box(GB, FVector(X0 - 30.f, -HW - 32.f, Top + 3.f), FVector(40.f, -HW - 30.f, Top + 22.f), K.Frame);
		G.Box(GB, FVector(X0 - 30.f, HW + 30.f, Top + 3.f), FVector(40.f, HW + 32.f, Top + 22.f), K.Frame);
		// Sectional door rolled up under the ceiling, with its rails
		for (const float y : { -162.f, 158.f }) G.Box(GB, FVector(-255.f, y, Top - 32.f), FVector(-WT, y + 4.f, Top - 24.f), K.Frame);
		G.Box(G.Glow, FVector(-520.f, -8.f, Top - 4.f), FVector(-160.f, 8.f, Top - 1.f), K.Plain);              // ceiling light
		G.Box(GB, FVector(-524.f, -11.f, Top - 2.f), FVector(-156.f, 11.f, Top), K.Frame);

		// Workbench, tool wall, shelving, bicycle, wall charger
		const float BX = X0 + WT;
		G.Box(GB, FVector(BX, -150.f, Fl + 86.f), FVector(BX + 65.f, 60.f, Fl + 92.f), K.Oak, true);
		for (const float y : { -146.f, 50.f }) G.Box(GB, FVector(BX + 4.f, y, Fl), FVector(BX + 60.f, y + 6.f, Fl + 86.f), K.Frame);
		G.Box(GB, FVector(BX + 4.f, -146.f, Fl + 20.f), FVector(BX + 60.f, 56.f, Fl + 24.f), K.Frame);
		// Pegboard with real tools hanging on it (all facing +X, into the garage)
		{
			using namespace PlanetShapes;
			const FLinearColor Board = B::VC(198, 160, 110), Hole = B::VC(120, 92, 60), Wood = B::VC(176, 120, 64), Metal = B::VC(150, 154, 160);
			G.Box(GB, FVector(BX, -140.f, Fl + 110.f), FVector(BX + 2.f, 50.f, Fl + 200.f), Board);
			RBox(G, GB, FVector(BX, -142.f, Fl + 108.f), FVector(BX + 2.6f, 52.f, Fl + 110.f), 0.4f, Wood);
			RBox(G, GB, FVector(BX, -142.f, Fl + 200.f), FVector(BX + 2.6f, 52.f, Fl + 202.f), 0.4f, Wood);
			for (float z = Fl + 115.f; z < Fl + 197.f; z += 6.f)
				for (float y = -136.f; y < 48.f; y += 6.f)
					G.Box(GB, FVector(BX + 1.95f, y - 0.45f, z - 0.45f), FVector(BX + 2.12f, y + 0.45f, z + 0.45f), Hole);
			const float X = BX + 3.5f;
			auto Hook = [&](float y, float z) { Tube(GB, { FVector(BX + 2.f, y, z), FVector(X + 1.f, y, z), FVector(X + 1.4f, y, z + 1.2f) }, 0.25f, 4, Metal); };
			// Spirit level on two pegs, three paint brushes hanging below the hand tools
			{
				const FLinearColor Alu = B::VC(232, 190, 40), Vial = B::VC(150, 220, 90);
				for (const float y : { -118.f, -82.f }) Hook(y, Fl + 131.f);
				SoftBox(GB, FVector(X + 0.2f, -100.f, Fl + 135.f), FVector(0.9f, 30.f, 2.4f), 0.6f, Alu);
				for (const float y : { -126.f, -100.f, -74.f })
				{
					G.Box(GB, FVector(X + 1.f, y - 2.6f, Fl + 133.6f), FVector(X + 1.2f, y + 2.6f, Fl + 136.4f), B::VC(40, 40, 44));
					Tube(GB, { FVector(X + 1.25f, y - 2.f, Fl + 135.f), FVector(X + 1.25f, y + 2.f, Fl + 135.f) }, 0.9f, 8, Vial);
				}
				const FLinearColor Paint[3] = { B::VC(60, 120, 200), B::VC(240, 240, 236), B::VC(210, 70, 50) };
				for (int32 t = 0; t < 3; ++t)
				{
					const float y = -40.f + t * 10.f, zt = Fl + 152.f, W = 1.8f + t * 0.7f;
					Hook(y, zt + 0.6f);
					Lathe(GB, FVector(X, y, zt - 13.f), { {0.9f, 0.f}, {1.1f, 3.f}, {0.8f, 9.f}, {0.9f, 12.f}, {0.6f, 13.f}, {0.f, 13.2f} }, 10, Wood);
					SoftBox(GB, FVector(X, y, zt - 14.5f), FVector(0.7f, W, 1.6f), 0.3f, Metal);
					SoftBox(GB, FVector(X, y, zt - 17.6f), FVector(0.55f, W - 0.1f, 1.8f), 0.3f, B::VC(150, 110, 70));
					SoftBox(GB, FVector(X, y, zt - 20.6f), FVector(0.58f, W - 0.05f, 1.5f), 0.4f, Paint[t]);
				}
			}
			// Three screwdrivers, handles up
			const FLinearColor Grips[3] = { B::VC(200, 40, 40), B::VC(230, 180, 40), B::VC(60, 110, 190) };
			for (int32 t = 0; t < 3; ++t)
			{
				const float y = -128.f + t * 7.f, zt = Fl + 186.f;
				Hook(y, zt - 11.f);
				Lathe(GB, FVector(X, y, zt - 11.f), { {1.f, 0.f}, {1.5f, 1.5f}, {1.5f, 8.5f}, {1.1f, 10.f}, {0.f, 10.4f} }, 10, Grips[t]);
				Lathe(GB, FVector(X, y, zt - 11.f - 12.f - t * 3.f), { {0.f, 0.f}, {0.35f, 0.6f}, {0.35f, 12.f + t * 3.f} }, 8, Metal, false, false);
			}
			// Two spanners
			for (int32 t = 0; t < 2; ++t)
			{
				const float y = -98.f + t * 9.f, L = 18.f + t * 5.f, zt = Fl + 188.f;
				Hook(y, zt + 1.f);
				G.OBox(GB, FVector(X, y, zt - L * 0.5f), FVector(0.35f, 1.1f, L * 0.5f - 2.f), FQuat::Identity, Metal);
				Tube(GB, Arc(FVector(X, y, zt - 1.f), 2.f + t * 0.3f, FVector::RightVector, FVector::UpVector, 0.f, 360.f, 20), 0.6f, 6, Metal, true);
				Tube(GB, Arc(FVector(X, y, zt - L + 1.f), 2.2f + t * 0.3f, FVector::RightVector, FVector::UpVector, 0.f, 360.f, 20), 0.6f, 6, Metal, true);
			}
			// Claw hammer, head up
			{
				const float y = -74.f, zt = Fl + 190.f;
				Hook(y + 2.f, zt - 6.f);
				Lathe(GB, FVector(X, y, zt - 30.f), { {1.2f, 0.f}, {1.4f, 10.f}, {1.f, 26.f} }, 10, Wood);
				Lathe(GB, FVector(X, y, zt - 30.f), { {1.5f, -0.4f}, {1.6f, 9.f} }, 10, B::VC(30, 30, 34));
				SoftBox(GB, FVector(X, y, zt - 2.f), FVector(1.5f, 6.f, 1.7f), 0.6f, Metal);
				Lathe(GB, FVector(X, y + 6.f, zt - 2.f), { {1.7f, 0.f}, {1.7f, 1.2f}, {0.f, 1.3f} }, 12, Metal, false, true, FQuat(FVector::XAxisVector, -HALF_PI));
			}
			// Hand saw: blade with a toothed edge and a wooden grip
			{
				const float y0 = -58.f, y1 = -12.f, zt = Fl + 180.f;
				Hook(y1 + 2.f, zt + 4.f);
				FVector Bl[8] = { { X - 0.15f, y0, zt - 3.f }, { X - 0.15f, y1, zt - 6.f }, { X - 0.15f, y1, zt + 6.f }, { X - 0.15f, y0, zt + 2.f },
				                  { X + 0.15f, y0, zt - 3.f }, { X + 0.15f, y1, zt - 6.f }, { X + 0.15f, y1, zt + 6.f }, { X + 0.15f, y0, zt + 2.f } };
				G.Hexa(GB, Bl, B::VC(200, 204, 210));
				for (float y = y0 + 1.f; y < y1 - 1.f; y += 1.6f)
				{
					const float zb = zt - 3.f - (y - y0) / (y1 - y0) * 3.f;
					G.Box(GB, FVector(X - 0.2f, y, zb - 0.7f), FVector(X + 0.2f, y + 0.8f, zb), B::VC(160, 164, 170));
				}
				SoftBox(GB, FVector(X, y1 + 5.f, zt), FVector(1.4f, 6.f, 7.f), 2.f, Wood);
				SoftBox(GB, FVector(X + 1.5f, y1 + 5.5f, zt + 0.5f), FVector(0.1f, 2.5f, 3.f), 0.1f, B::VC(90, 60, 34));
			}
			// Pliers: two crossing jaws with red grips
			{
				const float y = 8.f, zt = Fl + 190.f;
				Hook(y, zt + 1.f);
				for (const float s : { -1.f, 1.f })
				{
					Tube(GB, { FVector(X, y + s * 0.6f, zt), FVector(X, y - s * 0.6f, zt - 7.f), FVector(X, y - s * 3.f, zt - 20.f) }, 0.6f, 6, Metal);
					Tube(GB, { FVector(X, y - s * 1.4f, zt - 11.f), FVector(X, y - s * 3.2f, zt - 21.f) }, 0.95f, 8, B::VC(200, 40, 40));
				}
				Lathe(GB, FVector(X - 0.8f, y, zt - 7.f), { {1.f, 0.f}, {1.f, 1.6f} }, 10, Metal, true, true, FQuat(FVector::YAxisVector, HALF_PI));
			}
			// A coil of extension cable on a hook
			{
				const float y = 32.f, zt = Fl + 178.f;
				Hook(y, zt + 9.f);
				for (int32 k = 0; k < 4; ++k)
					Tube(GB, Arc(FVector(X + 1.f + k * 0.5f, y + k * 0.3f, zt - k * 0.6f), 8.f, FVector::RightVector, FVector::UpVector, 0.f, 360.f, 20), 0.7f, 6, B::VC(230, 150, 30), true);
			}
		}
		for (int32 sh = 0; sh < 4; ++sh)
		{
			const float z = Fl + 10.f + sh * 50.f;
			G.Box(GB, FVector(-560.f, -HW + WT, z), FVector(-440.f, -HW + WT + 45.f, z + 3.f), K.Steel);
			for (float x = -555.f; x < -455.f; x += 34.f)
			{
				const float h = G.Rng.FRandRange(18.f, 38.f);
				G.Box(GB, FVector(x, -HW + WT + 4.f, z + 3.f), FVector(x + 28.f, -HW + WT + 40.f, z + 3.f + h), G.Rng.FRand() < 0.5f ? B::VC(196, 160, 110) : B::VC(90, 120, 150));
			}
		}
		for (const float x : { -560.f, -440.f }) G.Box(GB, FVector(x - 2.f, -HW + WT, Fl), FVector(x + 2.f, -HW + WT + 45.f, Fl + 200.f), K.Steel);
		G.CollOnly(FVector(-560.f, -HW + WT, Fl), FVector(-440.f, -HW + WT + 45.f, Fl + 200.f));
		{
			const float BY = HW - WT - 14.f;
			using namespace PlanetShapes;
			const FLinearColor Bike = B::VC(40, 150, 140), Tyre = K.Black, Spoke = B::VC(200, 204, 210);
			for (const float wx : { -430.f, -300.f })
			{
				const FVector Hub(wx, BY, Fl + 34.f);
				Tube(GB, Arc(Hub, 31.f, FVector::ForwardVector, FVector::UpVector, 0.f, 360.f, 40), 2.4f, 8, Tyre, true);
				Tube(GB, Arc(Hub, 28.f, FVector::ForwardVector, FVector::UpVector, 0.f, 360.f, 40), 0.9f, 6, Spoke, true);
				Lathe(GB, Hub + FVector(0.f, -3.f, 0.f), { {1.6f, 0.f}, {1.6f, 6.f} }, 10, Spoke, true, true, FQuat(FVector::XAxisVector, -HALF_PI));
				for (int32 k = 0; k < 16; ++k)
				{
					const float a = k * 2.f * PI / 16.f;
					Tube(GB, { Hub + FVector(0.f, (k % 2) ? 2.6f : -2.6f, 0.f), Hub + FVector(FMath::Cos(a) * 27.5f, 0.f, FMath::Sin(a) * 27.5f) }, 0.12f, 3, Spoke);
				}
			}
			auto Pipe = [&](const FVector& A, const FVector& Bv, float R = 1.6f) { Tube(GB, { A, Bv }, R, 8, Bike); };
			const FVector RearHub(-430.f, BY, Fl + 34.f), FrontHub(-300.f, BY, Fl + 34.f), Crank(-372.f, BY, Fl + 36.f);
			const FVector SeatTop(-388.f, BY, Fl + 92.f), HeadTop(-318.f, BY, Fl + 96.f), HeadBot(-322.f, BY, Fl + 78.f);
			Pipe(Crank, SeatTop); Pipe(SeatTop, HeadTop); Pipe(Crank, HeadBot, 2.f); Pipe(HeadTop, HeadBot, 2.2f);
			for (const float dy : { -2.5f, 2.5f })
			{
				Pipe(RearHub + FVector(0.f, dy, 0.f), Crank + FVector(0.f, dy * 0.6f, 0.f), 0.9f);     // chain stays
				Pipe(RearHub + FVector(0.f, dy, 0.f), SeatTop + FVector(6.f, dy * 0.4f, -8.f), 0.9f);  // seat stays
				Pipe(HeadBot + FVector(0.f, dy * 0.6f, 0.f), FrontHub + FVector(0.f, dy, 0.f), 1.1f);    // fork
			}
			// Crank, chainring and pedals
			Lathe(GB, Crank + FVector(0.f, 3.f, 0.f), { {9.f, 0.f}, {9.f, 0.6f} }, 24, Spoke, true, true, FQuat(FVector::XAxisVector, -HALF_PI));
			Tube(GB, { Crank + FVector(0.f, 4.f, 0.f), Crank + FVector(8.f, 4.f, -14.f) }, 0.8f, 6, K.Black);
			SoftBox(GB, Crank + FVector(8.f, 7.f, -14.f), FVector(4.5f, 3.f, 0.8f), 0.5f, K.Black);
			Tube(GB, { RearHub + FVector(0.f, 3.4f, 0.f), Crank + FVector(0.f, 3.4f, 9.f) }, 0.3f, 4, B::VC(80, 80, 84));
			Tube(GB, { RearHub + FVector(0.f, 3.4f, -4.f), Crank + FVector(0.f, 3.4f, -9.f) }, 0.3f, 4, B::VC(80, 80, 84));
			// Saddle and handlebar
			Tube(GB, { SeatTop, SeatTop + FVector(-3.f, 0.f, 6.f) }, 1.1f, 8, Spoke);
			SoftBox(GB, SeatTop + FVector(-1.f, 0.f, 8.f), FVector(12.f, 5.f, 1.8f), 1.6f, K.Black, FQuat::Identity, 0.6f);
			Tube(GB, { HeadTop, HeadTop + FVector(2.f, 0.f, 6.f) }, 1.4f, 8, Spoke);
			Tube(GB, { HeadTop + FVector(2.f, -22.f, 6.f), HeadTop + FVector(2.f, 22.f, 6.f) }, 1.1f, 8, Spoke);
			for (const float s : { -1.f, 1.f }) Tube(GB, { HeadTop + FVector(2.f, s * 14.f, 6.f), HeadTop + FVector(2.f, s * 22.5f, 6.f) }, 1.6f, 8, K.Black);
		}
		G.Box(GB, FVector(-140.f, -HW + WT, Fl + 100.f), FVector(-100.f, -HW + WT + 14.f, Fl + 160.f), K.White);
		G.Box(GB, FVector(-130.f, -HW + WT + 14.f, Fl + 140.f), FVector(-110.f, -HW + WT + 15.f, Fl + 144.f), B::VC(60, 200, 120));
		G.Box(GB, FVector(-123.f, -HW + WT + 6.f, Fl + 40.f), FVector(-117.f, -HW + WT + 12.f, Fl + 100.f), K.Black);

		// Driveway pavers following the curved ground, with a dark edge strip
		int32 i = 0;
		for (float x = 0.f; x < 700.f; x += 50.f)
		{
			for (float y = -200.f; y < 200.f; y += 50.f, ++i)
			{
				const float cx = x + 25.f, cy = y + 25.f;
				const bool bEdge = y < -190.f || y > 140.f;
				const FLinearColor C = bEdge ? B::VC(96, 96, 98) : (((i + int32(x / 50.f)) % 2) ? ConcreteDk : Concrete);
				G.OBox(GB, FVector(cx, cy, -Drop(cx, cy) - 9.f), FVector(24.5f, 24.5f, 12.f), GroundQ(cx, cy), C);
			}
		}

		// A compact car parked nose-out on the driveway (original design). It is built in its own
		// frame (origin on the ground under its centre, +X forward) as a body mesh plus one wheel
		// mesh, so the drivable APlanetCar can reuse them and spin / steer the wheels.
		const float CarX = 330.f;
		CarParkLocal = FTransform(GroundQ(CarX, 0.f), FVector(CarX, 0.f, -Drop(CarX, 0.f) + 2.f));
		B& CB = CarBody;
		auto CBox = [&](const FVector& A, const FVector& Bv, const FLinearColor& Col)
		{
			const FVector Lo = A.ComponentMin(Bv), Hi = A.ComponentMax(Bv);
			G.OBox(CB, (Lo + Hi) * 0.5f, (Hi - Lo) * 0.5f, FQuat::Identity, Col);
		};
		const FLinearColor Paint = B::VC(196, 38, 44), Tint = B::VC(34, 44, 56), Rubber = B::VC(28, 28, 30);
		const FLinearColor PaintDk = B::VC(150, 26, 32), Chrome = B::VC(214, 218, 222), Lamp = B::VC(250, 246, 220);
		// Lower body: one rounded shell whose top falls gently towards the nose
		PlanetShapes::SoftBox(CB, FVector(-3.f, 0.f, 55.5f), FVector(213.f, 90.f, 28.f), 10.f, Paint, FQuat(FVector::YAxisVector, FMath::DegreesToRadians(1.38f)));
		// Glasshouse (tinted: opaque from outside, see-through from the driver's seat) and a rounded roof
		FVector Cabin[8] = { { -176.f, -86.f, 86.f }, { 92.f, -86.f, 80.f }, { 92.f, 86.f, 80.f }, { -176.f, 86.f, 86.f },
		                     { -150.f, -74.f, 146.f }, { 20.f, -74.f, 146.f }, { 20.f, 74.f, 146.f }, { -150.f, 74.f, 146.f } };
		G.Hexa(CB, Cabin, Tint);
		PlanetShapes::SoftBox(CB, FVector(-65.f, 0.f, 148.f), FVector(87.f, 77.f, 3.2f), 3.f, Paint);
		for (const float sy : { -1.f, 1.f })
		{
			PlanetShapes::Tube(CB, { FVector(-176.f, sy * 87.f, 86.5f), FVector(92.f, sy * 87.f, 80.5f) }, 1.f, 6, Chrome);   // belt line trim
			PlanetShapes::Tube(CB, { FVector(-176.f, sy * 86.5f, 87.f), FVector(-150.f, sy * 75.f, 145.5f), FVector(20.f, sy * 75.f, 145.5f), FVector(92.f, sy * 86.5f, 81.f) }, 0.9f, 6, K.Black);   // window frame
			PlanetShapes::SoftBox(CB, FVector(-46.f, sy * 80.f, 116.f), FVector(6.f, 7.5f, 30.f), 2.f, K.Black, FQuat(FVector::XAxisVector, FMath::DegreesToRadians(sy * -11.f)));   // B pillar
			// Mirror: painted shell, glass on the back
			PlanetShapes::SoftBox(CB, FVector(79.f, sy * 96.f, 98.f), FVector(7.f, 9.f, 5.5f), 3.f, Paint);
			PlanetShapes::SoftBox(CB, FVector(72.4f, sy * 96.5f, 98.f), FVector(0.6f, 7.5f, 4.f), 0.5f, B::VC(150, 170, 186));
			PlanetShapes::Tube(CB, { FVector(80.f, sy * 86.f, 90.f), FVector(80.f, sy * 90.f, 96.f) }, 1.2f, 6, K.Black);
			// Door seams and handles
			CBox(FVector(-46.f, sy * 90.6f, 36.f), FVector(-45.f, sy * 91.2f, 84.f), PaintDk);
			CBox(FVector(58.f, sy * 90.6f, 36.f), FVector(59.f, sy * 91.2f, 80.f), PaintDk);
			for (const float hx : { -14.f, -104.f })
			{
				PlanetShapes::SoftBox(CB, FVector(hx, sy * 91.2f, 75.5f), FVector(8.f, 1.2f, 1.6f), 0.8f, Chrome);
			}
			// Lamps: headlight glass in a dark housing, a light strip, round fog lamps; wrap-round tail lights
			PlanetShapes::SoftBox(CB, FVector(205.f, sy * 66.f, 67.f), FVector(4.f, 16.f, 6.f), 3.f, K.Black);
			PlanetShapes::SoftBox(CB, FVector(207.5f, sy * 66.f, 67.f), FVector(2.f, 14.f, 4.6f), 2.f, Lamp);
			CBox(FVector(209.2f, sy * 52.f, 62.6f), FVector(209.6f, sy * 79.f, 63.4f), B::VC(255, 255, 255));
			PlanetShapes::Lathe(CB, FVector(215.f, sy * 66.f, 38.f), { {3.6f, 0.f}, {3.6f, 1.f}, {3.f, 1.6f} }, 16, Lamp, true, true, FQuat(FVector::YAxisVector, HALF_PI));
			PlanetShapes::SoftBox(CB, FVector(-210.f, sy * 72.f, 74.f), FVector(3.f, 14.f, 6.f), 2.5f, B::VC(200, 24, 28));
			PlanetShapes::SoftBox(CB, FVector(-204.f, sy * 85.f, 74.f), FVector(8.f, 3.f, 5.f), 2.5f, B::VC(200, 24, 28));
			CBox(FVector(-213.4f, sy * 62.f, 71.f), FVector(-212.8f, sy * 80.f, 72.f), B::VC(250, 236, 230));
			// Wheel wells: a dark half disc behind each wheel with a lip around it
			for (const float wx : { -135.f, 135.f })
			{
				const float Rw = 42.f, Yw = sy * 90.4f;
				const FVector Nw(0.f, sy, 0.f);
				for (int32 k = 0; k < 18; ++k)
				{
					const float a0 = PI * k / 18.f, a1 = PI * (k + 1) / 18.f;
					const FVector C(wx, Yw, 33.f), P0(wx + FMath::Cos(a0) * Rw, Yw, 33.f + FMath::Sin(a0) * Rw), P1(wx + FMath::Cos(a1) * Rw, Yw, 33.f + FMath::Sin(a1) * Rw);
					CB.AddTriN(C, P0, P1, Nw, Nw, Nw, Rubber);
				}
				CBox(FVector(wx - Rw, Yw - sy * 0.01f, 24.f), FVector(wx + Rw, Yw, 33.f), Rubber);
				PlanetShapes::Tube(CB, PlanetShapes::Arc(FVector(wx, sy * 90.6f, 33.f), Rw + 1.2f, FVector::ForwardVector, FVector::UpVector, 0.f, 180.f, 20), 1.8f, 6, PaintDk);
			}
		}
		// Bumpers wrapping round the corners, a grille with chrome bars, number plates, the underside
		PlanetShapes::SoftBox(CB, FVector(211.f, 0.f, 38.f), FVector(8.f, 89.f, 12.f), 6.f, Rubber);
		PlanetShapes::SoftBox(CB, FVector(-211.f, 0.f, 38.f), FVector(8.f, 89.f, 12.f), 6.f, Rubber);
		PlanetShapes::SoftBox(CB, FVector(209.f, 0.f, 57.f), FVector(3.f, 40.f, 7.f), 3.f, K.Black);
		for (const float z : { 53.5f, 57.f, 60.5f }) PlanetShapes::Tube(CB, { FVector(212.2f, -37.f, z), FVector(212.2f, 37.f, z) }, 0.5f, 6, Chrome);
		PlanetShapes::Lathe(CB, FVector(212.f, 0.f, 57.f), { {3.2f, 0.f}, {3.2f, 0.6f}, {2.4f, 1.f} }, 18, Chrome, true, true, FQuat(FVector::YAxisVector, HALF_PI));   // badge
		for (const float sx : { 1.f, -1.f })
		{
			CBox(FVector(sx * 218.6f, -26.f, 31.f), FVector(sx * 219.2f, 26.f, 45.f), K.Black);
			CBox(FVector(sx * 219.f, -25.f, 32.f), FVector(sx * 219.6f, 25.f, 44.f), K.White);
			for (int32 c = 0; c < 6; ++c) CBox(FVector(sx * 219.6f, -18.f + c * 6.5f, 35.5f), FVector(sx * 219.8f, -14.f + c * 6.5f, 40.5f), B::VC(40, 50, 70));
		}
		CBox(FVector(-120.f, -60.f, 26.f), FVector(120.f, 60.f, 28.f), Rubber);                         // underbody
		PlanetShapes::Tube(CB, { FVector(-200.f, -50.f, 28.f), FVector(-222.f, -50.f, 28.f) }, 2.6f, 10, Chrome);   // exhaust
		// ---- Cockpit: only seen from the driver's seat in first person (the tinted cabin is opaque from outside,
		// and from inside its faces are culled, so it reads as clear glass)
		{
			const FLinearColor Trim = B::VC(62, 62, 68), TrimLt = B::VC(96, 96, 102), SeatC = B::VC(52, 40, 34), Liner = B::VC(190, 184, 172);
			const FLinearColor Dial = B::VC(236, 240, 246), Needle = B::VC(230, 60, 40), Screen = B::VC(46, 96, 150);
			auto BodyTop = [](float X) { return 88.f - (X + 208.f) * 10.f / 414.f; };   // top of the lower body
			// Cabin floor at the belt line, covering the painted top of the body
			{
				FVector F[8] = { { -176.f, -84.f, BodyTop(-176.f) + 0.2f }, { 92.f, -84.f, BodyTop(92.f) + 0.2f }, { 92.f, 84.f, BodyTop(92.f) + 0.2f }, { -176.f, 84.f, BodyTop(-176.f) + 0.2f },
				                 { -176.f, -84.f, BodyTop(-176.f) + 1.2f }, { 92.f, -84.f, BodyTop(92.f) + 1.2f }, { 92.f, 84.f, BodyTop(92.f) + 1.2f }, { -176.f, 84.f, BodyTop(-176.f) + 1.2f } };
				G.Hexa(CB, F, Trim);
			}
			for (const float sy : { -1.f, 1.f })
			{
				CBox(FVector(-176.f, sy * 77.f, 86.f), FVector(40.f, sy * 85.f, 93.f), TrimLt);                // door cards: arm rest
				CBox(FVector(-40.f, sy * 79.f, 93.f), FVector(-20.f, sy * 84.f, 95.f), K.Steel);              // door handle
				PlanetShapes::Tube(CB, { FVector(92.f, sy * 83.f, 81.f), FVector(20.f, sy * 73.f, 145.f) }, 3.2f, 6, Trim);   // A pillar
			}
			// Dashboard under the windshield, with the instrument binnacle in front of the driver
			{
				FVector D[8] = { { 30.f, -84.f, 82.f }, { 90.f, -84.f, 80.f }, { 90.f, 84.f, 80.f }, { 30.f, 84.f, 82.f },
				                 { 30.f, -84.f, 101.f }, { 86.f, -84.f, 85.f }, { 86.f, 84.f, 85.f }, { 30.f, 84.f, 101.f } };
				G.Hexa(CB, D, Trim);
			}
			CBox(FVector(27.f, -60.f, 97.f), FVector(42.f, -20.f, 107.f), Trim);                           // binnacle
			for (const float dy : { -50.f, -30.f })
			{
				PlanetShapes::Sphere(CB, FVector(26.8f, dy, 101.5f), FVector(0.3f, 7.f, 4.4f), 4, 18, Dial);  // speedo / rev counter
				CBox(FVector(26.3f, dy - 0.4f, 101.5f), FVector(26.5f, dy + 0.4f, 105.f), Needle);
			}
			CBox(FVector(28.f, -13.f, 90.f), FVector(31.f, 13.f, 104.f), Trim);                            // centre screen
			CBox(FVector(27.7f, -12.f, 91.f), FVector(28.f, 12.f, 103.f), Screen);
			CBox(FVector(-60.f, -11.f, 80.f), FVector(30.f, 11.f, 92.f), TrimLt);                          // centre console
			PlanetShapes::Tube(CB, { FVector(-6.f, 0.f, 92.f), FVector(-9.f, 0.f, 101.f) }, 0.8f, 6, K.Steel);
			PlanetShapes::Sphere(CB, FVector(-9.5f, 0.f, 102.5f), FVector(2.2f), 6, 10, Trim);           // gear knob
			// Front seats (backrests and headrests above the belt line) and the rear bench
			for (const float cy : { -40.f, 40.f })
			{
				FVector S[8] = { { -72.f, cy - 22.f, 88.f }, { -60.f, cy - 22.f, 88.f }, { -60.f, cy + 22.f, 88.f }, { -72.f, cy + 22.f, 88.f },
				                 { -86.f, cy - 20.f, 128.f }, { -74.f, cy - 20.f, 128.f }, { -74.f, cy + 20.f, 128.f }, { -86.f, cy + 20.f, 128.f } };
				G.Hexa(CB, S, SeatC);
				CBox(FVector(-89.f, cy - 12.f, 130.f), FVector(-79.f, cy + 12.f, 140.f), SeatC);
				CBox(FVector(-84.f, cy - 3.f, 127.f), FVector(-83.f, cy - 2.f, 131.f), K.Steel);
				CBox(FVector(-84.f, cy + 2.f, 127.f), FVector(-83.f, cy + 3.f, 131.f), K.Steel);
			}
			{
				FVector R[8] = { { -160.f, -74.f, 87.f }, { -148.f, -74.f, 87.f }, { -148.f, 74.f, 87.f }, { -160.f, 74.f, 87.f },
				                 { -170.f, -72.f, 120.f }, { -158.f, -72.f, 120.f }, { -158.f, 72.f, 120.f }, { -170.f, 72.f, 120.f } };
				G.Hexa(CB, R, SeatC);
			}
			CBox(FVector(-150.f, -73.f, 142.5f), FVector(20.f, 73.f, 145.f), Liner);                       // headliner
			CBox(FVector(12.f, -1.f, 138.f), FVector(15.f, 1.f, 145.f), Trim);                              // rear-view mirror
			CBox(FVector(10.f, -10.f, 132.f), FVector(13.f, 10.f, 138.f), Trim);
			CBox(FVector(9.8f, -9.f, 133.f), FVector(10.f, 9.f, 137.f), B::VC(150, 170, 186));
		}
		// One wheel, centred on its axle (along Y): a rounded tyre with tread grooves, five-spoke alloys on both faces
		{
			const FQuat Axle(FVector::XAxisVector, PI * 0.5f);   // lathe +Z -> -Y
			const FLinearColor Alloy = B::VC(196, 200, 206), Hub = B::VC(70, 72, 76);
			PlanetShapes::Lathe(CarWheel, FVector::ZeroVector, { {22.f, -11.5f}, {30.f, -12.f}, {32.8f, -11.f}, {34.f, -8.f}, {34.f, 8.f}, {32.8f, 11.f}, {30.f, 12.f}, {22.f, 11.5f} }, 32,
				[&](int32 i) { return Rubber; }, false, false, Axle);
			for (const float g : { -4.f, 0.f, 4.f })
			{
				PlanetShapes::Lathe(CarWheel, FVector::ZeroVector, { {34.05f, g - 0.6f}, {34.05f, g + 0.6f} }, 32, B::VC(18, 18, 20), false, false, Axle);
			}
			for (const float sy : { 1.f, -1.f })
			{
				const float Face = sy * 11.f;
				// Rim lip and dished centre, then the spokes and the hub
				PlanetShapes::Lathe(CarWheel, FVector::ZeroVector, sy > 0.f ? TArray<FVector2D>{ {18.5f, -10.f}, {19.5f, -12.6f}, {21.5f, -12.6f}, {22.f, -11.5f} } : TArray<FVector2D>{ {22.f, 11.5f}, {21.5f, 12.6f}, {19.5f, 12.6f}, {18.5f, 10.f} }, 32, Alloy, false, false, Axle);
				PlanetShapes::Lathe(CarWheel, FVector::ZeroVector, sy > 0.f ? TArray<FVector2D>{ {0.f, -10.f}, {18.5f, -10.f} } : TArray<FVector2D>{ {18.5f, 10.f}, {0.f, 10.f} }, 32, B::VC(40, 40, 44), false, false, Axle);
				for (int32 k = 0; k < 5; ++k)
				{
					const float a = k * 2.f * PI / 5.f;
					const FVector D(FMath::Cos(a), 0.f, FMath::Sin(a));
					const FQuat Q = FRotationMatrix::MakeFromXY(D, FVector::YAxisVector).ToQuat();
					G.OBox(CarWheel, D * 11.5f + FVector(0.f, Face * 1.05f, 0.f), FVector(8.f, 1.2f, 2.f), Q, Alloy);
				}
				PlanetShapes::Lathe(CarWheel, FVector(0.f, Face * 0.95f, 0.f), { {5.f, 0.f}, {5.f, 1.f}, {3.f, 2.2f}, {0.f, 2.4f} }, 18, Hub, true, true, sy > 0.f ? FQuat(FVector::XAxisVector, -PI * 0.5f) : Axle);
			}
		}
	}
	for (const FTransform& T : G.Coll) K.Coll.Add(T * GarageXf);

	// ---------------- Build ----------------
	UMaterialInterface* VertexMat = LoadMat(TEXT("/Game/Materials/M_Terrain.M_Terrain"), TEXT("/Engine/EngineDebugMaterials/VertexColorMaterial.VertexColorMaterial"));
	UMaterialInterface* LitMat = LoadMat(TEXT("/Game/Materials/M_Lit.M_Lit"), TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	auto Uniq = [this](const TCHAR* N) { return MakeUniqueObjectName(this, UStaticMesh::StaticClass(), N); };

	// Translucent glass, so you can see out of (and into) the house
	UMaterialInterface* GlassMat = LoadMat(TEXT("/Game/Materials/M_Glass.M_Glass"), TEXT("/Game/Materials/M_Lit.M_Lit"));
	HomeGlassMID = MakeLitMID(GlassMat, FLinearColor(0.5f, 0.65f, 0.72f), 0.03f, 0.f, FLinearColor::Black);
	HomeGlassMID->SetScalarParameterValue(TEXT("Opacity"), 0.16f);
	HomeGlowMID = MakeLitMID(LitMat, FLinearColor(1.f, 0.78f, 0.45f), 0.6f, 0.f, FLinearColor::Black);
	ZoneGlowMID.Reset();
	for (int32 z = 0; z < 4; ++z) ZoneGlowMID.Add(MakeLitMID(LitMat, FLinearColor(1.f, 0.78f, 0.45f), 0.6f, 0.f, FLinearColor::Black));

	// Interior surfaces go into their own mesh: sky light damped (there is no GI to occlude it),
	// lit by the fill lights. Window glass is split by facing so only the outside glows at night.
	UMaterialInstanceDynamic* HomeInMID = UMaterialInstanceDynamic::Create(VertexMat, this);
	HomeInMID->SetScalarParameterValue(TEXT("SkyOcclusion"), 0.2f);
	UMaterialInstanceDynamic* GarageInMID = UMaterialInstanceDynamic::Create(VertexMat, this);
	GarageInMID->SetScalarParameterValue(TEXT("SkyOcclusion"), 0.3f);
	HomeGlassInMID = MakeLitMID(GlassMat, FLinearColor(0.5f, 0.65f, 0.72f), 0.03f, 0.f, FLinearColor::Black);
	HomeGlassInMID->SetScalarParameterValue(TEXT("Opacity"), 0.1f);
	UMaterialInstanceDynamic* GlassInMID = HomeGlassInMID;
	auto FacesIn = [](const FVector& C, const FVector& N, const FVector2D& Centre)
	{
		return N.X * (C.X - Centre.X) + N.Y * (C.Y - Centre.Y) < 0.f;
	};
	B VillaIn, VillaOut, GlassIn, GlassOut;
	SplitTris(Body, VillaIn, VillaOut, [](const FVector& C, const FVector&) { return InVilla(C); });
	SplitTris(K.Glass, GlassIn, GlassOut, [&](const FVector& C, const FVector& N) { return FacesIn(C, N, FVector2D::ZeroVector); });
	HomeMesh->SetStaticMesh(VillaOut.Build(this, Uniq(TEXT("SM_Villa")), VertexMat, false));
	HomeMesh->SetMaterial(0, VertexMat);
	if (HomeGreen)
	{
		UMaterialInterface* Leafy = FoliageMID ? static_cast<UMaterialInterface*>(FoliageMID.Get()) : VertexMat;
		HomeGreen->SetStaticMesh(K.Green.Tris.Num() ? K.Green.Build(this, Uniq(TEXT("SM_VillaGreen")), TArray<UMaterialInterface*>{ VertexMat, Leafy }, false) : nullptr);
	}
	HomeInterior->SetStaticMesh(VillaIn.Build(this, Uniq(TEXT("SM_VillaInterior")), VertexMat, false));
	HomeInterior->SetMaterial(0, HomeInMID);
	HomeGlass->SetStaticMesh(GlassOut.Build(this, Uniq(TEXT("SM_VillaGlass")), GlassMat, false));
	HomeGlass->SetMaterial(0, HomeGlassMID);
	HomeGlassIn->SetStaticMesh(GlassIn.Build(this, Uniq(TEXT("SM_VillaGlassIn")), GlassMat, false));
	HomeGlassIn->SetMaterial(0, GlassInMID);
	// Light fittings inside each switched zone get their own glow mesh, so they go dark with the switch
	{
		B Zones[3], Rest, Tmp, Down;
		SplitTris(K.Glow, Tmp, Rest, [](const FVector& C, const FVector&) { return InVilla(C) && ((C.Z > 250.f && C.Z < SlabZ + 1.f) || C.Z > RoofZ - 30.f); });
		SplitTris(Tmp, Zones[2], Down, [](const FVector& C, const FVector&) { return C.Z > RoofZ - 30.f; });
		SplitTris(Down, Zones[0], Zones[1], [](const FVector& C, const FVector&) { return C.Y < -100.f; });
		for (int32 z = 0; z < 3 && z < ZoneGlow.Num(); ++z)
		{
			ZoneGlow[z]->SetStaticMesh(Zones[z].Tris.Num() ? Zones[z].Build(this, Uniq(TEXT("SM_VillaZoneGlow")), LitMat, false) : nullptr);
			ZoneGlow[z]->SetMaterial(0, ZoneGlowMID[z]);
		}
		HomeGlow->SetStaticMesh(Rest.Build(this, Uniq(TEXT("SM_VillaGlow")), LitMat, false));
	}
	HomeGlow->SetMaterial(0, HomeGlowMID);
	HomeMesh->SetRelativeTransform(FTransform(FRotationMatrix::MakeFromXZ(HomeF, HomeDir).ToQuat(), HomeOrigin));
	B GarIn, GarOut, GGlassIn, GGlassOut;
	SplitTris(G.Body, GarIn, GarOut, [](const FVector& C, const FVector&) { return InGarage(C); });
	SplitTris(G.Glass, GGlassIn, GGlassOut, [&](const FVector& C, const FVector& N) { return FacesIn(C, N, FVector2D(-GarDepth * 0.5f, 0.f)); });
	GarageMesh->SetStaticMesh(GarOut.Build(this, Uniq(TEXT("SM_Garage")), VertexMat, false));
	GarageMesh->SetMaterial(0, VertexMat);
	GarageInterior->SetStaticMesh(GarIn.Build(this, Uniq(TEXT("SM_GarageInterior")), VertexMat, false));
	GarageInterior->SetMaterial(0, GarageInMID);
	GarageGlass->SetStaticMesh(GGlassOut.Build(this, Uniq(TEXT("SM_GarageGlass")), GlassMat, false));
	GarageGlass->SetMaterial(0, HomeGlassMID);
	GarageGlassIn->SetStaticMesh(GGlassIn.Build(this, Uniq(TEXT("SM_GarageGlassIn")), GlassMat, false));
	GarageGlassIn->SetMaterial(0, GlassInMID);
	GarageGlow->SetStaticMesh(G.Glow.Build(this, Uniq(TEXT("SM_GarageGlow")), LitMat, false));
	GarageGlow->SetMaterial(0, ZoneGlowMID.Num() > 3 ? ZoneGlowMID[3].Get() : HomeGlowMID.Get());
	GarageMesh->SetRelativeTransform(GarageXf);
	// The parked car (static copy for the editor; at play time an APlanetCar takes its place)
	CarBodyMesh = CarBody.Build(this, Uniq(TEXT("SM_Car")), VertexMat, false);
	CarWheelMesh = CarWheel.Build(this, Uniq(TEXT("SM_CarWheel")), VertexMat, false);
	ParkedCar->SetStaticMesh(CarBodyMesh);
	ParkedCar->SetMaterial(0, VertexMat);
	ParkedCar->SetRelativeTransform(CarParkLocal);
	ParkedCar->SetVisibility(true, true);
	for (int32 w = 0; w < ParkedWheels.Num(); ++w)
	{
		ParkedWheels[w]->SetStaticMesh(CarWheelMesh);
		ParkedWheels[w]->SetMaterial(0, VertexMat);
		ParkedWheels[w]->SetRelativeLocation(APlanetCar::WheelOffset(w));
	}
	if (HomeLights.Num() >= 3)
	{
		// Kept well below the ceiling so they don't burn a hot spot into it
		HomeLights[0]->SetRelativeLocation(FVector(0.f, -420.f, 240.f));
		HomeLights[1]->SetRelativeLocation(FVector(0.f, 380.f, 240.f));
		HomeLights[2]->SetRelativeLocation(FVector(0.f, -200.f, F2 + 200.f));
	}
	if (HomeLights.Num() >= 4)
	{
		HomeLights[3]->SetRelativeLocation(GarageXf.TransformPosition(FVector(-340.f, 0.f, GarWallTop - 50.f)));
	}
	{
		const FVector FillAt[] = {
			{ 0.f, -560.f, 170.f }, { 0.f, -220.f, 170.f }, { 0.f, 130.f, 170.f }, { 0.f, 480.f, 170.f },
			{ 0.f, -560.f, F2 + 170.f }, { 0.f, -250.f, F2 + 170.f }, { -100.f, 90.f, F2 + 170.f } };
		for (int32 i = 0; i < FillLights.Num(); ++i)
		{
			const FVector P = i < UE_ARRAY_COUNT(FillAt) ? FillAt[i] : GarageXf.TransformPosition(FVector(-350.f, 0.f, 150.f));
			FillLights[i]->SetRelativeLocation(P);
		}
	}
	HomeCollision->AddInstances(K.Coll, false, false, false);

	// Stepping stones from the entrance towards the spawn point
	{
		B Stone;
		FRandomStream SR(77);
		Stone.AddFrustum(FVector::ZeroVector, 32.f, 28.f, 7.f, 7, B::VC(176, 170, 160), SR, 0.15f, false);
		HomePath->SetStaticMesh(Stone.Build(this, Uniq(TEXT("SM_PathStone")), VertexMat, false));
		HomePath->SetMaterial(0, VertexMat);
		const FVector2D AB = HomePathB - HomePathA;
		const float Len = AB.Size();
		const FVector2D Dir = AB / FMath::Max(Len, 1.f), Perp(-Dir.Y, Dir.X);
		int32 i = 0;
		for (float t = 0.f; t < Len; t += 72.f, ++i)
		{
			const FVector2D P = HomePathA + Dir * t + Perp * ((i % 2 ? 14.f : -14.f) + SR.FRandRange(-6.f, 6.f));
			const FVector D = (HomeDir * Radius + HomeF * P.X + HomeR * P.Y).GetSafeNormal();
			const float S = SR.FRandRange(0.85f, 1.15f);
			PlaceOnSurface(HomePath, D, SR.FRandRange(0.f, 360.f), FVector(S, S * SR.FRandRange(0.8f, 1.1f), 1.f), 3.f);
		}
	}
}

void APlanetWorld::UpdateHomeLights()
{
	if (!bHasHome || !HomeGlassMID || !HomeGlowMID || !Sun) return;
	const FVector ToSun = -Sun->GetForwardVector();
	const float Night = 1.f - FMath::SmoothStep(-0.12f, 0.1f, float(FVector::DotProduct(HomeDir, ToSun)));
	NightAmount = Night;
	HomeGlassMID->SetVectorParameterValue(TEXT("Emissive"), FMath::Lerp(FLinearColor::Black, FLinearColor(0.32f, 0.22f, 0.09f), Night));
	HomeGlowMID->SetVectorParameterValue(TEXT("Emissive"), FMath::Lerp(FLinearColor(2.f, 1.3f, 0.5f), FLinearColor(9.f, 5.8f, 2.2f), Night));
	// Light switches: each zone fades between on and off
	const float Dt = GetWorld() ? FMath::Min(GetWorld()->GetDeltaSeconds(), 0.1f) : 0.f;
	HomeLightOn.SetNum(4);
	HomeLightLevel.SetNum(4);
	for (int32 z = 0; z < 4; ++z)
	{
		HomeLightLevel[z] = (Dt <= 0.f) ? (HomeLightOn[z] ? 1.f : 0.f) : FMath::FInterpConstantTo(HomeLightLevel[z], HomeLightOn[z] ? 1.f : 0.f, Dt, 7.f);
	}
	const FLinearColor GlowOn = FMath::Lerp(FLinearColor(2.f, 1.3f, 0.5f), FLinearColor(9.f, 5.8f, 2.2f), Night);
	for (int32 z = 0; z < ZoneGlowMID.Num() && z < 4; ++z)
	{
		if (ZoneGlowMID[z]) ZoneGlowMID[z]->SetVectorParameterValue(TEXT("Emissive"), FMath::Lerp(FLinearColor(0.01f, 0.01f, 0.01f), GlowOn, HomeLightLevel[z]));
	}
	for (int32 i = 0; i < HomeLights.Num(); ++i)
	{
		// The garage (index 3) has no windows facing the sun, so its light stays bright by day too
		const float Level = i < 4 ? HomeLightLevel[i] : 1.f;
		if (HomeLights[i])
		{
			HomeLights[i]->SetIntensity((i == 3 ? 2200.f : FMath::Lerp(700.f, 1700.f, Night)) * Level);
			HomeLights[i]->SetVisibility(Level > 0.01f);
		}
	}
	// Fill lights stand in for bounced light: daylight through the windows stays when a zone is switched off
	static const int32 FillZone[8] = { 0, 0, 1, 1, 2, 2, 2, 3 };
	for (int32 i = 0; i < FillLights.Num(); ++i)
	{
		const int32 Z = FillZone[FMath::Min(i, 7)];
		const float Level = HomeLightLevel[Z];
		const float Off = Z == 3 ? 60.f : FMath::Lerp(420.f, 25.f, Night);
		if (FillLights[i]) FillLights[i]->SetIntensity(FMath::Lerp(Off, Z == 3 ? 650.f : FMath::Lerp(450.f, 650.f, Night), Level));
	}
	if (PorchLight)
	{
		PorchLight->SetIntensity(900.f * Night);
		PorchLight->SetVisibility(Night > 0.02f);
	}
	if (DockLight && bHasDock)
	{
		DockLight->SetIntensity(1100.f * Night);
		DockLight->SetVisibility(Night > 0.02f);
	}
}

bool APlanetWorld::IsUnderwater(const FVector& WorldPos) const
{
	const FVector D = (WorldPos - GetActorLocation()).GetSafeNormal();
	return HeightAt(D) < 8.f;
}

void APlanetWorld::SpawnCar()
{
	UWorld* World = GetWorld();
	if (!World || !World->IsGameWorld() || !bHasHome || !CarBodyMesh || !CarWheelMesh || !ParkedCar || Car) return;
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Params.ObjectFlags |= RF_Transient;
	const FTransform Ground = ParkedCar->GetComponentTransform();
	Car = World->SpawnActor<APlanetCar>(APlanetCar::StaticClass(), Ground, Params);
	if (Car)
	{
		Car->Init(this, CarBodyMesh, CarWheelMesh, Ground);
		ParkedCar->SetVisibility(false, true);
	}
}
