// Everything in the villa you can use or pick up: doors, the fridge, the garage door, light switches,
// the TV and lamps, the kitchen tap, sofas / bed / loungers, three surfaces to write on (study
// whiteboard, the notebook on the desk, the kitchen chalkboard) and ~50 loose physics props.
// Spawned at play time only; the static villa is built in PlanetHome.cpp.

#include "PlanetWorld.h"
#include "PlanetInteract.h"
#include "PlanetHomeKit.h"
#include "PlanetMeshShapes.h"

#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"

using namespace PlanetHomeDetail;

namespace
{
	template <typename T>
	T* SpawnInteractable(UWorld* World, TArray<TObjectPtr<AActor>>& Out)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Params.ObjectFlags |= RF_Transient;
		T* A = World->SpawnActor<T>(T::StaticClass(), FTransform::Identity, Params);
		if (A) Out.Add(A);
		return A;
	}

	FQuat Yaw(float Deg) { return FQuat(FVector::UpVector, FMath::DegreesToRadians(Deg)); }
}

FTransform APlanetWorld::GetHouseXf() const
{
	return HomeMesh ? HomeMesh->GetComponentTransform() : FTransform::Identity;
}

FTransform APlanetWorld::GetGarageXf() const
{
	return GarageMesh ? GarageMesh->GetComponentTransform() : FTransform::Identity;
}

float APlanetWorld::GetIndoorSkyOcclusion(const FVector& WorldPos) const
{
	if (!bHasHome || !HomeMesh) return 1.f;
	if (InVilla(GetHouseXf().InverseTransformPosition(WorldPos))) return 0.2f;
	if (GarageMesh && InGarage(GetGarageXf().InverseTransformPosition(WorldPos))) return 0.3f;
	return 1.f;
}

FVector APlanetWorld::GetPropUp(const FVector& WorldPos) const
{
	if (bHasHome && HomeMesh)
	{
		const FTransform HX = GetHouseXf();
		const FVector L = HX.InverseTransformPosition(WorldPos);
		if (L.X > -GX - 30.f && L.X < DX1 + 30.f && L.Y > -GY - 30.f && L.Y < FMath::Max(GY, DY1) + 30.f && L.Z > -190.f && L.Z < RoofZ + 150.f)
		{
			return HX.GetUnitAxis(EAxis::Z);
		}
		if (GarageMesh)
		{
			const FTransform GXf = GetGarageXf();
			const FVector G = GXf.InverseTransformPosition(WorldPos);
			if (G.X > -GarDepth - 20.f && G.X < 40.f && FMath::Abs(G.Y) < GarHalfW + 20.f && G.Z > -30.f && G.Z < GarWallTop + 60.f)
			{
				return GXf.GetUnitAxis(EAxis::Z);
			}
		}
	}
	return (WorldPos - GetActorLocation()).GetSafeNormal();
}

float APlanetWorld::GetWaterDepthAt(const FVector& WorldPos) const
{
	// The home sea is at the base radius; a planet with shallow water has its surface just above its flat level
	const float Surface = HasWadingWater() ? Radius + GetFlatLevel() + 4.f : Radius;
	return Surface - (WorldPos - GetActorLocation()).Size();
}

