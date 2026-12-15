// Finding things by what people call them: rooms, categories, everyday words ("喝的", "cup"), and the query
// commands built on them (search, rooms, catalog, categories, visit, wait, history). The rest of the command
// table is in PlanetApi.cpp.

#include "PlanetApi.h"
#include "PlanetApiCommands.h"
#include "PlanetCharacter.h"
#include "PlanetDaily.h"
#include "PlanetInteract.h"
#include "PlanetMovementComponent.h"
#include "PlanetPlayerController.h"
#include "PlanetWorld.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Components/CapsuleComponent.h"

namespace PlanetApiQueryDetail
{
	static double QRound(double V, double Scale) { return FMath::RoundToDouble(V * Scale) / Scale; }
	static TSharedRef<FJsonObject> QJson() { return MakeShared<FJsonObject>(); }
	static void QAdd(TArray<TSharedPtr<FJsonValue>>& Arr, const TSharedRef<FJsonObject>& J) { Arr.Add(MakeShared<FJsonValueObject>(J)); }
	static TSharedPtr<FJsonValue> QStr(const FString& S) { return MakeShared<FJsonValueString>(S); }

	/** Everyday words and the parts of names (or categories) they mean. */
	struct FWordAlias { const TCHAR* Word; const TCHAR* Hits; };
	static const FWordAlias WordAliases[] = {
		{ TEXT("杯子"), TEXT("杯") }, { TEXT("cup"), TEXT("杯") }, { TEXT("mug"), TEXT("杯") }, { TEXT("glass"), TEXT("杯") },
		{ TEXT("喝的"), TEXT("饮品") }, { TEXT("饮料"), TEXT("饮品") }, { TEXT("drink"), TEXT("饮品") },
		{ TEXT("water"), TEXT("一杯水|矿泉水") }, { TEXT("水"), TEXT("一杯水|矿泉水") }, { TEXT("milk"), TEXT("牛奶") }, { TEXT("juice"), TEXT("汁") }, { TEXT("coffee"), TEXT("咖啡") },
		{ TEXT("吃的"), TEXT("食物") }, { TEXT("食物"), TEXT("食物") }, { TEXT("food"), TEXT("食物") },
		{ TEXT("水果"), TEXT("苹果|香蕉|橙") }, { TEXT("fruit"), TEXT("苹果|香蕉|橙") },
		{ TEXT("apple"), TEXT("苹果") }, { TEXT("banana"), TEXT("香蕉") }, { TEXT("orange"), TEXT("橙") }, { TEXT("bread"), TEXT("面包") }, { TEXT("egg"), TEXT("鸡蛋") },
		{ TEXT("鞋子"), TEXT("鞋") }, { TEXT("shoes"), TEXT("鞋") }, { TEXT("slippers"), TEXT("拖鞋") },
		{ TEXT("书"), TEXT("读物") }, { TEXT("book"), TEXT("读物") }, { TEXT("读的"), TEXT("读物") }, { TEXT("magazine"), TEXT("杂志") },
		{ TEXT("pen"), TEXT("笔") }, { TEXT("文具"), TEXT("文具|笔|订书机|胶带|剪刀|尺|便利贴|计算器") },
		{ TEXT("灯"), TEXT("灯|蜡烛|手电筒") }, { TEXT("light"), TEXT("灯|蜡烛|手电筒") }, { TEXT("lamp"), TEXT("灯") },
		{ TEXT("flashlight"), TEXT("手电筒") }, { TEXT("torch"), TEXT("手电筒") }, { TEXT("candle"), TEXT("蜡烛") },
		{ TEXT("电视"), TEXT("电视") }, { TEXT("tv"), TEXT("电视") }, { TEXT("遥控"), TEXT("遥控器") }, { TEXT("remote"), TEXT("遥控器") },
		{ TEXT("音乐"), TEXT("吉他|收音机|耳机") }, { TEXT("music"), TEXT("吉他|收音机|耳机") }, { TEXT("guitar"), TEXT("吉他") },
		{ TEXT("radio"), TEXT("收音机") }, { TEXT("headphones"), TEXT("耳机") },
		{ TEXT("door"), TEXT("门") }, { TEXT("门"), TEXT("门") },
		{ TEXT("椅子"), TEXT("椅|凳") }, { TEXT("chair"), TEXT("椅|凳") }, { TEXT("坐的"), TEXT("椅|凳|沙发") }, { TEXT("seat"), TEXT("椅|凳|沙发") },
		{ TEXT("sofa"), TEXT("沙发") }, { TEXT("couch"), TEXT("沙发") }, { TEXT("bed"), TEXT("床") }, { TEXT("table"), TEXT("桌") }, { TEXT("desk"), TEXT("书桌|桌") },
		{ TEXT("phone"), TEXT("手机") }, { TEXT("电话"), TEXT("手机") }, { TEXT("key"), TEXT("钥匙") }, { TEXT("keys"), TEXT("钥匙") }, { TEXT("wallet"), TEXT("钱包") },
		{ TEXT("knife"), TEXT("刀") }, { TEXT("刀"), TEXT("刀") }, { TEXT("bowl"), TEXT("碗") }, { TEXT("chopsticks"), TEXT("筷子") },
		{ TEXT("spoon"), TEXT("勺") }, { TEXT("fork"), TEXT("叉") }, { TEXT("pan"), TEXT("锅") }, { TEXT("pot"), TEXT("锅") }, { TEXT("kettle"), TEXT("水壶") },
		{ TEXT("餐具"), TEXT("餐具|碗|筷子|勺|叉") }, { TEXT("厨具"), TEXT("厨具|锅|刀|水壶") },
		{ TEXT("工具"), TEXT("工具|锤|卷尺|手电筒|剪刀") }, { TEXT("tool"), TEXT("工具|锤|卷尺|手电筒") }, { TEXT("hammer"), TEXT("锤") },
		{ TEXT("clock"), TEXT("钟") }, { TEXT("钟"), TEXT("钟") }, { TEXT("glasses"), TEXT("眼镜") }, { TEXT("sunglasses"), TEXT("墨镜") },
		{ TEXT("umbrella"), TEXT("伞") }, { TEXT("plant"), TEXT("盆栽|植物|绿植") }, { TEXT("植物"), TEXT("盆栽|植物|绿植") }, { TEXT("花"), TEXT("花|盆栽") },
		{ TEXT("玩具"), TEXT("玩具|熊|飞盘|球") }, { TEXT("toy"), TEXT("玩具|熊|飞盘|球") }, { TEXT("ball"), TEXT("球") }, { TEXT("teddy"), TEXT("熊") },
		{ TEXT("box"), TEXT("箱|盒") }, { TEXT("盒子"), TEXT("箱|盒") }, { TEXT("blanket"), TEXT("毯") }, { TEXT("pillow"), TEXT("枕") },
		{ TEXT("电器"), TEXT("电器|电子产品") }, { TEXT("电子"), TEXT("电子产品") }, { TEXT("electronics"), TEXT("电器|电子产品") },
		{ TEXT("开关"), TEXT("开关") }, { TEXT("switch"), TEXT("开关") }, { TEXT("board"), TEXT("板|笔记本|便签") }, { TEXT("写字"), TEXT("板|笔记本|便签") },
	};

