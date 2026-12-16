// Everyday things around the villa: kitchenware and food, things on the dining and coffee tables, a guitar,
// bedside things, desk and shelf stationery, shoes and an umbrella by the door, tools on the garage bench and
// beach things on the terrace. Each is a small physics prop modelled in code (see PlanetHomeProps.cpp for the
// helpers it shares), with what it is made of, what it weighs, whether it breaks, and what E does with it.
//
// Also here: which room a point is in (for the API's room filters and the rooms command).

#include "PlanetWorld.h"
#include "PlanetInteract.h"
#include "PlanetHomeKit.h"
#include "PlanetMeshShapes.h"

#include "Engine/StaticMesh.h"
#include "Engine/World.h"

namespace PlanetItemsDetail
{
	template <typename T>
	T* SpawnItem(UWorld* World, TArray<TObjectPtr<AActor>>& Out)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Params.ObjectFlags |= RF_Transient;
		T* A = World->SpawnActor<T>(T::StaticClass(), FTransform::Identity, Params);
		if (A) Out.Add(A);
		return A;
	}

	FQuat YawOf(float Deg) { return FQuat(FVector::UpVector, FMath::DegreesToRadians(Deg)); }

	struct FRoomInfo { const TCHAR* Key; const TCHAR* Name; int32 LightZone; };
	static const FRoomInfo Rooms[] = {
		{ TEXT("kitchen"),  TEXT("厨房"),     0 },
		{ TEXT("hall"),     TEXT("门厅"),     0 },
		{ TEXT("stairs"),   TEXT("楼梯"),     0 },
		{ TEXT("dining"),   TEXT("餐厅"),     1 },
		{ TEXT("living"),   TEXT("客厅"),     1 },
		{ TEXT("bedroom"),  TEXT("卧室"),     2 },
		{ TEXT("study"),    TEXT("书房"),     2 },
		{ TEXT("terrace"),  TEXT("二楼露台"), -1 },
		{ TEXT("roof"),     TEXT("屋顶"),     -1 },
		{ TEXT("garage"),   TEXT("车库"),     3 },
		{ TEXT("driveway"), TEXT("车道"),     -1 },
		{ TEXT("beach"),    TEXT("海边露台"), -1 },
		{ TEXT("yard"),     TEXT("院子"),     -1 },
		{ TEXT("outdoors"), TEXT("野外"),     -1 },
	};
}

// ==========================================================================================
// Rooms
// ==========================================================================================

int32 APlanetWorld::NumRooms()
{
	return UE_ARRAY_COUNT(PlanetItemsDetail::Rooms);
}

FString APlanetWorld::RoomKey(int32 Index)
{
	return PlanetItemsDetail::Rooms[FMath::Clamp(Index, 0, NumRooms() - 1)].Key;
}

FString APlanetWorld::RoomName(int32 Index)
{
	return PlanetItemsDetail::Rooms[FMath::Clamp(Index, 0, NumRooms() - 1)].Name;
}

int32 APlanetWorld::RoomLightZone(int32 Index)
{
	return PlanetItemsDetail::Rooms[FMath::Clamp(Index, 0, NumRooms() - 1)].LightZone;
}

int32 APlanetWorld::FindRoom(const FString& KeyOrName)
{
	const FString Want = KeyOrName.TrimStartAndEnd();
	for (int32 i = 0; i < NumRooms(); ++i)
	{
		if (Want.Equals(PlanetItemsDetail::Rooms[i].Key, ESearchCase::IgnoreCase) || Want == PlanetItemsDetail::Rooms[i].Name) return i;
	}
	// A few other words people use
	static const TPair<const TCHAR*, int32> Alias[] = {
		{ TEXT("门口"), 1 }, { TEXT("玄关"), 1 }, { TEXT("entrance"), 1 }, { TEXT("饭厅"), 3 }, { TEXT("起居室"), 4 },
		{ TEXT("卧房"), 5 }, { TEXT("bed"), 5 }, { TEXT("office"), 6 }, { TEXT("露台"), 7 }, { TEXT("车房"), 9 },
		{ TEXT("海边"), 11 }, { TEXT("沙滩"), 11 }, { TEXT("terrace_beach"), 11 }, { TEXT("花园"), 12 }, { TEXT("garden"), 12 },
	};
	for (const TPair<const TCHAR*, int32>& A : Alias) if (Want.Equals(A.Key, ESearchCase::IgnoreCase)) return A.Value;
	return INDEX_NONE;
}

int32 APlanetWorld::RoomAt(const FVector& WorldPos) const
{
	using namespace PlanetHomeDetail;
	if (bHasHome)
	{
		const FVector L = GetHouseXf().InverseTransformPosition(WorldPos);
		const bool bInFootprint = L.X > -GX - 5.f && L.X < GX + 5.f && L.Y > -GY - 5.f && L.Y < GY + 5.f;
		if (bInFootprint && L.Z > RoofZ - 5.f && L.Z < RoofZ + 300.f) return 8;                 // roof
		if (bInFootprint && L.Z > SlabZ - 5.f && L.Z < RoofZ)
		{
			if (L.Y > UY1 - WT) return 7;                                                     // terrace
			return L.Y > -262.f ? 5 : 6;                                                      // bedroom / study (the low shelf on the line is the study's)
		}
		if (bInFootprint && L.Z > -50.f && L.Z <= SlabZ)
		{
			if (L.X < StX1 && L.Y > StY0 && L.Y < StY1 && L.Z > FT + 20.f) return 2;         // stairs
			if (L.Y < -380.f) return 0;                                                       // kitchen
			if (L.Y < 60.f) return 1;                                                         // hall
			return L.Y < 400.f ? 3 : 4;                                                       // dining / living
		}
		if (L.X >= DX0 - 5.f && L.X <= DX1 + 30.f && L.Y >= DY0 - 30.f && L.Y <= DY1 + 30.f && L.Z > -100.f && L.Z < 400.f) return 11;
		const FVector G = GetGarageXf().InverseTransformPosition(WorldPos);
		if (G.X > -GarDepth - 5.f && G.X < 5.f && FMath::Abs(G.Y) < GarHalfW + 5.f && G.Z > -50.f && G.Z < GarWallTop + 30.f) return 9;
		if (G.X >= 5.f && G.X < 720.f && FMath::Abs(G.Y) < GarHalfW + 60.f && G.Z > -100.f && G.Z < 400.f) return 10;
		if (FVector::Dist(WorldPos, GetHouseXf().GetLocation()) < 2600.f) return 12;
	}
	return 13;
}

// ==========================================================================================
// The things
// ==========================================================================================