void APlanetWorld::SpawnHomeInteractables()
{
	UWorld* World = GetWorld();
	if (!World || !World->IsGameWorld() || !bHasHome || !HomeMesh || HomeInteractables.Num() > 0) return;

	const FTransform House = GetHouseXf();
	const FTransform Garage = GetGarageXf();
	auto HX = [&](const FVector& L, float YawDeg = 0.f) { return FTransform(Yaw(YawDeg), L) * House; };
	auto GXf = [&](const FVector& L, float YawDeg = 0.f) { return FTransform(Yaw(YawDeg), L) * Garage; };
	auto HouseRot = [&](const FVector& X, const FVector& Z) { return FTransform(FRotationMatrix::MakeFromXZ(X, Z).ToQuat()) * House; };

	UMaterialInterface* VertexMat = LoadMat(TEXT("/Game/Materials/M_Terrain.M_Terrain"), TEXT("/Engine/EngineDebugMaterials/VertexColorMaterial.VertexColorMaterial"));
	auto Occluded = [&](float Occ)
	{
		UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(VertexMat, this);
		M->SetScalarParameterValue(TEXT("SkyOcclusion"), Occ);
		return M;
	};
	UMaterialInstanceDynamic* InMID = Occluded(0.2f);
	UMaterialInstanceDynamic* DoorMID = Occluded(0.55f);
	UMaterialInstanceDynamic* GarageInMID = Occluded(0.3f);
	UMaterialInstanceDynamic* GarageOutMID = Occluded(0.8f);

	int32 MeshCount = 0;
	auto MakeMesh = [&](TFunctionRef<void(FKit&, B&)> Fn)
	{
		FKit K;
		Fn(K, K.Body);
		return K.Body.Build(this, MakeUniqueObjectName(this, UStaticMesh::StaticClass(), *FString::Printf(TEXT("SM_Prop%d"), MeshCount++)), VertexMat, false);
	};

	FKit Pal;   // palette only
	const FLinearColor White = Pal.White, Walnut = Pal.Walnut, Oak = Pal.Oak, Steel = Pal.Steel, Black = Pal.Black, Frame = Pal.Frame;

	// ==================================================================================
	// Doors
	// ==================================================================================
	{
		const FLinearColor DoorCol = B::VC(92, 62, 42), Groove = B::VC(70, 46, 30);
		auto Leaf = [&](float Sign)
		{
			return MakeMesh([&](FKit& K, B& M)
			{
				const float Y0 = Sign > 0.f ? 0.f : -79.f, Y1 = Y0 + 79.f;
				K.Box(M, FVector(-3.f, Y0, 0.f), FVector(3.f, Y1, 246.f), DoorCol);
				for (const float z : { 60.f, 180.f }) K.Box(M, FVector(-3.3f, Y0 + 10.f, z), FVector(3.3f, Y1 - 10.f, z + 1.f), Groove);
				const float HY = Sign > 0.f ? Y1 - 10.f : Y0 + 6.f;
				for (const float x : { -1.f, 1.f })
				{
					K.Box(M, FVector(x * 3.f, HY, 110.f), FVector(x * 7.f, HY + 4.f, 150.f), Steel);
				}
			});
		};
		APlanetMover* A = SpawnInteractable<APlanetMover>(World, HomeInteractables);
		A->Init(this, HX(FVector(GX - WT - 4.f, DoorY0 + 1.f, FT + 1.f)), Leaf(1.f), DoorMID,
			FTransform::Identity, FTransform(Yaw(90.f)), FVector::ZeroVector, FVector::ZeroVector, TEXT("入户门"), true, 0.9f);
		APlanetMover* Bm = SpawnInteractable<APlanetMover>(World, HomeInteractables);
		Bm->Init(this, HX(FVector(GX - WT - 4.f, DoorY1 - 1.f, FT + 1.f)), Leaf(-1.f), DoorMID,
			FTransform::Identity, FTransform(Yaw(-90.f)), FVector::ZeroVector, FVector::ZeroVector, TEXT("入户门"), true, 0.9f);

		// Fridge door, hinged on its right-hand side
		UStaticMesh* FridgeDoor = MakeMesh([&](FKit& K, B& M)
		{
			K.Box(M, FVector(-76.f, 0.f, 0.f), FVector(0.f, 6.f, 204.f), Steel);
			K.Box(M, FVector(-76.f, 6.f, 150.f), FVector(0.f, 6.4f, 151.f), B::VC(150, 154, 158));
			K.Box(M, FVector(-70.f, 6.f, 110.f), FVector(-66.f, 9.f, 140.f), Frame);
			K.Box(M, FVector(-70.f, 6.f, 160.f), FVector(-66.f, 9.f, 185.f), Frame);
			for (const float z : { 50.f, 95.f, 135.f })   // door bins on the inside
			{
				K.Box(M, FVector(-70.f, -4.f, z), FVector(-6.f, 0.f, z + 8.f), B::VC(226, 232, 236));
			}
			K.Box(M, FVector(-60.f, -3.5f, 103.f), FVector(-52.f, -0.5f, 118.f), B::VC(240, 200, 60));   // butter
			K.Box(M, FVector(-40.f, -3.5f, 58.f), FVector(-33.f, -0.5f, 76.f), B::VC(200, 60, 50));     // ketchup
		});
		APlanetMover* Fridge = SpawnInteractable<APlanetMover>(World, HomeInteractables);
		Fridge->Init(this, HX(FVector(262.f, -IY + 70.f, FT + 1.f)), FridgeDoor, InMID,
			FTransform::Identity, FTransform(Yaw(-105.f)), FVector::ZeroVector, FVector::ZeroVector, TEXT("冰箱"), false, 0.6f);

		// Sectional garage door: swings up and back under the ceiling
		UStaticMesh* GDoor = MakeMesh([&](FKit& K, B& M)
		{
			K.Box(M, FVector(-2.f, -158.f, -238.f), FVector(2.f, 158.f, 0.f), B::VC(212, 214, 216));
			for (float z = -232.f; z < -4.f; z += 46.f) K.Box(M, FVector(2.f, -158.f, z), FVector(2.6f, 158.f, z + 1.2f), B::VC(160, 162, 166));
			K.Box(M, FVector(2.f, -20.f, -214.f), FVector(4.f, 20.f, -210.f), Frame);
		});
		const float Fl = 12.f, Top = GarWallTop;
		APlanetMover* GarageDoor = SpawnInteractable<APlanetMover>(World, HomeInteractables);
		GarageDoor->Init(this, Garage, GDoor, GarageOutMID,
			FTransform(FVector(-12.f, 0.f, Fl + 240.f)), FTransform(FQuat(FVector::YAxisVector, HALF_PI), FVector(-30.f, 0.f, Top - 27.f)),
			FVector::ZeroVector, FVector::ZeroVector, TEXT("车库门"), true, 2.4f);

		// ==================================================================================
		// Light switches (and the garage door button)
		// ==================================================================================
		// Rounded wall plates with a recessed rocker (X = out of the wall); the rocker rocks about its centre
		auto PlateMesh = [&](const FLinearColor& Col, float HalfW, float HalfH)
		{
			return MakeMesh([&](FKit& K, B& M)
			{
				PlanetShapes::SoftBox(M, FVector(0.45f, 0.f, 0.f), FVector(0.45f, 4.5f, 6.5f), 0.4f, Col);
				const FLinearColor Rim = B::VC(Col.R > 0.5f ? 214 : 70, Col.R > 0.5f ? 214 : 72, Col.R > 0.5f ? 210 : 76);
				K.Box(M, FVector(0.8f, -HalfW - 0.5f, HalfH), FVector(0.95f, HalfW + 0.5f, HalfH + 0.5f), Rim);     // recess frame
				K.Box(M, FVector(0.8f, -HalfW - 0.5f, -HalfH - 0.5f), FVector(0.95f, HalfW + 0.5f, -HalfH), Rim);
				K.Box(M, FVector(0.8f, -HalfW - 0.5f, -HalfH), FVector(0.95f, -HalfW, HalfH), Rim);
				K.Box(M, FVector(0.8f, HalfW, -HalfH), FVector(0.95f, HalfW + 0.5f, HalfH), Rim);
			});
		};
		UStaticMesh* Plate = PlateMesh(White, 2.7f, 3.9f);
		UStaticMesh* Rocker = MakeMesh([&](FKit& K, B& M)
		{
			PlanetShapes::SoftBox(M, FVector(0.f, 0.f, 0.f), FVector(0.55f, 2.6f, 3.8f), 0.45f, B::VC(236, 236, 232));
			K.Box(M, FVector(0.5f, -0.9f, 2.4f), FVector(0.62f, 0.9f, 2.8f), B::VC(240, 150, 60));   // the "on" side mark
		});
		UStaticMesh* GreyPlate = PlateMesh(B::VC(90, 92, 96), 2.6f, 2.6f);
		UStaticMesh* Button = MakeMesh([&](FKit& K, B& M)
		{
			const FQuat AlongX(FVector::YAxisVector, FMath::DegreesToRadians(90.f));
			PlanetShapes::Lathe(M, FVector(-0.5f, 0.f, 0.f), { {2.2f, 0.f}, {2.2f, 0.9f}, {1.9f, 1.3f}, {0.f, 1.4f} }, 20, B::VC(60, 190, 90), true, true, AlongX);
			K.Box(M, FVector(-0.3f, -2.f, -4.6f), FVector(0.1f, 2.f, -3.4f), B::VC(240, 200, 60));   // label: up / down
			K.Box(M, FVector(0.1f, -1.4f, -4.2f), FVector(0.2f, 1.4f, -3.8f), B::VC(40, 40, 44));
		});
		auto Switch = [&](const FTransform& Xf, UStaticMesh* P, UStaticMesh* R, UMaterialInterface* Mat, TArray<int32> Zones, APlanetMover* Door, const TCHAR* Name)
		{
			APlanetSwitch* S = SpawnInteractable<APlanetSwitch>(World, HomeInteractables);
			S->Init(this, Xf, P, R, Mat, Zones, Door, Name);
		};
		Switch(HX(FVector(IX - 0.2f, -168.f, FT + 120.f), 180.f), Plate, Rocker, InMID, { 0 }, nullptr, TEXT("厨房和门厅的灯"));
		Switch(HX(FVector(IX - 0.2f, -150.f, FT + 120.f), 180.f), Plate, Rocker, InMID, { 1 }, nullptr, TEXT("客厅和餐厅的灯"));
		Switch(HX(FVector(-IX + 0.2f, -600.f, FT + 120.f), 0.f), Plate, Rocker, InMID, { 2 }, nullptr, TEXT("楼上的灯"));
		Switch(HX(FVector(-IX + 0.2f, -50.f, F2 + 120.f), 0.f), Plate, Rocker, InMID, { 2 }, nullptr, TEXT("楼上的灯"));
		Switch(GXf(FVector(-WT - 0.2f, -170.f, Fl + 120.f), 180.f), Plate, Rocker, GarageInMID, { 3 }, nullptr, TEXT("车库的灯"));
		Switch(GXf(FVector(-WT - 0.2f, -185.f, Fl + 120.f), 180.f), GreyPlate, Button, GarageInMID, {}, GarageDoor, TEXT("车库门按钮"));
	}

	// ==================================================================================
	// TV, lamps, tap
	// ==================================================================================
	APlanetAppliance* TV = SpawnInteractable<APlanetAppliance>(World, HomeInteractables);
	TV->Init(this, EPlanetApplianceKind::TV, HX(FVector(-IX + 6.2f, 595.f, FT + 162.5f)), FVector2D(184.f, 99.f), TEXT("电视"),
		FVector(1.f, 0.f, 0.f), FVector(3.f, 95.f, 52.f), false);
	{
		auto Lamp = [&](const FVector& L, float Diameter, float Lumens, const TCHAR* Name, const FVector& FocusC, const FVector& FocusH, bool bOn)
		{
			APlanetAppliance* A = SpawnInteractable<APlanetAppliance>(World, HomeInteractables);
			A->Init(this, EPlanetApplianceKind::Lamp, HX(L), FVector2D(Diameter, Lumens), Name, FocusC, FocusH, bOn);
		};
		Lamp(FVector(170.f, 430.f, FT + 158.f), 13.f, 900.f, TEXT("落地灯"), FVector(0.f, 0.f, 4.f), FVector(22.f, 22.f, 18.f), true);
		const float BY1 = UY1 - WT;
		Lamp(FVector(-335.f, BY1 - 20.f, F2 + 69.f), 13.f, 380.f, TEXT("床头灯"), FVector(0.f, 0.f, -6.f), FVector(12.f, 12.f, 16.f), true);
		Lamp(FVector(-83.f, BY1 - 20.f, F2 + 69.f), 13.f, 380.f, TEXT("床头灯"), FVector(0.f, 0.f, -6.f), FVector(12.f, 12.f, 16.f), true);
		Lamp(FVector(100.f, -IY + 50.f, F2 + 106.f), 6.f, 500.f, TEXT("台灯"), FVector(0.f, -10.f, -6.f), FVector(12.f, 22.f, 18.f), true);

		APlanetAppliance* Tap = SpawnInteractable<APlanetAppliance>(World, HomeInteractables);
		Tap->Init(this, EPlanetApplianceKind::Faucet, HX(FVector(-75.f, -IY + 30.f, FT + 119.f)), FVector2D(49.f, 0.f), TEXT("水龙头"),
			FVector(0.f, -12.f, 0.f), FVector(10.f, 16.f, 12.f), false);   // the water falls into the sink bowl (FT + 70)
	}

	// ==================================================================================
	// Seats, beds and loungers (fixed furniture)
	// ==================================================================================
	{
		auto Seat = [&](const FVector& Hip, float YawDeg, EPlanetSeatPose Pose, const FVector& Exit, const TCHAR* Name, const FVector& FocusC, const FVector& FocusH)
		{
			APlanetSeat* S = SpawnInteractable<APlanetSeat>(World, HomeInteractables);
			S->Init(this, HX(Hip, YawDeg), Pose, House.TransformPosition(Exit), Name, FocusC, FocusH);
			return S;
		};
		const FVector SofaFocus(0.f, 0.f, -6.f), SofaHalf(48.f, 39.f, 14.f);
		Seat(FVector(98.f, 505.f, FT + 52.f), 180.f, EPlanetSeatPose::Sit, FVector(10.f, 505.f, FT), TEXT("沙发"), SofaFocus, SofaHalf);
		Seat(FVector(98.f, 585.f, FT + 52.f), 180.f, EPlanetSeatPose::Sit, FVector(10.f, 585.f, FT), TEXT("沙发"), SofaFocus, SofaHalf);
		Seat(FVector(98.f, 665.f, FT + 52.f), 180.f, EPlanetSeatPose::Sit, FVector(10.f, 640.f, FT), TEXT("沙发"), SofaFocus, SofaHalf);
		Seat(FVector(-70.f, 685.f, FT + 52.f), -90.f, EPlanetSeatPose::Sit, FVector(-175.f, 620.f, FT), TEXT("沙发"), FVector(0.f, 0.f, -6.f), FVector(37.f, 60.f, 14.f));
		Seat(FVector(-210.f, 117.f, F2 + 64.f), 90.f, EPlanetSeatPose::Lie, FVector(-60.f, 110.f, F2), TEXT("床"), FVector(13.f, 0.f, -12.f), FVector(85.f, 100.f, 14.f));
		APlanetSeat* Office = Seat(FVector(0.f, -626.f, F2 + 60.f), -90.f, EPlanetSeatPose::Sit, FVector(0.f, -540.f, F2), TEXT("办公椅"), FVector(-4.f, 0.f, -8.f), FVector(26.f, 26.f, 14.f));
		Seat(FVector(262.f, -525.f, F2 + 48.f), 180.f, EPlanetSeatPose::Sit, FVector(185.f, -525.f, F2), TEXT("阅读椅"), FVector(0.f, 0.f, -8.f), FVector(36.f, 36.f, 12.f));
		const FVector LoungerFocus(20.f, 0.f, -12.f), LoungerHalf(95.f, 36.f, 14.f);
		for (const float x : { -240.f, -140.f })
		{
			Seat(FVector(x, 535.f, F2 + 52.f), -90.f, EPlanetSeatPose::Recline, FVector(x < -200.f ? x - 70.f : x + 70.f, 520.f, F2 + 3.f), TEXT("躺椅"), LoungerFocus, LoungerHalf);
		}
		for (const float x : { 570.f, 690.f, 810.f })
		{
			Seat(FVector(x, 815.f, FT + 52.f), -90.f, EPlanetSeatPose::Recline, FVector(x, 655.f, FT), TEXT("沙滩躺椅"), LoungerFocus, LoungerHalf);
		}
		for (const float x : { 595.f, 735.f })
		{
			Seat(FVector(x, 505.f, FT + 52.f), -90.f, EPlanetSeatPose::Recline, FVector(x, 350.f, FT), TEXT("沙滩躺椅"), LoungerFocus, LoungerHalf);
		}

		// ==================================================================================
		// Boards to write on
		// ==================================================================================
		const FVector Up = House.GetUnitAxis(EAxis::Z);
		auto CameraFor = [&](const FTransform& Surface, float Dist, float LiftDeg)
		{
			// Looking at the middle of the surface, from Dist along its normal, raised by LiftDeg towards the surface's "up"
			const FVector C = Surface.GetLocation(), N = Surface.GetUnitAxis(EAxis::X), V = Surface.GetUnitAxis(EAxis::Z);
			const float A = FMath::DegreesToRadians(LiftDeg);
			const FVector P = C + (N * FMath::Cos(A) - V * FMath::Sin(A)) * Dist;
			return FTransform(FRotationMatrix::MakeFromXZ(C - P, V).ToQuat(), P);
		};

		// Study whiteboard on an easel, facing the study
		{
			APlanetBoard::FSpec S;
			S.Name = TEXT("白板");
			S.SaveKey = TEXT("Whiteboard");
			S.Size = FVector2D(150.f, 95.f);
			S.PixelsPerCm = 8;
			S.Paper = FLinearColor(0.92f, 0.93f, 0.94f);
			S.Inks = { FLinearColor(0.02f, 0.02f, 0.03f), FLinearColor(0.75f, 0.04f, 0.04f), FLinearColor(0.02f, 0.12f, 0.7f), FLinearColor(0.02f, 0.45f, 0.12f) };
			S.InkNames = { TEXT("黑"), TEXT("红"), TEXT("蓝"), TEXT("绿") };
			S.PenWidth = 6.f;
			const FTransform Surface = HouseRot(FVector(0.f, -1.f, 0.f), FVector::UpVector);
			const FTransform SurfaceXf(Surface.GetRotation(), House.TransformPosition(FVector(130.f, -332.f, F2 + 140.f)));
			UStaticMesh* Easel = MakeMesh([&](FKit& K, B& M)
			{
				const float HW = 75.f, HH = 47.5f;
				K.Box(M, FVector(-2.f, -HW - 3.f, -HH - 3.f), FVector(-0.2f, HW + 3.f, HH + 3.f), B::VC(210, 212, 214));   // backing
				K.Box(M, FVector(-2.f, -HW - 3.f, HH), FVector(1.f, HW + 3.f, HH + 3.f), Steel);                          // frame
				K.Box(M, FVector(-2.f, -HW - 3.f, -HH - 3.f), FVector(1.f, HW + 3.f, -HH), Steel);
				K.Box(M, FVector(-2.f, -HW - 3.f, -HH), FVector(1.f, -HW, HH), Steel);
				K.Box(M, FVector(-2.f, HW, -HH), FVector(1.f, HW + 3.f, HH), Steel);
				K.Box(M, FVector(-2.f, -HW, -HH - 3.f), FVector(7.f, HW, -HH - 1.5f), Steel);                           // marker tray
				const FLinearColor Caps[4] = { B::VC(20, 20, 22), B::VC(200, 30, 30), B::VC(30, 60, 200), B::VC(30, 140, 60) };
				for (int32 i = 0; i < 4; ++i)
				{
					K.Box(M, FVector(1.f, -30.f + i * 16.f, -HH - 1.5f), FVector(3.6f, -18.f + i * 16.f, -HH + 1.f), White);
					K.Box(M, FVector(1.f, -18.f + i * 16.f, -HH - 1.5f), FVector(3.6f, -15.f + i * 16.f, -HH + 1.f), Caps[i]);
				}
				K.Box(M, FVector(1.f, 40.f, -HH - 1.5f), FVector(5.f, 52.f, -HH + 2.f), B::VC(60, 60, 64));             // eraser
				const float Floor = -140.f;
				for (const float y : { -HW + 8.f, HW - 8.f })
				{
					K.OBox(M, FVector(-6.f, y, (Floor - HH) * 0.5f + 20.f), FVector(1.5f, 1.5f, (HH - Floor) * 0.5f + 18.f), FQuat(FVector::YAxisVector, FMath::DegreesToRadians(-4.f)), Frame);
				}
				K.OBox(M, FVector(-38.f, 0.f, (Floor + HH) * 0.5f - 20.f), FVector(1.5f, 1.5f, (HH - Floor) * 0.5f), FQuat(FVector::YAxisVector, FMath::DegreesToRadians(20.f)), Frame);
			});
			APlanetBoard* WB = SpawnInteractable<APlanetBoard>(World, HomeInteractables);
			WB->Init(this, S, SurfaceXf, CameraFor(SurfaceXf, 195.f, -6.f), Easel, VertexMat, FVector(-14.f, 0.f, -45.f), FVector(13.f, 78.f, 95.f));
		}
		// Notebook lying open on the desk, written in from the office chair
		{
			APlanetBoard::FSpec S;
			S.Name = TEXT("笔记本");
			S.SaveKey = TEXT("Notebook");
			S.Size = FVector2D(36.f, 24.f);
			S.PixelsPerCm = 28;
			S.Paper = FLinearColor(0.9f, 0.87f, 0.78f);
			S.Inks = { FLinearColor(0.015f, 0.015f, 0.02f), FLinearColor(0.02f, 0.06f, 0.45f), FLinearColor(0.6f, 0.03f, 0.03f), FLinearColor(0.25f, 0.25f, 0.26f) };
			S.InkNames = { TEXT("黑笔"), TEXT("蓝笔"), TEXT("红笔"), TEXT("铅笔") };
			S.PenWidth = 2.6f;
			S.bRuled = true;
			const FTransform Rot = HouseRot(FVector::UpVector, FVector(0.f, -1.f, 0.f));
			const FTransform SurfaceXf(Rot.GetRotation(), House.TransformPosition(FVector(8.f, -681.f, F2 + 76.9f)));
			UStaticMesh* Cover = MakeMesh([&](FKit& K, B& M)
			{
				// Surface frame: X up out of the page, -Y = the writer's right, Z = away from the writer
				K.Box(M, FVector(-0.9f, -18.6f, -12.5f), FVector(-0.05f, 18.6f, 12.5f), B::VC(40, 66, 110));
				K.Box(M, FVector(-0.6f, -18.2f, -12.2f), FVector(-0.06f, 18.2f, 12.2f), B::VC(236, 230, 214));
				// A pen lying to the right
				K.OBox(M, FVector(-0.1f, -22.f, -1.f), FVector(0.5f, 0.5f, 7.f), FQuat::Identity, B::VC(30, 40, 80));
				K.OBox(M, FVector(-0.1f, -22.f, 6.5f), FVector(0.55f, 0.55f, 1.2f), FQuat::Identity, Steel);
			});
			APlanetBoard* NB = SpawnInteractable<APlanetBoard>(World, HomeInteractables);
			// Camera at the writer's eyes, leaning over the desk
			const FVector Eye = House.TransformPosition(FVector(6.f, -640.f, F2 + 128.f));
			const FTransform Cam(FRotationMatrix::MakeFromXZ(SurfaceXf.GetLocation() - Eye, Up).ToQuat(), Eye);
			NB->Init(this, S, SurfaceXf, Cam, Cover, VertexMat, FVector::ZeroVector, FVector::ZeroVector);
			NB->DeskSeat = Office;
			NB->bShowWriter = true;
		}
		// Kitchen chalkboard on the wall between the window and the front door
		{
			APlanetBoard::FSpec S;
			S.Name = TEXT("小黑板");
			S.SaveKey = TEXT("Chalkboard");
			S.Size = FVector2D(80.f, 60.f);
			S.PixelsPerCm = 10;
			S.Paper = FLinearColor(0.025f, 0.06f, 0.045f);
			S.Inks = { FLinearColor(0.9f, 0.9f, 0.88f), FLinearColor(0.95f, 0.8f, 0.2f), FLinearColor(0.95f, 0.45f, 0.55f), FLinearColor(0.4f, 0.7f, 0.95f) };
			S.InkNames = { TEXT("白粉笔"), TEXT("黄粉笔"), TEXT("粉色粉笔"), TEXT("蓝粉笔") };
			S.PenWidth = 6.f;
			S.bChalk = true;
			const FTransform Rot = HouseRot(FVector(-1.f, 0.f, 0.f), FVector::UpVector);
			const FTransform SurfaceXf(Rot.GetRotation(), House.TransformPosition(FVector(IX - 2.2f, -400.f, FT + 148.f)));
			UStaticMesh* ChalkFrame = MakeMesh([&](FKit& K, B& M)
			{
				const float HW = 40.f, HH = 30.f;
				K.Box(M, FVector(-2.f, -HW - 4.f, HH), FVector(1.5f, HW + 4.f, HH + 4.f), Oak);
				K.Box(M, FVector(-2.f, -HW - 4.f, -HH - 4.f), FVector(1.5f, HW + 4.f, -HH), Oak);
				K.Box(M, FVector(-2.f, -HW - 4.f, -HH), FVector(1.5f, -HW, HH), Oak);
				K.Box(M, FVector(-2.f, HW, -HH), FVector(1.5f, HW + 4.f, HH), Oak);
				K.Box(M, FVector(-2.f, -HW, -HH - 4.f), FVector(6.f, HW, -HH - 2.5f), Oak);   // chalk ledge
				const FLinearColor Chalk[4] = { B::VC(240, 240, 236), B::VC(246, 222, 100), B::VC(246, 160, 180), B::VC(140, 190, 246) };
				for (int32 i = 0; i < 4; ++i) K.Box(M, FVector(2.f, -20.f + i * 9.f, -HH - 2.5f), FVector(3.4f, -14.f + i * 9.f, -HH - 1.1f), Chalk[i]);
				K.Box(M, FVector(1.5f, 18.f, -HH - 2.5f), FVector(5.f, 30.f, -HH + 0.5f), B::VC(120, 90, 60));
			});
			APlanetBoard* CB = SpawnInteractable<APlanetBoard>(World, HomeInteractables);
			CB->Init(this, S, SurfaceXf, CameraFor(SurfaceXf, 125.f, -4.f), ChalkFrame, VertexMat, FVector::ZeroVector, FVector::ZeroVector);
		}

		// ----------------------------------------------------------------------------------
		// Big typed boards: you type on them with the keyboard (E, then just type; Esc when done)
		// ----------------------------------------------------------------------------------
		// Camera far enough back to see the whole board, aimed a little low so the board sits in the
		// upper part of the screen, above the text box (FOV 50 horizontal, about 16:9)
		auto TypedCamera = [&](const FTransform& Surface, const FVector2D& Size)
		{
			const float Tan = FMath::Tan(FMath::DegreesToRadians(25.f)), Aspect = 16.f / 9.f;
			const float D = FMath::Max(Size.X * 1.15f / (2.f * Tan), Size.Y / 0.55f * 0.5f * Aspect / Tan);
			const float VisH = 2.f * D * Tan / Aspect;
			const FVector C = Surface.GetLocation(), N = Surface.GetUnitAxis(EAxis::X), V = Surface.GetUnitAxis(EAxis::Z);
			const FVector Eye = C + N * D;
			const FVector Aim = C - V * (VisH * 0.13f);
			return FTransform(FRotationMatrix::MakeFromXZ(Aim - Eye, V).ToQuat(), Eye);
		};
		struct FTypedLook { FLinearColor Paper, Ink, Heading, Frame; bool bChalk = false; };
		auto TypedSpec = [](const TCHAR* Name, const TCHAR* Key, const TCHAR* Heading, const FVector2D& Size, const FTypedLook& L, const TCHAR* Default)
		{
			APlanetBoard::FSpec S;
			S.Name = Name;
			S.SaveKey = Key;
			S.Size = Size;
			S.PixelsPerCm = FMath::Clamp(int32(2000.f / FMath::Max(Size.X, Size.Y)), 4, 10);
			S.Paper = L.Paper;
			S.Inks = { L.Ink };
			S.InkNames = { TEXT("字") };
			S.bTyped = true;
			S.bChalk = L.bChalk;
			S.TextCm = FMath::Clamp(Size.Y * 0.075f, 4.f, 10.f);
			S.Heading = Heading;
			S.HeadingColor = L.Heading;
			S.DefaultText = Default;
			return S;
		};
		// Frame (and posts, PostDrop cm down to the ground, when it stands on its own) in the surface frame:
		// X out of the face, Y along it, Z up
		auto TypedFrame = [&](const FVector2D& Size, const FLinearColor& Col, float PostDrop, bool bRoof)
		{
			return MakeMesh([&, Size, Col, PostDrop, bRoof](FKit& K, B& M)
			{
				const float HW = Size.X * 0.5f, HH = Size.Y * 0.5f, R = 5.f;
				K.Box(M, FVector(-3.f, -HW - R, -HH - R), FVector(-0.3f, HW + R, HH + R), B::VC(70, 62, 54));   // backing
				K.Box(M, FVector(-3.f, -HW - R, HH), FVector(1.2f, HW + R, HH + R), Col);
				K.Box(M, FVector(-3.f, -HW - R, -HH - R), FVector(1.2f, HW + R, -HH), Col);
				K.Box(M, FVector(-3.f, -HW - R, -HH), FVector(1.2f, -HW, HH), Col);
				K.Box(M, FVector(-3.f, HW, -HH), FVector(1.2f, HW + R, HH), Col);
				K.Box(M, FVector(-3.f, -HW, -HH - R), FVector(6.f, HW, -HH - R + 2.f), Col);   // ledge
				if (PostDrop > 0.f)
				{
					for (const float y : { -HW + 12.f, HW - 12.f })
					{
						K.Box(M, FVector(-9.f, y - 4.f, -PostDrop), FVector(-3.f, y + 4.f, HH + R + 6.f), Col);
						K.Box(M, FVector(-12.f, y - 7.f, -PostDrop), FVector(0.f, y + 7.f, -PostDrop + 4.f), B::VC(90, 90, 92));   // foot
					}
				}
				if (bRoof)
				{
					K.Box(M, FVector(-14.f, -HW - 14.f, HH + R + 6.f), FVector(12.f, HW + 14.f, HH + R + 10.f), Col);
				}
			});
		};
		auto PlaceTyped = [&](const APlanetBoard::FSpec& S, const FTransform& SurfaceXf, UStaticMesh* FrameMesh, float PostDrop)
		{
			const float HW = S.Size.X * 0.5f, HH = S.Size.Y * 0.5f;
			APlanetBoard* TB = SpawnInteractable<APlanetBoard>(World, HomeInteractables);
			const FVector BlockC(-5.f, 0.f, PostDrop > 0.f ? (HH - PostDrop) * 0.5f : 0.f);
			const FVector BlockH(6.f, HW + 8.f, PostDrop > 0.f ? (HH + PostDrop) * 0.5f + 8.f : HH + 6.f);
			TB->Init(this, S, SurfaceXf, TypedCamera(SurfaceXf, S.Size), FrameMesh, VertexMat, BlockC, BlockH);
		};
		// A board standing on the ground at house-local (X, Y), facing house-local direction Face
		auto OnGround = [&](float X, float Y, const FVector& Face, float CentreHeight)
		{
			const FVector Ctr = GetActorLocation();
			const FVector Dir = (House.TransformPosition(FVector(X, Y, 0.f)) - Ctr).GetSafeNormal();
			const FVector Ground = Ctr + Dir * (Radius + HeightAt(Dir));
			const FVector N = FVector::VectorPlaneProject(House.TransformVectorNoScale(Face), Dir).GetSafeNormal();
			return FTransform(FRotationMatrix::MakeFromXZ(N, Dir).ToQuat(), Ground + Dir * CentreHeight);
		};

		// Yard notice board, beside the path out of the front door, turned towards the door
		{
			const FVector2D Size(240.f, 140.f);
			const float Ctr = 150.f;
			const APlanetBoard::FSpec S = TypedSpec(TEXT("院子公告栏"), TEXT("YardNotice"), TEXT("院子公告栏"), Size,
				{ FLinearColor(0.93f, 0.9f, 0.8f), FLinearColor(0.07f, 0.06f, 0.05f), FLinearColor(0.16f, 0.3f, 0.18f), FLinearColor() },
				TEXT("欢迎来到小星球！\n按 E 走到板前就可以打字，Esc 写完离开，内容会自动保存。\n这块板子适合写今天的计划、想对访客说的话，或者随便记点什么。"));
			PlaceTyped(S, OnGround(1250.f, -560.f, FVector(-0.8f, 0.6f, 0.f), Ctr), TypedFrame(Size, B::VC(96, 70, 46), Ctr, true), Ctr);
		}
		// Garage message board on the side wall: above the car charger, below the rolled-up door, clear of the window
		{
			const FVector2D Size(200.f, 72.f);
			const APlanetBoard::FSpec S = TypedSpec(TEXT("车库留言板"), TEXT("GarageBoard"), TEXT("车库留言板"), Size,
				{ FLinearColor(0.92f, 0.93f, 0.94f), FLinearColor(0.03f, 0.05f, 0.12f), FLinearColor(0.2f, 0.27f, 0.36f), FLinearColor() },
				TEXT("保养记录、要买的零件、下次出门要带的东西……都可以写在这里。"));
			const FTransform Rot = FTransform(FRotationMatrix::MakeFromXZ(FVector(0.f, 1.f, 0.f), FVector::UpVector).ToQuat()) * Garage;
			const FTransform SurfaceXf(Rot.GetRotation(), Garage.TransformPosition(FVector(-150.f, -GarHalfW + WT + 3.2f, 12.f + 204.f)));
			PlaceTyped(S, SurfaceXf, TypedFrame(Size, B::VC(150, 152, 156), 0.f, false), 0.f);
		}
		// Beach terrace sign at the sea end of the deck, facing back across it
		{
			const FVector2D Size(180.f, 110.f);
			const float Ctr = 140.f;
			const APlanetBoard::FSpec S = TypedSpec(TEXT("海边告示牌"), TEXT("BeachSign"), TEXT("海边告示牌"), Size,
				{ FLinearColor(0.96f, 0.95f, 0.9f), FLinearColor(0.03f, 0.12f, 0.3f), FLinearColor(0.04f, 0.38f, 0.48f), FLinearColor() },
				TEXT("今日海况：风平浪静。\n在水里按住空格，喷气背包会带你飞出水面。"));
			const FTransform Rot = HouseRot(FVector(-1.f, 0.f, 0.f), FVector::UpVector);
			const FTransform SurfaceXf(Rot.GetRotation(), House.TransformPosition(FVector(1062.f, 480.f, FT + Ctr)));
			PlaceTyped(S, SurfaceXf, TypedFrame(Size, B::VC(222, 222, 218), Ctr, true), Ctr);
		}
		// Upstairs terrace: a chalk board at the far end, facing the terrace door
		{
			const FVector2D Size(200.f, 120.f);
			const float Ctr = 145.f;
			FTypedLook L{ FLinearColor(0.03f, 0.07f, 0.05f), FLinearColor(0.92f, 0.92f, 0.88f), FLinearColor(0.36f, 0.24f, 0.14f), FLinearColor() };
			L.bChalk = true;
			const APlanetBoard::FSpec S = TypedSpec(TEXT("露台留言板"), TEXT("TerraceBoard"), TEXT("露台留言板"), Size, L,
				TEXT("晚上在这里看星星。\n（按 E 改这段话）"));
			const FTransform Rot = HouseRot(FVector(0.f, -1.f, 0.f), FVector::UpVector);
			const FTransform SurfaceXf(Rot.GetRotation(), House.TransformPosition(FVector(150.f, GY - 38.f, F2 + 3.f + Ctr)));
			PlaceTyped(S, SurfaceXf, TypedFrame(Size, B::VC(120, 84, 52), Ctr, false), Ctr);
		}
		// Memo screens: three big displays hovering over the lawn across the path from the yard notice board, turned
		// towards the path near the spawn point. Their lower edge is about 2.2 m up, over your head; they can be used from
		// a few metres away on the ground (GetExtraReach) or hovering with the jetpack; no posts, they just float.
		{
			const FVector2D Size(420.f, 240.f);
			const float Ctr = 340.f;
			const FTypedLook L{ FLinearColor(0.015f, 0.03f, 0.06f), FLinearColor(0.82f, 0.94f, 1.f), FLinearColor(0.08f, 0.36f, 0.62f), FLinearColor() };
			struct FScreen { const TCHAR* Name; const TCHAR* Key; FVector2D At; const TCHAR* Text; };
			const FScreen Screens[] = {
				{ TEXT("备忘屏 1"), TEXT("MemoScreen1"), FVector2D(1250.f, 680.f), TEXT("备忘录\n点一下屏幕就能打字，点别处就保存退出。") },
				{ TEXT("备忘屏 2"), TEXT("MemoScreen2"), FVector2D(1780.f, 820.f), TEXT("待办\n- \n- \n- ") },
				{ TEXT("备忘屏 3"), TEXT("MemoScreen3"), FVector2D(2300.f, 680.f), TEXT("想法\n随手记下来。") },
			};
			// a slim dark bezel and a dark back, like a big monitor
			UStaticMesh* Bezel = MakeMesh([&, Size](FKit& K, B& M)
			{
				const float HW = Size.X * 0.5f, HH = Size.Y * 0.5f, R = 6.f;
				const FLinearColor Dark = B::VC(30, 34, 42), Edge = B::VC(52, 60, 74);
				K.Box(M, FVector(-6.f, -HW - R, -HH - R), FVector(-0.3f, HW + R, HH + R), Dark);   // back
				K.Box(M, FVector(-6.f, -HW - R, HH), FVector(1.2f, HW + R, HH + R), Edge);
				K.Box(M, FVector(-6.f, -HW - R, -HH - R), FVector(1.2f, HW + R, -HH), Edge);
				K.Box(M, FVector(-6.f, -HW - R, -HH), FVector(1.2f, -HW, HH), Edge);
				K.Box(M, FVector(-6.f, HW, -HH), FVector(1.2f, HW + R, HH), Edge);
			});
			for (const FScreen& Sc : Screens)
			{
				APlanetBoard::FSpec S = TypedSpec(Sc.Name, Sc.Key, Sc.Name, Size, L, Sc.Text);
				S.bScreen = true;
				S.TextCm = 15.f;   // read from the ground a few metres away
				const FVector Face(1780.f - Sc.At.X, -Sc.At.Y, 0.f);
				PlaceTyped(S, OnGround(Sc.At.X, Sc.At.Y, Face.GetSafeNormal(), Ctr), Bezel, 0.f);
			}
		}
	}

	// ==================================================================================
	// Loose props
	// ==================================================================================
	// What each loose thing is made of, what it is, and whether it breaks when dropped hard
	struct FPropInfo { const TCHAR* Name; const TCHAR* Material; const TCHAR* Desc; float BreakSpeed; FLinearColor Shard; };
	static const FPropInfo Infos[] = {
		{ TEXT("餐椅"),   TEXT("胡桃木、布艺坐垫"), TEXT("实木餐椅，靠背三根竖档，坐垫可拆洗。"), 0.f, FLinearColor::White },
		{ TEXT("露台椅"), TEXT("胡桃木、布艺坐垫"), TEXT("和餐椅同款，放在二楼露台。"), 0.f, FLinearColor::White },
		{ TEXT("吧凳"),   TEXT("镀铬钢、皮革"), TEXT("气压升降吧凳，铸铁底盘很沉。"), 0.f, FLinearColor::White },
		{ TEXT("苹果"),   TEXT("水果"), TEXT("红富士苹果，脆甜。按 E 吃掉。"), 0.f, FLinearColor::White },
		{ TEXT("橙子"),   TEXT("水果"), TEXT("赣南脐橙。按 E 吃掉。"), 0.f, FLinearColor::White },
		{ TEXT("汽水"),   TEXT("铝罐 330 ml"), TEXT("冰镇可乐，满罐。"), 0.f, FLinearColor::White },
		{ TEXT("牛奶"),   TEXT("屋顶型纸盒 1 L"), TEXT("全脂鲜牛奶，还剩大半盒。"), 0.f, FLinearColor::White },
		{ TEXT("橙汁"),   TEXT("PET 塑料瓶 1 L"), TEXT("100% 鲜榨橙汁。"), 0.f, FLinearColor::White },
		{ TEXT("咖啡"),   TEXT("陶瓷马克杯"), TEXT("一杯美式咖啡。陶瓷杯，摔重了会碎。"), 520.f, FLinearColor(0.9f, 0.9f, 0.88f) },
		{ TEXT("热茶"),   TEXT("陶瓷马克杯"), TEXT("一杯绿茶。陶瓷杯，摔重了会碎。"), 520.f, FLinearColor(0.25f, 0.5f, 0.75f) },
		{ TEXT("砧板"),   TEXT("竹"), TEXT("竹制砧板，带导流槽和挂孔。"), 0.f, FLinearColor::White },
		{ TEXT("汤锅"),   TEXT("不锈钢、钢化玻璃锅盖"), TEXT("24 cm 双耳汤锅，三层复合底，里面炖着半锅汤。"), 0.f, FLinearColor::White },
		{ TEXT("盘子"),   TEXT("骨瓷"), TEXT("27 cm 骨瓷餐盘，蓝色描边。摔重了会碎。"), 450.f, FLinearColor(0.95f, 0.95f, 0.93f) },
		{ TEXT("花瓶"),   TEXT("釉面陶瓷、鲜花、水"), TEXT("插着几支鲜花，里面有水。摔重了会碎。"), 380.f, FLinearColor(0.3f, 0.5f, 0.65f) },
		{ TEXT("遥控器"), TEXT("ABS 塑料、电池"), TEXT("电视遥控器。按 E 换台。"), 0.f, FLinearColor::White },
		{ TEXT("靠垫"),   TEXT("棉麻、羽绒填充"), TEXT("沙发靠垫，软软的。"), 0.f, FLinearColor::White },
		{ TEXT("沙滩球"), TEXT("PVC 充气"), TEXT("充满气的沙滩球，很轻，能浮在水上。"), 0.f, FLinearColor::White },
		{ TEXT("足球"),   TEXT("PU 皮革"), TEXT("5 号标准足球。"), 0.f, FLinearColor::White },
		{ TEXT("篮球"),   TEXT("合成皮革"), TEXT("7 号标准篮球，弹性很好。"), 0.f, FLinearColor::White },
		{ TEXT("洒水壶"), TEXT("塑料、水"), TEXT("6 L 洒水壶，装了半壶水。"), 0.f, FLinearColor::White },
		{ TEXT("木箱"),   TEXT("松木"), TEXT("装着杂物的木箱，很沉，要双手抱。"), 0.f, FLinearColor::White },
		{ TEXT("纸箱"),   TEXT("瓦楞纸"), TEXT("封好的快递纸箱，里面有些书。"), 0.f, FLinearColor::White },
		{ TEXT("工具箱"), TEXT("钢、工具"), TEXT("装满扳手、螺丝刀和钳子的铁皮工具箱。"), 0.f, FLinearColor::White },
		{ TEXT("水桶"),   TEXT("塑料"), TEXT("空的塑料水桶，提手是钢丝。"), 0.f, FLinearColor::White },
		{ TEXT("路锥"),   TEXT("PVC、橡胶底座"), TEXT("反光路锥，橡胶底座比较重。"), 0.f, FLinearColor::White },
	};
	auto Prop = [&](UStaticMesh* Mesh, const TCHAR* Name, const FTransform& Xf, TFunctionRef<void(APlanetProp::FSpec&)> Setup)
	{
		APlanetProp::FSpec S;
		S.Mesh = Mesh;
		S.Material = VertexMat;
		S.Name = Name;
		for (const FPropInfo& I : Infos)
		{
			if (FCString::Strcmp(I.Name, Name) == 0)
			{
				S.MaterialName = I.Material;
				S.Desc = I.Desc;
				S.BreakSpeed = I.BreakSpeed;
				S.ShardColor = I.Shard;
			}
		}
		// What kind of thing it is, for the API's category filter (books set their own)
		static const TPair<const TCHAR*, const TCHAR*> Kinds[] = {
			{ TEXT("餐椅"), TEXT("家具") }, { TEXT("露台椅"), TEXT("家具") }, { TEXT("吧凳"), TEXT("家具") },
			{ TEXT("苹果"), TEXT("食物") }, { TEXT("橙子"), TEXT("食物") },
			{ TEXT("汽水"), TEXT("饮品") }, { TEXT("牛奶"), TEXT("饮品") }, { TEXT("橙汁"), TEXT("饮品") }, { TEXT("咖啡"), TEXT("饮品") }, { TEXT("热茶"), TEXT("饮品") },
			{ TEXT("砧板"), TEXT("厨具") }, { TEXT("汤锅"), TEXT("厨具") }, { TEXT("盘子"), TEXT("餐具") },
			{ TEXT("花瓶"), TEXT("装饰") }, { TEXT("遥控器"), TEXT("电子产品") }, { TEXT("靠垫"), TEXT("家纺") },
			{ TEXT("沙滩球"), TEXT("玩具") }, { TEXT("足球"), TEXT("运动") }, { TEXT("篮球"), TEXT("运动") },
			{ TEXT("洒水壶"), TEXT("园艺") }, { TEXT("木箱"), TEXT("收纳") }, { TEXT("纸箱"), TEXT("收纳") },
			{ TEXT("工具箱"), TEXT("工具") }, { TEXT("水桶"), TEXT("清洁用品") }, { TEXT("路锥"), TEXT("工具") },
		};
		for (const TPair<const TCHAR*, const TCHAR*>& Kd : Kinds) if (FCString::Strcmp(Kd.Key, Name) == 0) S.Category = Kd.Value;
		Setup(S);
		APlanetProp* P = SpawnInteractable<APlanetProp>(World, HomeInteractables);
		P->Init(this, S, Xf);
		return P;
	};
	using namespace PlanetShapes;
	auto Shade = [](const FLinearColor& C, float F) { return FLinearColor(C.R * F, C.G * F, C.B * F, C.A); };

	// ---- Things that open (Z): lids, covers, caps and cut halves are separate pieces that turn on a hinge
	using FPart = APlanetProp::FPart;
	auto Hinge = [](UStaticMesh* PartMesh, const FVector& Pivot, const FVector& Axis, float Angle, float T0 = 0.f, float T1 = 1.f)
	{
		FPart P;
		P.Mesh = PartMesh; P.Pivot = Pivot; P.Axis = Axis; P.Angle = Angle; P.T0 = T0; P.T1 = T1;
		return P;
	};
	// Only there once the thing is open (the mouth of a can, the batteries under a cover)
	auto Appear = [](UStaticMesh* PartMesh, const FVector& Pivot, float T0 = 0.f, float T1 = 1.f)
	{
		FPart P;
		P.Mesh = PartMesh; P.Pivot = Pivot; P.Scale0 = 0.f; P.T0 = T0; P.T1 = T1;
		return P;
	};
	auto Opens = [](APlanetProp::FSpec& S, const TCHAR* OpenVerb, const TCHAR* CloseVerb, const TCHAR* Inside, float Seconds = 0.55f)
	{
		S.OpenVerb = OpenVerb; S.CloseVerb = CloseVerb; S.Inside = Inside; S.OpenSeconds = Seconds;
	};
	// Printed marks and labels (FKit::Box drops anything thinner than half a millimetre)
	auto Thin = [](FKit& K, B& M, const FVector& Lo, const FVector& Hi, const FLinearColor& Col) { K.OBox(M, (Lo + Hi) * 0.5f, (Hi - Lo) * 0.5f, FQuat::Identity, Col); };
	// Part of a surface of revolution about Z, from angle A0 to A1 (degrees): half a fruit
	auto LatheArc = [](B& M, const TArray<FVector2D>& Pf, int32 Sides, float A0, float A1, TFunctionRef<FLinearColor(int32)> ColorFn)
	{
		const int32 N = Pf.Num();
		auto Dir = [&](int32 s) { const float a = FMath::DegreesToRadians(FMath::Lerp(A0, A1, float(s) / Sides)); return FVector2D(FMath::Cos(a), FMath::Sin(a)); };
		auto Pt = [&](int32 i, int32 s) { const FVector2D D = Dir(s); return FVector(D.X * Pf[i].X, D.Y * Pf[i].X, Pf[i].Y); };
		auto Nrm = [&](int32 i, int32 s)
		{
			const FVector2D T = (Pf[FMath::Min(i + 1, N - 1)] - Pf[FMath::Max(i - 1, 0)]).GetSafeNormal();
			const FVector2D D = Dir(s);
			return FVector(D.X * T.Y, D.Y * T.Y, -T.X).GetSafeNormal();
		};
		for (int32 i = 0; i + 1 < N; ++i) for (int32 s = 0; s < Sides; ++s)
		{
			const FLinearColor C = ColorFn(i);
			M.AddTriN(Pt(i, s), Pt(i, s + 1), Pt(i + 1, s + 1), Nrm(i, s), Nrm(i, s + 1), Nrm(i + 1, s + 1), C);
			M.AddTriN(Pt(i, s), Pt(i + 1, s + 1), Pt(i + 1, s), Nrm(i, s), Nrm(i + 1, s + 1), Nrm(i + 1, s), C);
		}
	};
	// Rings R0..R1 of a UV ellipsoid with Rings rings (0 = the top pole)
	auto Dome = [](B& M, const FVector& C, const FVector& Rad, int32 Rings, int32 Segs, int32 R0, int32 R1, TFunctionRef<FLinearColor(const FVector&)> ColorFn)
	{
		auto Dir = [&](int32 r, int32 sg)
		{
			const float th = PI * r / Rings, ph = 2.f * PI * sg / Segs;
			return FVector(FMath::Sin(th) * FMath::Cos(ph), FMath::Sin(th) * FMath::Sin(ph), FMath::Cos(th));
		};
		auto Pt = [&](const FVector& D) { return C + D * Rad; };
		auto Nm = [&](const FVector& D) { return FVector(D.X / Rad.X, D.Y / Rad.Y, D.Z / Rad.Z).GetSafeNormal(); };
		for (int32 r = R0; r < R1; ++r) for (int32 sg = 0; sg < Segs; ++sg)
		{
			const FVector A = Dir(r, sg), Bv = Dir(r, sg + 1), Cv = Dir(r + 1, sg + 1), D = Dir(r + 1, sg);
			const FLinearColor Col = ColorFn((A + Bv + Cv + D).GetSafeNormal());
			if (r > 0) M.AddTriN(Pt(A), Pt(Bv), Pt(Cv), Nm(A), Nm(Bv), Nm(Cv), Col);
			if (r < Rings - 1) M.AddTriN(Pt(A), Pt(Cv), Pt(D), Nm(A), Nm(Cv), Nm(D), Col);
		}
	};

	// ---- Chairs and stools (sit on them, carry them around, knock them over)
	UStaticMesh* ChairMesh = MakeMesh([&](FKit& K, B& M)
	{
		const FLinearColor Wood = Walnut, WoodDk = Shade(Walnut, 0.82f), Fabric = B::VC(150, 140, 128);
		// Turned legs; the back ones carry on up into the backrest posts
		for (const float a : { -1.f, 1.f }) for (const float c : { -1.f, 1.f })
		{
			const bool bBack = a < 0.f;
			Lathe(M, FVector(a * 18.f, c * 18.f, 0.f), bBack ? TArray<FVector2D>{ {1.5f, 0.f}, {1.9f, 3.f}, {2.1f, 40.f}, {1.9f, 70.f}, {1.6f, 91.f}, {1.2f, 92.f} }
			                                            : TArray<FVector2D>{ {1.5f, 0.f}, {1.8f, 3.f}, {2.2f, 40.f}, {2.2f, 44.f} }, 10, Wood);
		}
		// Stretchers between the legs
		for (const float c : { -1.f, 1.f }) Tube(M, { FVector(-18.f, c * 18.f, 13.f), FVector(18.f, c * 18.f, 13.f) }, 0.8f, 6, WoodDk);
		Tube(M, { FVector(0.f, -18.f, 18.f), FVector(0.f, 18.f, 18.f) }, 0.8f, 6, WoodDk);
		// Apron and the upholstered seat
		RBox(K, M, FVector(-20.5f, -20.5f, 39.5f), FVector(20.5f, 20.5f, 44.f), 0.6f, WoodDk);
		RoundSlab(M, FVector2D(21.5f, 21.5f), 3.f, 44.f, 3.6f, 3, Fabric);
		RoundSlab(M, FVector2D(20.f, 20.f), 4.f, 47.6f, 1.4f, 3, Shade(Fabric, 1.06f));
		// Backrest: top rail, bottom rail, three slats
		RBox(K, M, FVector(-20.f, -18.5f, 83.f), FVector(-16.5f, 18.5f, 90.5f), 0.8f, Wood);
		RBox(K, M, FVector(-19.6f, -18.f, 54.f), FVector(-17.2f, 18.f, 57.f), 0.5f, Wood);
		for (const float y : { -9.f, 0.f, 9.f }) RBox(K, M, FVector(-19.2f, y - 1.6f, 57.f), FVector(-17.6f, y + 1.6f, 83.f), 0.4f, WoodDk);
	});
	auto ChairSpec = [](APlanetProp::FSpec& S)
	{
		S.Half = FVector(23.f, 23.f, 46.f); S.Offset = FVector(0.f, 0.f, 46.f); S.Mass = 6.5f; S.UseKind = EPlanetPropUse::Sit; S.SeatHeight = 49.f; S.Friction = 0.45f; S.ComNudge = FVector(0.f, 0.f, -10.f);   // felt feet slide; the seat carries the weight
	};
	for (const float y : { 150.f, 230.f, 310.f })
	{
		Prop(ChairMesh, TEXT("餐椅"), HX(FVector(-310.f, y, FT + 0.5f), 0.f), ChairSpec);
		Prop(ChairMesh, TEXT("餐椅"), HX(FVector(-130.f, y, FT + 0.5f), 180.f), ChairSpec);
	}

	UStaticMesh* StoolMesh = MakeMesh([&](FKit& K, B& M)
	{
		const FLinearColor Chrome = B::VC(205, 208, 214), Leather = B::VC(92, 58, 38);
		Lathe(M, FVector::ZeroVector, { {15.f, 0.f}, {15.f, 0.7f}, {13.5f, 1.8f}, {4.f, 2.6f}, {2.6f, 3.2f} }, 24, Chrome, true, false);
		Lathe(M, FVector::ZeroVector, { {2.f, 3.f}, {2.f, 62.f} }, 12, Chrome, false, false);
		Lathe(M, FVector::ZeroVector, { {2.9f, 32.f}, {2.9f, 58.f}, {2.2f, 59.f} }, 12, Black, true, false);
		// Footrest ring on three spokes
		Tube(M, Arc(FVector(0.f, 0.f, 30.f), 12.f, FVector::ForwardVector, FVector::RightVector, 0.f, 360.f, 24), 0.9f, 8, Chrome, true);
		for (int32 k = 0; k < 3; ++k)
		{
			const float a = FMath::DegreesToRadians(k * 120.f);
			Tube(M, { FVector(FMath::Cos(a) * 2.5f, FMath::Sin(a) * 2.5f, 30.f), FVector(FMath::Cos(a) * 12.f, FMath::Sin(a) * 12.f, 30.f) }, 0.6f, 6, Chrome);
		}
		Lathe(M, FVector::ZeroVector, { {6.f, 62.f}, {12.f, 63.5f}, {12.f, 64.f} }, 24, Black, true, false);
		// Padded seat with a welted edge
		Lathe(M, FVector::ZeroVector, { {13.f, 64.f}, {16.4f, 64.6f}, {17.f, 66.f}, {17.1f, 68.6f}, {16.5f, 70.6f}, {14.5f, 71.7f}, {8.f, 72.f}, {0.f, 72.f} }, 28, Leather, true, true);
		Tube(M, Arc(FVector(0.f, 0.f, 68.8f), 17.15f, FVector::ForwardVector, FVector::RightVector, 0.f, 360.f, 32), 0.35f, 6, Shade(Leather, 0.7f), true);
	});
	for (const float x : { -80.f, 0.f, 80.f })
	{
		Prop(StoolMesh, TEXT("吧凳"), HX(FVector(x, -390.f, FT + 0.5f), -90.f), [](APlanetProp::FSpec& S)
		{
			S.Half = FVector(16.f, 16.f, 36.f); S.Offset = FVector(0.f, 0.f, 36.f); S.Mass = 7.5f; S.UseKind = EPlanetPropUse::Sit; S.SeatHeight = 72.f; S.Friction = 0.5f; S.ComNudge = FVector(0.f, 0.f, -16.f);   // cast-iron base
		});
	}

	// ---- Food and drink
	// Apple: two halves that meet on the plane X = 0, so it can be cut open
	const TArray<FVector2D> ApplePf = { {0.f, -4.1f}, {1.4f, -4.05f}, {2.9f, -3.6f}, {4.1f, -2.2f}, {4.55f, -0.3f}, {4.45f, 1.6f}, {3.8f, 3.1f}, {2.5f, 3.95f}, {1.2f, 3.85f}, {0.f, 3.1f} };
	auto AppleHalf = [&](FKit& K, B& M, float Sx)
	{
		const FLinearColor Red = B::VC(196, 32, 38), Blush = B::VC(214, 70, 46), Top = B::VC(170, 150, 60);
		const FLinearColor Flesh = B::VC(250, 242, 206), Core = B::VC(232, 216, 160), Pip = B::VC(74, 44, 22);
		LatheArc(M, ApplePf, 9, Sx > 0.f ? -90.f : 90.f, Sx > 0.f ? 90.f : 270.f,
			[&](int32 i) { return i >= 7 ? Top : (i == 6 ? FMath::Lerp(Red, Top, 0.35f) : (i <= 1 ? FMath::Lerp(Red, Blush, 0.6f) : FMath::Lerp(Red, Blush, i % 2 ? 0.18f : 0.f))); });
		// The cut face: flesh, the core and two pips
		const FVector N(-Sx, 0.f, 0.f);
		for (int32 i = 0; i + 1 < ApplePf.Num(); ++i) for (const float sy : { -1.f, 1.f })
		{
			M.AddTriN(FVector::ZeroVector, FVector(0.f, sy * ApplePf[i].X, ApplePf[i].Y), FVector(0.f, sy * ApplePf[i + 1].X, ApplePf[i + 1].Y), N, N, N, Flesh);
		}
		Sphere(M, FVector(0.f, 0.f, -0.3f), FVector(0.05f, 1.5f, 2.1f), 4, 12, Core);
		for (const float sy : { -1.f, 1.f }) Sphere(M, FVector(0.f, sy * 0.55f, -0.3f), FVector(0.11f, 0.24f, 0.5f), 4, 8, Pip);
	};
	UStaticMesh* Apple = MakeMesh([&](FKit& K, B& M)
	{
		AppleHalf(K, M, -1.f);
		Tube(M, { FVector(0.f, 0.f, 3.f), FVector(-0.15f, 0.1f, 4.3f), FVector(-0.45f, 0.25f, 5.3f) }, 0.22f, 5, B::VC(92, 62, 32));
		Sphere(M, FVector(-1.2f, 0.5f, 4.9f), FVector(1.5f, 0.55f, 0.14f), 4, 8, B::VC(70, 150, 50));
	});
	UStaticMesh* AppleCut = MakeMesh([&](FKit& K, B& M) { AppleHalf(K, M, 1.f); });
	// Orange: cut across the middle, ten segments
	auto OrangeHalf = [&](FKit& K, B& M, bool bTop)
	{
		const FLinearColor Peel = B::VC(240, 140, 26), Pith = B::VC(250, 240, 214), Flesh = B::VC(250, 166, 40);
		FRandomStream R(bTop ? 7 : 8);
		// Dimpled peel: tiny colour variation per facet
		Dome(M, FVector::ZeroVector, FVector(4.8f, 4.8f, 4.5f), 14, 22, bTop ? 0 : 7, bTop ? 7 : 14, [&](const FVector&) { return Shade(Peel, 0.92f + 0.12f * R.FRand()); });
		if (bTop)
		{
			Sphere(M, FVector(0.f, 0.f, 4.45f), FVector(0.9f, 0.9f, 0.25f), 3, 8, B::VC(90, 120, 40));
			Lathe(M, FVector::ZeroVector, { {0.f, 0.f}, {0.45f, 0.f}, {4.15f, 0.f}, {4.45f, 0.f}, {4.8f, 0.f} }, 22, [&](int32 i) { return i == 1 ? Flesh : (i == 3 ? Peel : Pith); }, false, false);
		}
		else
		{
			Sphere(M, FVector(0.f, 0.f, -4.45f), FVector(0.6f, 0.6f, 0.2f), 3, 8, Shade(Peel, 0.75f));
			Lathe(M, FVector::ZeroVector, { {4.8f, 0.f}, {4.45f, 0.f}, {4.15f, 0.f}, {0.45f, 0.f}, {0.f, 0.f} }, 22, [&](int32 i) { return i == 2 ? Flesh : (i == 0 ? Peel : Pith); }, false, false);
		}
		for (int32 k = 0; k < 10; ++k)
		{
			const float a = FMath::DegreesToRadians(k * 36.f + 9.f);
			K.OBox(M, FVector(FMath::Cos(a) * 2.3f, FMath::Sin(a) * 2.3f, 0.f), FVector(1.85f, 0.07f, 0.04f), FQuat(FVector::UpVector, a), Pith);
		}
	};
	UStaticMesh* Orange = MakeMesh([&](FKit& K, B& M) { OrangeHalf(K, M, false); });
	UStaticMesh* OrangeTop = MakeMesh([&](FKit& K, B& M) { OrangeHalf(K, M, true); });
	auto FruitSpec = [](float R, float Mass) { return [R, Mass](APlanetProp::FSpec& S) { S.bSphere = true; S.Radius = R; S.Mass = Mass; S.Bounce = 0.3f; S.UseKind = EPlanetPropUse::Eat; S.Buoyancy = 1.6f; }; };
	auto AppleSpec = [&](float Mass)
	{
		return [&, Mass](APlanetProp::FSpec& S)
		{
			FruitSpec(4.5f, Mass)(S);
			S.Parts = { Hinge(AppleCut, FVector(0.f, 0.f, -4.1f), FVector::YAxisVector, 72.f) };
			Opens(S, TEXT("切开"), TEXT("拼回去"), TEXT("苹果切开了：果肉雪白，果核里有两粒褐色的籽。"), 0.4f);
		};
	};
	Prop(Apple, TEXT("苹果"), HX(FVector(55.f, -472.f, FT + 104.f)), AppleSpec(0.21f));
	Prop(Orange, TEXT("橙子"), HX(FVector(66.f, -465.f, FT + 104.5f)), [&](APlanetProp::FSpec& S)
	{
		FruitSpec(4.8f, 0.24f)(S);
		S.Parts = { Hinge(OrangeTop, FVector(4.8f, 0.f, 0.f), FVector::YAxisVector, 180.f) };
		Opens(S, TEXT("切开"), TEXT("拼回去"), TEXT("橙子切开了：十瓣果肉，汁水很足。"), 0.45f);
	});
	Prop(Apple, TEXT("苹果"), HX(FVector(62.f, -479.f, FT + 104.f)), AppleSpec(0.19f));
	Prop(Apple, TEXT("苹果"), HX(FVector(240.f, -690.f, FT + 66.f)), AppleSpec(0.2f));

	UStaticMesh* Can = MakeMesh([&](FKit& K, B& M)
	{
		const FLinearColor Alu = B::VC(200, 204, 210), Red = B::VC(196, 24, 32);
		Lathe(M, FVector::ZeroVector, { {2.4f, 0.f}, {3.0f, 0.2f}, {3.3f, 0.9f}, {3.3f, 10.4f}, {2.85f, 11.4f}, {2.6f, 11.75f}, {2.7f, 12.f}, {2.45f, 12.f}, {2.4f, 11.75f} }, 24,
			[&](int32 i) { return (i == 2) ? Red : Alu; }, true, true);
		// Label: a white wave band and a darker stripe
		Lathe(M, FVector::ZeroVector, { {3.33f, 4.5f}, {3.33f, 6.6f} }, 24, White, false, false);
		Lathe(M, FVector::ZeroVector, { {3.33f, 7.2f}, {3.33f, 7.7f} }, 24, B::VC(30, 30, 34), false, false);
		Lathe(M, FVector(0.5f, 0.f, 11.75f), { {0.3f, 0.f}, {0.3f, 0.22f}, {0.f, 0.27f} }, 8, Alu, false, false);   // rivet
	});
	// Ring pull: lifts on its rivet, and the mouth of the can shows
	UStaticMesh* CanTab = MakeMesh([&](FKit& K, B& M)
	{
		const FLinearColor Alu = B::VC(214, 218, 224);
		RBox(K, M, FVector(-0.3f, -0.6f, 11.78f), FVector(1.9f, 0.6f, 11.98f), 0.1f, Alu);
		Tube(M, Arc(FVector(-0.6f, 0.f, 11.88f), 0.6f, FVector::ForwardVector, FVector::RightVector, 0.f, 360.f, 10), 0.12f, 4, Alu, true);
	});
	UStaticMesh* CanMouth = MakeMesh([&](FKit& K, B& M) { Sphere(M, FVector(1.4f, 0.f, 11.755f), FVector(0.85f, 0.7f, 0.035f), 4, 14, B::VC(22, 12, 8)); });
	auto CanSpec = [&](APlanetProp::FSpec& S)
	{
		S.Half = FVector(3.3f, 3.3f, 6.f); S.Offset = FVector(0.f, 0.f, 6.f); S.Mass = 0.36f; S.UseKind = EPlanetPropUse::Drink; S.Buoyancy = 1.2f;
		S.Parts = { Hinge(CanTab, FVector(0.5f, 0.f, 11.8f), FVector::YAxisVector, 36.f, 0.f, 0.7f), Appear(CanMouth, FVector(1.4f, 0.f, 11.755f), 0.3f, 1.f) };
		Opens(S, TEXT("拉开拉环"), TEXT("按回拉环"), TEXT("嘶——汽水开了，罐口冒出一阵气泡。"), 0.3f);
	};
	Prop(Can, TEXT("汽水"), HX(FVector(205.f, -690.f, FT + 101.5f)), CanSpec);
	Prop(Can, TEXT("汽水"), HX(FVector(215.f, -680.f, FT + 101.5f)), CanSpec);
	const FQuat MilkTilt(FVector::RightVector, FMath::DegreesToRadians(53.f));
	const FLinearColor MilkBlue = B::VC(50, 110, 200);
	UStaticMesh* Milk = MakeMesh([&](FKit& K, B& M)
	{
		RBox(K, M, FVector(-3.6f, -3.6f, 0.f), FVector(3.6f, 3.6f, 15.6f), 0.25f, White);
		// Printed panels: blue band, a green meadow strip
		K.Box(M, FVector(-3.62f, -3.62f, 5.f), FVector(3.62f, 3.62f, 10.5f), MilkBlue);
		K.Box(M, FVector(-3.63f, -3.63f, 3.6f), FVector(3.63f, 3.63f, 5.f), B::VC(90, 170, 70));
		Thin(K, M, FVector(3.6f, -2.4f, 11.5f), FVector(3.66f, 2.4f, 14.f), B::VC(230, 236, 246));
		// Gable top and sealed fin
		const FVector C[8] = { FVector(-3.6f, -3.6f, 15.6f), FVector(3.6f, -3.6f, 15.6f), FVector(3.6f, 3.6f, 15.6f), FVector(-3.6f, 3.6f, 15.6f),
			FVector(-0.25f, -3.6f, 18.3f), FVector(0.25f, -3.6f, 18.3f), FVector(0.25f, 3.6f, 18.3f), FVector(-0.25f, 3.6f, 18.3f) };
		K.Hexa(M, C, White);
		K.Box(M, FVector(-0.25f, -3.6f, 18.2f), FVector(0.25f, 3.6f, 19.2f), Shade(White, 0.95f));
		// Pouring spout on the front slope (under the screw cap): you can see the milk in it
		Lathe(M, FVector(1.9f, 0.f, 16.9f), { {0.85f, 0.f}, {0.85f, 0.6f}, {0.62f, 0.6f}, {0.62f, 0.15f}, {0.f, 0.15f} }, 14,
			[&](int32 i) { return i >= 3 ? B::VC(252, 250, 240) : (i == 2 ? B::VC(180, 184, 190) : B::VC(232, 234, 238)); }, false, false, MilkTilt);
	});
	UStaticMesh* MilkCap = MakeMesh([&](FKit& K, B& M)
	{
		Lathe(M, FVector(1.9f, 0.f, 16.9f), { {1.05f, 0.f}, {1.05f, 0.9f}, {0.95f, 1.05f} }, 14, MilkBlue, false, true, MilkTilt);
		Lathe(M, FVector(1.9f, 0.f, 16.9f), { {0.f, 0.9f}, {0.93f, 0.9f}, {0.93f, 0.f}, {1.05f, 0.f} }, 14, Shade(MilkBlue, 0.75f), false, false, MilkTilt);   // inside of the cap
	});
	Prop(Milk, TEXT("牛奶"), HX(FVector(240.f, -690.f, FT + 101.5f)), [&](APlanetProp::FSpec& S)
	{
		S.Half = FVector(3.6f, 3.6f, 9.6f); S.Offset = FVector(0.f, 0.f, 9.6f); S.Mass = 0.86f; S.UseKind = EPlanetPropUse::Drink;
		// The cap flips down off the spout and hangs on its tether
		FPart Cap = Hinge(MilkCap, FVector(2.53f, 0.f, 16.06f), FVector::YAxisVector, 140.f);
		Cap.Slide = FVector(1.3f, 0.f, -0.3f);
		S.Parts = { Cap };
		Opens(S, TEXT("拧开盖子"), TEXT("拧上盖子"), TEXT("牛奶盒打开了，瓶口里是满满的鲜奶。"), 0.4f);
	});
	const FLinearColor JuiceCap = B::VC(60, 150, 60);
	UStaticMesh* Juice = MakeMesh([&](FKit& K, B& M)
	{
		const FLinearColor Jc = B::VC(248, 150, 30), Label = B::VC(250, 246, 236), Pet = B::VC(250, 196, 120);
		// Bottle, then the threaded neck: its rim, the inside wall and the juice just below
		Lathe(M, FVector::ZeroVector, { {3.0f, 0.f}, {3.8f, 0.35f}, {4.f, 1.2f}, {4.f, 5.5f}, {4.f, 11.5f}, {4.f, 13.f}, {3.6f, 15.5f}, {2.3f, 18.f}, {1.5f, 19.4f}, {1.5f, 21.5f}, {1.22f, 21.5f}, {1.22f, 19.7f}, {0.f, 19.7f} }, 22,
			[&](int32 i) { return i == 3 ? Label : (i == 11 ? Shade(Jc, 0.82f) : (i >= 8 ? Pet : Jc)); }, true, false);
		Tube(M, Arc(FVector(0.f, 0.f, 20.6f), 1.52f, FVector::ForwardVector, FVector::RightVector, 0.f, 360.f, 16), 0.12f, 4, Pet, true);
		// An orange slice printed on the label
		Sphere(M, FVector(4.f, 0.f, 8.5f), FVector(0.12f, 1.9f, 1.9f), 6, 12, B::VC(250, 170, 40));
		Sphere(M, FVector(4.06f, 0.f, 8.5f), FVector(0.1f, 1.4f, 1.4f), 6, 12, B::VC(252, 214, 110));
	});
	UStaticMesh* JuiceLid = MakeMesh([&](FKit& K, B& M)
	{
		Lathe(M, FVector(0.f, 0.f, 19.8f), { {1.85f, 0.f}, {1.85f, 0.35f}, {1.7f, 0.4f}, {1.7f, 2.0f}, {1.5f, 2.2f} }, 18, JuiceCap, false, true);
		Lathe(M, FVector(0.f, 0.f, 19.8f), { {0.f, 2.05f}, {1.58f, 2.05f}, {1.58f, 0.f}, {1.85f, 0.f} }, 18, Shade(JuiceCap, 0.72f), false, false);   // inside of the cap
		// Ribs to grip
		for (int32 k = 0; k < 12; ++k)
		{
			const float a = k * 30.f;
			K.OBox(M, FVector(FMath::Cos(FMath::DegreesToRadians(a)) * 1.72f, FMath::Sin(FMath::DegreesToRadians(a)) * 1.72f, 21.f), FVector(0.08f, 0.12f, 0.75f), FQuat(FVector::UpVector, FMath::DegreesToRadians(a)), Shade(JuiceCap, 0.8f));
		}
	});
	Prop(Juice, TEXT("橙汁"), HX(FVector(205.f, -680.f, FT + 61.5f)), [&](APlanetProp::FSpec& S)
	{
		S.Half = FVector(4.f, 4.f, 11.f); S.Offset = FVector(0.f, 0.f, 11.f); S.Mass = 1.08f; S.UseKind = EPlanetPropUse::Drink; S.Buoyancy = 1.1f;
		S.Parts = { Hinge(JuiceLid, FVector(-1.85f, 0.f, 19.85f), FVector::YAxisVector, -150.f) };
		Opens(S, TEXT("拧开盖子"), TEXT("拧上盖子"), TEXT("橙汁打开了，瓶口飘出橙子的香味。"), 0.4f);
	});

	auto Mug = [&](const FLinearColor& Col, const FLinearColor& Drink)
	{
		return MakeMesh([&, Col, Drink](FKit& K, B& M)
		{
			Lathe(M, FVector::ZeroVector, { {3.7f, 0.f}, {4.3f, 0.2f}, {4.5f, 0.9f}, {4.6f, 8.6f}, {4.48f, 9.f}, {4.15f, 9.f}, {4.02f, 8.6f}, {3.95f, 1.6f}, {0.f, 1.6f} }, 24,
				[&](int32 i) { return i == 0 ? Shade(Col, 0.8f) : Col; }, true, false);
			Lathe(M, FVector(0.f, 0.f, 7.4f), { {3.99f, 0.f}, {0.f, 0.f} }, 24, Drink, false, false);
			Tube(M, Arc(FVector(4.3f, 0.f, 4.7f), 2.7f, FVector::ForwardVector, FVector::UpVector, -100.f, 100.f, 12), 0.62f, 8, Col);
		});
	};
	auto MugSpec = [](APlanetProp::FSpec& S) { S.Half = FVector(5.5f, 4.6f, 4.5f); S.Offset = FVector(1.f, 0.f, 4.5f); S.Mass = 0.62f; S.UseKind = EPlanetPropUse::Drink; S.Buoyancy = 1.3f; };
	Prop(Mug(White, B::VC(60, 34, 18)), TEXT("咖啡"), HX(FVector(-220.f, -IY + 30.f, FT + 90.5f), 30.f), MugSpec);
	Prop(Mug(B::VC(70, 130, 190), B::VC(150, 160, 70)), TEXT("热茶"), HX(FVector(-195.f, -IY + 40.f, FT + 90.5f), -60.f), MugSpec);

	UStaticMesh* Board = MakeMesh([&](FKit& K, B& M)
	{
		const FLinearColor Bamboo = B::VC(214, 176, 120), Strip = B::VC(196, 156, 100);
		RoundSlab(M, FVector2D(15.f, 10.f), 2.4f, 0.f, 1.8f, 4, Bamboo);
		// Laminated strips on top, juice groove, hanging hole
		for (int32 k = 0; k < 7; ++k) K.Box(M, FVector(-14.f, -9.f + k * 3.f, 1.8f), FVector(14.f, -8.85f + k * 3.f, 1.83f), Strip);
		RoundSlab(M, FVector2D(13.4f, 8.4f), 1.6f, 1.81f, 0.03f, 3, Shade(Bamboo, 0.72f));
		RoundSlab(M, FVector2D(12.8f, 7.8f), 1.3f, 1.82f, 0.03f, 3, Bamboo);
		Lathe(M, FVector(13.7f, 0.f, 1.85f), { {0.75f, 0.f}, {0.f, 0.f} }, 12, B::VC(60, 46, 34), false, false);
	});
	Prop(Board, TEXT("砧板"), HX(FVector(-290.f, -IY + 33.f, FT + 90.5f), 5.f), [](APlanetProp::FSpec& S) { S.Half = FVector(15.f, 10.f, 0.9f); S.Offset = FVector(0.f, 0.f, 0.9f); S.Mass = 0.75f; S.Buoyancy = 2.f; });
	UStaticMesh* Pot = MakeMesh([&](FKit& K, B& M)
	{
		const FLinearColor Inox = B::VC(196, 200, 206);
		Lathe(M, FVector::ZeroVector, { {10.2f, 0.f}, {11.5f, 0.3f}, {11.8f, 1.2f}, {11.8f, 2.2f}, {11.8f, 11.2f}, {12.3f, 11.6f}, {12.3f, 11.9f}, {11.5f, 11.9f}, {11.4f, 1.6f}, {0.f, 1.6f} }, 32,
			[&](int32 i) { return i == 2 ? Shade(Inox, 0.85f) : Inox; }, true, false);
		// Riveted loop handles
		for (const float s : { -1.f, 1.f })
		{
			Tube(M, { FVector(s * 11.6f, -3.2f, 10.f), FVector(s * 13.6f, -3.4f, 10.4f), FVector(s * 14.6f, -1.6f, 10.6f), FVector(s * 14.6f, 1.6f, 10.6f), FVector(s * 13.6f, 3.4f, 10.4f), FVector(s * 11.6f, 3.2f, 10.f) }, 0.65f, 8, Black);
		}
		// Half a pot of soup: carrot, tofu, mushroom, chopped spring onion
		Lathe(M, FVector(0.f, 0.f, 6.f), { {11.42f, 0.f}, {0.f, 0.f} }, 32, B::VC(206, 138, 52), false, false);
		FRandomStream R(5);
		auto Spot = [&](float Z) { const float a = R.FRandRange(0.f, 2.f * PI), d = FMath::Sqrt(R.FRand()) * 9.4f; return FVector(FMath::Cos(a) * d, FMath::Sin(a) * d, Z); };
		for (int32 k = 0; k < 8; ++k) Lathe(M, Spot(5.8f), { {1.25f, 0.f}, {1.25f, 0.38f}, {0.f, 0.38f} }, 10, B::VC(238, 120, 36), false, false);
		for (int32 k = 0; k < 6; ++k) K.OBox(M, Spot(6.f), FVector(1.1f, 1.1f, 0.6f), FQuat(FVector::UpVector, R.FRandRange(0.f, PI)) * FQuat(FVector::ForwardVector, R.FRandRange(-0.25f, 0.25f)), B::VC(248, 242, 224));
		for (int32 k = 0; k < 5; ++k) Sphere(M, Spot(6.05f), FVector(1.6f, 1.15f, 0.32f), 4, 10, B::VC(150, 112, 80));
		for (int32 k = 0; k < 18; ++k) K.OBox(M, Spot(6.03f), FVector(0.42f, 0.16f, 0.07f), FQuat(FVector::UpVector, R.FRandRange(0.f, PI)), B::VC(90, 170, 70));
	});
	// Glass lid with a steel rim and a knob: tips up on the far rim
	UStaticMesh* PotLid = MakeMesh([&](FKit& K, B& M)
	{
		const FLinearColor Inox = B::VC(196, 200, 206), Glass = B::VC(120, 130, 136);
		Lathe(M, FVector::ZeroVector, { {12.f, 11.9f}, {11.8f, 12.3f}, {8.f, 13.1f}, {2.2f, 13.5f}, {0.f, 13.5f} }, 32, [&](int32 i) { return i == 0 ? Inox : Glass; }, false, false);
		Lathe(M, FVector::ZeroVector, { {0.f, 13.3f}, {2.2f, 13.3f}, {8.f, 12.9f}, {11.6f, 12.1f}, {11.8f, 11.9f}, {12.f, 11.9f} }, 32, [&](int32 i) { return i >= 3 ? Inox : Shade(Glass, 0.86f); }, false, false);   // underside
		Lathe(M, FVector(0.f, 0.f, 13.4f), { {1.f, 0.f}, {1.f, 0.6f}, {2.f, 0.9f}, {2.f, 1.4f}, {1.6f, 1.6f}, {0.f, 1.6f} }, 16, Black, false, false);
	});
	Prop(Pot, TEXT("汤锅"), HX(FVector(75.f, -IY + 31.f, FT + 91.5f)), [&](APlanetProp::FSpec& S)
	{
		S.Half = FVector(14.f, 12.f, 7.f); S.Offset = FVector(0.f, 0.f, 7.f); S.Mass = 3.2f;
		S.Parts = { Hinge(PotLid, FVector(-12.f, 0.f, 11.9f), FVector::YAxisVector, -66.f) };
		Opens(S, TEXT("揭开锅盖"), TEXT("盖上锅盖"), TEXT("锅里炖着半锅汤：胡萝卜、豆腐、蘑菇，撒了葱花。"));
	});

	// ---- Dining table
	UStaticMesh* Plate = MakeMesh([&](FKit& K, B& M)
	{
		const FLinearColor China = B::VC(246, 246, 242), Rim = B::VC(50, 90, 160);
		Lathe(M, FVector::ZeroVector, { {6.6f, 0.f}, {7.1f, 0.3f}, {8.8f, 0.48f}, {11.3f, 1.35f}, {12.f, 1.72f}, {11.75f, 1.84f}, {11.2f, 1.6f}, {9.f, 0.98f}, {7.6f, 0.78f}, {0.f, 0.78f} }, 36,
			[&](int32 i) { return (i == 4 || i == 5) ? Rim : China; }, true, false);
	});
	for (const FVector2D& P : { FVector2D(-255.f, 150.f), FVector2D(-185.f, 150.f), FVector2D(-255.f, 310.f), FVector2D(-185.f, 310.f) })
	{
		Prop(Plate, TEXT("盘子"), HX(FVector(P.X, P.Y, FT + 77.5f)), [](APlanetProp::FSpec& S) { S.Half = FVector(12.f, 12.f, 0.9f); S.Offset = FVector(0.f, 0.f, 0.9f); S.Mass = 0.58f; S.Bounce = 0.05f; });
	}
	UStaticMesh* Vase = MakeMesh([&](FKit& K, B& M)
	{
		const FLinearColor Glaze = B::VC(70, 120, 160), GlazeHi = B::VC(110, 160, 190);
		Lathe(M, FVector::ZeroVector, { {4.4f, 0.f}, {5.4f, 0.3f}, {6.6f, 3.f}, {7.8f, 8.f}, {7.7f, 12.f}, {6.f, 16.5f}, {3.7f, 19.4f}, {3.4f, 21.f}, {4.1f, 21.9f}, {3.85f, 22.2f}, {3.2f, 21.5f}, {3.f, 19.5f}, {0.f, 19.5f} }, 28,
			[&](int32 i) { return i < 2 ? Shade(Glaze, 0.75f) : (i == 3 || i == 4) ? GlazeHi : Glaze; }, true, false);
		// Five stems, leaves, and flowers with petals
		const FLinearColor Petals[5] = { B::VC(244, 204, 60), B::VC(236, 110, 130), B::VC(250, 250, 246), B::VC(240, 140, 60), B::VC(200, 120, 220) };
		FRandomStream R(11);
		for (int32 i = 0; i < 5; ++i)
		{
			const float a = i * 1.26f + 0.3f;
			const FVector Out(FMath::Cos(a), FMath::Sin(a), 0.f);
			const FVector Tip = Out * (5.f + i % 2 * 3.f) + FVector(0.f, 0.f, 36.f + i * 2.6f);
			Tube(M, { FVector(Out.X * 1.2f, Out.Y * 1.2f, 18.f), Out * 2.f + FVector(0.f, 0.f, 26.f), Tip - FVector(0.f, 0.f, 1.f) }, 0.28f, 5, K.Leaf);
			const FVector LeafP = Out * 2.6f + FVector(0.f, 0.f, 25.f + i);
			Sphere(M, LeafP + Out * 1.6f, FVector(2.4f, 0.8f, 0.2f) , 4, 8, K.LeafDk);
			Sphere(M, Tip, FVector(0.9f, 0.9f, 0.7f), 4, 8, B::VC(250, 200, 60));
			for (int32 p = 0; p < 6; ++p)
			{
				const float pa = p * PI / 3.f + R.FRand();
				const FVector PD(FMath::Cos(pa), FMath::Sin(pa), 0.f);
				K.Blob(M, Tip + PD * 1.9f + FVector(0.f, 0.f, 0.2f), FVector(1.5f, 1.5f, 0.35f), Petals[i], 1, 0.05f);
			}
		}
	});
	Prop(Vase, TEXT("花瓶"), HX(FVector(-220.f, 230.f, FT + 77.5f)), [](APlanetProp::FSpec& S) { S.Half = FVector(8.f, 8.f, 11.f); S.Offset = FVector(0.f, 0.f, 11.f); S.Mass = 1.9f; });

	// ---- Living room
	UStaticMesh* Remote = MakeMesh([&](FKit& K, B& M)
	{
		const FLinearColor Body = B::VC(44, 44, 48), Face = B::VC(26, 26, 30), Btn = B::VC(150, 150, 156);
		RoundSlab(M, FVector2D(7.5f, 2.3f), 1.5f, 0.f, 1.5f, 4, Body);
		RoundSlab(M, FVector2D(7.3f, 2.1f), 1.4f, 1.5f, 0.3f, 4, Face);
		Lathe(M, FVector(6.f, 0.f, 1.8f), { {0.55f, 0.f}, {0.55f, 0.15f}, {0.f, 0.2f} }, 12, B::VC(210, 40, 40), false, false);
		// Navigation ring with OK button, number pad, volume / channel rockers
		Tube(M, Arc(FVector(3.2f, 0.f, 1.85f), 1.05f, FVector::ForwardVector, FVector::RightVector, 0.f, 360.f, 16), 0.22f, 5, Btn, true);
		Lathe(M, FVector(3.2f, 0.f, 1.8f), { {0.5f, 0.f}, {0.5f, 0.12f}, {0.f, 0.16f} }, 12, Btn, false, false);
		for (int32 r = 0; r < 4; ++r) for (int32 c = 0; c < 3; ++c)
		{
			const FVector P(-0.6f - r * 1.15f, -1.1f + c * 1.1f, 1.8f);
			RBox(K, M, P - FVector(0.4f, 0.38f, 0.f), P + FVector(0.4f, 0.38f, 0.18f), 0.08f, Btn);
		}
		for (const float y : { -1.1f, 1.1f }) RBox(K, M, FVector(-6.4f, y - 0.4f, 1.8f), FVector(-5.f + 0.f, y + 0.4f, 2.f), 0.1f, Btn);
		K.Box(M, FVector(7.48f, -0.5f, 0.6f), FVector(7.55f, 0.5f, 1.1f), B::VC(20, 20, 30));   // IR window
	});
	// Underside: the battery cover swings open on its rear edge, two AAA cells in the bay
	UStaticMesh* RemoteCover = MakeMesh([&](FKit& K, B& M)
	{
		const FLinearColor Lid = B::VC(58, 58, 64);
		Thin(K, M, FVector(-6.5f, -1.75f, -0.09f), FVector(-1.5f, 1.75f, 0.02f), Lid);
		for (int32 k = 0; k < 3; ++k) Thin(K, M, FVector(-2.5f - k * 0.4f, -0.9f, -0.14f), FVector(-2.3f - k * 0.4f, 0.9f, -0.08f), Shade(Lid, 0.7f));   // thumb grip
	});
	UStaticMesh* RemoteCells = MakeMesh([&](FKit& K, B& M)
	{
		Thin(K, M, FVector(-6.3f, -1.6f, -0.06f), FVector(-1.7f, 1.6f, 0.03f), B::VC(16, 16, 18));
		for (const float sy : { -1.f, 1.f })
		{
			// Facing opposite ways, as the + and - marks ask
			const float X0 = sy > 0.f ? -6.f : -2.5f, X1 = sy > 0.f ? -2.5f : -6.f, Dx = sy > 0.f ? 1.f : -1.f;
			Tube(M, { FVector(X0, sy * 0.75f, 0.2f), FVector(X1, sy * 0.75f, 0.2f) }, 0.5f, 10, B::VC(34, 34, 38));
			Tube(M, { FVector(X0 + Dx * 0.05f, sy * 0.75f, 0.2f), FVector(X0 + Dx * 1.3f, sy * 0.75f, 0.2f) }, 0.52f, 10, B::VC(214, 172, 60));
			Tube(M, { FVector(X1, sy * 0.75f, 0.2f), FVector(X1 + Dx * 0.25f, sy * 0.75f, 0.2f) }, 0.2f, 6, Steel);
		}
	});
	APlanetProp* RemoteProp = Prop(Remote, TEXT("遥控器"), HX(FVector(-35.f, 585.f, FT + 36.5f), 80.f), [&](APlanetProp::FSpec& S)
	{
		S.Half = FVector(7.5f, 2.3f, 1.f); S.Offset = FVector(0.f, 0.f, 1.f); S.Mass = 0.14f; S.UseKind = EPlanetPropUse::Remote;
		S.Parts = { Hinge(RemoteCover, FVector(-6.5f, 0.f, -0.03f), FVector::YAxisVector, 115.f), Appear(RemoteCells, FVector(-4.f, 0.f, 0.f), 0.15f, 0.75f) };
		Opens(S, TEXT("打开电池盖"), TEXT("合上电池盖"), TEXT("电池仓里装着两节 7 号电池。（翻到背面看）"), 0.4f);
	});
	RemoteProp->RemoteTarget = TV;

	// A book is three pieces: the back cover with the right-hand half of the pages, the front cover with the
	// left-hand half (turns right over about the spine), and the spine (turns half as far, so it ends up underneath).
	struct FBookMeshes { UStaticMesh* Back = nullptr; UStaticMesh* Front = nullptr; UStaticMesh* Spine = nullptr; };
	auto Book = [&](const FLinearColor& Col, float W, float H, float T)
	{
		const FLinearColor Paper = B::VC(240, 234, 220), Gold = B::VC(220, 190, 110), Ink = B::VC(72, 66, 60);
		const float Cv = 0.22f, Mid = T * 0.5f, SX = -W * 0.5f + 0.35f;
		// Lines of print on the page face at Z = Mid. The top of a page is -Y and the lines run along X. The left-hand
		// page is modelled shut (face down), so its outer edge is +X here.
		auto Print = [&](FKit& K, B& M, bool bLeft)
		{
			FRandomStream R(bLeft ? 31 : 57);
			float y = -H * 0.5f + 1.6f;
			if (bLeft)
			{
				// A picture: sky, a hill, the sun
				Thin(K, M, FVector(-3.6f, y, Mid - 0.03f), FVector(5.6f, y + 6.4f, Mid + 0.03f), B::VC(176, 208, 236));
				Thin(K, M, FVector(-3.6f, y + 4.6f, Mid - 0.04f), FVector(5.6f, y + 6.4f, Mid + 0.04f), FMath::Lerp(Col, B::VC(90, 160, 80), 0.6f));
				Sphere(M, FVector(3.4f, y + 1.7f, Mid), FVector(0.9f, 0.9f, 0.05f), 3, 12, B::VC(250, 214, 90));
				y += 7.8f;
			}
			else
			{
				Thin(K, M, FVector(-5.2f, y, Mid - 0.03f), FVector(1.8f, y + 0.55f, Mid + 0.03f), Shade(Col, 0.8f));   // chapter heading
				y += 1.7f;
			}
			for (; y < H * 0.5f - 1.6f; y += 1.15f)
			{
				// Ragged on the reader's right: +X on the right-hand page, -X on the left-hand one (it is turned over once open)
				const float Ragged = R.FRand() < 0.3f ? R.FRandRange(1.5f, 5.f) : R.FRandRange(0.f, 0.5f);
				Thin(K, M, FVector(bLeft ? -5.2f + Ragged : -5.2f, y, Mid - 0.03f), FVector(bLeft ? 6.f : 6.f - Ragged, y + 0.26f, Mid + 0.03f), Ink);
			}
		};
		auto PageEdges = [&](FKit& K, B& M, int32 k0, int32 k1)
		{
			for (int32 k = k0; k <= k1; ++k)
			{
				const float z = Cv + (T - 2.f * Cv) * k / 6.f;
				Thin(K, M, FVector(W * 0.5f - 0.28f, -H * 0.5f + 0.3f, z), FVector(W * 0.5f - 0.22f, H * 0.5f - 0.3f, z + 0.05f), Shade(Paper, 0.85f));
			}
		};
		FBookMeshes Out;
		Out.Back = MakeMesh([&](FKit& K, B& M)
		{
			RBox(K, M, FVector(-W * 0.5f, -H * 0.5f, 0.f), FVector(W * 0.5f, H * 0.5f, Cv), 0.06f, Col);
			K.Box(M, FVector(SX, -H * 0.5f + 0.3f, Cv), FVector(W * 0.5f - 0.25f, H * 0.5f - 0.3f, Mid), Paper);
			PageEdges(K, M, 1, 2);
			Print(K, M, false);
		});
		Out.Front = MakeMesh([&](FKit& K, B& M)
		{
			RBox(K, M, FVector(-W * 0.5f, -H * 0.5f, T - Cv), FVector(W * 0.5f, H * 0.5f, T), 0.06f, Col);
			K.Box(M, FVector(SX, -H * 0.5f + 0.3f, Mid), FVector(W * 0.5f - 0.25f, H * 0.5f - 0.3f, T - Cv), Paper);
			PageEdges(K, M, 4, 5);
			Print(K, M, true);
			// Title and author stamped on the cover
			Thin(K, M, FVector(-W * 0.2f, -H * 0.3f, T - 0.02f), FVector(W * 0.3f, H * 0.05f, T + 0.04f), Gold);
			Thin(K, M, FVector(-W * 0.15f, H * 0.12f, T - 0.02f), FVector(W * 0.25f, H * 0.17f, T + 0.04f), Gold);
		});
		Out.Spine = MakeMesh([&](FKit& K, B& M)
		{
			// Rounded spine: the outer half of a tube along Y, with its ends closed
			auto HalfTube = [&](float Y0, float Y1, float Rr, const FLinearColor& Cc)
			{
				const int32 Steps = 10;
				auto Dir = [&](int32 k) { const float a = FMath::DegreesToRadians(90.f + 180.f * k / Steps); return FVector(FMath::Cos(a), 0.f, FMath::Sin(a)); };
				const FVector C0(SX, Y0, Mid), C1(SX, Y1, Mid);
				for (int32 k = 0; k < Steps; ++k)
				{
					const FVector N0 = Dir(k), N1 = Dir(k + 1);
					M.AddTriN(C0 + N0 * Rr, C0 + N1 * Rr, C1 + N1 * Rr, N0, N1, N1, Cc);
					M.AddTriN(C0 + N0 * Rr, C1 + N1 * Rr, C1 + N0 * Rr, N0, N1, N0, Cc);
					M.AddTriN(C0, C0 + N0 * Rr, C0 + N1 * Rr, -FVector::YAxisVector, -FVector::YAxisVector, -FVector::YAxisVector, Cc);
					M.AddTriN(C1, C1 + N0 * Rr, C1 + N1 * Rr, FVector::YAxisVector, FVector::YAxisVector, FVector::YAxisVector, Cc);
				}
			};
			HalfTube(-H * 0.5f, H * 0.5f, T * 0.5f, Col);
			for (const float y : { -H * 0.38f, H * 0.38f }) HalfTube(y - 0.25f, y + 0.25f, T * 0.5f + 0.04f, Gold);
		});
		return Out;
	};
	auto BookSpec = [](float W, float H, float T)
	{
		return [=](APlanetProp::FSpec& S) { S.Half = FVector(W * 0.5f, H * 0.5f, T * 0.5f); S.Offset = FVector(0.f, 0.f, T * 0.5f); S.Mass = 0.48f; S.UseKind = EPlanetPropUse::Read; S.Buoyancy = 1.4f;
			S.MaterialName = TEXT("纸、精装硬壳"); S.Desc = TEXT("一本精装书，按 E 翻开阅读。"); S.Category = TEXT("读物"); };
	};
	auto AddBook = [&](const FLinearColor& Col, const TCHAR* Title, const FTransform& Xf, TArray<FString> Pages)
	{
		const float BW = 15.f, BH = 21.f, BT = 2.6f;
		const FBookMeshes Bk = Book(Col, BW, BH, BT);
		APlanetProp* P = Prop(Bk.Back, Title, Xf, [&](APlanetProp::FSpec& S)
		{
			BookSpec(BW, BH, BT)(S);
			const FVector SpineAt(-BW * 0.5f + 0.35f, 0.f, BT * 0.5f);
			S.Parts = { Hinge(Bk.Front, SpineAt, FVector::YAxisVector, -180.f), Hinge(Bk.Spine, SpineAt, FVector::YAxisVector, -90.f) };
			Opens(S, TEXT("翻开"), TEXT("合上"), TEXT(""), 0.6f);
			S.OpenCentre = FVector(SpineAt.X, 0.f, 0.f);
		});
		P->Pages = Pages;
	};
	AddBook(B::VC(180, 60, 60), TEXT("小星球漫游指南"), HX(FVector(-65.f, 560.f, FT + 36.5f), 12.f), {
		TEXT("这颗星球的半径只有 150 米，一直朝前走，你会回到出发的地方。"),
		TEXT("游累了？在水里按住空格，喷气背包会带你飞出水面。"),
		TEXT("按住 T 可以快速看完一整天的日出日落，松开后太阳会慢慢回到真实的位置。"),
		TEXT("按 Tab 打开世界时钟，可以让天空跟随地球上任何一个城市。") });
	AddBook(B::VC(40, 60, 110), TEXT("星空图鉴"), HX(FVector(200.f, -282.f, F2 + 100.5f), 90.f), {
		TEXT("天上那颗带着光环的巨大行星，是我们的邻居——一颗气态巨星。"),
		TEXT("晚上把屋里的灯都关掉，星星会亮得多。"),
		TEXT("选择朗伊尔城看看极夜：那里的冬天，太阳整天都不会升起。") });
	AddBook(B::VC(70, 140, 90), TEXT("家常菜谱"), HX(FVector(235.f, -282.f, F2 + 100.5f), 85.f), {
		TEXT("番茄炒蛋：先把蛋炒到刚凝固盛出，再炒番茄出汁，合在一起加一小撮糖。"),
		TEXT("冰箱里有牛奶、橙汁和汽水。喝完记得把门关上。"),
		TEXT("水果在岛台的碗里，吃掉之后过一会儿就会再有。") });
	AddBook(B::VC(220, 180, 70), TEXT("小诗集"), HX(FVector(-83.f, UY1 - WT - 34.f, F2 + 50.5f), -20.f), {
		TEXT("小小的星球，大大的天空。"),
		TEXT("日落以后，海面会映出天空的颜色，码头灯光在水面上闪烁。"),
		TEXT("沿着码头走到尽头，小船在等你。") });
	AddBook(B::VC(120, 70, 140), TEXT("写字入门"), HX(FVector(270.f, -282.f, F2 + 100.5f), 95.f), {
		TEXT("书房的白板、书桌上的笔记本、厨房的小黑板都可以写字。"),
		TEXT("写字时：左键写，右键擦，1-4 换颜色，滚轮调粗细，C 清空，E、Esc 或点板子外面离开。直接点一块板子也能开始写。"),
		TEXT("写过的内容会自动保存，下次回来还在。") });

	const FLinearColor Cush[3] = { B::VC(222, 128, 60), B::VC(72, 140, 140), B::VC(236, 220, 180) };
	for (int32 c = 0; c < 3; ++c)
	{
		UStaticMesh* Cushion = MakeMesh([&](FKit& K, B& M)
		{
			// Plump square pillow: a squashed superellipsoid, piping round the seam, a button on each face
			const FLinearColor Col = Cush[c];
			const int32 Rg = 14, Sg = 28;
			auto Pt = [&](int32 r, int32 s)
			{
				const float th = PI * r / Rg, ph = 2.f * PI * s / Sg;
				auto Pw = [](float v, float e) { return FMath::Sign(v) * FMath::Pow(FMath::Abs(v), e); };
				const float st = FMath::Sin(th), ct = FMath::Cos(th);
				// X is the thin axis (pillow faces on +-X)
				const float Bulge = 1.f - 0.25f * FMath::Square(FMath::Sin(th)) * FMath::Abs(FMath::Sin(2.f * ph)) * 0.f;
				return FVector(Pw(ct, 0.9f) * 7.f * Bulge, Pw(st, 0.35f) * Pw(FMath::Cos(ph), 0.35f) * 20.5f, Pw(st, 0.35f) * Pw(FMath::Sin(ph), 0.35f) * 16.5f);
			};
			for (int32 r = 0; r < Rg; ++r) for (int32 s = 0; s < Sg; ++s)
			{
				const FVector A = Pt(r, s), Bv = Pt(r, s + 1), Cv = Pt(r + 1, s + 1), D = Pt(r + 1, s);
				auto N = [&](int32 rr, int32 ss)
				{
					const FVector P0 = Pt(FMath::Clamp(rr, 0, Rg), ss);
					FVector Nn = FVector::CrossProduct(Pt(FMath::Clamp(rr + 1, 0, Rg), ss) - Pt(FMath::Clamp(rr - 1, 0, Rg), ss), Pt(rr, ss + 1) - Pt(rr, ss - 1)).GetSafeNormal();
					if (Nn.IsNearlyZero()) Nn = P0.GetSafeNormal();
					return FVector::DotProduct(Nn, P0) < 0.f ? -Nn : Nn;
				};
				const FLinearColor C = Shade(Col, 0.94f + 0.06f * FMath::Abs(FMath::Cos(PI * r / Rg)));
				if (r > 0) M.AddTriN(A, Bv, Cv, N(r, s), N(r, s + 1), N(r + 1, s + 1), C);
				if (r < Rg - 1) M.AddTriN(A, Cv, D, N(r, s), N(r + 1, s + 1), N(r + 1, s), C);
			}
			TArray<FVector> Seam;
			for (int32 s = 0; s < Sg; ++s) Seam.Add(Pt(Rg / 2, s));
			Tube(M, Seam, 0.55f, 6, Shade(Col, 0.75f), true);
			for (const float sx : { -1.f, 1.f }) Sphere(M, FVector(sx * 5.4f, 0.f, 0.f), FVector(0.5f, 1.1f, 1.1f), 4, 10, Shade(Col, 0.7f));
		});
		const FTransform Xf(FQuat(FVector::YAxisVector, -0.25f), FVector(118.f, 505.f + c * 80.f, FT + 64.f));
		Prop(Cushion, TEXT("靠垫"), Xf * House, [](APlanetProp::FSpec& S) { S.Half = FVector(8.f, 21.f, 17.f); S.Mass = 0.45f; S.Bounce = 0.05f; S.Friction = 0.95f; S.Buoyancy = 3.f; });
	}

	// ---- Outside: beach terrace, lawn, entrance
	UStaticMesh* BeachBall = MakeMesh([&](FKit& K, B& M)
	{
		const FLinearColor Cols[6] = { B::VC(230, 50, 50), White, B::VC(40, 120, 220), White, B::VC(250, 200, 40), White };
		Sphere(M, FVector::ZeroVector, FVector(22.f), 18, 36, [&](const FVector& N)
		{
			if (FMath::Abs(N.Z) > 0.95f) return White;
			const int32 Seg = FMath::FloorToInt((FMath::Atan2(N.Y, N.X) + PI) / (2.f * PI) * 6.f) % 6;
			return Cols[Seg];
		});
		Lathe(M, FVector(0.f, 0.f, 0.f), { {3.2f, 21.8f}, {3.f, 22.1f}, {0.f, 22.2f} }, 16, White, false, false);
		Lathe(M, FVector::ZeroVector, { {1.0f, 0.f}, {0.9f, 0.9f}, {0.f, 1.f} }, 10, White, false, false, FQuat(FVector::RightVector, FMath::DegreesToRadians(80.f)) * FQuat(FVector::UpVector, 0.f));
	});
	Prop(BeachBall, TEXT("沙滩球"), HX(FVector(620.f, 140.f, FT + 24.f)), [](APlanetProp::FSpec& S)
	{
		S.bSphere = true; S.Radius = 22.f; S.Mass = 0.13f; S.Bounce = 0.75f; S.Friction = 0.5f; S.Buoyancy = 8.f;
	});
	auto OnGround = [&](const FVector& HouseLocal, float Lift)
	{
		const FVector W = House.TransformPosition(HouseLocal);
		const FVector Dir = (W - GetActorLocation()).GetSafeNormal();
		const FVector P = GetSurfacePoint(Dir) + Dir * Lift;
		return FTransform(FRotationMatrix::MakeFromXZ(FVector::VectorPlaneProject(House.GetUnitAxis(EAxis::X), Dir), Dir).ToQuat(), P);
	};
	UStaticMesh* Football = MakeMesh([&](FKit& K, B& M)
	{
		PlanetShapes::Football(M, FVector::ZeroVector, 11.f, B::VC(246, 246, 240), B::VC(26, 26, 30), B::VC(120, 120, 124));
	});
	Prop(Football, TEXT("足球"), OnGround(FVector(GX + 330.f, 260.f, 0.f), 15.f), [](APlanetProp::FSpec& S)
	{
		S.bSphere = true; S.Radius = 11.f; S.Mass = 0.43f; S.Bounce = 0.6f; S.Friction = 0.6f; S.Buoyancy = 4.f;
	});
	UStaticMesh* Can2 = MakeMesh([&](FKit& K, B& M)
	{
		const FLinearColor Green = B::VC(60, 150, 90), GreenDk = B::VC(44, 116, 70);
		Lathe(M, FVector::ZeroVector, { {9.2f, 0.f}, {10.2f, 0.5f}, {10.5f, 2.f}, {10.3f, 14.f}, {9.6f, 17.5f}, {6.5f, 19.8f}, {2.5f, 20.4f}, {0.f, 20.5f} }, 28,
			[&](int32 i) { return i == 0 ? GreenDk : Green; }, true, false);
		// Fill opening, long spout with a sprinkler rose, carrying handle over the top and a back handle
		Lathe(M, FVector(-3.f, 0.f, 19.4f), { {3.4f, 0.f}, {3.5f, 1.8f}, {3.9f, 2.2f}, {3.1f, 2.3f}, {3.f, 1.5f}, {0.f, 1.5f} }, 18, GreenDk, false, false);
		const FVector S0(8.5f, 0.f, 4.f), S1(17.5f, 0.f, 15.5f);
		Tube(M, { S0, FMath::Lerp(S0, S1, 0.5f), S1 }, 1.1f, 10, Green);
		const FVector SD = (S1 - S0).GetSafeNormal();
		const FQuat SR = FQuat::FindBetweenNormals(FVector::UpVector, SD);
		Lathe(M, S1 - SD * 0.3f, { {1.1f, 0.f}, {2.5f, 1.4f}, {2.7f, 2.f}, {0.f, 2.1f} }, 16, [&](int32 i) { return i == 2 ? B::VC(220, 220, 210) : Green; }, false, true, SR);
		Tube(M, Arc(FVector(-1.5f, 0.f, 19.f), 7.2f, FVector::ForwardVector, FVector::UpVector, 175.f, 20.f, 14), 0.9f, 8, Green);
		Tube(M, { FVector(-10.1f, 0.f, 15.f), FVector(-12.f, 0.f, 11.f), FVector(-11.6f, 0.f, 6.f), FVector(-10.3f, 0.f, 4.f) }, 0.85f, 8, Green);
	});
	Prop(Can2, TEXT("洒水壶"), HX(FVector(GX + 40.f, -405.f, FT + 0.5f), 30.f), [](APlanetProp::FSpec& S)
	{
		S.Half = FVector(15.f, 11.f, 12.f); S.Offset = FVector(4.f, 0.f, 12.f); S.Mass = 3.6f; S.Buoyancy = 1.1f;
	});

	// ---- Garage
	const float Fl = 12.f;
	// Wooden crates: the lid lifts on its back edge; each one has something different bedded in straw.
	// (They and the toolbox stand with the hinge to the wall, so the lid opens away from you.)
	auto CrateBody = [&](int32 Variant)
	{
		return MakeMesh([&, Variant](FKit& K, B& M)
		{
			const FLinearColor Wood = B::VC(196, 156, 104), Dark = B::VC(60, 44, 30), Lining = B::VC(156, 120, 78), Straw = B::VC(226, 200, 124);
			FRandomStream R(23 + Variant);
			// Inner skin: dark through the gaps between the planks from outside, bare wood from above once the lid is up
			K.Box(M, FVector(-24.f, -19.f, 0.6f), FVector(24.f, 19.f, 1.6f), Dark);
			for (const float s : { -1.f, 1.f })
			{
				K.Box(M, FVector(s > 0.f ? 23.6f : -24.f, -19.f, 1.6f), FVector(s > 0.f ? 24.f : -23.6f, 19.f, 34.6f), Dark);
				K.Box(M, FVector(s > 0.f ? 23.2f : -23.6f, -18.6f, 1.6f), FVector(s > 0.f ? 23.6f : -23.2f, 18.6f, 34.6f), Lining);
				K.Box(M, FVector(-24.f, s > 0.f ? 18.6f : -19.f, 1.6f), FVector(24.f, s > 0.f ? 19.f : -18.6f, 34.6f), Dark);
				K.Box(M, FVector(-23.6f, s > 0.f ? 18.2f : -18.6f, 1.6f), FVector(23.6f, s > 0.f ? 18.6f : -18.2f, 34.6f), Lining);
			}
			auto Plank = [&](const FVector& Lo, const FVector& Hi) { RBox(K, M, Lo, Hi, 0.25f, Shade(Wood, R.FRandRange(0.86f, 1.06f))); };
			const float Z[4] = { 0.f, 12.1f, 24.2f, 36.f };
			for (int32 k = 0; k < 3; ++k)
			{
				const float z0 = Z[k] + 0.4f, z1 = Z[k + 1] - 0.4f;
				for (const float s : { -1.f, 1.f })
				{
					Plank(FVector(-22.f, s > 0.f ? 18.8f : -20.f, z0), FVector(22.f, s > 0.f ? 20.f : -18.8f, z1));
					Plank(FVector(s > 0.f ? 23.8f : -25.f, -17.f, z0), FVector(s > 0.f ? 25.f : -23.8f, 17.f, z1));
				}
			}
			// Corner posts, a stencilled arrow and label
			for (const float a : { -1.f, 1.f }) for (const float c : { -1.f, 1.f })
			{
				Plank(FVector(a * 25.f - (a > 0.f ? 3.f : 0.f), c * 20.f - (c > 0.f ? 3.f : 0.f), 0.f), FVector(a * 25.f + (a > 0.f ? 0.f : 3.f), c * 20.f + (c > 0.f ? 0.f : 3.f), 36.f));
			}
			Thin(K, M, FVector(-9.f, 20.02f, 16.f), FVector(9.f, 20.08f, 20.f), Dark);
			Thin(K, M, FVector(14.f, 20.02f, 15.f), FVector(15.5f, 20.08f, 26.f), Dark);
			K.OBox(M, FVector(12.6f, 20.05f, 24.f), FVector(2.2f, 0.03f, 0.75f), FQuat(FVector::YAxisVector, FMath::DegreesToRadians(-45.f)), Dark);
			K.OBox(M, FVector(16.9f, 20.05f, 24.f), FVector(2.2f, 0.03f, 0.75f), FQuat(FVector::YAxisVector, FMath::DegreesToRadians(45.f)), Dark);

			// Straw bedding
			const float Bed = 15.f;
			K.Box(M, FVector(-23.2f, -18.2f, 1.6f), FVector(23.2f, 18.2f, Bed), Straw);
			for (int32 k = 0; k < 60; ++k)
			{
				K.OBox(M, FVector(R.FRandRange(-19.f, 19.f), R.FRandRange(-14.5f, 14.5f), Bed + R.FRandRange(0.f, 0.35f)), FVector(R.FRandRange(2.5f, 4.8f), 0.2f, 0.15f),
					FQuat(FVector::UpVector, R.FRandRange(0.f, PI)) * FQuat(FVector::RightVector, R.FRandRange(-0.14f, 0.14f)), Shade(Straw, R.FRandRange(0.76f, 1.08f)));
			}
			if (Variant == 0)
			{
				// Six jars of jam: strawberry, apricot, blueberry
				const FLinearColor Jam[3] = { B::VC(176, 30, 44), B::VC(236, 150, 40), B::VC(72, 44, 116) };
				for (int32 i = 0; i < 3; ++i) for (const float sy : { -1.f, 1.f })
				{
					const FVector P(-13.f + i * 13.f, sy * 8.f, Bed - 0.6f);
					Lathe(M, P, { {3.2f, 0.f}, {3.8f, 0.4f}, {3.8f, 7.f}, {3.2f, 8.f}, {3.2f, 8.3f} }, 14, Jam[i], true, false);
					Lathe(M, P, { {3.84f, 2.4f}, {3.84f, 5.4f} }, 14, B::VC(246, 240, 226), false, false);
					Lathe(M, P + FVector(0.f, 0.f, 8.2f), { {3.5f, 0.f}, {3.5f, 1.1f}, {3.2f, 1.3f}, {0.f, 1.3f} }, 14, sy > 0.f ? B::VC(214, 176, 76) : B::VC(196, 60, 60), false, false);
				}
			}
			else if (Variant == 1)
			{
				// A coil of hemp rope and an old storm lantern
				const FLinearColor Rope = B::VC(190, 160, 110), Tin = B::VC(46, 92, 78), Wire = B::VC(170, 174, 180);
				for (int32 k = 0; k < 4; ++k)
				{
					Tube(M, Arc(FVector(-10.f, 0.f, Bed + 1.f + k * 2.1f), 8.4f - (k % 2) * 0.7f, FVector::ForwardVector, FVector::RightVector, k * 40.f, k * 40.f + 360.f, 26), 1.15f, 6, Shade(Rope, k % 2 ? 0.92f : 1.f), true);
				}
				Tube(M, { FVector(-10.f, 8.f, Bed + 8.f), FVector(-6.f, 11.f, Bed + 6.f), FVector(-1.f, 12.5f, Bed + 1.f) }, 1.15f, 6, Rope);
				const FVector L(12.f, 1.f, Bed - 0.4f);
				Lathe(M, L, { {4.f, 0.f}, {4.4f, 0.5f}, {4.4f, 2.f}, {3.f, 2.7f} }, 16, Tin, true, false);
				Lathe(M, L, { {2.8f, 2.7f}, {3.7f, 5.f}, {3.7f, 9.f}, {2.6f, 11.4f} }, 16, B::VC(250, 240, 190), false, false);
				Lathe(M, L, { {3.f, 11.4f}, {3.4f, 12.f}, {2.f, 13.6f}, {0.8f, 14.2f}, {0.f, 14.2f} }, 16, Tin, false, false);
				Lathe(M, L + FVector(0.f, 0.f, 4.f), { {0.5f, 0.f}, {0.35f, 2.2f}, {0.f, 3.2f} }, 8, B::VC(250, 170, 60), false, false);   // the flame
				for (const float sy : { -1.f, 1.f }) Tube(M, { L + FVector(0.f, sy * 4.1f, 2.f), L + FVector(0.f, sy * 4.3f, 7.f), L + FVector(0.f, sy * 3.5f, 12.f) }, 0.18f, 5, Wire);
				Tube(M, Arc(L + FVector(0.f, 0.f, 12.f), 3.5f, FVector::RightVector, FVector::UpVector, 0.f, 180.f, 14), 0.18f, 5, Wire);
			}
			else
			{
				// Apples, oranges and a bottle of grape juice
				const FLinearColor Fruit[2] = { B::VC(196, 32, 38), B::VC(240, 140, 26) };
				const FVector2D At[7] = { FVector2D(-17.f, -11.f), FVector2D(-7.f, -12.f), FVector2D(3.f, -11.f), FVector2D(13.f, -12.f), FVector2D(-15.f, -1.5f), FVector2D(-5.f, -2.5f), FVector2D(17.f, -2.f) };
				for (int32 i = 0; i < 7; ++i)
				{
					const FVector P(At[i].X, At[i].Y, Bed + 3.6f);
					Sphere(M, P, FVector(4.6f, 4.6f, 4.3f), 10, 16, Shade(Fruit[i % 2], R.FRandRange(0.9f, 1.05f)));
					if (i % 2 == 0) Tube(M, { P + FVector(0.f, 0.f, 3.6f), P + FVector(0.3f, 0.2f, 5.4f) }, 0.2f, 5, B::VC(92, 62, 32));
				}
				const FQuat Lie(FVector::RightVector, FMath::DegreesToRadians(90.f));
				const FVector Bt(-16.f, 10.f, Bed + 3.6f);
				Lathe(M, Bt, { {3.3f, 0.f}, {3.8f, 0.5f}, {3.8f, 17.f}, {1.5f, 22.5f}, {1.5f, 27.f}, {1.75f, 27.2f}, {1.75f, 28.2f} }, 16, B::VC(40, 70, 46), true, true, Lie);
				Lathe(M, Bt, { {3.84f, 5.f}, {3.84f, 14.f} }, 16, B::VC(240, 232, 212), false, false, Lie);
				Lathe(M, Bt, { {3.87f, 7.f}, {3.87f, 9.5f} }, 16, B::VC(110, 40, 90), false, false, Lie);
			}
		});
	};
	UStaticMesh* CrateLid = MakeMesh([&](FKit& K, B& M)
	{
		const FLinearColor Wood = B::VC(196, 156, 104);
		FRandomStream R(41);
		for (int32 k = 0; k < 4; ++k)
		{
			const float y0 = -18.6f + k * 9.3f + 0.25f, y1 = -18.6f + (k + 1) * 9.3f - 0.25f;
			RBox(K, M, FVector(-23.6f, y0, 34.9f), FVector(23.6f, y1, 36.3f), 0.25f, Shade(Wood, R.FRandRange(0.86f, 1.06f)));
			for (const float x : { -15.f, 15.f }) Thin(K, M, FVector(x - 0.3f, (y0 + y1) * 0.5f - 0.3f, 36.3f), FVector(x + 0.3f, (y0 + y1) * 0.5f + 0.3f, 36.38f), B::VC(70, 70, 74));   // nail heads
		}
		// Two battens underneath hold the planks together
		for (const float x : { -15.f, 15.f }) RBox(K, M, FVector(x - 2.2f, -17.6f, 33.9f), FVector(x + 2.2f, 17.6f, 34.9f), 0.25f, Shade(Wood, 0.8f));
	});
	auto CrateSpec = [&](const TCHAR* Inside)
	{
		return [&, Inside](APlanetProp::FSpec& S)
		{
			S.Half = FVector(25.f, 20.f, 18.f); S.Offset = FVector(0.f, 0.f, 18.f); S.Mass = 13.f; S.Friction = 0.9f; S.Buoyancy = 1.3f;
			S.bLidOnTop = true;
			S.Parts = { Hinge(CrateLid, FVector(0.f, -18.6f, 36.f), FVector::XAxisVector, 96.f) };
			Opens(S, TEXT("掀开箱盖"), TEXT("盖上箱盖"), Inside, 0.7f);
		};
	};
	Prop(CrateBody(0), TEXT("木箱"), GXf(FVector(-575.f, 125.f, Fl + 0.5f), -90.f), CrateSpec(TEXT("木箱里垫着稻草，码着六罐果酱：草莓、杏子和蓝莓。")));
	Prop(CrateBody(1), TEXT("木箱"), GXf(FVector(-575.f, 125.f, Fl + 37.f), -96.f), CrateSpec(TEXT("木箱里垫着稻草，放着一卷麻绳和一盏老式提灯。")));
	Prop(CrateBody(2), TEXT("木箱"), GXf(FVector(-515.f, 130.f, Fl + 0.5f), -85.f), CrateSpec(TEXT("木箱里垫着稻草，有几个苹果和橙子，还有一瓶葡萄汁。")));

	// Cardboard boxes: four flaps under a strip of tape, books packed in kraft paper inside
	const FLinearColor CardCol = B::VC(198, 160, 110), CardTape = B::VC(214, 178, 120);
	UStaticMesh* Carton = MakeMesh([&](FKit& K, B& M)
	{
		const float Wl = 0.5f, Top = 27.6f;
		K.Box(M, FVector(-20.f, -15.f, 0.f), FVector(20.f, 15.f, Wl), CardCol);
		for (const float s : { -1.f, 1.f })
		{
			K.Box(M, FVector(-20.f, s > 0.f ? 15.f - Wl : -15.f, Wl), FVector(20.f, s > 0.f ? 15.f : -15.f + Wl, Top), CardCol);
			K.Box(M, FVector(s > 0.f ? 20.f - Wl : -20.f, -15.f + Wl, Wl), FVector(s > 0.f ? 20.f : -20.f + Wl, 15.f - Wl, Top), CardCol);
			// Packing tape down both ends
			K.Box(M, FVector(s * 20.f - (s > 0.f ? 0.f : 0.08f), -2.6f, 20.f), FVector(s * 20.f + (s > 0.f ? 0.08f : 0.f), 2.6f, Top), CardTape);
		}
		// Shipping label with a barcode, "this way up" arrows
		Thin(K, M, FVector(4.f, 15.f, 12.f), FVector(16.f, 15.06f, 21.f), White);
		for (int32 k = 0; k < 14; ++k) if (k % 3 != 1) Thin(K, M, FVector(5.f + k * 0.55f, 15.04f, 13.f), FVector(5.25f + k * 0.55f + (k % 4 == 0 ? 0.2f : 0.f), 15.09f, 16.f), B::VC(20, 20, 20));
		for (int32 k = 0; k < 3; ++k) Thin(K, M, FVector(5.f, 15.04f, 17.f + k * 1.2f), FVector(14.f - k * 2.5f, 15.09f, 17.5f + k * 1.2f), B::VC(60, 60, 60));
		for (const float x : { -14.f, -9.f })
		{
			Thin(K, M, FVector(x - 0.35f, 15.f, 18.f), FVector(x + 0.35f, 15.06f, 23.f), B::VC(30, 30, 30));
			K.OBox(M, FVector(x - 0.9f, 15.03f, 22.4f), FVector(1.1f, 0.03f, 0.3f), FQuat(FVector::YAxisVector, FMath::DegreesToRadians(-45.f)), B::VC(30, 30, 30));
			K.OBox(M, FVector(x + 0.9f, 15.03f, 22.4f), FVector(1.1f, 0.03f, 0.3f), FQuat(FVector::YAxisVector, FMath::DegreesToRadians(45.f)), B::VC(30, 30, 30));
		}
		// Inside: crumpled kraft paper, two stacks of books, a small parcel
		const FLinearColor Kraft = B::VC(206, 178, 132), Paper = B::VC(240, 234, 220);
		K.Box(M, FVector(-19.5f, -14.5f, Wl), FVector(19.5f, 14.5f, 9.f), Kraft);
		for (int32 k = 0; k < 9; ++k) K.Blob(M, FVector(-17.f + k * 4.2f, (k % 2 ? 11.5f : -11.5f), 9.5f), FVector(3.2f, 2.6f, 1.7f), Shade(Kraft, k % 3 ? 1.04f : 0.92f), 1, 0.3f);
		auto Volume = [&](const FVector& C, float YawDeg, const FLinearColor& Cover)
		{
			const FQuat Q = FQuat(FVector::UpVector, FMath::DegreesToRadians(YawDeg));
			K.OBox(M, C, FVector(7.5f, 10.5f, 1.3f), Q, Cover);
			K.OBox(M, C + Q.RotateVector(FVector(0.2f, 0.f, 0.f)), FVector(7.4f, 10.62f, 1.06f), Q, Paper);
		};
		const FLinearColor Covers[6] = { B::VC(180, 60, 60), B::VC(40, 60, 110), B::VC(70, 140, 90), B::VC(220, 180, 70), B::VC(120, 70, 140), B::VC(60, 60, 66) };
		const float Yaws[6] = { 2.f, -5.f, 4.f, -2.f, 6.f, -3.f };
		for (int32 k = 0; k < 4; ++k) Volume(FVector(-9.8f, 0.f, 10.3f + k * 2.6f), Yaws[k], Covers[k]);
		for (int32 k = 0; k < 2; ++k) Volume(FVector(9.8f, 0.f, 10.3f + k * 2.6f), Yaws[k + 4], Covers[k + 4]);
		K.OBox(M, FVector(-9.5f, -1.f, 20.75f), FVector(4.6f, 3.2f, 0.05f), FQuat(FVector::UpVector, 0.3f), B::VC(246, 246, 240));   // a postcard on top
		K.OBox(M, FVector(-9.5f, -1.f, 20.8f), FVector(3.9f, 2.5f, 0.05f), FQuat(FVector::UpVector, 0.3f), B::VC(120, 180, 220));
		RBox(K, M, FVector(4.f, -5.f, 14.2f), FVector(15.f, 4.f, 19.f), 0.3f, B::VC(244, 244, 240));                             // the small parcel
		Thin(K, M, FVector(8.8f, -5.02f, 14.2f), FVector(10.2f, 4.02f, 19.05f), B::VC(210, 60, 60));
	});
	auto CartonFlap = [&](bool bOuter, float Sign)
	{
		return MakeMesh([&, bOuter, Sign](FKit& K, B& M)
		{
			if (bOuter)
			{
				// Long flaps meet along the middle; each carries half of the cut tape
				K.Box(M, FVector(-20.f, Sign > 0.f ? 0.05f : -15.f, 27.6f), FVector(20.f, Sign > 0.f ? 15.f : -0.05f, 28.f), CardCol);
				Thin(K, M, FVector(-20.05f, Sign > 0.f ? 0.05f : -2.6f, 28.f), FVector(20.05f, Sign > 0.f ? 2.6f : -0.05f, 28.08f), CardTape);
			}
			else
			{
				K.Box(M, FVector(Sign > 0.f ? 5.f : -19.5f, -14.5f, 27.15f), FVector(Sign > 0.f ? 19.5f : -5.f, 14.5f, 27.55f), Shade(CardCol, 0.94f));
			}
		});
	};
	UStaticMesh* FlapYP = CartonFlap(true, 1.f);
	UStaticMesh* FlapYN = CartonFlap(true, -1.f);
	UStaticMesh* FlapXP = CartonFlap(false, 1.f);
	UStaticMesh* FlapXN = CartonFlap(false, -1.f);
	auto CartonSpec = [&](APlanetProp::FSpec& S)
	{
		S.Half = FVector(20.f, 15.f, 14.f); S.Offset = FVector(0.f, 0.f, 14.f); S.Mass = 4.2f; S.Friction = 0.8f; S.Buoyancy = 1.3f;
		S.bLidOnTop = true;
		// The two long flaps fold out first, then the short ones under them
		S.Parts = {
			Hinge(FlapYP, FVector(0.f, 15.f, 27.8f), FVector::XAxisVector, -125.f, 0.f, 0.65f),
			Hinge(FlapYN, FVector(0.f, -15.f, 27.8f), FVector::XAxisVector, 125.f, 0.f, 0.65f),
			Hinge(FlapXP, FVector(19.5f, 0.f, 27.5f), FVector::YAxisVector, 112.f, 0.35f, 1.f),
			Hinge(FlapXN, FVector(-19.5f, 0.f, 27.5f), FVector::YAxisVector, -112.f, 0.35f, 1.f) };
		Opens(S, TEXT("拆开纸箱"), TEXT("合上纸箱"), TEXT("纸箱里垫着牛皮纸，装着六本书、一张明信片和一个小包裹。"), 0.9f);
	};
	Prop(Carton, TEXT("纸箱"), GXf(FVector(-380.f, -110.f, Fl + 0.5f), 5.f), CartonSpec);
	Prop(Carton, TEXT("纸箱"), GXf(FVector(-334.f, -112.f, Fl + 0.5f), -8.f), CartonSpec);
	Prop(Carton, TEXT("纸箱"), GXf(FVector(-358.f, -110.f, Fl + 29.f), 14.f), CartonSpec);

	// Steel toolbox: a hollow tray of tools, the lid and its handle swing up on the rear hinge
	const FLinearColor BoxRed = B::VC(196, 36, 36), BoxRedDk = B::VC(150, 26, 26), BoxMetal = B::VC(190, 194, 200);
	UStaticMesh* Toolbox = MakeMesh([&](FKit& K, B& M)
	{
		RBox(K, M, FVector(-20.f, -11.f, 0.6f), FVector(20.f, 11.f, 1.6f), 0.3f, BoxRed);
		for (const float s : { -1.f, 1.f })
		{
			RBox(K, M, FVector(-20.f, s > 0.f ? 10.2f : -11.f, 0.6f), FVector(20.f, s > 0.f ? 11.f : -10.2f, 12.f), 0.3f, BoxRed);
			RBox(K, M, FVector(s > 0.f ? 19.2f : -20.f, -11.f, 0.6f), FVector(s > 0.f ? 20.f : -19.2f, 11.f, 12.f), 0.3f, BoxRed);
			// Pressed ribs round the outside
			for (const float z : { 4.f, 8.f })
			{
				K.Box(M, FVector(-19.f, s > 0.f ? 11.f : -11.1f, z), FVector(19.f, s > 0.f ? 11.1f : -11.f, z + 0.5f), BoxRedDk);
				K.Box(M, FVector(s > 0.f ? 20.f : -20.1f, -10.f, z), FVector(s > 0.f ? 20.1f : -20.f, 10.f, z + 0.5f), BoxRedDk);
			}
		}
		for (const float x : { -18.f, 18.f }) for (const float y : { -9.f, 9.f }) RBox(K, M, FVector(x - 1.2f, y - 1.2f, 0.f), FVector(x + 1.2f, y + 1.2f, 0.8f), 0.3f, Black);
		for (const float x : { -12.f, 12.f }) RBox(K, M, FVector(x - 1.6f, 11.f, 8.5f), FVector(x + 1.6f, 11.6f, 12.f), 0.2f, BoxMetal);   // latch plates
		Tube(M, { FVector(-19.f, -11.3f, 12.f), FVector(19.f, -11.3f, 12.f) }, 0.4f, 6, BoxMetal);                                          // rear hinge

		// The tools, lying on the bottom
		const float Z0 = 1.6f;
		const FLinearColor Hickory = B::VC(190, 140, 86), Chrome = B::VC(206, 210, 216);
		// Claw hammer
		Tube(M, { FVector(-16.f, -6.4f, Z0 + 1.1f), FVector(5.f, -6.4f, Z0 + 1.1f) }, 0.85f, 8, Hickory);
		Tube(M, { FVector(-16.f, -6.4f, Z0 + 1.1f), FVector(-8.5f, -6.4f, Z0 + 1.1f) }, 1.05f, 8, Black);
		RBox(K, M, FVector(4.6f, -8.6f, Z0), FVector(7.4f, -4.4f, Z0 + 2.6f), 0.3f, Chrome);
		Lathe(M, FVector(6.f, -4.4f, Z0 + 1.3f), { {1.1f, 0.f}, {1.3f, 0.5f}, {1.3f, 1.6f} }, 10, Chrome, false, true, FQuat(FVector::ForwardVector, FMath::DegreesToRadians(-90.f)));
		for (const float sx : { -1.f, 1.f }) K.OBox(M, FVector(6.f + sx * 0.7f, -9.6f, Z0 + 1.3f), FVector(0.45f, 1.2f, 0.5f), FQuat(FVector::UpVector, sx * 0.2f), Chrome);
		// Two screwdrivers
		const FLinearColor Grips[2] = { B::VC(240, 190, 40), B::VC(40, 100, 190) };
		const FQuat AlongX(FVector::RightVector, FMath::DegreesToRadians(90.f));
		for (int32 i = 0; i < 2; ++i)
		{
			const float y = -2.6f + i * 2.9f;
			Lathe(M, FVector(-17.5f + i * 2.f, y, Z0 + 1.25f), { {0.8f, 0.f}, {1.25f, 0.6f}, {1.25f, 6.f}, {0.7f, 7.6f} }, 10, Grips[i], true, true, AlongX);
			Tube(M, { FVector(-10.f + i * 2.f, y, Z0 + 1.25f), FVector(1.f + i * 2.f, y, Z0 + 1.25f) }, 0.3f, 6, Chrome);
		}
		// Adjustable spanner
		K.OBox(M, FVector(-3.f, 6.6f, Z0 + 0.4f), FVector(8.5f, 0.95f, 0.38f), FQuat(FVector::UpVector, 0.07f), Chrome);
		for (const float sx : { -1.f, 1.f })
		{
			const FVector E = FVector(-3.f, 6.6f, Z0 + 0.4f) + FQuat(FVector::UpVector, 0.07f).RotateVector(FVector(sx * 9.6f, 0.f, 0.f));
			Tube(M, Arc(E, 1.5f, FVector(sx, 0.f, 0.f), FVector::RightVector, 40.f, 320.f, 12), 0.5f, 6, Chrome);
		}
		// Pliers
		Tube(M, { FVector(18.f, 2.6f, Z0 + 0.6f), FVector(13.f, 4.2f, Z0 + 0.6f), FVector(11.f, 4.9f, Z0 + 0.6f) }, 0.6f, 6, BoxRed);
		Tube(M, { FVector(18.f, 7.4f, Z0 + 0.6f), FVector(13.f, 5.8f, Z0 + 0.6f), FVector(11.f, 5.1f, Z0 + 0.6f) }, 0.6f, 6, BoxRed);
		K.OBox(M, FVector(9.f, 5.f, Z0 + 0.6f), FVector(2.2f, 0.9f, 0.5f), FQuat::Identity, Chrome);
		Lathe(M, FVector(10.6f, 5.f, Z0 + 0.6f), { {0.7f, 0.f}, {0.7f, 0.6f}, {0.f, 0.65f} }, 10, Shade(Chrome, 0.8f), false, false);
		// Tape measure and a few loose nuts
		RBox(K, M, FVector(11.f, -9.4f, Z0), FVector(17.f, -3.6f, Z0 + 3.4f), 0.5f, B::VC(240, 200, 40));
		Lathe(M, FVector(14.f, -6.5f, Z0 + 3.4f), { {1.9f, 0.f}, {1.9f, 0.12f}, {0.f, 0.12f} }, 14, Black, false, false);
		Thin(K, M, FVector(10.2f, -9.f, Z0 + 0.2f), FVector(11.f, -7.6f, Z0 + 0.9f), Chrome);
		const FVector2D Nuts[5] = { FVector2D(0.f, 2.6f), FVector2D(3.f, 1.f), FVector2D(8.f, -1.f), FVector2D(-7.f, 3.4f), FVector2D(15.5f, 0.2f) };
		for (const FVector2D& Nt : Nuts) Lathe(M, FVector(Nt.X, Nt.Y, Z0), { {0.4f, 0.f}, {0.75f, 0.f}, {0.75f, 0.5f}, {0.4f, 0.5f} }, 6, Shade(Chrome, 0.85f), false, false);
	});
	UStaticMesh* ToolboxLid = MakeMesh([&](FKit& K, B& M)
	{
		RBox(K, M, FVector(-20.2f, -11.2f, 12.f), FVector(20.2f, 11.2f, 15.2f), 0.6f, BoxRedDk);
		RBox(K, M, FVector(-17.f, -8.f, 15.2f), FVector(17.f, 8.f, 16.f), 0.4f, BoxRedDk);
		Thin(K, M, FVector(-18.6f, -9.6f, 11.92f), FVector(18.6f, 9.6f, 12.02f), Shade(BoxRedDk, 0.7f));   // the pressed panel inside the lid
		for (const float x : { -12.f, 12.f }) RBox(K, M, FVector(x - 0.9f, 11.2f, 12.2f), FVector(x + 0.9f, 11.9f, 15.5f), 0.2f, BoxMetal);
		// Folding handle with a rubber grip
		Tube(M, { FVector(-10.f, 0.f, 16.f), FVector(-9.5f, 0.f, 19.5f), FVector(-8.f, 0.f, 21.f), FVector(8.f, 0.f, 21.f), FVector(9.5f, 0.f, 19.5f), FVector(10.f, 0.f, 16.f) }, 0.75f, 8, BoxMetal);
		Tube(M, { FVector(-6.f, 0.f, 21.f), FVector(6.f, 0.f, 21.f) }, 1.3f, 10, Black);
	});
	const float BX = -GarDepth + WT;
	Prop(Toolbox, TEXT("工具箱"), GXf(FVector(BX + 42.f, -80.f, Fl + 92.5f), -90.f), [&](APlanetProp::FSpec& S)
	{
		S.Half = FVector(20.f, 11.f, 11.f); S.Offset = FVector(0.f, 0.f, 11.f); S.Mass = 7.8f;
		S.bLidOnTop = true;
		S.Parts = { Hinge(ToolboxLid, FVector(0.f, -11.3f, 12.f), FVector::XAxisVector, 105.f) };
		Opens(S, TEXT("打开工具箱"), TEXT("合上工具箱"), TEXT("工具箱里有：羊角锤、活动扳手、两把螺丝刀、一把钳子、一个卷尺和几颗螺母。"), 0.6f);
	});
	UStaticMesh* Basketball = MakeMesh([&](FKit& K, B& M)
	{
		const float R = 12.f;
		const FLinearColor Seam = B::VC(34, 26, 22);
		Sphere(M, FVector::ZeroVector, FVector(R), 26, 44, B::VC(206, 98, 36));
		// Eight raised rubber seams: two great circles and two curved ones
		const float Rs = R + 0.02f;
		Tube(M, Arc(FVector::ZeroVector, Rs, FVector::YAxisVector, FVector::ZAxisVector, 0.f, 360.f, 64), 0.22f, 5, Seam);
		Tube(M, Arc(FVector::ZeroVector, Rs, FVector::XAxisVector, FVector::YAxisVector, 0.f, 360.f, 64), 0.22f, 5, Seam);
		for (int32 s = -1; s <= 1; s += 2)
		{
			const float Ring = R * 0.72f, Off = FMath::Sqrt(Rs * Rs - Ring * Ring);
			Tube(M, Arc(FVector(0.f, s * Off, 0.f), Ring, FVector::XAxisVector, FVector::ZAxisVector, 0.f, 360.f, 48), 0.22f, 5, Seam);
		}
	});
	Prop(Basketball, TEXT("篮球"), GXf(FVector(-260.f, 20.f, Fl + 13.f)), [](APlanetProp::FSpec& S)
	{
		S.bSphere = true; S.Radius = 12.f; S.Mass = 0.62f; S.Bounce = 0.78f; S.Friction = 0.7f; S.Buoyancy = 3.f;
	});
	UStaticMesh* Bucket = MakeMesh([&](FKit& K, B& M)
	{
		const FLinearColor Blue = B::VC(56, 116, 196), Wire = B::VC(170, 174, 180);
		Lathe(M, FVector::ZeroVector, { {11.6f, 0.f}, {12.3f, 0.4f}, {12.4f, 1.f}, {14.9f, 26.8f}, {15.6f, 27.3f}, {15.6f, 28.f}, {14.9f, 28.f}, {14.3f, 27.4f}, {11.7f, 1.4f}, {0.f, 1.4f} }, 32,
			[&](int32 i) { return i >= 4 && i <= 6 ? Shade(Blue, 0.85f) : Blue; }, true, false);
		for (const float z : { 8.f, 19.f }) Tube(M, Arc(FVector(0.f, 0.f, z), 12.45f + (z - 1.f) / 25.8f * 2.5f + 0.15f, FVector::ForwardVector, FVector::RightVector, 0.f, 360.f, 32), 0.3f, 5, Shade(Blue, 0.9f), true);
		// Ears and the wire bail with a grip
		for (const float s : { -1.f, 1.f }) RBox(K, M, FVector(s * 15.6f - 0.8f, -1.6f, 23.5f), FVector(s * 15.6f + 0.8f, 1.6f, 27.f), 0.3f, Shade(Blue, 0.85f));
		Tube(M, Arc(FVector(0.f, 0.f, 25.5f), 15.9f, FVector::ForwardVector, FVector::UpVector, 0.f, 180.f, 24), 0.22f, 5, Wire);
		Tube(M, { FVector(-4.f, 0.f, 41.f), FVector(4.f, 0.f, 41.f) }, 0.9f, 8, B::VC(30, 30, 32));
	});
	Prop(Bucket, TEXT("水桶"), GXf(FVector(-200.f, -150.f, Fl + 0.5f)), [](APlanetProp::FSpec& S) { S.Half = FVector(15.f, 15.f, 14.f); S.Offset = FVector(0.f, 0.f, 14.f); S.Mass = 0.85f; S.Buoyancy = 2.f; });
	UStaticMesh* Cone = MakeMesh([&](FKit& K, B& M)
	{
		const FLinearColor Orange = B::VC(250, 104, 28), Reflect = B::VC(240, 240, 236), Rubber = B::VC(36, 36, 38);
		RoundSlab(M, FVector2D(17.f, 17.f), 3.f, 0.f, 2.4f, 4, Rubber);
		Lathe(M, FVector::ZeroVector, { {12.8f, 2.4f}, {12.3f, 3.2f}, {11.5f, 5.f}, {8.25f, 20.f}, {6.95f, 26.f}, {5.65f, 32.f}, {4.78f, 36.f}, {2.4f, 47.f}, {1.8f, 48.6f}, {0.f, 49.f} }, 28,
			[&](int32 i) { return (i == 3 || i == 5) ? Reflect : Orange; }, false, false);
	});
	for (const float y : { -175.f, 175.f })
	{
		Prop(Cone, TEXT("路锥"), GXf(FVector(140.f, y, 3.f)), [](APlanetProp::FSpec& S) { S.Half = FVector(17.f, 17.f, 24.5f); S.Offset = FVector(0.f, 0.f, 24.5f); S.Mass = 1.6f; S.Friction = 0.9f; });
	}

	// Everyday things: kitchenware, food, stationery, shoes, tools, beach things (PlanetHomeItems.cpp)
	SpawnEverydayItems(VertexMat);
}