	static bool HitsAny(const FString& Hits, const FString& Name, const FString& Cat)
	{
		TArray<FString> Parts;
		Hits.ParseIntoArray(Parts, TEXT("|"), true);
		for (const FString& H : Parts) if (Name.Contains(H) || Cat == H) return true;
		return false;
	}

	/** Characters the two share: a weak hint, only for suggestions. */
	static int32 Overlap(const FString& A, const FString& B)
	{
		int32 N = 0;
		for (const TCHAR Ch : A) if (!FChar::IsWhitespace(Ch) && B.Contains(FString(1, &Ch))) ++N;
		return N;
	}

	static bool OneOfRoomHere(const FString& S)
	{
		for (const TCHAR* W : { TEXT("here"), TEXT("这里"), TEXT("这儿"), TEXT("当前"), TEXT("current") }) if (S.Equals(W, ESearchCase::IgnoreCase)) return true;
		return false;
	}

	static TArray<FString> SplitList(const FString& S)
	{
		TArray<FString> Out;
		S.ParseIntoArray(Out, TEXT(","), true);
		for (FString& E : Out) E.TrimStartAndEndInline();
		Out.RemoveAll([](const FString& E) { return E.IsEmpty(); });
		return Out;
	}
}
using namespace PlanetApiQueryDetail;

// ==========================================================================================
// Describing and matching things
// ==========================================================================================

FPlanetApi::FCommand& FPlanetApi::AddCommand(TArray<FCommand>& List, const TCHAR* Name, const TCHAR* Group, const TCHAR* Positional, const TCHAR* Params, const TCHAR* Help, TFunction<bool(FCtx&)> Fn)
{
	FCommand& Cmd = List.AddDefaulted_GetRef();
	Cmd.Name = Name;
	Cmd.Group = Group;
	Cmd.Params = Params;
	Cmd.Help = Help;
	FString(Positional).ParseIntoArray(Cmd.Positional, TEXT(" "), true);
	Cmd.Fn = MoveTemp(Fn);
	return Cmd;
}

TArray<TSharedPtr<FJsonObject>>& FPlanetApi::History()
{
	static TArray<TSharedPtr<FJsonObject>> Calls;
	return Calls;
}