void APlanetWorld::SpawnEverydayItems(UMaterialInterface* VertexMat)
{
	using namespace PlanetHomeDetail;
	using namespace PlanetShapes;
	using namespace PlanetItemsDetail;
	UWorld* World = GetWorld();
	if (!World) return;

	const FTransform HouseXf = GetHouseXf();
	const FTransform GarageXf = GetGarageXf();
	auto InHouse = [&](const FVector& L, float YawDeg = 0.f) { return FTransform(YawOf(YawDeg), L) * HouseXf; };
	auto InGarage = [&](const FVector& L, float YawDeg = 0.f) { return FTransform(YawOf(YawDeg), L) * GarageXf; };

	int32 ItemMeshes = 0;
	auto Mesh = [&](TFunctionRef<void(FKit&, B&)> Fn)
	{
		FKit K;
		Fn(K, K.Body);
		return K.Body.Build(this, MakeUniqueObjectName(this, UStaticMesh::StaticClass(), *FString::Printf(TEXT("SM_Item%d"), ItemMeshes++)), VertexMat, false);
	};
	auto Item = [&](UStaticMesh* M, const TCHAR* Name, const TCHAR* Category, const TCHAR* Made, const TCHAR* Desc, const FTransform& Xf,
		TFunctionRef<void(APlanetProp::FSpec&)> Setup)
	{
		APlanetProp::FSpec S;
		S.Mesh = M;
		S.Material = VertexMat;
		S.Name = Name;
		S.Category = Category;
		S.MaterialName = Made;
		S.Desc = Desc;
		Setup(S);
		APlanetProp* P = SpawnItem<APlanetProp>(World, HomeInteractables);
		P->Init(this, S, Xf);
		return P;
	};
	// A box body resting on its base: half size and mass
	auto BoxOn = [](float HX, float HY, float HZ, float Kg, float XOff = 0.f)
	{
		return [=](APlanetProp::FSpec& S) { S.Half = FVector(HX, HY, HZ); S.Offset = FVector(XOff, 0.f, HZ); S.Mass = Kg; };
	};
	auto Act = [](APlanetProp::FSpec& S, const TCHAR* Verb, TArray<FString> Lines)
	{
		S.UseKind = EPlanetPropUse::Action;
		S.UseVerb = Verb;
		S.UseLines = MoveTemp(Lines);
	};
	auto Toggle = [](APlanetProp::FSpec& S, const TCHAR* On, const TCHAR* Off, const TCHAR* OnLine, const TCHAR* OffLine)
	{
		S.UseKind = EPlanetPropUse::Action;
		S.bUseToggles = true;
		S.UseVerb = On;
		S.UseVerbOff = Off;
		S.UseLines = { OnLine, OffLine };
	};
	auto Shade = [](const FLinearColor& C, float F) { return FLinearColor(C.R * F, C.G * F, C.B * F, C.A); };
	auto Thin = [](FKit& K, B& M, const FVector& Lo, const FVector& Hi, const FLinearColor& Col) { K.OBox(M, (Lo + Hi) * 0.5f, (Hi - Lo) * 0.5f, FQuat::Identity, Col); };
	auto Ring = [](B& M, const FVector& C, float R, const FVector& AX, const FVector& AY, float Thick, const FLinearColor& Col)
	{
		Tube(M, Arc(C, R, AX, AY, 0.f, 360.f, 24), Thick, 6, Col, true);
	};
	const FQuat AlongX(FVector::YAxisVector, FMath::DegreesToRadians(90.f));   // lathe axis Z -> X
	const FQuat AlongY(FVector::XAxisVector, FMath::DegreesToRadians(-90.f));  // lathe axis Z -> Y

	FKit Pal;
	const FLinearColor White = Pal.White, Steel = Pal.Steel, Black = Pal.Black, Walnut = Pal.Walnut, Oak = Pal.Oak;
	const FLinearColor China = B::VC(246, 246, 242), Blue = B::VC(52, 96, 170), Red = B::VC(206, 52, 44), Paper = B::VC(240, 236, 226);
	const float KitchenTop = FT + 90.5f, IslandTop = FT + 92.5f, TableTop = FT + 77.5f, CoffeeTop = FT + 36.5f, StandTop = FT + 45.5f;
	const float NightTop = F2 + 50.5f, DeskTop = F2 + 76.5f, ShelfTop = F2 + 100.5f;

	// ==================================================================================
	// Kitchen counter
	// ==================================================================================
	{
		// Electric kettle: switch it on and its base glows blue; the lid flips up
		const FLinearColor Body = B::VC(236, 236, 232), Trim = B::VC(60, 62, 66);
		UStaticMesh* Kettle = Mesh([&](FKit& K, B& M)
		{
			Lathe(M, FVector::ZeroVector, { {9.f, 0.f}, {9.3f, 1.6f}, {0.f, 1.6f} }, 28, Trim);
			Lathe(M, FVector(0.f, 0.f, 1.6f), { {7.6f, 0.f}, {8.1f, 0.6f}, {8.2f, 12.f}, {7.4f, 16.f}, {5.6f, 17.6f}, {0.f, 17.6f} }, 28,
				[&](int32 i) { return i == 0 ? Shade(Body, 0.9f) : Body; }, true, false);
			Thin(K, M, FVector(6.5f, -1.f, 3.f), FVector(8.4f, 1.f, 3.6f), B::VC(80, 150, 230));   // power light window
			Tube(M, { FVector(-7.8f, 0.f, 5.f), FVector(-13.f, 0.f, 6.f), FVector(-13.5f, 0.f, 14.f), FVector(-7.f, 0.f, 18.5f) }, 1.3f, 8, Trim);
			Tube(M, { FVector(7.6f, 0.f, 13.f), FVector(10.f, 0.f, 15.5f), FVector(11.6f, 0.f, 16.5f) }, 1.2f, 8, Body);
			Thin(K, M, FVector(-13.2f, -0.6f, 15.f), FVector(-12.2f, 0.6f, 17.f), B::VC(40, 120, 220));   // switch
		});
		UStaticMesh* KettleLid = Mesh([&](FKit& K, B& M)
		{
			Lathe(M, FVector(0.f, 0.f, 19.2f), { {5.7f, 0.f}, {5.2f, 0.9f}, {1.6f, 1.6f}, {1.2f, 2.6f}, {0.f, 2.8f} }, 24, Trim, true, false);
		});
		Item(Kettle, TEXT("电水壶"), TEXT("电器"), TEXT("不锈钢、PP 塑料"), TEXT("1.7 L 电水壶。按 E 烧水，Z 掀开壶盖。"), InHouse(FVector(-200.f, -IY + 30.f, KitchenTop), 200.f), [&](APlanetProp::FSpec& S)
		{
			BoxOn(10.f, 9.5f, 11.f, 1.1f, -1.f)(S);
			Toggle(S, TEXT("烧水"), TEXT("关掉电水壶"), TEXT("电水壶开始烧水，底座亮起蓝光。"), TEXT("关掉了电水壶。"));
			S.LightIntensity = 3.f; S.LightColor = FLinearColor(0.25f, 0.55f, 1.f); S.LightRadius = 70.f; S.LightOffset = FVector(10.f, 0.f, 4.f);
			S.Parts = { [&] { APlanetProp::FPart P; P.Mesh = KettleLid; P.Pivot = FVector(-5.f, 0.f, 19.2f); P.Axis = FVector::YAxisVector; P.Angle = -75.f; return P; }() };
			S.OpenVerb = TEXT("掀开壶盖"); S.CloseVerb = TEXT("盖上壶盖"); S.Inside = TEXT("壶里有半壶清水。");
		});

		// Salt and soy sauce by the cutting board
		UStaticMesh* Salt = Mesh([&](FKit& K, B& M)
		{
			Lathe(M, FVector::ZeroVector, { {2.2f, 0.f}, {2.5f, 0.4f}, {2.5f, 6.6f}, {2.3f, 7.f}, {0.f, 7.f} }, 18, [&](int32 i) { return i == 1 ? B::VC(250, 250, 250) : B::VC(226, 232, 236); });
			Lathe(M, FVector(0.f, 0.f, 7.f), { {2.4f, 0.f}, {2.4f, 1.f}, {1.6f, 2.2f}, {0.f, 2.5f} }, 18, Steel, false, true);
		});
		Item(Salt, TEXT("盐瓶"), TEXT("调味品"), TEXT("玻璃、不锈钢盖"), TEXT("细盐，盖子上有一排小孔。"), InHouse(FVector(-238.f, -IY + 18.f, KitchenTop)), [&](APlanetProp::FSpec& S)
		{
			BoxOn(2.5f, 2.5f, 4.75f, 0.16f)(S);
			Act(S, TEXT("撒点盐"), { TEXT("撒了一点盐。"), TEXT("又撒了一点。别太咸了。") });
			S.BreakSpeed = 420.f; S.ShardColor = FLinearColor(0.85f, 0.88f, 0.9f);
		});
		UStaticMesh* Soy = Mesh([&](FKit& K, B& M)
		{
			Lathe(M, FVector::ZeroVector, { {3.f, 0.f}, {3.2f, 0.5f}, {3.2f, 11.f}, {2.6f, 13.5f}, {1.1f, 15.f}, {1.1f, 16.5f}, {0.f, 16.5f} }, 20,
				[&](int32 i) { return i == 1 ? B::VC(52, 26, 14) : i == 2 ? B::VC(40, 20, 10) : B::VC(30, 14, 8); });
			Lathe(M, FVector(0.f, 0.f, 3.5f), { {3.24f, 0.f}, {3.24f, 5.f} }, 20, B::VC(230, 200, 120), false, false);   // label
			Lathe(M, FVector(0.f, 0.f, 16.f), { {1.4f, 0.f}, {1.4f, 2.2f}, {0.f, 2.2f} }, 14, Red, true, true);
		});
		Item(Soy, TEXT("酱油"), TEXT("调味品"), TEXT("玻璃瓶 500 ml"), TEXT("生抽酱油，还剩大半瓶。"), InHouse(FVector(-252.f, -IY + 22.f, KitchenTop)), [&](APlanetProp::FSpec& S)
		{
			BoxOn(3.2f, 3.2f, 9.1f, 0.65f)(S);
			Act(S, TEXT("倒点酱油"), { TEXT("倒了一点酱油，闻着很香。") });
			S.BreakSpeed = 420.f; S.ShardColor = FLinearColor(0.25f, 0.12f, 0.05f);
		});

		// By the sink: washing-up liquid and a sponge
		UStaticMesh* Soap = Mesh([&](FKit& K, B& M)
		{
			const FLinearColor Green = B::VC(90, 190, 90);
			RBox(K, M, FVector(-2.4f, -4.f, 0.f), FVector(2.4f, 4.f, 15.f), 1.f, Green);
			Thin(K, M, FVector(2.38f, -3.f, 4.f), FVector(2.5f, 3.f, 10.f), White);
			Lathe(M, FVector(0.f, 0.f, 15.f), { {1.4f, 0.f}, {1.4f, 1.6f}, {0.f, 1.6f} }, 14, White);
			K.Box(M, FVector(-0.5f, -0.5f, 16.6f), FVector(0.5f, 0.5f, 18.6f), White);
			K.Box(M, FVector(-0.5f, -0.6f, 18.6f), FVector(3.2f, 0.6f, 19.6f), White);   // pump nozzle
		});
		Item(Soap, TEXT("洗洁精"), TEXT("清洁用品"), TEXT("PE 塑料瓶"), TEXT("柠檬味洗洁精，按压式。"), InHouse(FVector(-15.f, -IY + 20.f, KitchenTop), 180.f), [&](APlanetProp::FSpec& S)
		{
			BoxOn(2.5f, 4.1f, 9.8f, 0.55f)(S);
			Act(S, TEXT("按一下"), { TEXT("挤出一点洗洁精，有股柠檬味。") });
			S.Buoyancy = 1.3f;
		});
		UStaticMesh* Sponge = Mesh([&](FKit& K, B& M)
		{
			RBox(K, M, FVector(-5.f, -3.5f, 0.f), FVector(5.f, 3.5f, 2.6f), 0.5f, B::VC(250, 214, 70));
			RBox(K, M, FVector(-5.f, -3.5f, 2.6f), FVector(5.f, 3.5f, 3.4f), 0.3f, B::VC(50, 140, 70));
		});
		Item(Sponge, TEXT("海绵"), TEXT("清洁用品"), TEXT("海绵、百洁布"), TEXT("洗碗海绵，一面软一面粗。"), InHouse(FVector(10.f, -IY + 26.f, KitchenTop), 15.f), [&](APlanetProp::FSpec& S)
		{
			BoxOn(5.f, 3.5f, 1.7f, 0.02f)(S);
			Act(S, TEXT("挤一挤"), { TEXT("挤了挤海绵，冒出一串泡泡。") });
			S.Buoyancy = 4.f; S.Bounce = 0.05f;
		});

		// Frying pan beside the hob, handle towards the room
		UStaticMesh* Pan = Mesh([&](FKit& K, B& M)
		{
			const FLinearColor Coat = B::VC(40, 40, 44), Out = B::VC(70, 72, 78);
			Lathe(M, FVector::ZeroVector, { {0.f, 0.3f}, {11.f, 0.3f}, {12.4f, 0.9f}, {14.f, 4.3f}, {14.2f, 4.6f}, {13.5f, 4.6f}, {12.1f, 1.3f}, {11.f, 0.95f}, {0.f, 0.95f} }, 36,
				[&](int32 i) { return i >= 4 ? Coat : Out; }, true, false);
			Lathe(M, FVector::ZeroVector, { {0.f, 0.f}, {11.f, 0.f}, {11.f, 0.3f} }, 36, Out, false, false);
			Tube(M, { FVector(13.2f, 0.f, 3.6f), FVector(17.f, 0.f, 4.4f) }, 0.9f, 8, Steel);
			RBox(K, M, FVector(16.f, -1.4f, 3.6f), FVector(32.f, 1.4f, 5.6f), 0.6f, B::VC(30, 30, 32));
		});
		Item(Pan, TEXT("平底锅"), TEXT("厨具"), TEXT("铝合金、不粘涂层、电木手柄"), TEXT("28 cm 不粘平底锅，煎蛋正合适。"), InHouse(FVector(148.f, -IY + 30.f, KitchenTop), 90.f), [&](APlanetProp::FSpec& S)
		{
			BoxOn(23.f, 14.2f, 2.8f, 1.3f, 9.f)(S);
			Act(S, TEXT("颠一下锅"), { TEXT("手腕一抖，颠了一下空锅。"), TEXT("锅是热的吗？不，是凉的。") });
		});

		// A Chinese cleaver lying on the counter
		UStaticMesh* Cleaver = Mesh([&](FKit& K, B& M)
		{
			RBox(K, M, FVector(-2.f, -4.6f, 0.f), FVector(18.f, 4.6f, 0.35f), 0.12f, B::VC(210, 214, 220));
			Thin(K, M, FVector(-2.f, 3.9f, 0.34f), FVector(18.f, 4.6f, 0.38f), B::VC(240, 242, 246));   // the ground edge
			Lathe(M, FVector(-2.f, 0.f, 1.3f), { {1.1f, 0.f}, {1.4f, 1.f}, {1.35f, 11.f}, {1.1f, 12.f}, {0.f, 12.f} }, 12, Walnut, true, true, FQuat(FVector::YAxisVector, FMath::DegreesToRadians(-90.f)));
			for (const float x : { -5.f, -10.f }) Lathe(M, FVector(x, 0.f, 2.66f), { {0.3f, 0.f}, {0.3f, 0.1f} }, 8, Steel);
		});
		Item(Cleaver, TEXT("菜刀"), TEXT("厨具"), TEXT("不锈钢刀身、胡桃木柄"), TEXT("中式菜刀，刀口很锋利，小心拿。"), InHouse(FVector(-340.f, -IY + 40.f, KitchenTop), 8.f), [&](APlanetProp::FSpec& S)
		{
			BoxOn(16.f, 4.6f, 1.35f, 0.36f, 2.f)(S);
		});
	}

	// ==================================================================================
	// Kitchen island
	// ==================================================================================
	{
		// Glasses of water
		UStaticMesh* Glass = Mesh([&](FKit& K, B& M)
		{
			const FLinearColor Clear = B::VC(214, 232, 240), Water = B::VC(150, 196, 226);
			Lathe(M, FVector::ZeroVector, { {3.f, 0.f}, {3.2f, 0.9f}, {3.6f, 10.5f}, {3.4f, 10.5f}, {3.f, 1.2f}, {0.f, 1.2f} }, 24, Clear, true, false);
			Lathe(M, FVector(0.f, 0.f, 1.2f), { {3.05f, 0.f}, {3.35f, 6.8f}, {0.f, 6.8f} }, 24, Water, false, true);
		});
		for (const FVector2D& P : { FVector2D(-60.f, -462.f), FVector2D(-38.f, -492.f) })
		{
			Item(Glass, TEXT("一杯水"), TEXT("饮品"), TEXT("玻璃杯、凉白开"), TEXT("一杯凉白开。玻璃杯，摔重了会碎。"), InHouse(FVector(P.X, P.Y, IslandTop)), [&](APlanetProp::FSpec& S)
			{
				BoxOn(3.6f, 3.6f, 5.25f, 0.36f)(S);
				Act(S, TEXT("喝口水"), { TEXT("喝了一口水，好清爽。"), TEXT("又喝了一口。") });
				S.BreakSpeed = 400.f; S.ShardColor = FLinearColor(0.8f, 0.9f, 0.95f);
			});
		}
		// Bottled water: the cap twists off
		UStaticMesh* Bottle = Mesh([&](FKit& K, B& M)
		{
			Lathe(M, FVector::ZeroVector, { {2.6f, 0.f}, {3.2f, 0.4f}, {3.3f, 2.f}, {3.1f, 3.f}, {3.3f, 4.f}, {3.3f, 14.f}, {2.6f, 17.f}, {1.3f, 19.f}, {1.3f, 20.f}, {0.f, 20.f} }, 22,
				[&](int32 i) { return i >= 5 && i <= 5 ? B::VC(70, 160, 220) : B::VC(200, 228, 240); });
		});
		UStaticMesh* BottleCap = Mesh([&](FKit& K, B& M)
		{
			Lathe(M, FVector(0.f, 0.f, 19.6f), { {1.55f, 0.f}, {1.55f, 1.6f}, {0.f, 1.6f} }, 16, B::VC(40, 110, 200), true, true);
		});
		for (const FVector2D& P : { FVector2D(-95.f, -448.f), FVector2D(-100.f, -503.f) })
		{
			Item(Bottle, TEXT("矿泉水"), TEXT("饮品"), TEXT("PET 塑料瓶 550 ml"), TEXT("一瓶矿泉水，还没开过。"), InHouse(FVector(P.X, P.Y, IslandTop)), [&](APlanetProp::FSpec& S)
			{
				BoxOn(3.3f, 3.3f, 10.6f, 0.57f)(S);
				S.UseKind = EPlanetPropUse::Drink; S.Buoyancy = 1.1f;
				APlanetProp::FPart Cap; Cap.Mesh = BottleCap; Cap.Pivot = FVector(0.f, 0.f, 20.f); Cap.Axis = FVector::ZAxisVector; Cap.Angle = 540.f; Cap.Slide = FVector(0.f, 0.f, 3.f);
				S.Parts = { Cap };
				S.OpenVerb = TEXT("拧开瓶盖"); S.CloseVerb = TEXT("拧上瓶盖"); S.Inside = TEXT("满满一瓶水。"); S.OpenSeconds = 0.5f;
			});
		}
		// Bananas, bread and a box of eggs
		UStaticMesh* Banana = Mesh([&](FKit& K, B& M)
		{
			// One smooth curved fruit with five soft ridges, a green stalk and a brown tip
			const FLinearColor Peel = B::VC(246, 214, 70), Ripe = B::VC(236, 196, 56), Tip = B::VC(70, 52, 30), Green = B::VC(150, 176, 60);
			TArray<FVector> Path;
			TArray<float> Radii;
			const int32 Steps = 22;
			for (int32 k = 0; k <= Steps; ++k)
			{
				const float t = float(k) / Steps, a = FMath::DegreesToRadians(-50.f + t * 100.f);
				Path.Add(FVector(FMath::Sin(a) * 14.f, 0.f, 15.f - FMath::Cos(a) * 14.f + 2.2f));
				const float Body = 2.3f * FMath::Pow(FMath::Sin(PI * FMath::Clamp((t - 0.1f) / 0.86f, 0.f, 1.f)), 0.6f);
				Radii.Add(t < 0.1f ? 0.55f + t * 2.f : (t > 0.97f ? 0.5f : FMath::Max(0.6f, Body)));
			}
			TaperTube(M, Path, Radii, 15, [&](int32 i) { return i < 2 ? Green : i >= Steps - 1 ? Tip : (i % 4 == 1 ? Ripe : Peel); }, 5, 0.07f);
		});
		Item(Banana, TEXT("香蕉"), TEXT("食物"), TEXT("水果"), TEXT("熟透的香蕉，按 E 吃掉。"), InHouse(FVector(25.f, -506.f, IslandTop), 20.f), [&](APlanetProp::FSpec& S)
		{
			BoxOn(10.5f, 2.6f, 2.6f, 0.15f)(S);
			S.UseKind = EPlanetPropUse::Eat; S.Buoyancy = 1.5f;
		});
		UStaticMesh* Bread = Mesh([&](FKit& K, B& M)
		{
			const FLinearColor Crust = B::VC(196, 132, 60), Top = B::VC(170, 104, 42);
			RBox(K, M, FVector(-11.f, -6.f, 0.f), FVector(11.f, 6.f, 6.f), 1.5f, Crust);
			Sphere(M, FVector(0.f, 0.f, 6.f), FVector(11.f, 6.f, 4.f), 6, 20, [&](const FVector& N) { return N.Z > 0.4f ? Top : Crust; });
			for (const float x : { -6.f, 0.f, 6.f }) K.OBox(M, FVector(x, 0.f, 9.6f), FVector(0.4f, 4.f, 0.2f), FQuat(FVector::ZAxisVector, 0.5f), B::VC(236, 206, 150));
		});
		Item(Bread, TEXT("面包"), TEXT("食物"), TEXT("全麦吐司"), TEXT("早上刚买的全麦吐司。按 E 吃掉。"), InHouse(FVector(-8.f, -446.f, IslandTop), 3.f), [&](APlanetProp::FSpec& S)
		{
			BoxOn(11.f, 6.f, 5.f, 0.45f)(S);
			S.UseKind = EPlanetPropUse::Eat; S.Buoyancy = 2.f;
		});
		UStaticMesh* EggTray = Mesh([&](FKit& K, B& M)
		{
			const FLinearColor Pulp = B::VC(196, 186, 164);
			RBox(K, M, FVector(-9.f, -5.8f, 0.f), FVector(9.f, 5.8f, 3.6f), 0.6f, Pulp);
			for (int32 i = 0; i < 3; ++i) for (int32 j = 0; j < 2; ++j)
			{
				Sphere(M, FVector(-6.f + i * 6.f, -2.9f + j * 5.8f, 4.6f), FVector(2.2f, 2.2f, 2.8f), 6, 12, B::VC(236, 214, 186));
			}
		});
		UStaticMesh* EggLid = Mesh([&](FKit& K, B& M)
		{
			const FLinearColor Pulp = B::VC(186, 176, 154);
			RBox(K, M, FVector(-9.2f, -6.f, 3.6f), FVector(9.2f, 6.f, 7.8f), 1.4f, Pulp);
			Thin(K, M, FVector(-4.f, -3.f, 7.79f), FVector(4.f, 3.f, 7.86f), B::VC(240, 190, 60));   // label
		});
		Item(EggTray, TEXT("鸡蛋"), TEXT("食物"), TEXT("纸浆蛋托、鸡蛋"), TEXT("一盒六个鸡蛋，摔了会碎。Z 打开盒子。"), InHouse(FVector(100.f, -500.f, IslandTop), -5.f), [&](APlanetProp::FSpec& S)
		{
			BoxOn(9.2f, 6.f, 3.9f, 0.42f)(S);
			APlanetProp::FPart Lid; Lid.Mesh = EggLid; Lid.Pivot = FVector(0.f, -6.f, 3.6f); Lid.Axis = FVector::XAxisVector; Lid.Angle = 110.f;
			S.Parts = { Lid };
			S.OpenVerb = TEXT("打开蛋盒"); S.CloseVerb = TEXT("合上蛋盒"); S.Inside = TEXT("六个新鲜鸡蛋，一个都没碎。");
			S.BreakSpeed = 330.f; S.ShardColor = FLinearColor(0.95f, 0.8f, 0.3f);
		});
		// Keys and a wallet left on the island, as you do
		UStaticMesh* Keys = Mesh([&](FKit& K, B& M)
		{
			Ring(M, FVector(0.f, 0.f, 0.3f), 1.6f, FVector::ForwardVector, FVector::RightVector, 0.18f, Steel);
			const FLinearColor Brass = B::VC(214, 176, 80);
			for (int32 k = 0; k < 3; ++k)
			{
				const FQuat Q(FVector::ZAxisVector, FMath::DegreesToRadians(-30.f + k * 30.f));
				const FLinearColor Col = k == 1 ? Brass : Steel;
				K.OBox(M, FVector(0.f, 0.f, 0.3f + k * 0.12f) + Q.RotateVector(FVector(4.f, 0.f, 0.f)), FVector(2.8f, 0.6f, 0.08f), Q, Col);
				K.OBox(M, FVector(0.f, 0.f, 0.3f + k * 0.12f) + Q.RotateVector(FVector(2.f, 0.f, 0.f)), FVector(0.9f, 1.1f, 0.1f), Q, Col);
			}
			RBox(K, M, FVector(-5.4f, -1.2f, 0.f), FVector(-1.6f, 1.2f, 0.9f), 0.4f, Blue);   // fob
		});
		Item(Keys, TEXT("钥匙"), TEXT("随身物品"), TEXT("黄铜、不锈钢"), TEXT("一串钥匙：家门、车库和车。"), InHouse(FVector(100.f, -444.f, IslandTop), 30.f), [&](APlanetProp::FSpec& S)
		{
			BoxOn(5.5f, 2.6f, 0.5f, 0.06f, 1.f)(S);
			Act(S, TEXT("晃一晃"), { TEXT("钥匙串叮当作响：家门、车库、车，一共三把。") });
		});
		UStaticMesh* Wallet = Mesh([&](FKit& K, B& M)
		{
			const FLinearColor Leather = B::VC(110, 66, 40);
			RBox(K, M, FVector(-5.5f, -4.5f, 0.f), FVector(5.5f, 4.5f, 0.8f), 0.3f, Leather);
			for (int32 c = 0; c < 3; ++c) Thin(K, M, FVector(-4.6f, -3.8f + c * 1.f, 0.8f), FVector(4.6f, -1.2f + c * 1.f, 0.85f + c * 0.02f), c == 1 ? B::VC(60, 140, 210) : B::VC(220, 200, 90));
		});
		UStaticMesh* WalletFlap = Mesh([&](FKit& K, B& M)
		{
			RBox(K, M, FVector(-5.5f, -4.5f, 0.86f), FVector(5.5f, 4.5f, 1.6f), 0.3f, B::VC(98, 58, 34));
			Thin(K, M, FVector(-5.f, -4.f, 1.59f), FVector(5.f, -3.6f, 1.63f), B::VC(150, 100, 64));   // stitching
		});
		Item(Wallet, TEXT("钱包"), TEXT("随身物品"), TEXT("头层牛皮"), TEXT("对折皮夹，Z 打开看看。"), InHouse(FVector(-115.f, -470.f, IslandTop), 90.f), [&](APlanetProp::FSpec& S)
		{
			BoxOn(5.5f, 4.5f, 0.8f, 0.12f)(S);
			APlanetProp::FPart Flap; Flap.Mesh = WalletFlap; Flap.Pivot = FVector(-5.5f, 0.f, 0.83f); Flap.Axis = FVector::YAxisVector; Flap.Angle = -170.f;
			S.Parts = { Flap };
			S.OpenVerb = TEXT("打开钱包"); S.CloseVerb = TEXT("合上钱包"); S.Inside = TEXT("钱包里有两张卡、几张零钱和一张码头的船票。");
		});
	}

	// ==================================================================================
	// Dining table
	// ==================================================================================
	{
		UStaticMesh* Bowl = Mesh([&](FKit& K, B& M)
		{
			Lathe(M, FVector::ZeroVector, { {0.f, 0.f}, {3.4f, 0.f}, {3.5f, 0.9f}, {6.f, 2.6f}, {7.5f, 5.4f}, {7.6f, 5.8f}, {7.2f, 5.8f}, {5.8f, 3.1f}, {3.3f, 1.3f}, {0.f, 1.3f} }, 32,
				[&](int32 i) { return (i == 4 || i == 5) ? Blue : China; }, false, false);
		});
		UStaticMesh* Chopsticks = Mesh([&](FKit& K, B& M)
		{
			for (const float y : { -0.8f, 0.8f }) Lathe(M, FVector(-12.f, y, 0.4f), { {0.4f, 0.f}, {0.36f, 8.f}, {0.22f, 24.f} }, 8, [&](int32 i) { return i == 0 ? Shade(Walnut, 0.7f) : Walnut; }, true, true, AlongX);
		});
		UStaticMesh* Spoon = Mesh([&](FKit& K, B& M)
		{
			Sphere(M, FVector(4.2f, 0.f, 0.9f), FVector(2.8f, 2.f, 0.7f), 6, 16, Steel);
			K.OBox(M, FVector(-3.f, 0.f, 0.9f), FVector(5.f, 0.5f, 0.15f), FQuat(FVector::YAxisVector, FMath::DegreesToRadians(-6.f)), Steel);
		});
		UStaticMesh* Fork = Mesh([&](FKit& K, B& M)
		{
			K.OBox(M, FVector(-3.f, 0.f, 0.6f), FVector(5.f, 0.5f, 0.15f), FQuat(FVector::YAxisVector, FMath::DegreesToRadians(-6.f)), Steel);
			K.OBox(M, FVector(2.8f, 0.f, 0.3f), FVector(1.f, 1.1f, 0.15f), FQuat::Identity, Steel);
			for (int32 t = 0; t < 4; ++t) K.OBox(M, FVector(5.6f, -0.9f + t * 0.6f, 0.3f), FVector(1.9f, 0.13f, 0.12f), FQuat::Identity, Steel);
		});
		for (const FVector2D& P : { FVector2D(-240.f, 190.f), FVector2D(-200.f, 268.f) })
		{
			Item(Bowl, TEXT("碗"), TEXT("餐具"), TEXT("骨瓷"), TEXT("4.5 寸骨瓷饭碗，蓝色描边。摔重了会碎。"), InHouse(FVector(P.X, P.Y, TableTop)), [&](APlanetProp::FSpec& S)
			{
				BoxOn(7.5f, 7.5f, 2.9f, 0.28f)(S);
				S.BreakSpeed = 450.f; S.ShardColor = FLinearColor(0.95f, 0.95f, 0.93f); S.Buoyancy = 1.2f;
			});
			Item(Chopsticks, TEXT("筷子"), TEXT("餐具"), TEXT("鸡翅木"), TEXT("一双木筷子。"), InHouse(FVector(P.X + 18.f, P.Y + 2.f, TableTop), 90.f), [&](APlanetProp::FSpec& S)
			{
				BoxOn(12.f, 1.3f, 0.45f, 0.03f)(S);
				Act(S, TEXT("夹一夹"), { TEXT("用筷子夹了夹空气，手法很稳。") });
				S.Buoyancy = 2.f;
			});
		}
		Item(Spoon, TEXT("勺子"), TEXT("餐具"), TEXT("304 不锈钢"), TEXT("一把汤勺。"), InHouse(FVector(-274.f, 150.f, TableTop), 90.f), BoxOn(7.5f, 2.f, 0.8f, 0.04f));
		Item(Fork, TEXT("叉子"), TEXT("餐具"), TEXT("304 不锈钢"), TEXT("一把餐叉。"), InHouse(FVector(-166.f, 150.f, TableTop), 90.f), BoxOn(7.6f, 1.2f, 0.6f, 0.04f));

		UStaticMesh* Tissue = Mesh([&](FKit& K, B& M)
		{
			RBox(K, M, FVector(-12.f, -6.f, 0.f), FVector(12.f, 6.f, 9.f), 0.6f, B::VC(236, 240, 232));
			for (int32 i = 0; i < 5; ++i) Thin(K, M, FVector(-11.f + i * 5.f, -6.05f, 2.f), FVector(-9.f + i * 5.f, 6.05f, 7.f), B::VC(150, 196, 170));   // leaf print
			Thin(K, M, FVector(-6.f, -1.2f, 8.98f), FVector(6.f, 1.2f, 9.04f), B::VC(180, 180, 176));
			Sphere(M, FVector(0.f, 0.f, 10.5f), FVector(4.f, 1.6f, 2.6f), 5, 10, White);
		});
		Item(Tissue, TEXT("纸巾盒"), TEXT("日用品"), TEXT("卡纸、原木纸巾"), TEXT("抽纸，还有大半盒。"), InHouse(FVector(-220.f, 336.f, TableTop), 0.f), [&](APlanetProp::FSpec& S)
		{
			BoxOn(12.f, 6.f, 5.5f, 0.2f)(S);
			Act(S, TEXT("抽一张纸巾"), { TEXT("抽了一张纸巾，擦了擦手。"), TEXT("又抽了一张。") });
			S.Buoyancy = 2.f;
		});
	}

	// ==================================================================================
	// Living room
	// ==================================================================================
	{
		UStaticMesh* Phone = Mesh([&](FKit& K, B& M)
		{
			RBox(K, M, FVector(-3.6f, -7.5f, 0.f), FVector(3.6f, 7.5f, 0.8f), 0.4f, B::VC(30, 32, 38));
			Thin(K, M, FVector(-3.3f, -7.1f, 0.79f), FVector(3.3f, 7.1f, 0.84f), B::VC(20, 40, 70));
			Thin(K, M, FVector(-2.6f, -6.f, 0.84f), FVector(2.6f, -4.6f, 0.86f), B::VC(80, 120, 170));   // clock widget
			for (int32 r = 0; r < 4; ++r) for (int32 c = 0; c < 4; ++c)
				Thin(K, M, FVector(-2.6f + c * 1.45f, -3.6f + r * 1.7f, 0.84f), FVector(-1.7f + c * 1.45f, -2.7f + r * 1.7f, 0.87f), (r + c) % 3 == 0 ? B::VC(240, 140, 60) : (r + c) % 3 == 1 ? B::VC(80, 190, 120) : B::VC(90, 150, 240));
			Lathe(M, FVector(1.8f, 5.6f, -0.2f), { {0.6f, 0.f}, {0.6f, 0.25f} }, 12, Black);   // camera
		});
		Item(Phone, TEXT("手机"), TEXT("电子产品"), TEXT("玻璃、铝合金边框"), TEXT("你的手机。按 E 看一眼。"), InHouse(FVector(-100.f, 528.f, CoffeeTop), 75.f), [&](APlanetProp::FSpec& S)
		{
			BoxOn(3.6f, 7.5f, 0.4f, 0.19f)(S);
			Act(S, TEXT("看手机"), { TEXT("{time} · {place}。没有新消息。"), TEXT("{date}。电量 86%。"), TEXT("相册里存着上次在码头拍的日落。"), TEXT("天气：晴，适合出海。") });
			S.BreakSpeed = 650.f; S.ShardColor = FLinearColor(0.1f, 0.12f, 0.15f);
		});
		UStaticMesh* Pad = Mesh([&](FKit& K, B& M)
		{
			const FLinearColor Shell = B::VC(44, 46, 52), Btn = B::VC(220, 220, 220);
			RBox(K, M, FVector(-3.f, -6.f, 0.f), FVector(3.f, 6.f, 2.6f), 1.f, Shell);
			for (const float y : { -5.2f, 5.2f }) Sphere(M, FVector(-1.8f, y, 1.6f), FVector(3.4f, 2.6f, 1.6f), 6, 12, Shell);
			for (const float y : { -2.6f, 1.2f }) Lathe(M, FVector(0.6f + (y < 0.f ? 0.8f : -0.6f), y, 2.6f), { {0.9f, 0.f}, {0.9f, 0.5f}, {0.f, 0.6f} }, 12, Black);
			for (int32 b = 0; b < 4; ++b)
			{
				const FVector P(0.9f + (b == 0 ? 1.1f : b == 2 ? -1.1f : 0.f), 3.6f + (b == 1 ? 1.1f : b == 3 ? -1.1f : 0.f), 2.6f);
				const FLinearColor C[4] = { B::VC(80, 200, 120), B::VC(230, 80, 70), B::VC(80, 140, 240), B::VC(240, 200, 60) };
				Lathe(M, P, { {0.45f, 0.f}, {0.45f, 0.3f}, {0.f, 0.35f} }, 10, C[b]);
			}
			K.Box(M, FVector(0.4f, -3.9f, 2.6f), FVector(1.6f, -3.5f, 2.75f), Btn);
			K.Box(M, FVector(-0.2f, -4.3f, 2.6f), FVector(2.2f, -3.1f, 2.7f), Btn);
		});
		Item(Pad, TEXT("游戏手柄"), TEXT("电子产品"), TEXT("ABS 塑料、锂电池"), TEXT("无线游戏手柄。"), InHouse(FVector(-35.f, 535.f, CoffeeTop), -90.f), [&](APlanetProp::FSpec& S)
		{
			BoxOn(5.f, 8.6f, 1.6f, 0.21f, -1.f)(S);
			Act(S, TEXT("按几下"), { TEXT("按了几下手柄，手柄震了一下。"), TEXT("上上下下左右左右……什么也没发生。") });
		});
		UStaticMesh* Magazine = Mesh([&](FKit& K, B& M)
		{
			RBox(K, M, FVector(-10.5f, -14.f, 0.f), FVector(10.5f, 14.f, 0.6f), 0.1f, Paper);
			Thin(K, M, FVector(-10.f, -13.5f, 0.6f), FVector(10.f, 4.f, 0.64f), B::VC(60, 150, 200));    // cover photo: sea
			Thin(K, M, FVector(-10.f, -2.f, 0.64f), FVector(10.f, 4.f, 0.67f), B::VC(230, 206, 150));     // beach
			Thin(K, M, FVector(-8.f, 6.f, 0.6f), FVector(8.f, 9.f, 0.66f), Red);                         // title
			Thin(K, M, FVector(-8.f, 10.5f, 0.6f), FVector(4.f, 11.5f, 0.66f), Black);
		});
		APlanetProp* Mag = Item(Magazine, TEXT("旅行杂志"), TEXT("读物"), TEXT("铜版纸"), TEXT("《海岛旅行》月刊。按 E 翻看。"), InHouse(FVector(-100.f, 592.f, CoffeeTop), 0.f), [&](APlanetProp::FSpec& S)
		{
			BoxOn(10.5f, 14.f, 0.35f, 0.3f)(S);
			S.UseKind = EPlanetPropUse::Read; S.Buoyancy = 1.5f;
		});
		Mag->Pages = {
			TEXT("封面故事：一座半径 150 米的星球，绕着走一圈只要几分钟。"),
			TEXT("出海指南：码头的小船能开进每一片海和湖，水道把它们都连在了一起。"),
			TEXT("滑翔小贴士：按住空格飞上去，松开就会展开翅膀滑翔下来，转弯时翅膀会跟着倾斜。"),
			TEXT("读者来信：「晚上关掉别墅的灯，星星亮得惊人。」") };

		// Candle in a glass jar on the TV stand: light it and it flickers
		UStaticMesh* Candle = Mesh([&](FKit& K, B& M)
		{
			Lathe(M, FVector::ZeroVector, { {3.6f, 0.f}, {4.f, 0.5f}, {4.f, 9.f}, {3.7f, 9.f}, {3.7f, 0.8f}, {0.f, 0.8f} }, 24, B::VC(200, 220, 214), true, false);
			Lathe(M, FVector(0.f, 0.f, 0.8f), { {3.65f, 0.f}, {3.65f, 5.6f}, {0.f, 5.6f} }, 24, B::VC(246, 236, 214), false, true);
			Tube(M, { FVector(0.f, 0.f, 6.4f), FVector(0.f, 0.f, 7.6f) }, 0.12f, 5, Black);
			Lathe(M, FVector(0.f, 0.f, 3.f), { {4.02f, 0.f}, {4.02f, 2.f} }, 24, B::VC(200, 150, 90), false, false);   // label band
		});
		UStaticMesh* Flame = Mesh([&](FKit& K, B& M)
		{
			Lathe(M, FVector(0.f, 0.f, 7.3f), { {0.f, 0.f}, {0.5f, 0.4f}, {0.55f, 1.f}, {0.3f, 1.9f}, {0.f, 2.6f} }, 10, [&](int32 i) { return i < 1 ? B::VC(120, 160, 255) : B::VC(255, 196, 80); });
		});
		Item(Candle, TEXT("香薰蜡烛"), TEXT("装饰"), TEXT("大豆蜡、玻璃杯"), TEXT("雪松味的香薰蜡烛。按 E 点燃或吹灭。"), InHouse(FVector(-354.f, 478.f, StandTop)), [&](APlanetProp::FSpec& S)
		{
			BoxOn(4.f, 4.f, 4.6f, 0.38f)(S);
			S.UseKind = EPlanetPropUse::Action; S.bUseOpens = true;
			S.UseVerb = TEXT("点燃蜡烛"); S.UseVerbOff = TEXT("吹灭蜡烛");
			S.UseLines = { TEXT("点燃了蜡烛，空气里有股雪松的味道。"), TEXT("呼——吹灭了蜡烛。") };
			APlanetProp::FPart F; F.Mesh = Flame; F.Pivot = FVector(0.f, 0.f, 7.3f); F.Scale0 = 0.f;
			S.Parts = { F };
			S.OpenVerb = TEXT("点燃"); S.CloseVerb = TEXT("吹灭"); S.OpenSeconds = 0.3f;
			S.LightIntensity = 8.f; S.LightColor = FLinearColor(1.f, 0.62f, 0.3f); S.LightRadius = 260.f; S.LightOffset = FVector(0.f, 0.f, 9.f); S.bFlicker = true;
			S.BreakSpeed = 420.f; S.ShardColor = FLinearColor(0.8f, 0.88f, 0.85f);
		});
		UStaticMesh* Frame = Mesh([&](FKit& K, B& M)
		{
			const FQuat Lean(FVector::YAxisVector, FMath::DegreesToRadians(-12.f));
			auto P = [&](const FVector& V) { return Lean.RotateVector(V); };
			K.OBox(M, P(FVector(0.f, 0.f, 9.f)), FVector(0.6f, 7.5f, 9.f), Lean, Oak);
			K.OBox(M, P(FVector(0.62f, 0.f, 9.f)), FVector(0.05f, 6.2f, 7.6f), Lean, B::VC(120, 180, 220));     // sky
			K.OBox(M, P(FVector(0.66f, 0.f, 4.f)), FVector(0.05f, 6.2f, 2.6f), Lean, B::VC(40, 110, 170));      // sea
			K.OBox(M, P(FVector(0.7f, 2.f, 6.2f)), FVector(0.05f, 1.f, 1.6f), Lean, B::VC(240, 240, 236));      // a little sail
			K.OBox(M, FVector(-3.2f, 0.f, 6.f), FVector(0.4f, 1.2f, 6.f), FQuat(FVector::YAxisVector, FMath::DegreesToRadians(25.f)), Walnut);   // stand
		});
		Item(Frame, TEXT("相框"), TEXT("装饰"), TEXT("橡木相框、玻璃"), TEXT("一张海边帆船的照片。"), InHouse(FVector(-352.f, 700.f, StandTop), 0.f), [&](APlanetProp::FSpec& S)
		{
			BoxOn(3.5f, 7.6f, 9.f, 0.42f, -1.6f)(S);
			Act(S, TEXT("看看照片"), { TEXT("照片上是一艘白帆小船，停在夕阳下的码头。") });
			S.BreakSpeed = 500.f; S.ShardColor = FLinearColor(0.85f, 0.9f, 0.92f);
		});
		UStaticMesh* Succulent = Mesh([&](FKit& K, B& M)
		{
			Lathe(M, FVector::ZeroVector, { {3.f, 0.f}, {3.4f, 0.4f}, {4.2f, 6.f}, {4.5f, 6.4f}, {4.5f, 7.f}, {0.f, 7.f} }, 20, [&](int32 i) { return i >= 3 ? B::VC(190, 100, 64) : B::VC(206, 116, 76); });
			for (int32 k = 0; k < 9; ++k)
			{
				const float a = k * 2.4f, r = k < 5 ? 2.4f : 1.f;
				Sphere(M, FVector(FMath::Cos(a) * r, FMath::Sin(a) * r, 8.2f + (k < 5 ? 0.f : 1.2f)), FVector(1.5f, 1.5f, 1.1f), 5, 10, k < 5 ? B::VC(110, 170, 130) : B::VC(140, 196, 150));
			}
		});
		Item(Succulent, TEXT("多肉盆栽"), TEXT("植物"), TEXT("陶盆、多肉植物"), TEXT("一小盆石莲花。陶盆，摔了会碎。"), InHouse(FVector(-22.f, 600.f, CoffeeTop)), [&](APlanetProp::FSpec& S)
		{
			BoxOn(4.5f, 4.5f, 4.8f, 0.45f)(S);
			Act(S, TEXT("浇点水"), { TEXT("给多肉浇了一点点水。它不需要太多。") });
			S.BreakSpeed = 400.f; S.ShardColor = FLinearColor(0.7f, 0.35f, 0.2f);
		});

		// An acoustic guitar lying on the floor between the sofa and the window
		UStaticMesh* Guitar = Mesh([&](FKit& K, B& M)
		{
			const FLinearColor Spruce = B::VC(222, 176, 112), Side = B::VC(130, 70, 36), Neck = B::VC(100, 60, 34), Board = B::VC(40, 30, 26);
			const FLinearColor Bind = B::VC(236, 222, 190), Bone = B::VC(240, 234, 214), Shell = B::VC(84, 48, 28), Wire = B::VC(214, 204, 176);
			// Body outline: two bouts melted into one with a smooth waist
			auto Smin = [](float a, float b, float k) { return -k * FMath::Loge(FMath::Exp(-a / k) + FMath::Exp(-b / k)); };
			auto Field = [&](const FVector2D& P) { return Smin((P - FVector2D(0.f, 0.f)).Size() - 17.f, (P - FVector2D(23.f, 0.f)).Size() - 13.f, 3.f); };
			auto Outline = [&](float Grow)
			{
				TArray<FVector2D> O;
				const FVector2D C(10.f, 0.f);
				for (int32 k = 0; k < 96; ++k)
				{
					const float a = 2.f * PI * k / 96.f;
					const FVector2D D(FMath::Cos(a), FMath::Sin(a));
					float Lo = 0.f, Hi = 40.f;
					for (int32 it = 0; it < 24; ++it) { const float Md = (Lo + Hi) * 0.5f; (Field(C + D * Md) < Grow ? Lo : Hi) = Md; }
					O.Add(C + D * Lo);
				}
				return O;
			};
			const TArray<FVector2D> Body = Outline(0.f), Edge = Outline(0.3f);
			Extrude(M, Body, 0.6f, 7.9f, Side, Side, Side);
			Extrude(M, Edge, 0.f, 0.6f, Side, Bind, Side);              // back, bound in cream
			Extrude(M, Edge, 7.9f, 8.6f, Spruce, Bind, Side);           // top, bound in cream
			// Sound hole with a rosette, a pickguard, the bridge with its saddle and pins
			Lathe(M, FVector(14.f, 0.f, 8.62f), { {4.2f, 0.f}, {0.f, 0.f} }, 32, Black, false, false);
			for (const float Rr : { 4.9f, 5.5f }) Ring(M, FVector(14.f, 0.f, 8.62f), Rr, FVector::ForwardVector, FVector::RightVector, 0.16f, Rr < 5.f ? Shell : Bind);
			{
				TArray<FVector2D> Guard;
				for (int32 k = 0; k < 28; ++k) { const float a = 2.f * PI * k / 28.f; Guard.Add(FVector2D(19.5f + FMath::Cos(a) * 4.6f, -6.4f + FMath::Sin(a) * 3.2f)); }
				Extrude(M, Guard, 8.6f, 8.68f, Shell, Shell, Shell);
			}
			RBox(K, M, FVector(-9.f, -6.f, 8.6f), FVector(-5.f, 6.f, 9.4f), 0.3f, Board);
			K.Box(M, FVector(-6.5f, -4.2f, 9.4f), FVector(-6.1f, 4.2f, 9.9f), Bone);
			for (int32 sx = 0; sx < 6; ++sx) Sphere(M, FVector(-7.8f, -3.4f + sx * 1.36f, 9.45f), FVector(0.32f, 0.32f, 0.2f), 4, 8, Bone);
			// Neck: heel, rounded back, fingerboard with frets and dots, bone nut
			SoftBox(M, FVector(36.f, 0.f, 4.6f), FVector(3.f, 2.6f, 3.8f), 1.2f, Neck);
			SoftBox(M, FVector(59.f, 0.f, 6.9f), FVector(23.5f, 2.3f, 1.4f), 1.2f, Neck);
			K.Box(M, FVector(34.f, -2.35f, 8.2f), FVector(82.f, 2.35f, 8.8f), Board);
			const float Nut = 82.f, Scale = Nut - (-6.3f);
			for (int32 n = 1; n < 20; ++n)
			{
				const float x = Nut - Scale * (1.f - FMath::Pow(2.f, -n / 12.f));
				if (x < 35.f) break;
				K.Box(M, FVector(x - 0.1f, -2.35f, 8.8f), FVector(x + 0.1f, 2.35f, 8.98f), Steel);
				if (n == 3 || n == 5 || n == 7 || n == 9 || n == 12)
				{
					const float xm = Nut - Scale * (1.f - FMath::Pow(2.f, -(n - 0.5f) / 12.f));
					Lathe(M, FVector(xm, 0.f, 8.81f), { {0.35f, 0.f}, {0.f, 0.f} }, 10, Bone, false, false);
				}
			}
			K.Box(M, FVector(Nut, -2.4f, 8.2f), FVector(Nut + 0.6f, 2.4f, 9.3f), Bone);
			// Headstock with three tuners a side
			const FQuat HeadTilt(FVector::YAxisVector, FMath::DegreesToRadians(-10.f));
			K.OBox(M, FVector(89.f, 0.f, 7.6f), FVector(7.f, 3.8f, 0.8f), HeadTilt, Neck);
			for (int32 t = 0; t < 3; ++t) for (const float sy : { -1.f, 1.f })
			{
				const float x = 86.f + t * 3.f, z = 7.6f + (89.f - x) * FMath::Tan(FMath::DegreesToRadians(10.f));
				Tube(M, { FVector(x, sy * 3.6f, z - 0.2f), FVector(x, sy * 5.4f, z - 0.2f) }, 0.3f, 6, Steel);
				SoftBox(M, FVector(x, sy * 6.1f, z - 0.2f), FVector(0.8f, 0.6f, 0.9f), 0.4f, Bone);
				Lathe(M, FVector(x, sy * 2.2f, z + 0.8f), { {0.45f, 0.f}, {0.45f, 0.6f} }, 8, Steel);
			}
			// Six strings from the saddle over the nut
			for (int32 sx = 0; sx < 6; ++sx)
			{
				const float y0 = -3.4f + sx * 1.36f, y1 = -1.9f + sx * 0.76f;
				Tube(M, { FVector(-6.3f, y0, 9.95f), FVector(Nut + 0.3f, y1, 9.35f), FVector(86.f + (sx % 3) * 3.f, (sx < 3 ? -2.2f : 2.2f), 8.9f) }, sx < 3 ? 0.07f : 0.05f, 3, Wire);
			}
		});
		Item(Guitar, TEXT("吉他"), TEXT("乐器"), TEXT("云杉面板、桃花心木背侧"), TEXT("一把民谣吉他。按 E 弹一段。"), InHouse(FVector(255.f, 520.f, FT + 0.5f), 90.f), [&](APlanetProp::FSpec& S)
		{
			BoxOn(57.f, 18.f, 4.8f, 2.2f, 39.f)(S);
			Act(S, TEXT("弹一段"), { TEXT("弹了一段《小星星》，有点跑调。"), TEXT("扫了几个和弦：C、G、Am、F。"), TEXT("即兴弹了一段，弦音在屋里回荡。") });
			S.Buoyancy = 1.3f;
		});
		UStaticMesh* Blanket = Mesh([&](FKit& K, B& M)
		{
			// A folded wool throw: three soft layers, the folds showing on one side, stripes wrapping round, a fringe
			const FLinearColor Wool = B::VC(196, 92, 70), WoolDk = B::VC(172, 78, 60), Stripe = B::VC(240, 220, 190);
			for (int32 l = 0; l < 3; ++l)
			{
				SoftBox(M, FVector(0.f, (l % 2) ? -0.4f : 0.3f, 1.f + l * 2.f), FVector(20.f - l * 0.3f, 14.8f, 1.05f), 1.f, l == 1 ? WoolDk : Wool, FQuat::Identity, 0.25f);
			}
			for (const float z : { 2.f, 4.f }) Tube(M, { FVector(-19.6f, 14.6f, z), FVector(19.6f, 14.6f, z) }, 1.05f, 10, Wool);   // fold edges
			for (const float x : { -12.f, 0.f, 12.f })
			{
				SoftBox(M, FVector(x, 0.f, 3.15f), FVector(1.3f, 15.1f, 3.25f), 1.1f, Stripe);
				for (const float x2 : { x - 2.4f, x + 2.4f }) SoftBox(M, FVector(x2, 0.f, 3.15f), FVector(0.35f, 15.08f, 3.22f), 0.3f, Stripe);
			}
			for (int32 f = 0; f < 14; ++f)
			{
				const float y = -13.f + f * 2.f;
				Tube(M, { FVector(-20.f, y, 0.4f), FVector(-21.6f, y + 0.3f, 0.25f), FVector(-23.f, y - 0.2f, 0.2f) }, 0.28f, 4, Stripe);
			}
		});
		Item(Blanket, TEXT("毛毯"), TEXT("家纺"), TEXT("羊毛混纺"), TEXT("叠好的格子毛毯，冬天看电视时盖。"), InHouse(FVector(85.f, 690.f, FT + 44.5f), 10.f), [&](APlanetProp::FSpec& S)
		{
			BoxOn(20.f, 15.f, 3.f, 1.2f)(S);
			Act(S, TEXT("抖一抖"), { TEXT("抖了抖毛毯，又叠好放回去。") });
			S.Bounce = 0.02f; S.Friction = 0.95f; S.Buoyancy = 1.6f;
		});
	}

	// ==================================================================================
	// Bedroom
	// ==================================================================================
	{
		UStaticMesh* Clock = Mesh([&](FKit& K, B& M)
		{
			const FLinearColor Case = B::VC(220, 70, 60);
			Lathe(M, FVector(-1.6f, 0.f, 5.6f), { {0.f, 0.f}, {4.6f, 0.f}, {4.8f, 0.4f}, {4.8f, 3.f}, {4.4f, 3.4f}, {0.f, 3.4f} }, 28, Case, true, true, AlongX);
			Lathe(M, FVector(1.85f, 0.f, 5.6f), { {4.1f, 0.f}, {0.f, 0.f} }, 28, White, false, false, AlongX);   // dial
			for (int32 h = 0; h < 12; ++h)
			{
				const float a = h * PI / 6.f;
				Thin(K, M, FVector(1.86f, FMath::Sin(a) * 3.4f - 0.15f, 5.6f + FMath::Cos(a) * 3.4f - 0.15f), FVector(1.92f, FMath::Sin(a) * 3.4f + 0.15f, 5.6f + FMath::Cos(a) * 3.4f + 0.15f), Black);
			}
			Thin(K, M, FVector(1.9f, -0.12f, 5.6f), FVector(1.95f, 0.12f, 8.f), Black);
			Thin(K, M, FVector(1.9f, 0.f, 5.48f), FVector(1.95f, 2.f, 5.72f), Black);
			for (const float y : { -2.6f, 2.6f })
			{
				Sphere(M, FVector(0.f, y, 10.4f), FVector(1.8f, 1.8f, 1.4f), 6, 12, Steel);
				Tube(M, { FVector(0.f, y * 0.8f, 1.3f), FVector(0.f, y * 1.2f, 0.f) }, 0.35f, 6, Steel);
			}
			Tube(M, Arc(FVector(0.f, 0.f, 11.f), 2.6f, FVector::RightVector, FVector::UpVector, 0.f, 180.f, 10), 0.3f, 6, Steel);
		});
		Item(Clock, TEXT("闹钟"), TEXT("日用品"), TEXT("铁皮外壳、石英机芯"), TEXT("双铃闹钟。按 E 看时间。"), InHouse(FVector(-325.f, 192.f, NightTop), -90.f), [&](APlanetProp::FSpec& S)
		{
			BoxOn(2.2f, 5.f, 6.6f, 0.32f)(S);
			Act(S, TEXT("看时间"), { TEXT("闹钟指着 {time}。闹铃定在明早 7:30。") });
		});
		UStaticMesh* Glasses = Mesh([&](FKit& K, B& M)
		{
			const FLinearColor Rim = B::VC(40, 34, 30), Lens = B::VC(200, 220, 230);
			for (const float y : { -3.4f, 3.4f })
			{
				Ring(M, FVector(0.f, y, 2.2f), 2.3f, FVector::RightVector, FVector::UpVector, 0.25f, Rim);
				Lathe(M, FVector(0.f, y, 2.2f), { {2.2f, 0.f}, {0.f, 0.f} }, 20, Lens, false, false, FQuat(FVector::YAxisVector, FMath::DegreesToRadians(90.f)));
				Tube(M, { FVector(0.f, y * 1.67f, 2.6f), FVector(-3.f, y * 1.7f, 2.4f), FVector(-6.f, y * 0.4f, 0.4f) }, 0.18f, 5, Rim);   // folded temples
			}
			Tube(M, Arc(FVector(0.f, 0.f, 2.6f), 1.1f, FVector::RightVector, FVector::UpVector, 20.f, 160.f, 8), 0.2f, 5, Rim);
		});
		Item(Glasses, TEXT("眼镜"), TEXT("随身物品"), TEXT("板材镜框、树脂镜片"), TEXT("看书用的眼镜。"), InHouse(FVector(-85.f, 192.f, NightTop), -90.f), [&](APlanetProp::FSpec& S)
		{
			BoxOn(3.3f, 6.f, 2.4f, 0.03f, -2.5f)(S);
			Act(S, TEXT("擦擦镜片"), { TEXT("擦了擦镜片，世界清楚多了。") });
			S.BreakSpeed = 600.f; S.ShardColor = FLinearColor(0.8f, 0.88f, 0.92f);
		});
		UStaticMesh* Glass = Mesh([&](FKit& K, B& M)
		{
			Lathe(M, FVector::ZeroVector, { {3.f, 0.f}, {3.2f, 0.9f}, {3.6f, 10.5f}, {3.4f, 10.5f}, {3.f, 1.2f}, {0.f, 1.2f} }, 24, B::VC(214, 232, 240), true, false);
			Lathe(M, FVector(0.f, 0.f, 1.2f), { {3.05f, 0.f}, {3.25f, 4.f}, {0.f, 4.f} }, 24, B::VC(150, 196, 226), false, true);
		});
		Item(Glass, TEXT("一杯水"), TEXT("饮品"), TEXT("玻璃杯、凉白开"), TEXT("床头的半杯水。"), InHouse(FVector(-68.f, 216.f, NightTop)), [&](APlanetProp::FSpec& S)
		{
			BoxOn(3.6f, 3.6f, 5.25f, 0.3f)(S);
			Act(S, TEXT("喝口水"), { TEXT("喝了一口水，好清爽。") });
			S.BreakSpeed = 400.f; S.ShardColor = FLinearColor(0.8f, 0.9f, 0.95f);
		});
		UStaticMesh* Bear = Mesh([&](FKit& K, B& M)
		{
			const FLinearColor Fur = B::VC(176, 124, 76), Light = B::VC(226, 190, 140), Eye = B::VC(20, 16, 14);
			Sphere(M, FVector(0.f, 0.f, 7.f), FVector(6.f, 7.f, 7.f), 10, 18, Fur);
			Sphere(M, FVector(1.2f, 0.f, 7.f), FVector(5.f, 5.f, 5.f), 8, 14, Light);
			Sphere(M, FVector(0.5f, 0.f, 17.f), FVector(5.5f, 5.5f, 5.f), 10, 18, Fur);
			Sphere(M, FVector(4.8f, 0.f, 16.2f), FVector(2.2f, 2.6f, 1.8f), 6, 12, Light);
			Sphere(M, FVector(6.7f, 0.f, 16.8f), FVector(0.6f, 0.8f, 0.5f), 4, 8, Eye);
			for (const float y : { -2.f, 2.f }) Sphere(M, FVector(4.6f, y, 18.6f), FVector(0.6f, 0.6f, 0.7f), 4, 8, Eye);
			for (const float y : { -4.f, 4.f }) Sphere(M, FVector(0.f, y, 21.4f), FVector(1.4f, 1.8f, 1.8f), 6, 10, Fur);
			for (const float y : { -6.6f, 6.6f }) Sphere(M, FVector(2.f, y, 8.5f), FVector(2.2f, 2.f, 4.f), 6, 10, Fur);
			for (const float y : { -3.6f, 3.6f }) Sphere(M, FVector(5.f, y, 2.4f), FVector(4.f, 2.6f, 2.4f), 6, 10, Fur);
		});
		Item(Bear, TEXT("毛绒熊"), TEXT("玩具"), TEXT("短毛绒、PP 棉"), TEXT("一只旧旧的泰迪熊。"), InHouse(FVector(-210.f, 150.f, F2 + 57.5f), 180.f), [&](APlanetProp::FSpec& S)
		{
			BoxOn(6.f, 8.6f, 11.5f, 0.32f, 2.f)(S);
			Act(S, TEXT("抱一抱"), { TEXT("抱了抱小熊，软乎乎的。"), TEXT("小熊的一只眼睛有点松了。") });
			S.Bounce = 0.1f; S.Friction = 0.95f; S.Buoyancy = 2.5f;
		});
		UStaticMesh* Slippers = Mesh([&](FKit& K, B& M)
		{
			const FLinearColor Sole = B::VC(220, 214, 200), Strap = B::VC(90, 120, 160);
			for (const float y : { -6.5f, 6.5f })
			{
				RoundSlab(M, FVector2D(13.f, 4.6f), 4.f, 0.f, 1.6f, 4, Sole, FVector(0.f, y, 0.f));
				Sphere(M, FVector(6.f, y, 1.6f), FVector(6.f, 4.8f, 3.f), 6, 14, [&](const FVector& N) { return N.Z < -0.1f ? Sole : Strap; });
			}
		});
		Item(Slippers, TEXT("拖鞋"), TEXT("衣物"), TEXT("棉布、EVA 鞋底"), TEXT("一双居家拖鞋。"), InHouse(FVector(-92.f, 95.f, F2 + 3.5f), 180.f), [&](APlanetProp::FSpec& S)
		{
			BoxOn(13.f, 11.2f, 2.3f, 0.4f)(S);
			S.Buoyancy = 2.f;
		});
	}

	// ==================================================================================
	// Study: desk and the low shelf
	// ==================================================================================
	{
		UStaticMesh* PenCup = Mesh([&](FKit& K, B& M)
		{
			Lathe(M, FVector::ZeroVector, { {3.6f, 0.f}, {3.8f, 0.4f}, {3.8f, 9.f}, {3.5f, 9.f}, {3.5f, 0.6f}, {0.f, 0.6f} }, 20, B::VC(60, 70, 80), true, false);
			const FLinearColor Ink[4] = { Black, Blue, Red, B::VC(250, 200, 40) };
			for (int32 p = 0; p < 4; ++p)
			{
				const float a = p * PI * 0.5f + 0.4f;
				const FVector Base(FMath::Cos(a) * 1.6f, FMath::Sin(a) * 1.6f, 0.8f), Top = Base + FVector(FMath::Cos(a) * 1.4f, FMath::Sin(a) * 1.4f, 12.5f - p * 0.8f);
				Tube(M, { Base, Top }, 0.45f, 6, p == 3 ? Ink[p] : White);
				Tube(M, { Top, Top + (Top - Base).GetSafeNormal() * 1.2f }, 0.5f, 6, Ink[p]);
			}
		});
		Item(PenCup, TEXT("笔筒"), TEXT("文具"), TEXT("金属笔筒、几支笔"), TEXT("插着黑、蓝、红笔和一支铅笔。"), InHouse(FVector(-112.f, -712.f, DeskTop)), [&](APlanetProp::FSpec& S)
		{
			BoxOn(3.9f, 3.9f, 7.3f, 0.3f)(S);
		});
		UStaticMesh* Calendar = Mesh([&](FKit& K, B& M)
		{
			for (const float s : { -1.f, 1.f })
			{
				const FQuat Q(FVector::YAxisVector, FMath::DegreesToRadians(s * 20.f));
				K.OBox(M, FVector(s * 2.f, 0.f, 6.f), FVector(0.15f, 8.f, 6.4f), Q, s > 0.f ? Paper : B::VC(60, 60, 64));
			}
			Thin(K, M, FVector(2.3f, -6.f, 9.f), FVector(4.0f, 6.f, 10.6f), Red);   // month heading (tilted face approximated)
			for (int32 r = 0; r < 4; ++r) Thin(K, M, FVector(2.4f - r * 0.6f, -6.f, 7.f - r * 1.6f), FVector(4.0f - r * 0.6f, 6.f, 7.3f - r * 1.6f), B::VC(160, 160, 160));
			Ring(M, FVector(0.f, -4.f, 12.4f), 0.7f, FVector::ForwardVector, FVector::UpVector, 0.12f, Steel);
			Ring(M, FVector(0.f, 4.f, 12.4f), 0.7f, FVector::ForwardVector, FVector::UpVector, 0.12f, Steel);
		});
		Item(Calendar, TEXT("台历"), TEXT("文具"), TEXT("卡纸、铁圈"), TEXT("今年的台历。按 E 看日期。"), InHouse(FVector(-80.f, -712.f, DeskTop), -90.f), [&](APlanetProp::FSpec& S)
		{
			BoxOn(4.4f, 8.f, 6.6f, 0.25f)(S);
			Act(S, TEXT("看日期"), { TEXT("今天是 {date}。") });
		});
		UStaticMesh* Headphones = Mesh([&](FKit& K, B& M)
		{
			const FLinearColor Band = B::VC(40, 40, 46), Cush = B::VC(70, 70, 76);
			for (const float y : { -7.f, 7.f })
			{
				Lathe(M, FVector(0.f, y, 0.f), { {0.f, 0.f}, {4.f, 0.f}, {4.2f, 2.6f}, {3.6f, 3.4f}, {0.f, 3.4f} }, 20, [&](int32 i) { return i >= 2 ? Cush : Band; });
			}
			Tube(M, Arc(FVector(-1.f, 0.f, 1.8f), 8.f, FVector::RightVector, -FVector::ForwardVector, 0.f, 180.f, 16), 0.9f, 8, Band);
		});
		Item(Headphones, TEXT("耳机"), TEXT("电子产品"), TEXT("蛋白皮耳罩、铝合金头梁"), TEXT("头戴式耳机。按 E 戴上听音乐。"), InHouse(FVector(66.f, -688.f, DeskTop), 15.f), [&](APlanetProp::FSpec& S)
		{
			BoxOn(5.f, 11.f, 1.9f, 0.26f, -3.f)(S);
			Toggle(S, TEXT("戴上听音乐"), TEXT("摘下耳机"), TEXT("耳机里放着轻柔的钢琴曲。"), TEXT("摘下了耳机，屋里很安静。"));
		});
		UStaticMesh* Calculator = Mesh([&](FKit& K, B& M)
		{
			RBox(K, M, FVector(-8.f, -4.5f, 0.f), FVector(8.f, 4.5f, 1.2f), 0.4f, B::VC(52, 56, 62));
			Thin(K, M, FVector(3.5f, -3.6f, 1.2f), FVector(7.f, 3.6f, 1.26f), B::VC(170, 186, 160));
			for (int32 r = 0; r < 5; ++r) for (int32 c = 0; c < 4; ++c)
				RBox(K, M, FVector(-7.f + r * 2.1f, -3.4f + c * 1.8f, 1.2f), FVector(-5.6f + r * 2.1f, -2.2f + c * 1.8f, 1.5f), 0.1f, r == 0 && c == 3 ? B::VC(230, 120, 50) : B::VC(200, 200, 204));
		});
		Item(Calculator, TEXT("计算器"), TEXT("文具"), TEXT("ABS 塑料、太阳能电池"), TEXT("科学计算器。按 E 算一道题。"), InHouse(FVector(-80.f, -683.f, DeskTop), 90.f), [&](APlanetProp::FSpec& S)
		{
			BoxOn(8.f, 4.5f, 0.75f, 0.12f)(S);
			Act(S, TEXT("算一算"), { TEXT("2 × π × 150 米 ≈ 942 米：绕星球一圈有这么远。"), TEXT("365 × 24 = 8760：一年有这么多小时。"), TEXT("4/3 × π × 150³ ≈ 1414 万立方米：整颗星球的体积。"), TEXT("12 × 12 = 144。") });
		});
		// On the low shelf between the bedroom and the study
		UStaticMesh* Globe = Mesh([&](FKit& K, B& M)
		{
			Lathe(M, FVector::ZeroVector, { {0.f, 0.f}, {6.f, 0.f}, {6.f, 1.2f}, {2.f, 2.4f}, {1.f, 4.f}, {0.6f, 4.f} }, 24, Walnut, true, false);
			const FQuat Tilt(FVector::XAxisVector, FMath::DegreesToRadians(23.4f));
			Sphere(M, FVector(0.f, 0.f, 15.f), FVector(10.f), 14, 28, [&](const FVector& N)
			{
				const FVector P = Tilt.UnrotateVector(N);
				const float L = FMath::PerlinNoise3D(P * 2.1f + FVector(3.1f, 1.7f, 0.4f)) + 0.35f * FMath::PerlinNoise3D(P * 5.f);
				if (FMath::Abs(P.Z) > 0.9f) return B::VC(240, 244, 246);
				return L > 0.12f ? (L > 0.3f ? B::VC(190, 160, 90) : B::VC(110, 170, 90)) : B::VC(70, 130, 200);
			});
			Tube(M, Arc(FVector(0.f, 0.f, 15.f), 11.f, Tilt.RotateVector(FVector::UpVector), Tilt.RotateVector(FVector::ForwardVector), -100.f, 100.f, 20), 0.4f, 6, B::VC(200, 170, 90));
			Tube(M, { FVector(0.f, 0.f, 3.5f), Tilt.RotateVector(FVector(0.f, 0.f, -11.f)) + FVector(0.f, 0.f, 15.f) }, 0.5f, 6, B::VC(200, 170, 90));
		});
		Item(Globe, TEXT("地球仪"), TEXT("装饰"), TEXT("胡桃木底座、纸面球体"), TEXT("一只老式地球仪。按 E 转一转。"), InHouse(FVector(-115.f, -282.f, ShelfTop)), [&](APlanetProp::FSpec& S)
		{
			BoxOn(10.5f, 10.5f, 12.5f, 0.9f)(S);
			Act(S, TEXT("转一转"), { TEXT("转了转地球仪，手指停在了{place}附近。"), TEXT("地球仪转啊转，比咱们这颗小星球大多了。") });
		});
		UStaticMesh* Stapler = Mesh([&](FKit& K, B& M)
		{
			const FLinearColor Base = B::VC(40, 40, 44);
			SoftBox(M, FVector(0.f, 0.f, 0.5f), FVector(7.f, 2.f, 0.5f), 0.45f, Base);
			K.Box(M, FVector(4.2f, -0.8f, 1.f), FVector(6.4f, 0.8f, 1.08f), Steel);                       // anvil
			K.Box(M, FVector(-6.4f, -1.2f, 1.1f), FVector(6.2f, 1.2f, 2.5f), Shade(Steel, 0.9f));            // magazine
			const FQuat Tilt(FVector::YAxisVector, FMath::DegreesToRadians(2.5f));
			SoftBox(M, FVector(0.5f, 0.f, 3.25f), FVector(7.1f, 1.7f, 0.95f), 0.85f, Red, Tilt, 0.25f);   // arm
			K.OBox(M, FVector(1.f, 0.f, 4.22f), FVector(4.f, 0.5f, 0.05f), Tilt, Shade(Red, 1.2f));          // grip pad
			Lathe(M, FVector(-6.2f, -2.f, 2.2f), { {0.9f, 0.f}, {0.9f, 4.f} }, 12, Steel, true, true, FQuat(FVector::XAxisVector, FMath::DegreesToRadians(-90.f)));   // hinge
		});
		Item(Stapler, TEXT("订书机"), TEXT("文具"), TEXT("钢、ABS 塑料"), TEXT("订书机，里面装满了订书钉。"), InHouse(FVector(-70.f, -284.f, ShelfTop), 10.f), [&](APlanetProp::FSpec& S)
		{
			BoxOn(7.5f, 2.f, 2.f, 0.28f)(S);
			Act(S, TEXT("订一下"), { TEXT("咔嚓！订好了。") });
		});
		UStaticMesh* Tape = Mesh([&](FKit& K, B& M)
		{
			Lathe(M, FVector::ZeroVector, { {2.6f, 0.f}, {4.6f, 0.f}, {4.6f, 1.9f}, {2.6f, 1.9f}, {2.6f, 0.f} }, 28, [&](int32 i) { return i == 1 ? B::VC(236, 224, 170) : B::VC(220, 206, 150); }, false, false);
			Lathe(M, FVector::ZeroVector, { {2.6f, 0.f}, {2.2f, 0.f}, {2.2f, 1.9f}, {2.6f, 1.9f} }, 28, B::VC(200, 180, 140), false, false);
		});
		Item(Tape, TEXT("胶带"), TEXT("文具"), TEXT("BOPP 胶带"), TEXT("一卷透明胶带。"), InHouse(FVector(-38.f, -282.f, ShelfTop)), [&](APlanetProp::FSpec& S)
		{
			BoxOn(4.6f, 4.6f, 0.95f, 0.08f)(S);
			Act(S, TEXT("撕一段"), { TEXT("嘶啦——撕下一段胶带。") });
		});
		UStaticMesh* Scissors = Mesh([&](FKit& K, B& M)
		{
			K.OBox(M, FVector(4.f, 0.4f, 0.3f), FVector(4.6f, 0.5f, 0.1f), FQuat(FVector::ZAxisVector, FMath::DegreesToRadians(-4.f)), Steel);
			Ring(M, FVector(-3.6f, 1.6f, 0.3f), 1.6f, FVector::ForwardVector, FVector::RightVector, 0.35f, Red);
			Tube(M, { FVector(-2.f, 1.2f, 0.3f), FVector(0.f, 0.3f, 0.3f) }, 0.35f, 6, Red);
		});
		UStaticMesh* Blade = Mesh([&](FKit& K, B& M)
		{
			K.OBox(M, FVector(4.f, -0.4f, 0.5f), FVector(4.6f, 0.5f, 0.1f), FQuat(FVector::ZAxisVector, FMath::DegreesToRadians(4.f)), Shade(Steel, 0.95f));
			Ring(M, FVector(-3.6f, -1.6f, 0.5f), 1.6f, FVector::ForwardVector, FVector::RightVector, 0.35f, Red);
			Tube(M, { FVector(-2.f, -1.2f, 0.5f), FVector(0.f, -0.3f, 0.5f) }, 0.35f, 6, Red);
			Lathe(M, FVector(0.f, 0.f, 0.f), { {0.4f, 0.f}, {0.4f, 0.8f} }, 8, Steel);
		});
		Item(Scissors, TEXT("剪刀"), TEXT("文具"), TEXT("不锈钢、ABS 手柄"), TEXT("一把剪刀。Z 张开。"), InHouse(FVector(-5.f, -285.f, ShelfTop), 0.f), [&](APlanetProp::FSpec& S)
		{
			BoxOn(8.6f, 3.4f, 0.4f, 0.07f)(S);
			APlanetProp::FPart P; P.Mesh = Blade; P.Pivot = FVector::ZeroVector; P.Axis = FVector::ZAxisVector; P.Angle = 28.f;
			S.Parts = { P };
			S.OpenVerb = TEXT("张开剪刀"); S.CloseVerb = TEXT("合上剪刀"); S.OpenSeconds = 0.25f;
		});
		UStaticMesh* Ruler = Mesh([&](FKit& K, B& M)
		{
			K.Box(M, FVector(-15.f, -1.6f, 0.f), FVector(15.f, 1.6f, 0.25f), B::VC(230, 236, 240));
			for (int32 cm = 0; cm <= 28; ++cm)
			{
				const float x = -14.f + cm, L = cm % 5 == 0 ? 0.9f : 0.5f;
				Thin(K, M, FVector(x - 0.04f, 1.6f - L, 0.25f), FVector(x + 0.04f, 1.6f, 0.27f), Black);
			}
		});
		Item(Ruler, TEXT("尺子"), TEXT("文具"), TEXT("有机玻璃"), TEXT("30 cm 直尺。"), InHouse(FVector(40.f, -278.f, ShelfTop), 0.f), [&](APlanetProp::FSpec& S)
		{
			BoxOn(15.f, 1.6f, 0.2f, 0.03f)(S);
		});
		UStaticMesh* Notes = Mesh([&](FKit& K, B& M)
		{
			// A pad of sticky notes: the sheets show as fine layers, the top one has its corner lifting
			for (int32 l = 0; l < 9; ++l)
			{
				const float z = l * 0.12f;
				K.Box(M, FVector(-3.8f + (l % 3) * 0.03f, -3.8f, z), FVector(3.8f, 3.8f - (l % 2) * 0.04f, z + 0.12f), (l % 2) ? B::VC(250, 230, 100) : B::VC(242, 218, 86));
			}
			K.Box(M, FVector(-3.8f, -3.8f, 1.08f), FVector(1.6f, 3.8f, 1.16f), B::VC(254, 240, 130));
			K.OBox(M, FVector(2.65f, 0.f, 1.3f), FVector(1.1f, 3.8f, 0.04f), FQuat(FVector::YAxisVector, FMath::DegreesToRadians(-14.f)), B::VC(254, 240, 130));
			for (int32 r = 0; r < 3; ++r) K.Box(M, FVector(-2.8f, -2.4f + r * 1.3f, 1.16f), FVector(-0.4f - r * 0.5f, -2.25f + r * 1.3f, 1.18f), B::VC(60, 70, 120));   // a few words
		});
		Item(Notes, TEXT("便利贴"), TEXT("文具"), TEXT("便签纸"), TEXT("一沓黄色便利贴。"), InHouse(FVector(78.f, -284.f, ShelfTop), 12.f), [&](APlanetProp::FSpec& S)
		{
			BoxOn(3.8f, 3.8f, 0.6f, 0.05f)(S);
			Act(S, TEXT("写一张"), { TEXT("写了一张便利贴：记得给多肉浇水。"), TEXT("写了一张便利贴：周末去开船。"), TEXT("写了一张便利贴：电水壶别忘了关。") });
		});
		UStaticMesh* Radio = Mesh([&](FKit& K, B& M)
		{
			const FLinearColor Case = B::VC(150, 196, 180), Grille = B::VC(220, 214, 196);
			RBox(K, M, FVector(-5.f, -12.f, 0.f), FVector(5.f, 12.f, 13.f), 1.6f, Case);
			Lathe(M, FVector(5.f, -4.f, 6.5f), { {4.4f, 0.f}, {0.f, 0.f} }, 24, Grille, false, false, AlongX);
			for (int32 r = -3; r <= 3; ++r) Thin(K, M, FVector(5.01f, -8.f, 6.5f + r * 1.1f - 0.12f), FVector(5.06f, 0.f, 6.5f + r * 1.1f + 0.12f), Shade(Grille, 0.7f));
			Lathe(M, FVector(5.f, 7.f, 8.f), { {1.6f, 0.f}, {1.6f, 0.8f}, {0.f, 0.8f} }, 16, B::VC(240, 236, 226), false, true, AlongX);   // dial
			Thin(K, M, FVector(5.f, 3.f, 3.f), FVector(5.1f, 10.f, 4.2f), B::VC(240, 220, 160));       // frequency window
			Tube(M, { FVector(-2.f, 10.f, 13.f), FVector(-6.f, 14.f, 32.f) }, 0.25f, 6, Steel);         // antenna
			Tube(M, Arc(FVector(0.f, 0.f, 13.f), 9.f, FVector::RightVector, FVector::UpVector, 25.f, 155.f, 12), 0.5f, 6, B::VC(70, 60, 50));   // carry handle
		});
		Item(Radio, TEXT("收音机"), TEXT("电器"), TEXT("ABS 外壳、扬声器"), TEXT("复古收音机。按 E 打开。"), InHouse(FVector(168.f, -284.f, ShelfTop), -90.f), [&](APlanetProp::FSpec& S)
		{
			BoxOn(5.f, 12.f, 6.6f, 1.1f)(S);
			Toggle(S, TEXT("打开收音机"), TEXT("关掉收音机"), TEXT("收音机沙沙几声，传来轻快的爵士乐。"), TEXT("关掉了收音机。"));
			S.LightIntensity = 1.2f; S.LightColor = FLinearColor(1.f, 0.7f, 0.3f); S.LightRadius = 50.f; S.LightOffset = FVector(7.f, 6.f, 4.f);
		});
	}

	// ==================================================================================
	// By the front door
	// ==================================================================================
	{
		UStaticMesh* Sneakers = Mesh([&](FKit& K, B& M)
		{
			const FLinearColor Sole = B::VC(240, 240, 236), Upper = B::VC(60, 110, 190), Lace = White;
			for (const float y : { -6.f, 6.f })
			{
				RoundSlab(M, FVector2D(14.f, 4.8f), 4.4f, 0.f, 2.2f, 4, Sole, FVector(0.f, y, 0.f));
				Sphere(M, FVector(1.f, y, 2.2f), FVector(13.f, 4.6f, 5.6f), 8, 18, [&](const FVector& N) { return N.Z < -0.2f ? Sole : Upper; });
				for (int32 l = 0; l < 4; ++l) Thin(K, M, FVector(2.f + l * 1.8f - 0.3f, y - 2.f, 7.f - l * 0.6f), FVector(2.f + l * 1.8f + 0.3f, y + 2.f, 7.3f - l * 0.6f), Lace);
				Lathe(M, FVector(-6.f, y, 6.f), { {2.6f, 0.f}, {2.4f, 1.6f}, {0.f, 1.6f} }, 14, B::VC(30, 30, 34), false, false);   // opening
			}
		});
		Item(Sneakers, TEXT("运动鞋"), TEXT("衣物"), TEXT("网面、橡胶大底"), TEXT("一双跑鞋，42 码。"), InHouse(FVector(300.f, -150.f, FT + 0.5f), 180.f), [&](APlanetProp::FSpec& S)
		{
			BoxOn(14.f, 11.f, 4.f, 0.7f)(S);
			S.Buoyancy = 1.5f;
		});
		UStaticMesh* Umbrella = Mesh([&](FKit& K, B& M)
		{
			const FLinearColor Canopy = B::VC(40, 60, 110), Handle = B::VC(90, 56, 34);
			Lathe(M, FVector(-38.f, 0.f, 3.f), { {0.f, 0.f}, {0.5f, 0.f}, {0.5f, 8.f} }, 10, Steel, false, false, AlongX);                     // tip and shaft
			Lathe(M, FVector(-30.f, 0.f, 3.f), { {0.6f, 0.f}, {2.8f, 8.f}, {3.f, 34.f}, {2.6f, 42.f}, {1.f, 44.f} }, 16, [&](int32 i) { return i == 1 ? Shade(Canopy, 0.85f) : Canopy; }, false, false, AlongX);
			Tube(M, { FVector(-30.f + 26.f, 0.f, 3.f + 3.1f), FVector(-30.f + 28.f, 0.f, 3.f + 3.2f) }, 0.4f, 6, Steel);   // strap button
			// Straight grip, then the J hook curling round in the plane of the floor
			TArray<FVector> Hook = { FVector(14.f, 0.f, 3.f), FVector(24.f, 0.f, 3.f) };
			for (int32 k = 1; k <= 8; ++k) { const float a = PI * k / 8.f; Hook.Add(FVector(24.f + FMath::Sin(a) * 4.f, (1.f - FMath::Cos(a)) * 4.f, 3.f)); }
			Tube(M, Hook, 1.1f, 8, Handle);
		});
		Item(Umbrella, TEXT("雨伞"), TEXT("日用品"), TEXT("碳纤维伞骨、防水布"), TEXT("一把长柄伞，收着放在门口。"), InHouse(FVector(250.f, -395.f, FT + 0.5f), 90.f), [&](APlanetProp::FSpec& S)
		{
			S.Half = FVector(34.f, 5.5f, 3.f); S.Offset = FVector(-4.f, 3.f, 3.f); S.Mass = 0.55f;
			Act(S, TEXT("抖一抖"), { TEXT("抖了抖雨伞。今天天气很好，用不上。") });
		});
	}

	// ==================================================================================
	// Garage workbench
	// ==================================================================================
	{
		const float BenchX = -GarDepth + WT + 32.f, BenchTop = 12.f + 92.5f;
		UStaticMesh* Torch = Mesh([&](FKit& K, B& M)
		{
			Lathe(M, FVector(-10.f, 0.f, 2.2f), { {0.f, 0.f}, {1.6f, 0.f}, {1.7f, 0.4f}, {1.7f, 12.f}, {2.2f, 14.f}, {2.6f, 17.f}, {2.6f, 18.5f}, {0.f, 18.5f} }, 18,
				[&](int32 i) { return i >= 4 ? B::VC(60, 62, 66) : B::VC(30, 30, 34); }, true, false, AlongX);
			Lathe(M, FVector(8.5f, 0.f, 2.2f), { {2.4f, 0.f}, {0.f, 0.f} }, 18, B::VC(250, 246, 220), false, false, AlongX);   // lens
			K.Box(M, FVector(-2.f, -0.6f, 3.8f), FVector(0.f, 0.6f, 4.15f), B::VC(220, 60, 40));   // switch
		});
		Item(Torch, TEXT("手电筒"), TEXT("工具"), TEXT("铝合金、LED"), TEXT("强光手电。按 E 开关。"), InGarage(FVector(BenchX, -128.f, BenchTop), 0.f), [&](APlanetProp::FSpec& S)
		{
			BoxOn(9.3f, 2.6f, 2.6f, 0.24f, -0.7f)(S);
			Toggle(S, TEXT("打开手电筒"), TEXT("关掉手电筒"), TEXT("咔哒，手电筒亮了。"), TEXT("关掉了手电筒。"));
			S.LightIntensity = 260.f; S.LightColor = FLinearColor(1.f, 0.96f, 0.88f); S.LightRadius = 1800.f; S.LightOffset = FVector(9.f, 0.f, 2.2f); S.bSpotLight = true;
		});
		UStaticMesh* Hammer = Mesh([&](FKit& K, B& M)
		{
			// Ash handle with a rubber grip, a forged head: round striking face on +Y, curved claw on -Y
			const FLinearColor Ash = B::VC(196, 146, 84), Grip = B::VC(30, 30, 34), Head = B::VC(96, 100, 108), Face = B::VC(170, 174, 180);
			TaperTube(M, { FVector(-14.f, 0.f, 1.2f), FVector(-6.f, 0.f, 1.2f), FVector(4.f, 0.f, 1.2f), FVector(13.f, 0.f, 1.2f) }, { 1.3f, 1.25f, 1.0f, 1.05f }, 12, [&](int32) { return Ash; });
			TaperTube(M, { FVector(-14.3f, 0.f, 1.2f), FVector(-10.f, 0.f, 1.2f), FVector(-5.5f, 0.f, 1.2f) }, { 1.45f, 1.5f, 1.35f }, 12, [&](int32) { return Grip; }, 8, 0.05f);
			SoftBox(M, FVector(13.f, 0.f, 1.5f), FVector(1.9f, 2.4f, 1.5f), 0.5f, Head);                                    // eye
			Lathe(M, FVector(13.f, 2.f, 1.5f), { {1.25f, 0.f}, {1.35f, 1.8f}, {1.6f, 2.6f}, {1.6f, 3.4f}, {1.4f, 3.6f}, {0.f, 3.6f} }, 16, [&](int32 i) { return i >= 3 ? Face : Head; }, false, true, AlongY);
			for (const float cx : { 12.35f, 13.65f })   // split claw: two curved prongs
				TaperTube(M, { FVector(cx, -2.f, 1.5f), FVector(cx, -4.f, 1.4f), FVector(cx, -6.f, 1.1f), FVector(cx, -7.6f, 0.6f) }, { 0.75f, 0.68f, 0.52f, 0.3f }, 10, [&](int32) { return Head; });
		});
		Item(Hammer, TEXT("锤子"), TEXT("工具"), TEXT("碳钢锤头、白蜡木柄"), TEXT("羊角锤。"), InGarage(FVector(BenchX, 2.f, BenchTop), 0.f), [&](APlanetProp::FSpec& S)
		{
			BoxOn(14.6f, 5.5f, 1.5f, 0.6f, 0.5f)(S);
			S.Offset.Y = -1.f;
			Act(S, TEXT("敲两下"), { TEXT("在工作台上敲了两下：咚咚。") });
		});
		UStaticMesh* Measure = Mesh([&](FKit& K, B& M)
		{
			// Rounded yellow case with a rubber band, lock button, belt clip and the steel tape's hook poking out
			const FLinearColor Case = B::VC(250, 200, 30), Rubber = B::VC(40, 40, 44), Tape = B::VC(236, 214, 70);
			SoftBox(M, FVector(0.f, 0.f, 3.4f), FVector(3.6f, 1.9f, 3.4f), 1.8f, Case);
			SoftBox(M, FVector(0.f, 0.f, 3.4f), FVector(3.7f, 1.3f, 3.5f), 1.7f, Rubber);
			Lathe(M, FVector(0.f, 1.9f, 3.6f), { {2.2f, 0.f}, {2.2f, 0.12f}, {0.f, 0.16f} }, 24, B::VC(200, 40, 36), false, true, AlongY);         // badge
			Lathe(M, FVector(0.f, -1.9f, 3.6f), { {2.2f, 0.f}, {2.2f, 0.12f}, {0.f, 0.16f} }, 24, Shade(Case, 0.9f), false, true, FQuat(FVector::XAxisVector, PI * 0.5f));
			SoftBox(M, FVector(1.2f, 0.f, 6.95f), FVector(1.1f, 0.5f, 0.35f), 0.3f, Rubber);                          // lock
			K.Box(M, FVector(-3.9f, -0.9f, 1.2f), FVector(-3.6f, 0.9f, 5.6f), Shade(K.Steel, 0.9f));                 // belt clip
			K.Box(M, FVector(3.4f, -0.85f, 0.45f), FVector(4.4f, 0.85f, 0.55f), Tape);                               // tape
			K.Box(M, FVector(4.3f, -1.f, 0.45f), FVector(4.5f, 1.f, 1.5f), K.Steel);                                  // hook
		});
		Item(Measure, TEXT("卷尺"), TEXT("工具"), TEXT("ABS 外壳、钢卷尺 5 m"), TEXT("5 米钢卷尺。按 E 量一量。"), InGarage(FVector(BenchX, 40.f, BenchTop), 0.f), [&](APlanetProp::FSpec& S)
		{
			BoxOn(4.2f, 2.f, 3.4f, 0.28f, 0.4f)(S);
			Act(S, TEXT("量一量"), { TEXT("拉出卷尺量了量：工作台宽 65 厘米。"), TEXT("量了量车库门：4 米多一点。") });
		});
	}

	// ==================================================================================
	// Beach terrace
	// ==================================================================================
	{
		const float SideTop = FT + 42.5f;
		UStaticMesh* Shades = Mesh([&](FKit& K, B& M)
		{
			const FLinearColor Rim = B::VC(30, 30, 34), Lens = B::VC(30, 40, 60);
			for (const float y : { -3.6f, 3.6f })
			{
				Ring(M, FVector(0.f, y, 2.2f), 2.5f, FVector::RightVector, FVector::UpVector, 0.3f, Rim);
				Lathe(M, FVector(0.f, y, 2.2f), { {2.4f, 0.f}, {0.f, 0.f} }, 20, Lens, false, false, FQuat(FVector::YAxisVector, FMath::DegreesToRadians(90.f)));
				Tube(M, { FVector(0.f, y * 1.69f, 2.6f), FVector(-3.f, y * 1.7f, 2.4f), FVector(-6.f, y * 0.4f, 0.4f) }, 0.2f, 5, Rim);
			}
			Tube(M, Arc(FVector(0.f, 0.f, 2.8f), 1.2f, FVector::RightVector, FVector::UpVector, 20.f, 160.f, 8), 0.22f, 5, Rim);
		});
		Item(Shades, TEXT("墨镜"), TEXT("随身物品"), TEXT("TR90 镜框、偏光镜片"), TEXT("一副偏光墨镜。"), InHouse(FVector(868.f, 442.f, SideTop), 180.f), [&](APlanetProp::FSpec& S)
		{
			BoxOn(3.3f, 6.4f, 2.5f, 0.03f, -2.5f)(S);
			Act(S, TEXT("戴上看看"), { TEXT("戴上墨镜，海面一下子不刺眼了。") });
		});
		UStaticMesh* Sunscreen = Mesh([&](FKit& K, B& M)
		{
			// Squeeze tube standing on its flip cap: round at the cap, pinched flat into a crimped seal at the top
			const FLinearColor Tube = B::VC(250, 160, 50), Cap = White, Label = B::VC(255, 236, 200);
			Lathe(M, FVector::ZeroVector, { {0.f, 0.f}, {2.2f, 0.f}, {2.4f, 0.4f}, {2.4f, 2.6f}, {2.1f, 3.f}, {0.f, 3.f} }, 20, Cap);
			K.Box(M, FVector(-0.5f, -2.42f, 1.f), FVector(0.5f, -2.3f, 2.4f), Shade(Cap, 0.85f));   // hinge
			// One smooth loft: a round-ish section at the cap squashed into a flat seam at the top
			constexpr int32 Rows = 14, Sides = 28;
			TArray<FVector> P; P.SetNum((Rows + 1) * Sides);
			for (int32 r = 0; r <= Rows; ++r)
			{
				const float t = r / float(Rows), z = 3.f + t * 12.8f, w = FMath::Lerp(2.f, 3.4f, FMath::Pow(t, 0.7f)), d = FMath::Lerp(2.f, 0.3f, FMath::Pow(t, 1.4f));
				for (int32 k = 0; k < Sides; ++k)
				{
					const float A = 2.f * PI * k / Sides, c = FMath::Cos(A), sn = FMath::Sin(A);
					const float e = FMath::Lerp(1.f, 0.45f, t);   // squarer as it flattens
					P[r * Sides + k] = FVector(d * FMath::Sign(c) * FMath::Pow(FMath::Abs(c), e), w * FMath::Sign(sn) * FMath::Pow(FMath::Abs(sn), e), z);
				}
			}
			auto At = [&](int32 r, int32 k) { return P[FMath::Clamp(r, 0, Rows) * Sides + (k + Sides) % Sides]; };
			auto Nrm = [&](int32 r, int32 k)
			{
				const FVector Around = At(r, k + 1) - At(r, k - 1), Up = At(r + 1, k) - At(r - 1, k), V = At(r, k);
				FVector N = FVector::CrossProduct(Around, Up).GetSafeNormal();
				return FVector::DotProduct(N, FVector(V.X, V.Y, 0.f)) < 0.f ? -N : N;
			};
			for (int32 r = 0; r < Rows; ++r)
			{
				const float t = (r + 0.5f) / Rows;
				const FLinearColor Col = t > 0.3f && t < 0.72f ? Label : Tube;
				for (int32 k = 0; k < Sides; ++k)
				{
					M.AddTriN(At(r, k), At(r, k + 1), At(r + 1, k + 1), Nrm(r, k), Nrm(r, k + 1), Nrm(r + 1, k + 1), Col);
					M.AddTriN(At(r, k), At(r + 1, k + 1), At(r + 1, k), Nrm(r, k), Nrm(r + 1, k + 1), Nrm(r + 1, k), Col);
				}
			}
			K.Box(M, FVector(-0.32f, -3.45f, 15.4f), FVector(0.32f, 3.45f, 16.2f), Shade(Tube, 0.85f));      // crimp
			for (int32 c = 0; c < 8; ++c) K.Box(M, FVector(-0.34f, -3.f + c * 0.85f, 15.5f), FVector(0.34f, -2.7f + c * 0.85f, 16.1f), Shade(Tube, 0.7f));
			Thin(K, M, FVector(1.3f, -1.4f, 8.2f), FVector(1.62f, 1.4f, 9.4f), B::VC(240, 110, 40));        // "SPF 50"
		});
		Item(Sunscreen, TEXT("防晒霜"), TEXT("日用品"), TEXT("PE 软管"), TEXT("SPF 50 防晒霜。"), InHouse(FVector(885.f, 466.f, SideTop), 0.f), [&](APlanetProp::FSpec& S)
		{
			BoxOn(2.4f, 3.5f, 8.f, 0.2f)(S);
			Act(S, TEXT("抹一点"), { TEXT("抹了点防晒霜，有股椰子味。") });
			S.Buoyancy = 1.4f;
		});
		UStaticMesh* Frisbee = Mesh([&](FKit& K, B& M)
		{
			const FLinearColor Col = B::VC(240, 80, 60);
			Lathe(M, FVector::ZeroVector, { {12.f, 0.f}, {13.4f, 1.f}, {13.6f, 2.4f}, {12.6f, 3.2f}, {6.f, 3.5f}, {0.f, 3.5f} }, 36, [&](int32 i) { return i == 3 ? Shade(Col, 1.1f) : Col; }, false, true);
			Lathe(M, FVector::ZeroVector, { {12.f, 0.f}, {11.6f, 0.f}, {11.6f, 2.9f}, {0.f, 2.9f} }, 36, Shade(Col, 0.8f), false, false);
			Ring(M, FVector(0.f, 0.f, 3.52f), 8.f, FVector::ForwardVector, FVector::RightVector, 0.15f, White);
		});
		Item(Frisbee, TEXT("飞盘"), TEXT("玩具"), TEXT("PE 塑料"), TEXT("175 克标准飞盘。拿起来按 Q 扔出去。"), InHouse(FVector(650.f, 640.f, FT + 0.6f), 0.f), [&](APlanetProp::FSpec& S)
		{
			BoxOn(13.6f, 13.6f, 1.8f, 0.175f)(S);
			S.Bounce = 0.35f; S.Buoyancy = 3.f;
		});
		UStaticMesh* Racket = Mesh([&](FKit& K, B& M)
		{
			const FLinearColor FrameCol = B::VC(40, 160, 120), Grip = B::VC(240, 240, 236);
			TArray<FVector> Hoop;
			for (int32 k = 0; k < 28; ++k) { const float a = 2.f * PI * k / 28.f; Hoop.Add(FVector(20.f + FMath::Cos(a) * 11.f, FMath::Sin(a) * 9.f, 1.f)); }
			Tube(M, Hoop, 0.5f, 6, FrameCol, true);
			for (int32 k = -3; k <= 3; ++k)
			{
				const float y = k * 2.4f, hx = 11.f * FMath::Sqrt(FMath::Max(0.f, 1.f - FMath::Square(y / 9.f)));
				Thin(K, M, FVector(20.f - hx, y - 0.05f, 0.97f), FVector(20.f + hx, y + 0.05f, 1.03f), White);
				const float x = 20.f + k * 3.f, hy = 9.f * FMath::Sqrt(FMath::Max(0.f, 1.f - FMath::Square((x - 20.f) / 11.f)));
				Thin(K, M, FVector(x - 0.05f, -hy, 0.97f), FVector(x + 0.05f, hy, 1.03f), White);
			}
			Tube(M, { FVector(-16.f, 0.f, 1.f), FVector(9.f, 0.f, 1.f) }, 0.35f, 6, Steel);
			Lathe(M, FVector(-33.f, 0.f, 1.f), { {0.f, 0.f}, {1.3f, 0.f}, {1.2f, 17.f}, {0.6f, 18.f} }, 10, Grip, true, false, AlongX);
		});
		Item(Racket, TEXT("羽毛球拍"), TEXT("运动"), TEXT("碳纤维拍框、尼龙拍线"), TEXT("一支羽毛球拍。"), InHouse(FVector(640.f, 300.f, FT + 0.5f), 30.f), [&](APlanetProp::FSpec& S)
		{
			BoxOn(32.f, 9.5f, 1.3f, 0.09f, -1.f)(S);
			Act(S, TEXT("挥两下"), { TEXT("挥了两下拍子，呼呼生风。") });
			S.Buoyancy = 2.f;
		});
	}
}