int32 FPlanetApi::RoomOfThing(FCtx& C, const APlanetInteractable* I)
{
	if (const APlanetProp* P = Cast<APlanetProp>(I))
	{
		// in the hands or the backpack: wherever the explorer is
		if (P->IsHeld() || P->IsStashed()) return C.Planet->RoomAt(C.Me->GetActorLocation());
	}
	return C.Planet->RoomAt(ThingLocation(I));
}

FString FPlanetApi::CategoryOf(const APlanetInteractable* I)
{
	if (const APlanetProp* P = Cast<APlanetProp>(I)) return P->GetSpec().Category.IsEmpty() ? FString(TEXT("物品")) : P->GetSpec().Category;
	if (I->IsA<APlanetMover>()) return TEXT("门");
	if (I->IsA<APlanetSwitch>()) return TEXT("开关");
	if (const APlanetAppliance* A = Cast<APlanetAppliance>(I)) return A->GetKind() == EPlanetApplianceKind::Faucet ? TEXT("厨卫") : TEXT("电器");
	if (I->IsA<APlanetSeat>()) return TEXT("家具");
	if (I->IsA<APlanetBoard>()) return TEXT("文具");
	return TEXT("其他");
}

int32 FPlanetApi::MatchScore(const APlanetInteractable* I, const FString& Query, FString* OutField)
{
	const FString Q = Query.TrimStartAndEnd();
	if (Q.IsEmpty()) return 0;
	auto Hit = [OutField](const TCHAR* Field, int32 Score) { if (OutField) *OutField = Field; return Score; };
	const FString& Name = I->DisplayName;
	if (Name.Equals(Q, ESearchCase::IgnoreCase)) return Hit(TEXT("name"), 100);
	if (Name.Contains(Q)) return Hit(TEXT("name"), 80);
	if (Name.Len() >= 2 && Q.Contains(Name)) return Hit(TEXT("name"), 70);
	const FString Cat = CategoryOf(I);
	if (Cat.Equals(Q) || (Q.Len() >= 2 && Cat.Contains(Q))) return Hit(TEXT("category"), 60);
	if (Q.Equals(KindOf(I), ESearchCase::IgnoreCase)) return Hit(TEXT("kind"), 60);
	for (const FWordAlias& A : WordAliases)
	{
		if (Q.Equals(A.Word, ESearchCase::IgnoreCase) && HitsAny(A.Hits, Name, Cat)) return Hit(TEXT("alias"), 55);
	}
	if (const APlanetProp* P = Cast<APlanetProp>(I))
	{
		if (Q.Len() >= 2 && P->GetSpec().Desc.Contains(Q)) return Hit(TEXT("description"), 35);
		if (Q.Len() >= 2 && P->GetSpec().MaterialName.Contains(Q)) return Hit(TEXT("material"), 35);
	}
	return 0;
}

void FPlanetApi::SplitRoomQuery(const FString& Key, FString& OutName, int32& OutRoom)
{
	OutName = Key;
	OutRoom = INDEX_NONE;
	FString L, R;
	if (Key.Split(TEXT("@"), &L, &R))
	{
		const int32 Room = APlanetWorld::FindRoom(R.TrimStartAndEnd());
		if (Room != INDEX_NONE) { OutName = L.TrimStartAndEnd(); OutRoom = Room; }
		return;
	}
	for (const TCHAR* Sep : { TEXT(":"), TEXT("："), TEXT("的"), TEXT("里的"), TEXT("里") })
	{
		if (!Key.Split(Sep, &L, &R) || R.TrimStartAndEnd().IsEmpty()) continue;
		const int32 Room = APlanetWorld::FindRoom(L.TrimStartAndEnd());
		if (Room != INDEX_NONE) { OutName = R.TrimStartAndEnd(); OutRoom = Room; return; }
	}
}

FString FPlanetApi::Suggest(FCtx& C, const FString& Query, TFunctionRef<bool(APlanetInteractable*)> Filter)
{
	const FVector Here = C.Me->GetActorLocation();
	TMap<FString, double> Best;   // name -> rank (lower is better)
	for (TActorIterator<APlanetInteractable> It(C.World); It; ++It)
	{
		APlanetInteractable* I = *It;
		if (!Filter(I) || I->DisplayName.IsEmpty()) continue;
		const int32 Common = Overlap(Query, I->DisplayName);
		if (Common == 0) continue;
		const double Rank = -Common * 1e6 + FVector::Dist(ThingLocation(I), Here);
		double& R = Best.FindOrAdd(I->DisplayName, 1e18);
		R = FMath::Min(R, Rank);
	}
	Best.ValueSort([](double A, double B) { return A < B; });
	TArray<FString> Names;
	for (const TPair<FString, double>& E : Best) { Names.Add(E.Key); if (Names.Num() == 4) break; }
	return Names.Num() > 0 ? FString::Printf(TEXT("是不是想找：%s？"), *FString::Join(Names, TEXT("、"))) : FString();
}

void FPlanetApi::KeepFields(FJsonObject& J, const FString& Fields)
{
	const TArray<FString> Keep = SplitList(Fields);
	if (Keep.Num() == 0) return;
	TArray<FString> Keys;
	J.Values.GetKeys(Keys);
	for (const FString& K : Keys) if (!Keep.Contains(K)) J.RemoveField(K);
}

bool FPlanetApi::IsSwitchable(const APlanetInteractable* I)
{
	const APlanetProp* P = Cast<APlanetProp>(I);
	return I->IsA<APlanetAppliance>() || I->IsA<APlanetSwitch>() || (P && P->CanSwitch());
}

bool FPlanetApi::IsUsable(const APlanetInteractable* I, APlanetCharacter* Me)
{
	if (const APlanetProp* P = Cast<APlanetProp>(I)) return P->GetSpec().UseKind != EPlanetPropUse::None && !P->IsEaten() && !P->IsBroken();
	return !I->GetUsePrompt(Me).IsEmpty();
}

bool FPlanetApi::IsCarryable(const APlanetInteractable* I)
{
	const APlanetProp* P = Cast<APlanetProp>(I);
	return P && P->CanCarry() && P->GetMass() <= PlanetActions::MaxLiftMass;
}

// ==========================================================================================
// The query commands
// ==========================================================================================

void FPlanetApi::AddQueryCommands(TArray<FCommand>& List)
{
	const TCHAR* G = TEXT("查询");
	auto RoomArg = [](FCtx& C, int32& OutRoom) -> bool
	{
		OutRoom = INDEX_NONE;
		const FString R = C.Str(TEXT("room"));
		if (R.IsEmpty()) return true;
		if (OneOfRoomHere(R)) { OutRoom = C.Planet->RoomAt(C.Me->GetActorLocation()); return true; }
		OutRoom = APlanetWorld::FindRoom(R);
		if (OutRoom != INDEX_NONE) return true;
		TArray<FString> Keys;
		for (int32 r = 0; r < APlanetWorld::NumRooms(); ++r) Keys.Add(FString::Printf(TEXT("%s（%s）"), *APlanetWorld::RoomKey(r), *APlanetWorld::RoomName(r)));
		return C.Fail(FString::Printf(TEXT("没有「%s」这个房间。可以用：%s，或 here（我所在的）"), *R, *FString::Join(Keys, TEXT("、"))));
	};

	AddCommand(List, TEXT("search"), G, TEXT("q"), TEXT("q limit? room? category? kind? fields?"),
		TEXT("按叫法找东西，结果按匹配程度和距离排序：名字、名字的一部分、类别（饮品、文具…）、常用说法（喝的、吃的、杯子、cup、book…）、描述和材质都算。每条带 score 和 matched（命中的是哪一项）。q 可以带房间：杯子@kitchen、客厅的遥控器"),
		[RoomArg](FCtx& C)
	{
		FString Q;
		int32 Room = INDEX_NONE;
		SplitRoomQuery(C.Str(TEXT("q"), C.Str(TEXT("name"))), Q, Room);
		if (Q.IsEmpty()) return C.Fail(TEXT("需要 q：要找的东西（名字、类别或者常用说法）"));
		if (Room == INDEX_NONE && !RoomArg(C, Room)) return false;
		const FString Cat = C.Str(TEXT("category")), Kind = C.Str(TEXT("kind")).ToLower(), Fields = C.Str(TEXT("fields"));
		const int32 Limit = FMath::Clamp(int32(C.Num(TEXT("limit"), 20)), 1, 500);
		const FVector Here = C.Me->GetActorLocation();
		struct FHit { int32 Score; double Dist; APlanetInteractable* Thing; FString Field; };
		TArray<FHit> Hits;
		for (TActorIterator<APlanetInteractable> It(C.World); It; ++It)
		{
			APlanetInteractable* I = *It;
			if (!Kind.IsEmpty() && Kind != KindOf(I)) continue;
			if (!Cat.IsEmpty() && !CategoryOf(I).Contains(Cat)) continue;
			if (Room != INDEX_NONE && RoomOfThing(C, I) != Room) continue;
			FString Field;
			const int32 Score = MatchScore(I, Q, &Field);
			if (Score <= 0) continue;
			Hits.Add({ Score, FVector::Dist(ThingLocation(I), Here), I, Field });
		}
		Hits.Sort([](const FHit& A, const FHit& B) { return A.Score != B.Score ? A.Score > B.Score : A.Dist < B.Dist; });
		TArray<TSharedPtr<FJsonValue>> Arr;
		for (int32 i = 0; i < Hits.Num() && i < Limit; ++i)
		{
			TSharedRef<FJsonObject> E = ThingJson(C, Hits[i].Thing, false);
			E->SetNumberField(TEXT("score"), Hits[i].Score);
			E->SetStringField(TEXT("matched"), Hits[i].Field);
			if (!Fields.IsEmpty()) KeepFields(*E, Fields);
			QAdd(Arr, E);
		}
		C.bFieldsUsed = true;
		C.Out->SetStringField(TEXT("q"), Q);
		if (Room != INDEX_NONE) C.Out->SetStringField(TEXT("room"), APlanetWorld::RoomKey(Room));
		C.Out->SetNumberField(TEXT("total"), Hits.Num());
		C.Out->SetArrayField(TEXT("objects"), Arr);
		if (Hits.Num() == 0)
		{
			const FString Hint = Suggest(C, Q, [](APlanetInteractable*) { return true; });
			if (!Hint.IsEmpty()) C.Out->SetStringField(TEXT("suggest"), Hint);
		}
		return true;
	});

	AddCommand(List, TEXT("rooms"), G, TEXT("name"), TEXT("name?"),
		TEXT("别墅里的房间和户外区域：每个有多少东西、有哪些类别和物品、灯开没开，以及我现在在哪。name=房间（kitchen / 厨房 / here…）只看那一间，带上里面每件东西的 id"),
		[RoomArg](FCtx& C)
	{
		const int32 Mine = C.Planet->RoomAt(C.Me->GetActorLocation());
		C.Out->SetStringField(TEXT("you_are_in"), APlanetWorld::RoomKey(Mine));
		C.Out->SetStringField(TEXT("you_are_in_name"), APlanetWorld::RoomName(Mine));
		int32 Only = INDEX_NONE;
		if (C.Has(TEXT("name")))
		{
			C.Args->SetStringField(TEXT("room"), C.Str(TEXT("name")));
			if (!RoomArg(C, Only)) return false;
		}
		const int32 NR = APlanetWorld::NumRooms();
		TArray<TArray<APlanetInteractable*>> In;
		In.SetNum(NR);
		for (TActorIterator<APlanetInteractable> It(C.World); It; ++It)
		{
			const int32 R = RoomOfThing(C, *It);
			if (In.IsValidIndex(R)) In[R].Add(*It);
		}
		const FVector Here = C.Me->GetActorLocation();
		TArray<TSharedPtr<FJsonValue>> Arr;
		for (int32 r = 0; r < NR; ++r)
		{
			if (Only != INDEX_NONE && r != Only) continue;
			TSharedRef<FJsonObject> E = QJson();
			E->SetStringField(TEXT("room"), APlanetWorld::RoomKey(r));
			E->SetStringField(TEXT("name"), APlanetWorld::RoomName(r));
			E->SetNumberField(TEXT("count"), In[r].Num());
			const int32 Zone = APlanetWorld::RoomLightZone(r);
			if (Zone >= 0) E->SetBoolField(TEXT("lights_on"), C.Planet->IsHomeLightOn(Zone));
			if (r == Mine) E->SetBoolField(TEXT("you_are_here"), true);
			TMap<FString, int32> Cats, Names;
			for (APlanetInteractable* I : In[r]) { ++Cats.FindOrAdd(CategoryOf(I)); ++Names.FindOrAdd(I->DisplayName); }
			TSharedRef<FJsonObject> CatJ = QJson();
			for (const TPair<FString, int32>& KV : Cats) CatJ->SetNumberField(KV.Key, KV.Value);
			E->SetObjectField(TEXT("categories"), CatJ);
			if (Only == INDEX_NONE)
			{
				TArray<TSharedPtr<FJsonValue>> NameArr;
				for (const TPair<FString, int32>& KV : Names) NameArr.Add(QStr(KV.Value > 1 ? FString::Printf(TEXT("%s×%d"), *KV.Key, KV.Value) : KV.Key));
				E->SetArrayField(TEXT("things"), NameArr);
			}
			else
			{
				In[r].Sort([&Here](const APlanetInteractable& A, const APlanetInteractable& B)
				{
					return FVector::DistSquared(ThingLocation(&A), Here) < FVector::DistSquared(ThingLocation(&B), Here);
				});
				TArray<TSharedPtr<FJsonValue>> Things;
				for (APlanetInteractable* I : In[r])
				{
					TSharedRef<FJsonObject> T = QJson();
					T->SetStringField(TEXT("id"), C.Api->IdOf(I));
					T->SetStringField(TEXT("name"), I->DisplayName);
					T->SetStringField(TEXT("category"), CategoryOf(I));
					T->SetNumberField(TEXT("distance_m"), QRound(FVector::Dist(ThingLocation(I), Here) / 100.0, 10));
					QAdd(Things, T);
				}
				E->SetArrayField(TEXT("things"), Things);
			}
			QAdd(Arr, E);
		}
		C.Out->SetArrayField(TEXT("rooms"), Arr);
		return true;
	});

	AddCommand(List, TEXT("catalog"), G, TEXT("category"), TEXT("category? room? q?"),
		TEXT("物品图鉴：同名的东西合成一条，给出数量、所有 id、在哪些房间、重量、尺寸、材质、说明、能做什么（use / 开合 / 开关 / 能不能拿、易碎）。category=只看某一类；room=只看某个房间；q=按叫法筛"),
		[RoomArg](FCtx& C)
	{
		int32 Room = INDEX_NONE;
		if (!RoomArg(C, Room)) return false;
		const FString Cat = C.Str(TEXT("category")), Q = C.Str(TEXT("q"));
		struct FEntry { APlanetInteractable* First = nullptr; TArray<FString> Ids; TArray<FString> Rooms; };
		TMap<FString, FEntry> Entries;
		for (TActorIterator<APlanetInteractable> It(C.World); It; ++It)
		{
			APlanetInteractable* I = *It;
			if (!Cat.IsEmpty() && !CategoryOf(I).Contains(Cat)) continue;
			const int32 R = RoomOfThing(C, I);
			if (Room != INDEX_NONE && R != Room) continue;
			if (!Q.IsEmpty() && MatchScore(I, Q) <= 0) continue;
			FEntry& E = Entries.FindOrAdd(FString(KindOf(I)) + TEXT("|") + I->DisplayName);
			if (!E.First) E.First = I;
			E.Ids.Add(C.Api->IdOf(I));
			E.Rooms.AddUnique(APlanetWorld::RoomKey(R));
		}
		TArray<FEntry> Sorted;
		Entries.GenerateValueArray(Sorted);
		Sorted.Sort([](const FEntry& A, const FEntry& B)
		{
			const FString CA = CategoryOf(A.First), CB = CategoryOf(B.First);
			return CA != CB ? CA < CB : A.First->DisplayName < B.First->DisplayName;
		});
		static const TCHAR* UseKeys[] = { TEXT(""), TEXT("sit"), TEXT("eat"), TEXT("remote"), TEXT("drink"), TEXT("read"), TEXT("action") };
		TArray<TSharedPtr<FJsonValue>> Arr;
		for (const FEntry& E : Sorted)
		{
			APlanetInteractable* I = E.First;
			TSharedRef<FJsonObject> J = QJson();
			J->SetStringField(TEXT("name"), I->DisplayName);
			J->SetStringField(TEXT("category"), CategoryOf(I));
			J->SetStringField(TEXT("kind"), KindOf(I));
			J->SetNumberField(TEXT("count"), E.Ids.Num());
			TArray<TSharedPtr<FJsonValue>> Ids, RoomArr;
			for (const FString& Id : E.Ids) Ids.Add(QStr(Id));
			for (const FString& R : E.Rooms) RoomArr.Add(QStr(R));
			J->SetArrayField(TEXT("ids"), Ids);
			J->SetArrayField(TEXT("rooms"), RoomArr);
			J->SetBoolField(TEXT("switchable"), IsSwitchable(I));
			J->SetBoolField(TEXT("carryable"), IsCarryable(I));
			if (const APlanetProp* P = Cast<APlanetProp>(I))
			{
				const APlanetProp::FSpec& S = P->GetSpec();
				J->SetNumberField(TEXT("mass_kg"), QRound(S.Mass, 100));
				const FVector Size = P->GetSizeCm();
				J->SetArrayField(TEXT("size_cm"), { MakeShared<FJsonValueNumber>(QRound(Size.X, 1)), MakeShared<FJsonValueNumber>(QRound(Size.Y, 1)), MakeShared<FJsonValueNumber>(QRound(Size.Z, 1)) });
				if (!S.MaterialName.IsEmpty()) J->SetStringField(TEXT("material"), S.MaterialName);
				if (!S.Desc.IsEmpty()) J->SetStringField(TEXT("description"), S.Desc);
				if (S.UseKind != EPlanetPropUse::None) J->SetStringField(TEXT("use"), UseKeys[FMath::Clamp(int32(S.UseKind), 0, 6)]);
				if (!S.UseVerb.IsEmpty()) J->SetStringField(TEXT("use_verb"), S.UseVerb);
				J->SetBoolField(TEXT("can_open"), P->HasOpenParts());
				J->SetBoolField(TEXT("fragile"), P->IsFragile());
			}
			QAdd(Arr, J);
		}
		C.Out->SetNumberField(TEXT("types"), Arr.Num());
		C.Out->SetArrayField(TEXT("items"), Arr);
		return true;
	});

	AddCommand(List, TEXT("categories"), G, TEXT(""), TEXT(""), TEXT("所有物品类别：每类有几件、举几个例子（可以拿去给 objects / search / catalog 的 category 参数）"), [](FCtx& C)
	{
		TMap<FString, TArray<FString>> Names;
		TMap<FString, int32> Counts;
		for (TActorIterator<APlanetInteractable> It(C.World); It; ++It)
		{
			const FString Cat = CategoryOf(*It);
			++Counts.FindOrAdd(Cat);
			Names.FindOrAdd(Cat).AddUnique(It->DisplayName);
		}
		Counts.ValueSort([](int32 A, int32 B) { return A > B; });
		TArray<TSharedPtr<FJsonValue>> Arr;
		for (const TPair<FString, int32>& KV : Counts)
		{
			TSharedRef<FJsonObject> E = QJson();
			E->SetStringField(TEXT("category"), KV.Key);
			E->SetNumberField(TEXT("count"), KV.Value);
			const TArray<FString>& N = Names[KV.Key];
			E->SetNumberField(TEXT("types"), N.Num());
			TArray<TSharedPtr<FJsonValue>> Ex;
			for (int32 i = 0; i < N.Num() && i < 10; ++i) Ex.Add(QStr(N[i]));
			E->SetArrayField(TEXT("examples"), Ex);
			QAdd(Arr, E);
		}
		C.Out->SetArrayField(TEXT("categories"), Arr);
		return true;
	});

	AddCommand(List, TEXT("visit"), G, TEXT("room"), TEXT("room"),
		TEXT("瞬间移动到某个房间（kitchen / 厨房 / bedroom / 书房 / garage / terrace …，见 rooms），站在房间里能看到东西的地方"),
		[RoomArg](FCtx& C)
	{
		int32 Room = INDEX_NONE;
		if (!C.Has(TEXT("room"))) return C.Fail(TEXT("需要 room（用 rooms 看有哪些）"));
		if (!RoomArg(C, Room)) return false;
		FVector Sum = FVector::ZeroVector;
		int32 N = 0;
		TArray<APlanetInteractable*> InRoom;
		for (TActorIterator<APlanetInteractable> It(C.World); It; ++It)
		{
			if (RoomOfThing(C, *It) != Room) continue;
			const APlanetProp* P = Cast<APlanetProp>(*It);
			if (P && (P->IsHeld() || P->IsStashed())) continue;
			Sum += ThingLocation(*It);
			++N;
			InRoom.Add(*It);
		}
		if (N == 0) return C.Fail(FString::Printf(TEXT("%s里没有东西，不知道往哪站"), *APlanetWorld::RoomName(Room)));
		const FVector Mid = Sum / N;
		// the floor: the lowest surface under the room's things (some sit on the floor, others on tables and sofas)
		const FVector PlanetMid = C.Planet->GetPlanetCenter();
		FCollisionQueryParams FloorQ(SCENE_QUERY_STAT(PlanetApiVisit), false, C.Me);
		for (APlanetInteractable* I : InRoom) FloorQ.AddIgnoredActor(I);
		double FloorR = 1e18;
		for (APlanetInteractable* I : InRoom)
		{
			const FVector At = ThingLocation(I);
			const FVector Up = (At - PlanetMid).GetSafeNormal();
			FHitResult Hit;
			if (C.World->LineTraceSingleByChannel(Hit, At + Up * 40.f, At - Up * 300.f, ECC_Pawn, FloorQ)) FloorR = FMath::Min(FloorR, (Hit.ImpactPoint - PlanetMid).Size());
		}
		const float HalfH = C.Me->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
		// look at the thing nearest the middle of the room, from a free spot on the floor next to it
		InRoom.Sort([&Mid](const APlanetInteractable& A, const APlanetInteractable& B) { return FVector::DistSquared(ThingLocation(&A), Mid) < FVector::DistSquared(ThingLocation(&B), Mid); });
		FVector Spot;
		for (int32 Pass = 0; Pass < 2; ++Pass)   // second pass: anywhere free next to something in the room
		for (APlanetInteractable* I : InRoom)
		{
			const FVector At = ThingLocation(I);
			if (!FindStandSpot(C, At, Mid - At, 130.f, I, Spot)) continue;
			const double FeetR = (Spot - PlanetMid).Size() - HalfH - 3.0;
			if (Pass == 0 && (C.Planet->RoomAt(Spot) != Room || (FloorR < 1e17 && FeetR > FloorR + 20.0))) continue;   // not on the sofa, the bed or a table
			StopWalk(C.Me, TEXT("cancelled"));
			if (C.Me->DrivenCar) C.Me->ExitCar();
			if (C.Me->Seat.IsValid()) C.Me->StandUp();
			TeleportTo(C, Spot, At - Spot, &At);
			C.Out->SetStringField(TEXT("room"), APlanetWorld::RoomKey(Room));
			C.Out->SetStringField(TEXT("name"), APlanetWorld::RoomName(Room));
			C.Out->SetStringField(TEXT("facing"), I->DisplayName);
			C.Out->SetObjectField(TEXT("position"), PosJson(C.Planet, C.Me->GetActorLocation()));
			return true;
		}
		return C.Fail(FString::Printf(TEXT("%s里找不到能站的地方"), *APlanetWorld::RoomName(Room)));
	});

	AddCommand(List, TEXT("wait"), G, TEXT("until"), TEXT("until? seconds? timeout?"),
		TEXT("等一件事做完再回答（只有 HTTP 会真的等；控制台和 batch 里只报告现在的情况）。until=walk（walk_to 走完）/ move（move、walk_to、drive 都停了）/ landed（落地了）/ activity（日常动作做完）/ idle（以上全部）；seconds=至少等几秒；timeout=最多等几秒（默认 30，最大 120）。返回 done、waited_s 和那时的状态"),
		[](FCtx& C)
	{
		const FString Until = C.Str(TEXT("until")).ToLower();
		const double Elapsed = C.Num(TEXT("_elapsed"), 0.0);
		const double MinWait = FMath::Max(0.0, C.Num(TEXT("seconds"), 0.0));
		const double Timeout = FMath::Clamp(C.Num(TEXT("timeout"), FMath::Max(30.0, MinWait)), 0.0, 120.0);
		TSharedRef<FJsonObject> St = QJson();
		FillState(C, *St);
		const TSharedPtr<FJsonObject>* Walk = nullptr;
		FString WalkStatus;
		if (St->TryGetObjectField(TEXT("walk"), Walk)) (*Walk)->TryGetStringField(TEXT("status"), WalkStatus);
		const FString Mode = St->GetStringField(TEXT("mode"));
		const bool bWalkDone = WalkStatus != TEXT("walking");
		const bool bMoveDone = !St->GetBoolField(TEXT("moving_by_api"));
		const bool bLanded = Mode != TEXT("falling") && Mode != TEXT("flying");
		const bool bActivityDone = !St->HasField(TEXT("activity"));
		bool bCond = true;
		if (Until.IsEmpty()) bCond = true;
		else if (Until == TEXT("walk")) bCond = bWalkDone;
		else if (Until == TEXT("move")) bCond = bMoveDone;
		else if (Until == TEXT("landed") || Until == TEXT("land")) bCond = bLanded;
		else if (Until == TEXT("activity")) bCond = bActivityDone;
		else if (Until == TEXT("idle")) bCond = bWalkDone && bMoveDone && bLanded && bActivityDone;
		else return C.Fail(TEXT("until 只能是 walk / move / landed / activity / idle"));
		const bool bDone = Elapsed >= MinWait && bCond;
		C.Out->SetBoolField(TEXT("done"), bDone);
		C.Out->SetBoolField(TEXT("timed_out"), !bDone && Elapsed >= Timeout);
		C.Out->SetNumberField(TEXT("waited_s"), QRound(Elapsed, 100));
		if (!Until.IsEmpty()) C.Out->SetStringField(TEXT("until"), Until);
		C.Out->SetObjectField(TEXT("state"), St);
		return true;
	});

	AddCommand(List, TEXT("history"), G, TEXT("limit"), TEXT("limit? errors?"),
		TEXT("最近调用过的指令（最多保留 200 条，新的在后）：指令、参数、成没成功、出错原因、用了几毫秒。errors=true 只看失败的"), [](FCtx& C)
	{
		const int32 Limit = FMath::Clamp(int32(C.Num(TEXT("limit"), 20)), 1, 200);
		const bool bErrors = C.Bool(TEXT("errors"), false);
		const TArray<TSharedPtr<FJsonObject>>& All = History();
		TArray<TSharedPtr<FJsonValue>> Arr;
		for (int32 i = All.Num() - 1; i >= 0 && Arr.Num() < Limit; --i)
		{
			if (bErrors && All[i]->GetBoolField(TEXT("ok"))) continue;
			Arr.Insert(MakeShared<FJsonValueObject>(All[i]), 0);
		}
		C.Out->SetNumberField(TEXT("kept"), All.Num());
		C.Out->SetArrayField(TEXT("calls"), Arr);
		return true;
	});
	List.Last().bNeedsPlayer = false;
}
