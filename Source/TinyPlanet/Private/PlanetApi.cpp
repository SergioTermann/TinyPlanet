// The scripting API: one table of named commands (JSON in, JSON out) covering everything the explorer can do
// and everything in the world that can be used. The console command and the HTTP server (PlanetApiServer.cpp)
// and Blueprints all end up in FPlanetApi::Run.

#include "PlanetApi.h"
#include "PlanetUser.h"
#include "PlanetAudio.h"
#include "PlanetSkyDeck.h"
#include "PlanetRocket.h"
#include "GenericPlatform/GenericPlatformInputDeviceMapper.h"
#include "PlanetApiCommands.h"
#include "PlanetBoat.h"
#include "PlanetCar.h"
#include "PlanetCharacter.h"
#include "PlanetClock.h"
#include "PlanetDaily.h"
#include "PlanetInteract.h"
#include "PlanetMovementComponent.h"
#include "PlanetPlane.h"
#include "PlanetBike.h"
#include "PlanetBalloon.h"
#include "PlanetSub.h"
#include "PlanetPlayerController.h"
#include "PlanetVehicle.h"
#include "PlanetWaypoint.h"
#include "PlanetWorld.h"
#include "PlanetGod.h"
#include "PlanetOnline.h"
#include "PlanetLoading.h"
#include "Components/CapsuleComponent.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/HUD.h"
#include "GameFramework/SpringArmComponent.h"
#include "TimerManager.h"
#include "HAL/FileManager.h"
#include "InputActionValue.h"
#include "InputKeyEventArgs.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "Serialization/JsonSerializer.h"
#include "UnrealClient.h"
#include "HAL/IConsoleManager.h"
#include "Components/DirectionalLightComponent.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/SViewport.h"

/** Things an API call asked to keep going for a while (see APlanetCharacter::ApiTick). */
struct FPlanetApiDrive
{
	// "move": like holding WASD
	float MoveTime = 0.f;
	FVector2D MoveIn = FVector2D::ZeroVector;
	bool bMoveSprint = false;
	float VertTime = 0.f, Vert = 0.f;
	// "walk_to": straight towards a point
	bool bWalking = false, bWalkRun = false;
	FVector WalkTarget = FVector::ZeroVector;
	float WalkRadius = 80.f, WalkTimeLeft = 0.f, StuckTimer = 0.f;
	FVector StuckFrom = FVector::ZeroVector;
	FString WalkStatus = TEXT("idle");   // idle, walking, arrived, blocked, timeout, cancelled
	FString WalkLabel;
	// "drive": like holding the driving keys
	float DriveTime = 0.f, Throttle = 0.f, Steer = 0.f, Lift = 0.f;
	bool bHandbrake = false, bBoost = false;
};

namespace PlanetApiDetail
{
	using FJson = TSharedRef<FJsonObject>;
	static FJson NewJson() { return MakeShared<FJsonObject>(); }
	static double Rnd(double V, double Scale) { return FMath::RoundToDouble(V * Scale) / Scale; }

	static const TCHAR* ActivityKeys[] = { TEXT(""), TEXT("phone"), TEXT("photo"), TEXT("coffee"), TEXT("laptop"), TEXT("sweep"), TEXT("note"), TEXT("watch"), TEXT("stretch") };
	static const TCHAR* ActionKeys[] = { TEXT("dash"), TEXT("pickup"), TEXT("stash"), TEXT("take_out"), TEXT("put_down"), TEXT("throw"), TEXT("jump"), TEXT("use") };
	static const TCHAR* ZoneKeys[] = { TEXT("kitchen"), TEXT("living"), TEXT("upstairs"), TEXT("garage") };
	static const TCHAR* ZoneNames[] = { TEXT("厨房和门厅"), TEXT("客厅和餐厅"), TEXT("楼上"), TEXT("车库") };

	static bool OneOf(const FString& S, std::initializer_list<const TCHAR*> List)
	{
		for (const TCHAR* L : List) if (S.Equals(L, ESearchCase::IgnoreCase)) return true;
		return false;
	}
	static void AddObj(TArray<TSharedPtr<FJsonValue>>& Arr, const FJson& J) { Arr.Add(MakeShared<FJsonValueObject>(J)); }
}
using namespace PlanetApiDetail;

// ==========================================================================================
// Arguments
// ==========================================================================================

FString FPlanetApi::FCtx::Str(const TCHAR* Key, const FString& Def) const
{
	const TSharedPtr<FJsonValue> V = Args.IsValid() ? Args->TryGetField(Key) : nullptr;
	if (!V.IsValid() || V->Type == EJson::Null) return Def;
	if (V->Type == EJson::Boolean) return V->AsBool() ? TEXT("true") : TEXT("false");
	if (V->Type == EJson::Number)
	{
		const double N = V->AsNumber();
		return N == FMath::RoundToDouble(N) ? FString::Printf(TEXT("%lld"), int64(N)) : FString::SanitizeFloat(N);
	}
	FString S;
	return V->TryGetString(S) ? S.TrimStartAndEnd() : Def;
}

double FPlanetApi::FCtx::Num(const TCHAR* Key, double Def) const
{
	const TSharedPtr<FJsonValue> V = Args.IsValid() ? Args->TryGetField(Key) : nullptr;
	if (!V.IsValid()) return Def;
	if (V->Type == EJson::Number) return V->AsNumber();
	if (V->Type == EJson::Boolean) return V->AsBool() ? 1.0 : 0.0;
	FString S;
	if (V->TryGetString(S))
	{
		S.TrimStartAndEndInline();
		if (S.IsNumeric()) return FCString::Atod(*S);
	}
	return Def;
}

bool FPlanetApi::FCtx::Bool(const TCHAR* Key, bool Def) const
{
	const TSharedPtr<FJsonValue> V = Args.IsValid() ? Args->TryGetField(Key) : nullptr;
	if (!V.IsValid()) return Def;
	if (V->Type == EJson::Boolean) return V->AsBool();
	if (V->Type == EJson::Number) return V->AsNumber() != 0.0;
	FString S;
	if (V->TryGetString(S))
	{
		if (OneOf(S, { TEXT("1"), TEXT("true"), TEXT("on"), TEXT("yes"), TEXT("open"), TEXT("开"), TEXT("是") })) return true;
		if (OneOf(S, { TEXT("0"), TEXT("false"), TEXT("off"), TEXT("no"), TEXT("close"), TEXT("closed"), TEXT("关"), TEXT("否") })) return false;
	}
	return Def;
}

bool FPlanetApi::FCtx::Vec(const TCHAR* Key, FVector& OutV) const
{
	const TSharedPtr<FJsonValue> V = Args.IsValid() ? Args->TryGetField(Key) : nullptr;
	if (V.IsValid() && V->Type == EJson::Array)
	{
		const TArray<TSharedPtr<FJsonValue>>& A = V->AsArray();
		if (A.Num() != 3) return false;
		OutV = FVector(A[0]->AsNumber(), A[1]->AsNumber(), A[2]->AsNumber());
		return true;
	}
	FString S;
	if (V.IsValid() && V->TryGetString(S))
	{
		TArray<FString> Parts;
		S.ParseIntoArray(Parts, TEXT(","), true);
		if (Parts.Num() != 3) return false;
		OutV = FVector(FCString::Atod(*Parts[0]), FCString::Atod(*Parts[1]), FCString::Atod(*Parts[2]));
		return true;
	}
	return false;
}

FVector FPlanetApi::FCtx::Up() const
{
	return -Move->GetGravityDirection();
}

// ==========================================================================================
// Ids and describing things
// ==========================================================================================

const TCHAR* FPlanetApi::KindOf(const APlanetInteractable* I)
{
	if (Cast<APlanetProp>(I)) return TEXT("prop");
	if (Cast<APlanetMover>(I)) return TEXT("mover");
	if (Cast<APlanetSwitch>(I)) return TEXT("switch");
	if (const APlanetAppliance* A = Cast<APlanetAppliance>(I))
	{
		return A->GetKind() == EPlanetApplianceKind::TV ? TEXT("tv") : A->GetKind() == EPlanetApplianceKind::Lamp ? TEXT("lamp") : TEXT("faucet");
	}
	if (Cast<APlanetSeat>(I)) return TEXT("seat");
	if (Cast<APlanetBoard>(I)) return TEXT("board");
	return TEXT("thing");
}

void UPlanetApi::RefreshIds()
{
	UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	if (!World) return;
	for (TActorIterator<APlanetInteractable> It(World); It; ++It)
	{
		APlanetInteractable* I = *It;
		if (Ids.Contains(I)) continue;
		const FString Prefix = FPlanetApi::KindOf(I);
		const FString Id = FString::Printf(TEXT("%s%d"), *Prefix, ++IdCounters.FindOrAdd(Prefix));
		Ids.Add(I, Id);
		ById.Add(Id, I);
		if (!I->PersistentId.IsEmpty()) ById.Add(I->PersistentId, I);
	}
}

FString UPlanetApi::IdOf(AActor* Actor)
{
	if (!Actor) return FString();
	if (const FString* Id = Ids.Find(Actor)) return *Id;
	RefreshIds();
	const FString* Id = Ids.Find(Actor);
	return Id ? *Id : FString();
}

AActor* UPlanetApi::FindById(const FString& Id) const
{
	const TWeakObjectPtr<AActor>* A = ById.Find(Id.ToLower());
	return A ? A->Get() : nullptr;
}

FVector FPlanetApi::ThingLocation(const APlanetInteractable* I)
{
	if (const APlanetProp* P = Cast<APlanetProp>(I))
	{
		if (P->GetBody()) return P->GetBody()->GetComponentLocation();
	}
	// A board: the middle of its face (its bounds would also take in the writing camera standing metres away)
	if (const APlanetBoard* B = Cast<APlanetBoard>(I)) return B->UVToWorld(FVector2D(0.5f, 0.5f));
	const FBox Box = I->GetComponentsBoundingBox(true);
	return Box.IsValid ? Box.GetCenter() : I->GetActorLocation();
}

TSharedRef<FJsonObject> FPlanetApi::PosJson(const APlanetWorld* P, const FVector& W)
{
	FJson J = NewJson();
	const FVector L = P->GetActorTransform().InverseTransformPositionNoScale(W);
	const FVector D = L.GetSafeNormal();
	J->SetNumberField(TEXT("x"), Rnd(W.X, 10));
	J->SetNumberField(TEXT("y"), Rnd(W.Y, 10));
	J->SetNumberField(TEXT("z"), Rnd(W.Z, 10));
	J->SetNumberField(TEXT("lat"), Rnd(FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(D.Z, -1.0, 1.0))), 1000));
	J->SetNumberField(TEXT("lon"), Rnd(FMath::RadiansToDegrees(FMath::Atan2(D.Y, D.X)), 1000));
	J->SetNumberField(TEXT("alt_m"), Rnd((L.Size() - P->GetRadius()) / 100.0, 100));
	return J;
}

FVector FPlanetApi::DirFromLatLon(const APlanetWorld* P, double LatDeg, double LonDeg)
{
	const double La = FMath::DegreesToRadians(LatDeg), Lo = FMath::DegreesToRadians(LonDeg);
	const FVector L(FMath::Cos(La) * FMath::Cos(Lo), FMath::Cos(La) * FMath::Sin(Lo), FMath::Sin(La));
	return P->GetActorTransform().TransformVectorNoScale(L).GetSafeNormal();
}

namespace PlanetApiDetail
{
	static TArray<FString> Methods(APlanetInteractable* I, APlanetCharacter* Me)
	{
		TArray<FString> Names = { TEXT("object"), TEXT("memory_set"), TEXT("memory_get"), TEXT("memory_list"), TEXT("memory_delete") };
		const auto* Prop = Cast<APlanetProp>(I);
		const auto* Device = Cast<APlanetAppliance>(I);
		const bool bMover = I->IsA<APlanetMover>();
		if (Prop)
		{
			Names.Append({ TEXT("pickup"), TEXT("place"), TEXT("stash"), TEXT("respawn"), TEXT("upright"), TEXT("inspect") });
			if (Prop->GetSpec().UseKind != EPlanetPropUse::None) Names.Add(TEXT("use"));
			if (Prop->GetSpec().UseKind == EPlanetPropUse::Sit) Names.Add(TEXT("sit"));
		}
		else if (!bMover || !I->GetUsePrompt(Me).IsEmpty()) Names.Add(TEXT("use"));
		if (bMover || (Prop && Prop->HasOpenParts())) Names.Append({ TEXT("open"), TEXT("close") });
		if (Device || I->IsA<APlanetSwitch>() || (Prop && Prop->CanSwitch())) Names.Append({ TEXT("turn_on"), TEXT("turn_off") });
		if (Device || I->IsA<APlanetSwitch>() || bMover || (Prop && (Prop->HasOpenParts() || Prop->CanSwitch()))) Names.Add(TEXT("toggle"));
		if (Device && Device->GetKind() == EPlanetApplianceKind::TV) Names.Add(TEXT("tv_channel"));
		if (I->IsA<APlanetSeat>()) Names.Add(TEXT("sit"));
		if (const APlanetBoard* Bd = Cast<APlanetBoard>(I))
		{
			if (Bd->IsTyped()) Names.Append({ TEXT("write"), TEXT("board_type"), TEXT("board_text"), TEXT("board_clear") });
			else Names.Append({ TEXT("write"), TEXT("board_draw"), TEXT("board_text"), TEXT("board_clear") });
		}
		return Names;
	}

	enum class EMemoryOp { Get, List, Set, Delete };

	static bool Memory(FPlanetApi::FCtx& C, APlanetInteractable* I, EMemoryOp Op)
	{
		if (I->PersistentId.IsEmpty()) return C.Fail(TEXT("物件尚未初始化"));
		for (TActorIterator<APlanetInteractable> It(C.World); It; ++It)
			if (*It != I && It->PersistentId == I->PersistentId) return C.Fail(TEXT("物件的长期编号重复，无法访问记忆"));
		const FString Key = C.Str(TEXT("key"));
		if (Op != EMemoryOp::List && (Key.TrimStartAndEnd().IsEmpty() || Key.Len() > 128))
			return C.Fail(TEXT("需要非空 key，最多 128 字符"));
		const FString Dir = PlanetUser::Dir() / TEXT("ObjectMemory");
		const FString Path = Dir / (I->PersistentId + TEXT(".json"));
		IFileManager& Files = IFileManager::Get();
		TSharedPtr<FJsonObject> Data = NewJson();
		FString Json;
		if (Files.FileExists(*Path))
		{
			if (!FFileHelper::LoadFileToString(Json, *Path) ||
				!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Data) || !Data)
				return C.Fail(TEXT("无法读取物件记忆，已保留原文件"));
		}
		C.Out->SetStringField(TEXT("persistent_id"), I->PersistentId);
		if (Op == EMemoryOp::List)
		{
			C.Out->SetObjectField(TEXT("memory"), Data);
			return true;
		}
		C.Out->SetStringField(TEXT("key"), Key);
		if (Op == EMemoryOp::Get)
		{
			C.Out->SetBoolField(TEXT("found"), Data->HasField(Key));
			if (Data->HasField(Key)) C.Out->SetField(TEXT("value"), Data->TryGetField(Key));
			return true;
		}
		if (Op == EMemoryOp::Delete)
		{
			C.Out->SetBoolField(TEXT("deleted"), Data->HasField(Key));
			if (!Data->HasField(Key)) return true;
			Data->RemoveField(Key);
		}
		else
		{
			if (!C.Has(TEXT("value"))) return C.Fail(TEXT("需要 value"));
			Data->SetField(Key, C.Args->TryGetField(TEXT("value")));
		}
		Json.Reset();
		if (!FJsonSerializer::Serialize(Data.ToSharedRef(), TJsonWriterFactory<>::Create(&Json)) || Json.Len() > 65536)
			return C.Fail(TEXT("单件物品记忆序列化失败或超过 65536 字符"));
		if (!Files.MakeDirectory(*Dir, true)) return C.Fail(TEXT("无法创建物件记忆目录"));
		const FString Temp = FPaths::CreateTempFilename(*Dir, TEXT("memory"));
		if (!FFileHelper::SaveStringToFile(Json, *Temp, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM) ||
			!Files.Move(*Path, *Temp, true))
		{
			Files.Delete(*Temp);
			return C.Fail(TEXT("物件记忆保存失败"));
		}
		return true;
	}
}

TSharedRef<FJsonObject> FPlanetApi::ThingJson(FCtx& C, APlanetInteractable* I, bool bDetail)
{
	FJson J = NewJson();
	J->SetStringField(TEXT("id"), C.Api->IdOf(I));
	J->SetStringField(TEXT("persistent_id"), I->PersistentId);
	TArray<TSharedPtr<FJsonValue>> Actions;
	for (const FString& Method : Methods(I, C.Me)) Actions.Add(MakeShared<FJsonValueString>(Method));
	J->SetArrayField(TEXT("methods"), Actions);
	J->SetStringField(TEXT("kind"), KindOf(I));
	J->SetStringField(TEXT("name"), I->DisplayName);
	J->SetStringField(TEXT("category"), CategoryOf(I));
	const int32 Room = RoomOfThing(C, I);
	J->SetStringField(TEXT("room"), APlanetWorld::RoomKey(Room));
	J->SetStringField(TEXT("room_name"), APlanetWorld::RoomName(Room));
	const FVector Loc = ThingLocation(I);
	J->SetNumberField(TEXT("distance_m"), Rnd(FVector::Dist(Loc, C.Me->GetActorLocation()) / 100.0, 100));
	const FString Prompt = I->GetUsePrompt(C.Me);
	if (!Prompt.IsEmpty()) J->SetStringField(TEXT("use_prompt"), Prompt);
	if (bDetail) J->SetObjectField(TEXT("position"), PosJson(C.Planet, Loc));

	if (const APlanetProp* P = Cast<APlanetProp>(I))
	{
		const APlanetProp::FSpec& S = P->GetSpec();
		J->SetNumberField(TEXT("mass_kg"), Rnd(S.Mass, 100));
		if (P->IsHeld()) J->SetBoolField(TEXT("held"), true);
		if (P->IsStashed()) J->SetBoolField(TEXT("in_backpack"), true);
		if (P->IsBroken()) J->SetBoolField(TEXT("broken"), true);
		if (P->IsEaten()) J->SetBoolField(TEXT("eaten"), true);
		if (P->IsTipped()) J->SetBoolField(TEXT("tipped_over"), true);
		static const TCHAR* Uses[] = { TEXT(""), TEXT("sit"), TEXT("eat"), TEXT("remote"), TEXT("drink"), TEXT("read"), TEXT("action") };
		if (S.UseKind != EPlanetPropUse::None) J->SetStringField(TEXT("use"), Uses[FMath::Clamp(int32(S.UseKind), 0, int32(UE_ARRAY_COUNT(Uses)) - 1)]);
		if (S.UseKind == EPlanetPropUse::Action)
		{
			if (!S.UseVerb.IsEmpty()) J->SetStringField(TEXT("use_verb"), P->IsActive() && !S.UseVerbOff.IsEmpty() ? S.UseVerbOff : S.UseVerb);
			if (P->GetUseCount() > 0) J->SetNumberField(TEXT("use_count"), P->GetUseCount());
		}
		if (P->CanSwitch())
		{
			J->SetBoolField(TEXT("switchable"), true);
			J->SetBoolField(TEXT("on"), P->IsActive());
		}
		// Lids, covers, caps: can it be opened, and is it open
		J->SetBoolField(TEXT("can_open"), P->HasOpenParts());
		if (P->HasOpenParts())
		{
			J->SetBoolField(TEXT("open"), P->IsOpen());
			J->SetStringField(TEXT("open_verb"), P->IsOpen() ? S.CloseVerb : S.OpenVerb);
			if (P->IsOpen() && !S.Inside.IsEmpty()) J->SetStringField(TEXT("inside"), S.Inside);
		}
		if (S.UseKind == EPlanetPropUse::Read && P->Pages.Num() > 0)
		{
			J->SetNumberField(TEXT("page"), P->GetPageIndex() + 1);
			J->SetNumberField(TEXT("pages"), P->Pages.Num());
			if (P->IsOpen() || bDetail) J->SetStringField(TEXT("page_text"), P->GetPageText());
		}
		if (bDetail)
		{
			const FVector Size = P->GetSizeCm();
			J->SetArrayField(TEXT("size_cm"), { MakeShared<FJsonValueNumber>(Rnd(Size.X, 10)), MakeShared<FJsonValueNumber>(Rnd(Size.Y, 10)), MakeShared<FJsonValueNumber>(Rnd(Size.Z, 10)) });
			J->SetNumberField(TEXT("volume_l"), Rnd(P->GetVolumeLiters(), 100));
			J->SetBoolField(TEXT("can_carry"), P->CanCarry() && S.Mass <= PlanetActions::MaxLiftMass);
			J->SetBoolField(TEXT("fragile"), P->IsFragile());
			if (!S.MaterialName.IsEmpty()) J->SetStringField(TEXT("material"), S.MaterialName);
			if (!S.Desc.IsEmpty()) J->SetStringField(TEXT("description"), S.Desc);
			const FString Refusal = C.Me->BackpackRefusal(P);
			J->SetBoolField(TEXT("fits_backpack"), Refusal.IsEmpty());
		}
	}
	else if (const APlanetMover* M = Cast<APlanetMover>(I))
	{
		J->SetBoolField(TEXT("open"), M->IsOpen());
	}
	else if (const APlanetSwitch* Sw = Cast<APlanetSwitch>(I))
	{
		J->SetBoolField(TEXT("on"), Sw->IsOn());
		J->SetStringField(TEXT("controls"), Sw->GetDoor() ? TEXT("door") : TEXT("lights"));
		if (APlanetMover* Door = Sw->GetDoor()) J->SetStringField(TEXT("door"), C.Api->IdOf(Door));
		TArray<TSharedPtr<FJsonValue>> Zones;
		for (const int32 Z : Sw->GetLightZones()) if (Z >= 0 && Z < 4) Zones.Add(MakeShared<FJsonValueString>(ZoneKeys[Z]));
		if (Zones.Num() > 0) J->SetArrayField(TEXT("light_zones"), Zones);
	}
	else if (const APlanetAppliance* A = Cast<APlanetAppliance>(I))
	{
		J->SetBoolField(TEXT("on"), A->IsOn());
		if (A->GetKind() == EPlanetApplianceKind::TV) J->SetNumberField(TEXT("channel"), A->GetChannel());
	}
	else if (const APlanetBoard* B = Cast<APlanetBoard>(I))
	{
		J->SetNumberField(TEXT("ink"), B->Ink);
		if (bDetail)
		{
			const APlanetBoard::FSpec& S = B->GetSpec();
			J->SetArrayField(TEXT("size_cm"), { MakeShared<FJsonValueNumber>(S.Size.X), MakeShared<FJsonValueNumber>(S.Size.Y) });
			TArray<TSharedPtr<FJsonValue>> Inks;
			for (const FString& N : S.InkNames) Inks.Add(MakeShared<FJsonValueString>(N));
			J->SetArrayField(TEXT("inks"), Inks);
			J->SetStringField(TEXT("saved_as"), FString::Printf(TEXT("Saved/Boards/%s.%s"), *S.SaveKey, S.bTyped ? TEXT("txt") : TEXT("png")));
		}
		if (B->IsTyped())
		{
			J->SetBoolField(TEXT("typed"), true);
			const FString& T = B->GetTypedText();
			J->SetStringField(TEXT("text"), bDetail || T.Len() <= 60 ? T : T.Left(60) + TEXT("…"));
		}
	}
	FTransform Hip;
	EPlanetSeatPose Pose;
	FVector Exit;
	if (I->GetSeat(Hip, Pose, Exit))
	{
		J->SetStringField(TEXT("seat_pose"), Pose == EPlanetSeatPose::Sit ? TEXT("sit") : Pose == EPlanetSeatPose::Lie ? TEXT("lie") : TEXT("recline"));
		J->SetBoolField(TEXT("occupied"), I->IsOccupied());
	}
	return J;
}

// ==========================================================================================
// Finding what a call is talking about
// ==========================================================================================

APlanetInteractable* FPlanetApi::ResolveThing(FCtx& C, const FString& Key, TFunctionRef<bool(APlanetInteractable*)> Filter, const TCHAR* What)
{
	if (Key.IsEmpty())
	{
		C.Error = FString::Printf(TEXT("需要参数 target：%s的 id 或名字（用 objects 指令查看）"), What);
		return nullptr;
	}
	if (OneOf(Key, { TEXT("focus"), TEXT("准星") }))
	{
		APlanetInteractable* I = C.Me->Focus.Get();
		if (!I || !Filter(I)) { C.Error = FString::Printf(TEXT("准星没有对着%s"), What); return nullptr; }
		return I;
	}
	if (OneOf(Key, { TEXT("held"), TEXT("手里") }))
	{
		APlanetInteractable* I = C.Me->Held.Get();
		if (!I || !Filter(I)) { C.Error = FString::Printf(TEXT("手里没有%s"), What); return nullptr; }
		return I;
	}
	if (APlanetInteractable* I = Cast<APlanetInteractable>(C.Api->FindById(Key)))
	{
		if (!Filter(I)) { C.Error = FString::Printf(TEXT("%s（%s）不是%s"), *Key, *I->DisplayName, What); return nullptr; }
		return I;
	}
	// "沙发@living", "客厅的沙发", room=living: only look in that room
	FString Query;
	int32 Room = INDEX_NONE;
	SplitRoomQuery(Key, Query, Room);
	if (Room == INDEX_NONE && C.Has(TEXT("room"))) Room = APlanetWorld::FindRoom(C.Str(TEXT("room")));
	if (Room != INDEX_NONE)
	{
		if (APlanetInteractable* I = Cast<APlanetInteractable>(C.Api->FindById(Query)))
			if (Filter(I)) return I;
	}
	const bool bNearest = Query.IsEmpty() || OneOf(Query, { TEXT("nearest"), TEXT("最近") });
	const FVector Here = C.Me->GetActorLocation();
	APlanetInteractable* Best = nullptr;
	double BestScore = 1e18;
	for (TActorIterator<APlanetInteractable> It(C.World); It; ++It)
	{
		APlanetInteractable* I = *It;
		if (!Filter(I)) continue;
		if (Room != INDEX_NONE && RoomOfThing(C, I) != Room) continue;
		int32 Match = 100;
		if (!bNearest)
		{
			// names first, then categories and everyday words; descriptions only count in search
			Match = MatchScore(I, Query);
			if (Match < 50) continue;
		}
		const double Score = (100 - Match) * 1e9 + (I->IsHidden() ? 5e8 : 0.0) + FVector::Dist(ThingLocation(I), Here);
		if (Score < BestScore) { BestScore = Score; Best = I; }
	}
	if (!Best)
	{
		const FString Where = Room != INDEX_NONE ? FString::Printf(TEXT("%s里"), *APlanetWorld::RoomName(Room)) : FString();
		C.Error = FString::Printf(TEXT("%s找不到「%s」（要找的是%s；用 search 或 objects 看有哪些）"), *Where, *Query, What);
		const FString Hint = Suggest(C, Query, Filter);
		if (!Hint.IsEmpty()) C.Error += Hint;
	}
	return Best;
}

APlanetVehicle* FPlanetApi::ResolveVehicle(FCtx& C, const FString& Key)
{
	if (OneOf(Key, { TEXT("car"), TEXT("车"), TEXT("汽车"), TEXT("小车") })) return C.Planet->GetCar();
	if (OneOf(Key, { TEXT("boat"), TEXT("船"), TEXT("小船") })) return C.Planet->GetBoat();
	if (OneOf(Key, { TEXT("plane"), TEXT("airplane"), TEXT("aircraft"), TEXT("飞机"), TEXT("小飞机") })) return C.Planet->GetPlane();
	if (OneOf(Key, { TEXT("bike"), TEXT("bicycle"), TEXT("cycle"), TEXT("自行车"), TEXT("单车"), TEXT("脚踏车") })) return C.Planet->GetBike();
	if (OneOf(Key, { TEXT("balloon"), TEXT("hot air balloon"), TEXT("hot-air balloon"), TEXT("热气球"), TEXT("气球") })) return C.Planet->GetBalloon();
	if (OneOf(Key, { TEXT("sub"), TEXT("submarine"), TEXT("潜艇"), TEXT("潜水艇"), TEXT("小潜艇") })) return C.Planet->GetSub();
	if (Key.IsEmpty() || OneOf(Key, { TEXT("nearest"), TEXT("最近"), TEXT("vehicle") }))
	{
		const FVector Here = C.Me->GetActorLocation();
		APlanetVehicle* Best = nullptr;
		for (APlanetVehicle* V : C.Planet->GetVehicles())
		{
			if (!Best || FVector::Dist(Here, V->GetActorLocation()) < FVector::Dist(Here, Best->GetActorLocation())) Best = V;
		}
		return Best;
	}
	return nullptr;
}

int32 FPlanetApi::ResolveWaypoint(FCtx& C, const FString& Key)
{
	for (int32 i = 0; i < C.Me->Waypoints.Num(); ++i)
	{
		if (C.Me->Waypoints[i] && C.Me->Waypoints[i]->GetId().Equals(Key, ESearchCase::IgnoreCase)) return i;
	}
	for (int32 i = 0; i < C.Me->Waypoints.Num(); ++i)
	{
		if (C.Me->Waypoints[i] && !Key.IsEmpty() && C.Me->Waypoints[i]->GetPlaceName().Contains(Key)) return i;
	}
	return INDEX_NONE;
}

FVector FPlanetApi::GroundAt(FCtx& C, const FVector& Dir)
{
	const FVector Ctr = C.Planet->GetPlanetCenter();
	FVector Surf = C.Planet->GetSurfacePoint(Dir);
	if ((Surf - Ctr).Size() < C.Planet->GetRadius()) Surf = Ctr + Dir * C.Planet->GetRadius();   // the sea surface
	FHitResult Hit;
	FCollisionQueryParams Q(SCENE_QUERY_STAT(PlanetApiGround), false, C.Me);
	if (C.World->LineTraceSingleByChannel(Hit, Surf + Dir * 3000.f, Surf - Dir * 50.f, ECC_Visibility, Q)) return Hit.ImpactPoint;
	return Surf;
}

bool FPlanetApi::FindStandSpot(FCtx& C, const FVector& Around, const FVector& Prefer, float Standoff, AActor* Ignore, FVector& OutCenter)
{
	const FVector Up = (Around - C.Planet->GetPlanetCenter()).GetSafeNormal();
	FVector F = FVector::VectorPlaneProject(Prefer, Up);
	if (!F.Normalize())
	{
		F = FVector::VectorPlaneProject(C.Me->GetActorLocation() - Around, Up);
		if (!F.Normalize()) F = FVector::CrossProduct(Up, FVector(0.3f, 0.5f, 0.8f)).GetSafeNormal();
	}
	UCapsuleComponent* Cap = C.Me->GetCapsuleComponent();
	const float HalfH = Cap->GetScaledCapsuleHalfHeight(), Rad = Cap->GetScaledCapsuleRadius();
	FCollisionQueryParams Q(SCENE_QUERY_STAT(PlanetApiSpot), false, C.Me);
	if (Ignore) Q.AddIgnoredActor(Ignore);
	if (APlanetProp* H = C.Me->Held.Get()) Q.AddIgnoredActor(H);

	bool bFallback = false;
	static const float Angles[] = { 0.f, 180.f, 90.f, -90.f, 45.f, -45.f, 135.f, -135.f };
	static const float Scales[] = { 1.f, 1.5f, 0.7f, 2.2f };
	for (const float Scale : Scales)
	{
		for (const float Ang : Angles)
		{
			const FVector Dir = F.RotateAngleAxis(Ang, Up);
			const FVector Cand = Around + Dir * (Standoff * Scale);
			FHitResult Hit;
			// (Tall things — a dust devil, a vent in eruption — have their middle high up: look further down for the ground)
			if (!C.World->LineTraceSingleByChannel(Hit, Cand + Up * 60.f, Cand - Up * 420.f, ECC_Pawn, Q)
				&& !C.World->LineTraceSingleByChannel(Hit, Cand + Up * 60.f, Cand - Up * 2500.f, ECC_Pawn, Q)) continue;
			const FVector Center = Hit.ImpactPoint + Up * (HalfH + 3.f);
			const FQuat Rot = FRotationMatrix::MakeFromXZ(-Dir, Up).ToQuat();
			if (C.World->OverlapBlockingTestByChannel(Center, Rot, ECC_Pawn, FCollisionShape::MakeCapsule(Rad - 2.f, HalfH - 2.f), Q)) continue;
			// Standing there, is the thing in plain view? (not on the other side of a wall)
			FHitResult Block;
			const bool bBlocked = C.World->LineTraceSingleByChannel(Block, Center + Up * 55.f, Around, ECC_Visibility, Q) && FVector::Dist(Block.ImpactPoint, Around) > 35.f;
			if (!bBlocked) { OutCenter = Center; return true; }
			if (!bFallback) { bFallback = true; OutCenter = Center; }
		}
	}
	return bFallback;
}

void FPlanetApi::LookAtPoint(FCtx& C, const FVector& Point)
{
	const FVector Up = (C.Me->GetActorLocation() - C.Planet->GetPlanetCenter()).GetSafeNormal();
	FVector Dir = (Point - (C.Me->GetActorLocation() + Up * 60.f)).GetSafeNormal();
	if (Dir.IsNearlyZero()) return;
	FVector Flat = FVector::VectorPlaneProject(Dir, Up);
	if (!Flat.Normalize()) return;
	// not straight up or down: the view needs a horizon
	const float Pitch = FMath::Clamp(FMath::RadiansToDegrees(FMath::Asin(FVector::DotProduct(Dir, Up))), -80.f, 80.f);
	Dir = Flat.RotateAngleAxis(-Pitch, FVector::CrossProduct(Up, Flat).GetSafeNormal());
	C.PC->SnapView(FRotationMatrix::MakeFromXZ(Dir, Up).Rotator(), -Up);
	if (!C.Me->DrivenCar && !C.Me->Seat.IsValid()) C.Me->SetActorRotation(FRotationMatrix::MakeFromXZ(Flat, Up).Rotator());
}

FPlanetApiDrive& FPlanetApi::Drive(APlanetCharacter* Me)
{
	if (!Me->ApiDrive.IsValid()) Me->ApiDrive = MakeShared<FPlanetApiDrive>();
	return *Me->ApiDrive;
}

void FPlanetApi::StopWalk(APlanetCharacter* Me, const TCHAR* Status)
{
	FPlanetApiDrive* D = Me->ApiDrive.Get();
	if (!D || !D->bWalking) return;
	D->bWalking = false;
	D->WalkStatus = Status;
	if (D->bWalkRun) Me->SprintOff();
	D->bWalkRun = false;
}

void FPlanetApi::TeleportTo(FCtx& C, const FVector& Center, const FVector& Facing, const FVector* LookAt)
{
	APlanetCharacter* Me = C.Me;
	StopWalk(Me, TEXT("cancelled"));
	if (Me->bMapOpen) Me->ToggleMap();
	Me->LeaveInteractions();
	if (Me->DrivenCar) Me->ExitCar();
	Me->SetFlying(false);
	const FVector Up = (Center - C.Planet->GetPlanetCenter()).GetSafeNormal();
	FVector F = FVector::VectorPlaneProject(Facing, Up);
	if (!F.Normalize())
	{
		F = FVector::VectorPlaneProject(Me->GetActorForwardVector(), Up);
		if (!F.Normalize()) F = FVector::CrossProduct(Up, FVector(0.3f, 0.5f, 0.8f)).GetSafeNormal();
	}
	const FRotator Rot = FRotationMatrix::MakeFromXZ(F, Up).Rotator();
	C.Move->Velocity = FVector::ZeroVector;
	C.Move->SetGravityDirection(-Up);
	Me->SetActorLocationAndRotation(Center, Rot, false, nullptr, ETeleportType::TeleportPhysics);
	C.PC->SnapView(Rot, -Up);
	Me->CameraBoom->bEnableCameraLag = false;   // no swoop across the planet (switched back on by the map code)
	Me->bFPEyeValid = false;
	if (LookAt) LookAtPoint(C, *LookAt);
}

// ==========================================================================================
// State
// ==========================================================================================

TSharedRef<FJsonObject> FPlanetApi::TimeJson(FCtx& C)
{
	FJson J = NewJson();
	const int32 City = C.Planet->GetClockCity();
	const TArray<FPlanetCity>& Cities = PlanetClock::Cities();
	J->SetStringField(TEXT("city"), Cities.IsValidIndex(City) ? Cities[City].Key : TEXT("local"));
	J->SetStringField(TEXT("place"), C.Planet->GetClockPlaceName());
	J->SetStringField(TEXT("local_time"), C.Planet->GetClockLocalTime().ToString(TEXT("%Y-%m-%d %H:%M:%S")));
	J->SetNumberField(TEXT("utc_offset_hours"), Rnd(C.Planet->GetClockUtcOffset(), 100));
	J->SetNumberField(TEXT("sun_elevation_deg"), Rnd(C.Planet->GetClockSunElevation(), 10));
	J->SetNumberField(TEXT("night"), Rnd(C.Planet->GetNightAmount(), 100));
	if (C.Planet->FillLight)
	{
		// The moon (the moonlight comes from it): how high it stands over the explorer, and a point to look_at
		const FVector ToMoon = -C.Planet->FillLight->GetForwardVector();
		const FVector Here = C.Me ? C.Me->GetActorLocation() : C.Planet->GetActorLocation();
		const FVector Up = (Here - C.Planet->GetActorLocation()).GetSafeNormal();
		J->SetNumberField(TEXT("moon_elevation_deg"), Rnd(FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(FVector::DotProduct(Up, ToMoon), -1.0, 1.0))), 10));
		const FVector P = Here + ToMoon * 50000.f;
		TArray<TSharedPtr<FJsonValue>> Arr = { MakeShared<FJsonValueNumber>(Rnd(P.X, 1)), MakeShared<FJsonValueNumber>(Rnd(P.Y, 1)), MakeShared<FJsonValueNumber>(Rnd(P.Z, 1)) };
		J->SetArrayField(TEXT("moon_look"), Arr);
	}
	J->SetBoolField(TEXT("previewing"), C.Planet->IsTimePreviewing());
	return J;
}

TSharedRef<FJsonObject> FPlanetApi::BackpackJson(FCtx& C)
{
	FJson J = NewJson();
	TArray<TSharedPtr<FJsonValue>> Items;
	int32 Index = 0;
	for (const TWeakObjectPtr<APlanetProp>& P : C.Me->Backpack)
	{
		if (!P.IsValid()) continue;
		FJson E = NewJson();
		E->SetNumberField(TEXT("index"), ++Index);
		E->SetStringField(TEXT("id"), C.Api->IdOf(P.Get()));
		E->SetStringField(TEXT("name"), P->DisplayName);
		E->SetNumberField(TEXT("mass_kg"), Rnd(P->GetMass(), 100));
		E->SetNumberField(TEXT("volume_l"), Rnd(P->GetVolumeLiters(), 100));
		AddObj(Items, E);
	}
	J->SetArrayField(TEXT("items"), Items);
	J->SetNumberField(TEXT("count"), Index);
	J->SetNumberField(TEXT("max_count"), PlanetActions::BackpackSize);
	J->SetNumberField(TEXT("mass_kg"), Rnd(C.Me->GetBackpackMass(), 100));
	J->SetNumberField(TEXT("max_mass_kg"), PlanetActions::BackpackMaxMass);
	J->SetNumberField(TEXT("volume_l"), Rnd(C.Me->GetBackpackVolume(), 100));
	J->SetNumberField(TEXT("max_volume_l"), PlanetActions::BackpackMaxVolume);
	return J;
}

void FPlanetApi::FillState(FCtx& C, FJsonObject& J)
{
	APlanetCharacter* Me = C.Me;
	const UCharacterMovementComponent* M = C.Move;
	const TCHAR* Mode = TEXT("standing");
	if (Me->IsOnRocket()) Mode = TEXT("rocket");
	else if (Me->Board.IsValid()) Mode = TEXT("writing");
	else if (Me->DrivenCar) Mode = TEXT("driving");
	else if (Me->Seat.IsValid()) Mode = Me->SeatPose == uint8(EPlanetSeatPose::Sit) ? TEXT("sitting") : TEXT("lying");
	else if (Me->bSwimming) Mode = TEXT("swimming");
	else if (Me->IsFlyingMode()) Mode = TEXT("flying");
	else if (M->IsFalling()) Mode = TEXT("falling");
	else if (Me->GetVelocity().Size() > 20.f) Mode = Me->bSprinting ? TEXT("running") : TEXT("walking");
	J.SetStringField(TEXT("mode"), Mode);
	if (Me->bClimbing) J.SetStringField(TEXT("air"), TEXT("climbing"));
	else if (Me->bJetting) J.SetStringField(TEXT("air"), TEXT("jetpack"));
	else if (Me->GlideBlend > 0.5f) J.SetStringField(TEXT("air"), TEXT("gliding"));
	APlanetWorld* Here = C.Move && C.Move->GetPlanet() ? C.Move->GetPlanet() : C.Planet;
	J.SetStringField(TEXT("planet"), Here->GetPlanetName());
	J.SetObjectField(TEXT("position"), PosJson(Here, Me->GetActorLocation()));
	const int32 Room = C.Planet->RoomAt(Me->GetActorLocation());
	J.SetStringField(TEXT("room"), APlanetWorld::RoomKey(Room));
	J.SetStringField(TEXT("room_name"), APlanetWorld::RoomName(Room));
	J.SetNumberField(TEXT("speed_mps"), Rnd(Me->GetSpeedMeters(), 100));
	J.SetNumberField(TEXT("height_above_ground_m"), Rnd(Me->GetAltitudeMeters(), 100));
	const FRotator Rel = APlanetPlayerController::GetGravityRelativeRotation(C.PC->GetControlRotation(), M->GetGravityDirection());
	FJson View = NewJson();
	View->SetNumberField(TEXT("yaw"), Rnd(Rel.Yaw, 10));
	View->SetNumberField(TEXT("pitch"), Rnd(FRotator::NormalizeAxis(Rel.Pitch), 10));
	View->SetBoolField(TEXT("first_person"), Me->bFirstPerson);
	View->SetNumberField(TEXT("camera_distance_m"), Rnd(Me->TargetArmLength / 100.0, 100));
	J.SetObjectField(TEXT("view"), View);
	J.SetBoolField(TEXT("sprinting"), Me->bSprinting);
	if (APlanetProp* Look = Me->GetInspected())
	{
		// Looking at something up close (the inspect command / X)
		FJson Ins = ThingJson(C, Look, false);
		Ins->SetBoolField(TEXT("in_hand"), Me->bInspectInHand);
		if (Me->bInspectInHand) Ins->SetNumberField(TEXT("distance_cm"), Rnd(Me->InspectDist, 10));
		else Ins->SetNumberField(TEXT("zoom"), Rnd(Me->InspectZoom, 100));
		J.SetObjectField(TEXT("inspecting"), Ins);
	}

	if (APlanetInteractable* S = Me->Seat.Get()) J.SetObjectField(TEXT("seat"), ThingJson(C, S, false));
	if (APlanetVehicle* V = Me->DrivenCar)
	{
		FJson Veh = NewJson();
		Veh->SetStringField(TEXT("id"), V->GetNoun());
		Veh->SetNumberField(TEXT("speed_kmh"), Rnd(V->GetSpeedKmh(), 10));
		Veh->SetNumberField(TEXT("throttle"), Rnd(V->GetThrottle(), 100));
		Veh->SetNumberField(TEXT("steer"), Rnd(V->GetSteer(), 100));
		Veh->SetBoolField(TEXT("handbrake"), V->IsHandbrakeOn());
		if (V->UsesLift())
		{
			Veh->SetNumberField(TEXT("lift"), Rnd(V->GetLift(), 100));
			if (V->IsWaterCraft()) Veh->SetNumberField(TEXT("depth_m"), Rnd(V->GetDepthMeters(), 10));
			else
			{
				Veh->SetBoolField(TEXT("airborne"), V->IsAirborne());
				Veh->SetNumberField(TEXT("altitude_m"), Rnd(V->GetAltitudeMeters(), 10));
			}
		}
		Veh->SetObjectField(TEXT("position"), PosJson(C.Planet, V->GetActorLocation()));
		const FVector VF = V->GetActorForwardVector();
		TArray<TSharedPtr<FJsonValue>> FwdArr = { MakeShared<FJsonValueNumber>(Rnd(VF.X, 1000)), MakeShared<FJsonValueNumber>(Rnd(VF.Y, 1000)), MakeShared<FJsonValueNumber>(Rnd(VF.Z, 1000)) };
		Veh->SetArrayField(TEXT("forward"), FwdArr);
		J.SetObjectField(TEXT("vehicle"), Veh);
	}
	if (APlanetProp* H = Me->Held.Get()) J.SetObjectField(TEXT("held"), ThingJson(C, H, false));
	if (APlanetInteractable* F = Me->Focus.Get()) J.SetObjectField(TEXT("focus"), ThingJson(C, F, false));
	{
		// What the crosshair ray hits first (up to 8 m), interactable or not
		FVector AimO, AimD;
		Me->GetAim(AimO, AimD);
		FCollisionQueryParams AimParams(SCENE_QUERY_STAT(PlanetApiAim), false, Me);
		FHitResult AimHit;
		if (C.World->LineTraceSingleByChannel(AimHit, AimO, AimO + AimD * 800.f, ECC_Visibility, AimParams))
		{
			TSharedRef<FJsonObject> Aim = MakeShared<FJsonObject>();
			const APlanetInteractable* AI = Cast<APlanetInteractable>(AimHit.GetActor());
			Aim->SetStringField(TEXT("thing"), AI ? AI->DisplayName : (AimHit.GetActor() ? AimHit.GetActor()->GetName() : FString()));
			Aim->SetStringField(TEXT("component"), AimHit.GetComponent() ? AimHit.GetComponent()->GetName() : FString());
			Aim->SetNumberField(TEXT("distance_m"), Rnd(AimHit.Distance / 100.0, 100));
			J.SetObjectField(TEXT("aim"), Aim);
		}
	}
	if (APlanetBoard* B = Me->Board.Get()) J.SetObjectField(TEXT("writing_on"), ThingJson(C, B, false));
	if (APlanetVehicle* Near = Me->GetEnterableVehicle()) J.SetStringField(TEXT("vehicle_in_reach"), Near->GetNoun());
	if (Me->Activity != EPlanetActivity::None) J.SetStringField(TEXT("activity"), ActivityKeys[int32(Me->Activity)]);
	J.SetObjectField(TEXT("backpack"), BackpackJson(C));
	J.SetNumberField(TEXT("carry_load_kg"), Rnd(Me->GetCarryLoad(), 100));
	J.SetNumberField(TEXT("speed_factor"), Rnd(Me->GetLoadSpeedFactor(), 100));
	J.SetBoolField(TEXT("map_open"), Me->bMapOpen);
	J.SetBoolField(TEXT("clock_panel_open"), Me->bClockPanel);
	J.SetStringField(TEXT("style"), C.Planet->IsToonStyle() ? TEXT("toon") : TEXT("real"));

	const FPlanetApiDrive& D = Drive(Me);
	FJson Walk = NewJson();
	Walk->SetStringField(TEXT("status"), D.WalkStatus);
	if (!D.WalkLabel.IsEmpty()) Walk->SetStringField(TEXT("target"), D.WalkLabel);
	if (D.bWalking) Walk->SetNumberField(TEXT("distance_m"), Rnd(FVector::Dist(D.WalkTarget, Me->GetActorLocation()) / 100.0, 100));
	J.SetObjectField(TEXT("walk"), Walk);
	J.SetBoolField(TEXT("moving_by_api"), D.MoveTime > 0.f || D.bWalking || D.DriveTime > 0.f);

	if (Me->DailyMsgTime > 0.f && !Me->DailyMsg.IsEmpty()) J.SetStringField(TEXT("message"), Me->DailyMsg);
	if (Me->ToastTime > 0.f && !Me->ToastText.IsEmpty()) J.SetStringField(TEXT("toast"), Me->ToastText);
	J.SetObjectField(TEXT("time"), TimeJson(C));
}

// ==========================================================================================
// Shared pieces of commands
// ==========================================================================================

void FPlanetApi::SetBoardText(FCtx& C, APlanetBoard* B, const FString& Text)
{
	B->SetTypedText(Text);
	if (C.Me && C.Me->Board.Get() == B && C.Me->TextEditorBox.IsValid())
	{
		C.Me->TextEditorBox->SetText(FText::FromString(B->GetTypedText()));
	}
	B->Save();
	BoardTextJson(C, B);
}

void FPlanetApi::BoardTextJson(FCtx& C, const APlanetBoard* B)
{
	C.Out->SetStringField(TEXT("board"), B->DisplayName);
	C.Out->SetStringField(TEXT("text"), B->GetTypedText());
	C.Out->SetNumberField(TEXT("chars"), B->GetTypedText().Len());
	C.Out->SetNumberField(TEXT("lines"), B->GetDrawnLines());
	C.Out->SetNumberField(TEXT("letter_cm"), Rnd(B->GetFittedTextCm(), 10));
	C.Out->SetBoolField(TEXT("overflow"), B->IsTextOverflowing());
	C.Out->SetStringField(TEXT("saved_as"), FString::Printf(TEXT("Saved/Boards/%s.txt"), *B->GetSpec().SaveKey));
}

bool FPlanetApi::DoAction(FCtx& C, int32 Index)
{
	FString Why;
	if (!C.Me->CanUseAction(Index, &Why)) return C.Fail(Why.IsEmpty() ? FString(TEXT("现在做不了这个动作（还在冷却，或者有面板开着），稍等再试")) : Why);
	C.Me->UseAction(Index);
	return true;
}

bool FPlanetApi::DoPickup(FCtx& C, const FString& Target)
{
	APlanetCharacter* Me = C.Me;
	if (Me->DrivenCar) return C.Fail(TEXT("开车的时候拿不了东西（先 exit）"));
	if (Me->Board.IsValid()) Me->StopWriting();
	if (Me->Seat.IsValid()) return C.Fail(TEXT("先站起来（stand）"));
	APlanetProp* P = nullptr;
	if (Target.IsEmpty())
	{
		P = Me->FindNearbyProp();
		if (!P) return C.Fail(TEXT("附近没有能拿的东西（可以用 target 指定任何地方的物件）"));
	}
	else
	{
		P = Cast<APlanetProp>(ResolveThing(C, Target, [](APlanetInteractable* X) { return Cast<APlanetProp>(X) != nullptr; }, TEXT("物件")));
		if (!P) return false;
	}
	if (Me->Held.Get() == P) return true;
	if (P->IsStashed())
	{
		// it is in the backpack: bring it to the top and take it out
		const int32 Idx = Me->Backpack.IndexOfByPredicate([P](const TWeakObjectPtr<APlanetProp>& B) { return B.Get() == P; });
		if (Idx != INDEX_NONE) { Me->Backpack.RemoveAt(Idx); Me->Backpack.Add(P); }
		return DoAction(C, PlanetActions::TakeOut) && (Me->Held.Get() == P || C.Fail(TEXT("没能从背包里拿出来")));
	}
	if (P->GetMass() > PlanetActions::MaxLiftMass) return C.Fail(FString::Printf(TEXT("%s有 %.0f kg，太重了，搬不动（只能推）"), *P->DisplayName, P->GetMass()));
	if (!P->CanCarry() || !P->GetBody()) return C.Fail(FString::Printf(TEXT("%s现在拿不了（有人坐着、已经吃掉或者碎了）"), *P->DisplayName));
	if (Me->Held.IsValid())
	{
		if (!Me->BackpackRefusal(Me->Held.Get()).IsEmpty()) Me->PutDownHeld();
		else Me->StashHeld();
	}
	if (Me->Activity != EPlanetActivity::None && Me->ActivityUsesHands()) Me->StopActivity();
	const FTransform Hands = Me->HandsXf(P->GetHoldRadius());
	if (FVector::Dist(P->GetBody()->GetComponentLocation(), Hands.GetLocation()) > 110.f)
	{
		P->GetBody()->SetWorldLocation(Hands.GetLocation(), false, nullptr, ETeleportType::TeleportPhysics);
	}
	Me->Focus = P;
	Me->Grab();
	if (Me->Held.Get() != P) return C.Fail(FString::Printf(TEXT("没能拿起%s"), *P->DisplayName));
	Me->DailyMessage(FString::Printf(TEXT("拿起了%s"), *P->DisplayName), PlanetActions::Get(PlanetActions::PickUp).Color);
	return true;
}

bool FPlanetApi::SetPower(FCtx& C, int32 Want)
{
	// Want: 1 on, 0 off, -1 toggle
	const FString T = C.Str(TEXT("target"));
	int32 Zone = -2;
	if (OneOf(T, { TEXT("lights"), TEXT("all"), TEXT("灯"), TEXT("所有灯"), TEXT("全部") })) Zone = -1;
	else if (OneOf(T, { TEXT("kitchen"), TEXT("hall"), TEXT("厨房"), TEXT("门厅"), TEXT("0") })) Zone = 0;
	else if (OneOf(T, { TEXT("living"), TEXT("dining"), TEXT("客厅"), TEXT("餐厅"), TEXT("1") })) Zone = 1;
	else if (OneOf(T, { TEXT("upstairs"), TEXT("bedroom"), TEXT("楼上"), TEXT("二楼"), TEXT("卧室"), TEXT("2") })) Zone = 2;
	else if (OneOf(T, { TEXT("garage"), TEXT("车库"), TEXT("3") })) Zone = 3;
	if (Zone > -2)
	{
		TArray<TSharedPtr<FJsonValue>> Zones;
		for (int32 z = 0; z < 4; ++z)
		{
			if (Zone >= 0 && z != Zone) continue;
			const bool bOn = Want < 0 ? !C.Planet->IsHomeLightOn(z) : Want > 0;
			C.Planet->SetHomeLight(z, bOn);
			FJson E = NewJson();
			E->SetStringField(TEXT("zone"), ZoneKeys[z]);
			E->SetStringField(TEXT("name"), ZoneNames[z]);
			E->SetBoolField(TEXT("on"), bOn);
			AddObj(Zones, E);
		}
		C.Out->SetArrayField(TEXT("lights"), Zones);
		return true;
	}
	APlanetInteractable* I = ResolveThing(C, T, [Want](APlanetInteractable* X)
	{
		const APlanetProp* P = Cast<APlanetProp>(X);
		return Cast<APlanetAppliance>(X) || Cast<APlanetSwitch>(X) || Cast<APlanetMover>(X) || (P && P->CanSwitch()) || (Want < 0 && P && P->HasOpenParts());
	}, TEXT("电器、开关或门"));
	if (!I) return false;
	if (APlanetProp* P = Cast<APlanetProp>(I))
	{
		if (P->CanSwitch())
		{
			// the kettle, the radio, the flashlight, a candle...
			if (P->IsStashed()) return C.Fail(TEXT("它在背包里，先 take_out"));
			if (P->IsBroken()) return C.Fail(FString::Printf(TEXT("%s已经坏了"), *P->DisplayName));
			P->SetActive(Want < 0 ? !P->IsActive() : Want > 0, C.Me);
		}
		else
		{
			// toggle also opens and closes things with a lid
			FString Why;
			if (!C.Me->SetPropOpen(P, -1, &Why)) return C.Fail(Why);
		}
	}
	if (APlanetAppliance* A = Cast<APlanetAppliance>(I)) A->SetOn(Want < 0 ? !A->IsOn() : Want > 0);
	else if (APlanetSwitch* Sw = Cast<APlanetSwitch>(I)) { if (Want < 0 || Sw->IsOn() != (Want > 0)) Sw->Use(C.Me); }
	else if (APlanetMover* M = Cast<APlanetMover>(I)) M->SetOpen(Want < 0 ? !M->IsOpen() : Want > 0);
	C.Out->SetObjectField(TEXT("object"), ThingJson(C, I, false));
	return true;
}

bool FPlanetApi::ParseStrokes(const TSharedPtr<FJsonValue>& V, TArray<TArray<FVector2D>>& Strokes)
{
	if (!V.IsValid()) return false;
	auto Point = [](const TSharedPtr<FJsonValue>& E, FVector2D& P)
	{
		if (!E.IsValid() || E->Type != EJson::Array || E->AsArray().Num() != 2) return false;
		double U = 0.0, V2 = 0.0;
		if (!E->AsArray()[0].IsValid() || !E->AsArray()[1].IsValid() || !E->AsArray()[0]->TryGetNumber(U) || !E->AsArray()[1]->TryGetNumber(V2)) return false;
		P = FVector2D(U, V2);
		return true;
	};
	if (V->Type == EJson::Array)
	{
		const TArray<TSharedPtr<FJsonValue>>& A = V->AsArray();
		if (A.Num() == 0) return false;
		FVector2D P;
		if (Point(A[0], P))
		{
			TArray<FVector2D>& S = Strokes.AddDefaulted_GetRef();
			for (const TSharedPtr<FJsonValue>& E : A) { if (!Point(E, P)) return false; S.Add(P); }
			return true;
		}
		for (const TSharedPtr<FJsonValue>& Sv : A)
		{
			if (!Sv.IsValid() || Sv->Type != EJson::Array) return false;
			TArray<FVector2D>& S = Strokes.AddDefaulted_GetRef();
			for (const TSharedPtr<FJsonValue>& E : Sv->AsArray()) { if (!Point(E, P)) return false; S.Add(P); }
		}
		return Strokes.Num() > 0;
	}
	FString Text;
	if (!V->TryGetString(Text)) return false;
	// "u,v;u,v;u,v | u,v;u,v": points separated by ';', strokes by '|'
	TArray<FString> Parts;
	Text.ParseIntoArray(Parts, TEXT("|"), true);
	for (const FString& Part : Parts)
	{
		TArray<FString> Pts;
		Part.ParseIntoArray(Pts, TEXT(";"), true);
		TArray<FVector2D>& S = Strokes.AddDefaulted_GetRef();
		for (const FString& Pt : Pts)
		{
			FString U, Vv;
			if (!Pt.TrimStartAndEnd().Split(TEXT(","), &U, &Vv)) return false;
			S.Add(FVector2D(FCString::Atod(*U), FCString::Atod(*Vv)));
		}
	}
	return Strokes.Num() > 0;
}

// ==========================================================================================
// The command table
// ==========================================================================================

const TArray<FPlanetApi::FCommand>& FPlanetApi::Commands()
{
	static TArray<FCommand> List;
	if (List.Num() > 0) return List;
	auto Add = [&](const TCHAR* Name, const TCHAR* Group, const TCHAR* Positional, const TCHAR* Params, const TCHAR* Help, TFunction<bool(FCtx&)> Fn)
	{
		AddCommand(List, Name, Group, Positional, Params, Help, MoveTemp(Fn));
	};
	auto IsProp = [](APlanetInteractable* X) { return Cast<APlanetProp>(X) != nullptr; };
	auto IsAny = [](APlanetInteractable* X) { return true; };
	auto IsBoard = [](APlanetInteractable* X) { return Cast<APlanetBoard>(X) != nullptr; };

	// ---------------------------------------------------------------- 查询
	const TCHAR* G = TEXT("查询");
	Add(TEXT("commands"), G, TEXT(""), TEXT(""), TEXT("列出所有指令、参数和说明"), [](FCtx& C)
	{
		TArray<TSharedPtr<FJsonValue>> Arr;
		for (const FCommand& Cmd : Commands())
		{
			FJson E = NewJson();
			E->SetStringField(TEXT("name"), Cmd.Name);
			E->SetStringField(TEXT("group"), Cmd.Group);
			E->SetStringField(TEXT("params"), Cmd.Params);
			E->SetStringField(TEXT("help"), Cmd.Help);
			AddObj(Arr, E);
		}
		C.Out->SetArrayField(TEXT("commands"), Arr);
		return true;
	});
	List.Last().bNeedsPlayer = false;

	Add(TEXT("state"), G, TEXT(""), TEXT(""), TEXT("人物当前状态：位置、姿态、手里和背包里的东西、准星对着什么、正在做的动作、时间"), [](FCtx& C)
	{
		FillState(C, *C.Out);
		return true;
	});

	Add(TEXT("objects"), G, TEXT("name"), TEXT("name? kind? category? room? q? near? carryable? usable? switchable? on? sort? offset? limit? detail? brief? fields?"),
		TEXT("列出能交互的东西（可以叠加筛选）。name=名字里包含的字；kind=prop/mover/switch/tv/lamp/faucet/seat/board；category=类别（饮品、文具…，见 categories）；room=房间（kitchen / 卧室 / here…，见 rooms）；q=按叫法模糊找（同 search）；near=只看多少米以内；carryable / usable / switchable=true 只看能拿的 / 能用的 / 能开关的；on=true/false 只看开着 / 关着的；sort=distance（默认）/ name / mass / room；offset+limit 分页（默认 limit 300），返回 total 和 has_more；detail=true 带位置和详细属性；brief=true 只给 id、名字、类别、房间、距离；fields=id,name,on 只要这些字段"), [](FCtx& C)
	{
		const FString Name = C.Str(TEXT("name")), Kind = C.Str(TEXT("kind")).ToLower(), Cat = C.Str(TEXT("category")), Q = C.Str(TEXT("q"));
		const FString Sort = C.Str(TEXT("sort"), TEXT("distance")).ToLower(), Fields = C.Str(TEXT("fields"));
		const double Near = C.Num(TEXT("near"), 0.0);
		const int32 Limit = FMath::Clamp(int32(C.Num(TEXT("limit"), 300)), 1, 2000);
		const int32 Offset = FMath::Max(0, int32(C.Num(TEXT("offset"), 0)));
		const bool bDetail = C.Bool(TEXT("detail"), false), bBrief = C.Bool(TEXT("brief"), false);
		int32 InRoom = INDEX_NONE;
		if (C.Has(TEXT("room")))
		{
			const FString R = C.Str(TEXT("room"));
			InRoom = OneOf(R, { TEXT("here"), TEXT("这里"), TEXT("当前") }) ? C.Planet->RoomAt(C.Me->GetActorLocation()) : APlanetWorld::FindRoom(R);
			if (InRoom == INDEX_NONE) return C.Fail(FString::Printf(TEXT("没有「%s」这个房间（用 rooms 看有哪些）"), *R));
		}
		const FVector Here = C.Me->GetActorLocation();
		struct FFound { double Dist; int32 Score; int32 RoomIdx; APlanetInteractable* Thing; };
		TArray<FFound> Found;
		for (TActorIterator<APlanetInteractable> It(C.World); It; ++It)
		{
			APlanetInteractable* I = *It;
			if (!Kind.IsEmpty() && Kind != KindOf(I)) continue;
			if (!Name.IsEmpty() && !I->DisplayName.Contains(Name)) continue;
			if (!Cat.IsEmpty() && !CategoryOf(I).Contains(Cat)) continue;
			if (C.Has(TEXT("carryable")) && IsCarryable(I) != C.Bool(TEXT("carryable"), true)) continue;
			if (C.Has(TEXT("usable")) && IsUsable(I, C.Me) != C.Bool(TEXT("usable"), true)) continue;
			if (C.Has(TEXT("switchable")) && IsSwitchable(I) != C.Bool(TEXT("switchable"), true)) continue;
			if (C.Has(TEXT("on")))
			{
				const APlanetProp* P = Cast<APlanetProp>(I);
				const APlanetAppliance* A = Cast<APlanetAppliance>(I);
				const APlanetSwitch* Sw = Cast<APlanetSwitch>(I);
				if (!A && !Sw && !(P && P->CanSwitch())) continue;
				const bool bIsOn = A ? A->IsOn() : Sw ? Sw->IsOn() : P->IsActive();
				if (bIsOn != C.Bool(TEXT("on"), true)) continue;
			}
			const int32 Score = Q.IsEmpty() ? 0 : MatchScore(I, Q);
			if (!Q.IsEmpty() && Score <= 0) continue;
			const double Dist = FVector::Dist(ThingLocation(I), Here);
			if (Near > 0.0 && Dist > Near * 100.0) continue;
			const int32 R = RoomOfThing(C, I);
			if (InRoom != INDEX_NONE && R != InRoom) continue;
			Found.Add({ Dist, Score, R, I });
		}
		Found.Sort([&Sort](const FFound& A, const FFound& B)
		{
			if (A.Score != B.Score) return A.Score > B.Score;
			if (Sort == TEXT("name") && A.Thing->DisplayName != B.Thing->DisplayName) return A.Thing->DisplayName < B.Thing->DisplayName;
			if (Sort == TEXT("room") && A.RoomIdx != B.RoomIdx) return A.RoomIdx < B.RoomIdx;
			if (Sort == TEXT("mass"))
			{
				const APlanetProp* PA = Cast<APlanetProp>(A.Thing);
				const APlanetProp* PB = Cast<APlanetProp>(B.Thing);
				const float MA = PA ? PA->GetMass() : 0.f, MB = PB ? PB->GetMass() : 0.f;
				if (MA != MB) return MA > MB;
			}
			return A.Dist < B.Dist;
		});
		TArray<TSharedPtr<FJsonValue>> Arr;
		for (int32 i = Offset; i < Found.Num() && i < Offset + Limit; ++i)
		{
			APlanetInteractable* I = Found[i].Thing;
			FJson E = NewJson();
			if (bBrief)
			{
				E->SetStringField(TEXT("id"), C.Api->IdOf(I));
				E->SetStringField(TEXT("name"), I->DisplayName);
				E->SetStringField(TEXT("kind"), KindOf(I));
				E->SetStringField(TEXT("category"), CategoryOf(I));
				E->SetStringField(TEXT("room"), APlanetWorld::RoomKey(Found[i].RoomIdx));
				E->SetNumberField(TEXT("distance_m"), Rnd(Found[i].Dist / 100.0, 10));
			}
			else E = ThingJson(C, I, bDetail);
			if (!Fields.IsEmpty()) KeepFields(*E, Fields);
			AddObj(Arr, E);
		}
		C.bFieldsUsed = true;
		C.Out->SetNumberField(TEXT("total"), Found.Num());
		C.Out->SetNumberField(TEXT("offset"), Offset);
		C.Out->SetNumberField(TEXT("count"), Arr.Num());
		C.Out->SetBoolField(TEXT("has_more"), Offset + Arr.Num() < Found.Num());
		C.Out->SetArrayField(TEXT("objects"), Arr);
		// the car and the boat are not "things in the villa" but can be used too
		const bool bFiltered = !Name.IsEmpty() || !Cat.IsEmpty() || !Q.IsEmpty() || InRoom != INDEX_NONE || C.Has(TEXT("carryable")) || C.Has(TEXT("usable")) || C.Has(TEXT("switchable")) || C.Has(TEXT("on")) || Offset > 0;
		TArray<TSharedPtr<FJsonValue>> Vehicles;
		for (APlanetVehicle* V : C.Planet->GetVehicles())
		{
			if ((!Kind.IsEmpty() && Kind != TEXT("vehicle")) || bFiltered) continue;
			FJson E = NewJson();
			E->SetStringField(TEXT("id"), V->GetNoun());
			E->SetStringField(TEXT("kind"), TEXT("vehicle"));
			E->SetNumberField(TEXT("distance_m"), Rnd(FVector::Dist(V->GetActorLocation(), Here) / 100.0, 100));
			E->SetBoolField(TEXT("driving"), V->GetDriver() != nullptr);
			E->SetNumberField(TEXT("speed_kmh"), Rnd(V->GetSpeedKmh(), 10));
			E->SetNumberField(TEXT("from_parking_m"), Rnd(V->GetDistanceFromStart() / 100.0, 10));
			if (bDetail) E->SetObjectField(TEXT("position"), PosJson(C.Planet, V->GetActorLocation()));
			AddObj(Vehicles, E);
		}
		C.Out->SetArrayField(TEXT("vehicles"), Vehicles);
		return true;
	});

	Add(TEXT("object"), G, TEXT("target"), TEXT("target"), TEXT("一件东西的详细信息（位置、重量、尺寸、状态、能做什么）。target 可以是 id、名字、focus（准星对着的）、held（手里的）、nearest"), [IsAny](FCtx& C)
	{
		APlanetInteractable* I = ResolveThing(C, C.Str(TEXT("target")), IsAny, TEXT("东西"));
		if (!I) return false;
		C.Out->SetObjectField(TEXT("object"), ThingJson(C, I, true));
		return true;
	});

	// search, rooms, catalog, categories, visit, wait, history (PlanetApiQuery.cpp)
	AddQueryCommands(List);

	Add(TEXT("memory_set"), G, TEXT("target key value"), TEXT("target key value"), TEXT("保存或覆盖一条物件记忆，value 支持 JSON，重启后保留"), [IsAny](FCtx& C)
	{
		auto* I = ResolveThing(C, C.Str(TEXT("target")), IsAny, TEXT("物件"));
		return I && Memory(C, I, EMemoryOp::Set);
	});
	Add(TEXT("memory_get"), G, TEXT("target key"), TEXT("target key"), TEXT("读取物件记忆，返回 found 和命中时的 value"), [IsAny](FCtx& C)
	{
		auto* I = ResolveThing(C, C.Str(TEXT("target")), IsAny, TEXT("物件"));
		return I && Memory(C, I, EMemoryOp::Get);
	});
	Add(TEXT("memory_list"), G, TEXT("target"), TEXT("target"), TEXT("返回此物件的全部记忆 memory"), [IsAny](FCtx& C)
	{
		auto* I = ResolveThing(C, C.Str(TEXT("target")), IsAny, TEXT("物件"));
		return I && Memory(C, I, EMemoryOp::List);
	});
	Add(TEXT("memory_delete"), G, TEXT("target key"), TEXT("target key"), TEXT("删除一条记忆，返回 deleted"), [IsAny](FCtx& C)
	{
		auto* I = ResolveThing(C, C.Str(TEXT("target")), IsAny, TEXT("物件"));
		return I && Memory(C, I, EMemoryOp::Delete);
	});
	Add(TEXT("invoke"), G, TEXT("target method"), TEXT("target method"), TEXT("调用物件 methods 中的动作，额外参数沿用原指令，如 method=tv_channel channel=2"), [IsAny](FCtx& C)
	{
		auto* I = ResolveThing(C, C.Str(TEXT("target")), IsAny, TEXT("物件"));
		if (!I) return false;
		const FString Method = C.Str(TEXT("method")).ToLower();
		if (!Methods(I, C.Me).Contains(Method)) return C.Fail(TEXT("此物件不支持该方法，请查看 object 的 methods"));
		const FCommand* Action = Find(Method);
		if (!Action) return C.Fail(TEXT("方法未注册"));
		C.Args = MakeShared<FJsonObject>(*C.Args);
		C.Args->SetStringField(TEXT("target"), C.Api->IdOf(I));
		C.Out->SetStringField(TEXT("method"), Method);
		return Action->Fn(C);
	});

	Add(TEXT("skills"), G, TEXT(""), TEXT(""), TEXT("技能栏两页（动作 / 生活）上的每一项：现在能不能用，不能用的原因"), [](FCtx& C)
	{
		TArray<TSharedPtr<FJsonValue>> Acts, Daily;
		for (int32 i = 0; i < PlanetActions::Num; ++i)
		{
			FJson E = NewJson();
			FString Why;
			E->SetStringField(TEXT("key"), ActionKeys[i]);
			E->SetStringField(TEXT("name"), PlanetActions::Get(i).Name);
			E->SetStringField(TEXT("description"), PlanetActions::Get(i).Desc);
			E->SetBoolField(TEXT("available"), C.Me->CanUseAction(i, &Why));
			if (!Why.IsEmpty()) E->SetStringField(TEXT("why_not"), Why);
			AddObj(Acts, E);
		}
		for (int32 i = 0; i < PlanetDaily::Num; ++i)
		{
			const PlanetDaily::FDailyInfo& Info = PlanetDaily::Get(i);
			FJson E = NewJson();
			FString Why;
			E->SetStringField(TEXT("key"), ActivityKeys[int32(Info.Activity)]);
			E->SetStringField(TEXT("name"), Info.Name);
			E->SetStringField(TEXT("description"), Info.Desc);
			E->SetBoolField(TEXT("active"), C.Me->Activity == Info.Activity);
			E->SetBoolField(TEXT("available"), C.Me->CanStartDaily(i, &Why));
			if (!Why.IsEmpty()) E->SetStringField(TEXT("why_not"), Why);
			AddObj(Daily, E);
		}
		C.Out->SetArrayField(TEXT("actions"), Acts);
		C.Out->SetArrayField(TEXT("daily"), Daily);
		return true;
	});

	// ---------------------------------------------------------------- 移动
	G = TEXT("移动");
	Add(TEXT("move"), G, TEXT("forward right duration"), TEXT("forward? right? up? duration? sprint?"),
		TEXT("像按住 WASD 一样移动一段时间（相对镜头方向）。forward/right 取 -1..1；up 是飞行时的升降；duration 秒（默认 1，最长 600）；sprint=true 冲刺。开车时请用 drive"), [](FCtx& C)
	{
		if (C.Me->DrivenCar) return C.Fail(TEXT("正在开车：用 drive 指令控制油门和方向"));
		if (C.Me->Board.IsValid()) C.Me->StopWriting();
		if (C.Me->Seat.IsValid()) C.Me->StandUp();
		StopWalk(C.Me, TEXT("cancelled"));
		FPlanetApiDrive& D = Drive(C.Me);
		const float Dur = FMath::Clamp(float(C.Num(TEXT("duration"), 1.0)), 0.f, 600.f);
		D.MoveIn = FVector2D(FMath::Clamp(C.Num(TEXT("right"), 0.0), -1.0, 1.0), FMath::Clamp(C.Num(TEXT("forward"), 0.0), -1.0, 1.0));
		D.MoveTime = D.MoveIn.IsNearlyZero() ? 0.f : Dur;
		D.Vert = FMath::Clamp(float(C.Num(TEXT("up"), 0.0)), -1.f, 1.f);
		D.VertTime = FMath::IsNearlyZero(D.Vert) ? 0.f : Dur;
		const bool bSprint = C.Bool(TEXT("sprint"), false);
		if (bSprint && D.MoveTime > 0.f) { C.Me->SprintOn(); D.bMoveSprint = true; }
		else if (D.bMoveSprint) { C.Me->SprintOff(); D.bMoveSprint = false; }
		C.Out->SetNumberField(TEXT("duration"), Dur);
		return true;
	});

	Add(TEXT("stop"), G, TEXT(""), TEXT(""), TEXT("停下 API 发起的移动（move、walk_to、drive）"), [](FCtx& C)
	{
		FPlanetApiDrive& D = Drive(C.Me);
		StopWalk(C.Me, TEXT("cancelled"));
		if (D.bMoveSprint) { C.Me->SprintOff(); D.bMoveSprint = false; }
		D.MoveTime = D.VertTime = 0.f;
		C.Me->VerticalInput = 0.f;
		if (D.DriveTime > 0.f) D.DriveTime = 0.001f;   // the next tick lets go of the pedals
		return true;
	});

	Add(TEXT("walk_to"), G, TEXT("target"), TEXT("target? lat? lon? position? run? radius? timeout?"),
		TEXT("朝一个目标直线走过去（不会绕墙）。target=物件 id/名字、car、boat、home、dock、传送塔；或给 lat/lon，或 position=[x,y,z]。run=true 跑；radius 到多近算到（米，默认 1.2）；timeout 秒（默认 30）。进度看 state.walk.status：walking / arrived / blocked / timeout"), [IsAny](FCtx& C)
	{
		APlanetCharacter* Me = C.Me;
		if (Me->DrivenCar) return C.Fail(TEXT("先下车（exit）"));
		if (Me->bMapOpen) return C.Fail(TEXT("星图开着（map open=false）"));
		FVector Target;
		FString Label = C.Str(TEXT("target"));
		float Radius = 120.f;
		if (C.Has(TEXT("lat")) || C.Has(TEXT("lon")))
		{
			Target = GroundAt(C, DirFromLatLon(C.Planet, C.Num(TEXT("lat"), 0.0), C.Num(TEXT("lon"), 0.0)));
			Label = FString::Printf(TEXT("lat %.2f lon %.2f"), C.Num(TEXT("lat"), 0.0), C.Num(TEXT("lon"), 0.0));
			Radius = 60.f;
		}
		else if (C.Vec(TEXT("position"), Target)) { Label = TEXT("position"); Radius = 60.f; }
		else if (OneOf(Label, { TEXT("home"), TEXT("家"), TEXT("别墅") })) Target = C.Planet->GetHomeDoorstep();
		else if (OneOf(Label, { TEXT("dock"), TEXT("码头") }))
		{
			FVector Facing;
			if (!C.Planet->GetDockSpot(Target, Facing)) return C.Fail(TEXT("这颗星球没有码头"));
		}
		else if (APlanetVehicle* V = Label.IsEmpty() ? nullptr : ResolveVehicle(C, Label)) { Target = V->GetActorLocation(); Radius = V->GetEnterRadius() - 60.f; }
		else if (const int32 W = ResolveWaypoint(C, Label); W != INDEX_NONE) { Target = Me->Waypoints[W]->GetActorLocation(); Radius = 400.f; }
		else
		{
			APlanetInteractable* I = ResolveThing(C, Label, IsAny, TEXT("目标"));
			if (!I) return false;
			Target = ThingLocation(I);
			Label = FString::Printf(TEXT("%s (%s)"), *C.Api->IdOf(I), *I->DisplayName);
		}
		if (C.Has(TEXT("radius"))) Radius = FMath::Clamp(float(C.Num(TEXT("radius"), 1.2)) * 100.f, 20.f, 5000.f);
		if (Me->Board.IsValid()) Me->StopWriting();
		if (Me->Seat.IsValid()) Me->StandUp();
		StopWalk(Me, TEXT("cancelled"));
		FPlanetApiDrive& D = Drive(Me);
		D.MoveTime = 0.f;
		D.bWalking = true;
		D.WalkTarget = Target;
		D.WalkRadius = Radius;
		D.WalkTimeLeft = FMath::Clamp(float(C.Num(TEXT("timeout"), 30.0)), 1.f, 3600.f);
		D.WalkStatus = TEXT("walking");
		D.WalkLabel = Label;
		D.StuckFrom = Me->GetActorLocation();
		D.StuckTimer = 0.f;
		D.bWalkRun = C.Bool(TEXT("run"), false);
		if (D.bWalkRun) Me->SprintOn();
		C.Out->SetStringField(TEXT("target"), Label);
		C.Out->SetNumberField(TEXT("distance_m"), Rnd(FVector::Dist(Target, Me->GetActorLocation()) / 100.0, 100));
		return true;
	});

	Add(TEXT("teleport"), G, TEXT("target"), TEXT("target? lat? lon? alt? position? at? reverse? fade? force?"),
		TEXT("瞬间移动。target=home / dock / car / boat / plane / rocket（所在星球的火箭站）/ 星球名（赤砂星、冰霜星、翠菇星、熔岩星、珊瑚星、樱花星、糖果星、银月星，或 red / ice / mushroom / lava / coral / blossom / candy / moon；satellite = 赤砂星）：直接到那颗星球的火箭站 / 传送塔的 id 或名字 / 任何物件的 id 或名字（会站到它旁边并面向它）；waterway、waterway2…（第几条水道，从长到短）连船一起带过去、人坐在船上，at=0–1，reverse=true 船头朝另一头；或 lat/lon（alt 给了就悬停在那个海拔，米）；或 position=[x,y,z]（脚的位置，厘米）。传送塔加 fade=true 走游戏里的黑屏过渡；没点亮的塔要 force=true"), [IsAny](FCtx& C)
	{
		APlanetCharacter* Me = C.Me;
		const float HalfH = Me->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
		const FVector Ctr = C.Planet->GetPlanetCenter();
		const FString T = C.Str(TEXT("target"));
		FVector Feet;
		if (C.Has(TEXT("lat")) || C.Has(TEXT("lon")))
		{
			const FVector Dir = DirFromLatLon(C.Planet, C.Num(TEXT("lat"), 0.0), C.Num(TEXT("lon"), 0.0));
			const FVector Ground = GroundAt(C, Dir);
			if (C.Has(TEXT("alt")))
			{
				const FVector High = Ctr + Dir * FMath::Max<double>(C.Planet->GetRadius() + C.Num(TEXT("alt"), 0.0) * 100.0, (Ground - Ctr).Size() + HalfH + 4.0);
				TeleportTo(C, High, FVector::ZeroVector, nullptr);
				Me->SetFlying(true);
			}
			else TeleportTo(C, Ground + Dir * (HalfH + 4.f), FVector::ZeroVector, nullptr);
		}
		else if (C.Vec(TEXT("position"), Feet))
		{
			TeleportTo(C, Feet + (Feet - Ctr).GetSafeNormal() * (HalfH + 4.f), FVector::ZeroVector, nullptr);
		}
		else if (OneOf(T, { TEXT("home"), TEXT("家"), TEXT("别墅") }))
		{
			StopWalk(Me, TEXT("cancelled"));
			if (Me->bMapOpen) Me->ToggleMap();
			Me->GoHome();
		}
		else if (OneOf(T, { TEXT("dock"), TEXT("码头") }))
		{
			StopWalk(Me, TEXT("cancelled"));
			if (Me->bMapOpen) Me->ToggleMap();
			Me->GoToBoat();
		}
		else if (OneOf(T, { TEXT("sky"), TEXT("skydeck"), TEXT("空中平台"), TEXT("平台") }))
		{
			if (!C.Planet->GetSkyDeck()) return C.Fail(TEXT("这颗星球上没有空中平台"));
			StopWalk(Me, TEXT("cancelled"));
			if (Me->bMapOpen) Me->ToggleMap();
			Me->GoToSkyDeck();
		}
		else if (OneOf(T, { TEXT("rocket"), TEXT("rocketstation"), TEXT("火箭站"), TEXT("火箭") }))
		{
			// The station on the planet you are on (L in the game)
			if (Me->IsOnRocket()) return C.Fail(TEXT("正在坐火箭，落地再说"));
			if (!C.Planet->GetRocketStation()) return C.Fail(TEXT("没有火箭站"));
			StopWalk(Me, TEXT("cancelled"));
			if (Me->bMapOpen) Me->ToggleMap();
			Me->GoToRocketStation();
		}
		else if (APlanetWorld* Sat = OneOf(T, { TEXT("satellite"), TEXT("mars"), TEXT("planet2"), TEXT("第二颗星球") }) ? APlanetWorld::FindPlanetByName(C.Planet, TEXT("red"))
			: T.IsNumeric() ? nullptr : APlanetWorld::FindPlanetByName(C.Planet, T); Sat && Sat->IsSatellite())
		{
			// Straight to that planet's rocket station, no ride
			const APlanetRocketStation* St = Sat->GetRocketStation();
			if (!St) return C.Fail(FString::Printf(TEXT("%s上没有火箭站"), *Sat->GetPlanetName()));
			if (Me->IsOnRocket()) return C.Fail(TEXT("正在坐火箭，落地再说"));
			StopWalk(Me, TEXT("cancelled"));
			if (Me->bMapOpen) Me->ToggleMap();
			Me->LeaveInteractions();
			if (Me->DrivenCar) Me->ExitCar();
			Me->SetFlying(false);
			FVector Facing;
			const FVector Spot = St->GetVisitorFeet(Facing);
			Me->LeaveRocket(Spot, Facing);
			Me->CameraBoom->bEnableCameraLag = false;
			Me->bFPEyeValid = false;
		}
		else if (OneOf(T, { TEXT("skylift"), TEXT("升降台"), TEXT("光柱") }))
		{
			// Beside the glowing circle on the ground, a few steps away, facing it
			const APlanetSkyDeck* Deck = C.Planet->GetSkyDeck();
			if (!Deck) return C.Fail(TEXT("这颗星球上没有空中平台"));
			StopWalk(Me, TEXT("cancelled"));
			if (Me->bMapOpen) Me->ToggleMap();
			const FVector Pad = Deck->GetPadGround();
			const FVector Up = (Pad - Ctr).GetSafeNormal();
			const FVector Away = FVector::VectorPlaneProject(Deck->GetActorForwardVector(), Up).GetSafeNormal();
			const FVector Spot = C.Planet->GetSurfacePoint((Pad + Away * 320.f - Ctr).GetSafeNormal());
			TeleportTo(C, Spot + Up * (HalfH + 4.f), Pad - Spot, nullptr);
		}
		else if (T.StartsWith(TEXT("waterway"), ESearchCase::IgnoreCase) || T.StartsWith(TEXT("水道")))
		{
			// "waterway2" = the second longest channel; at = how far along it (0..1). The boat comes along, you at the helm.
			const FString Digits = T.Mid(T.StartsWith(TEXT("水道")) ? 2 : 8).TrimStartAndEnd();
			const int32 Idx = Digits.IsEmpty() ? 0 : FCString::Atoi(*Digits) - 1;
			const TArray<APlanetWorld::FWaterway>& Ways = C.Planet->GetWaterways();
			if (!Ways.IsValidIndex(Idx)) return C.Fail(FString::Printf(TEXT("没有第 %d 条水道（一共 %d 条，用 waterways 看列表）"), Idx + 1, Ways.Num()));
			APlanetVehicle* Boat = C.Planet->GetBoat();
			if (!Boat) return C.Fail(TEXT("没有船"));
			const TArray<FVector>& Ds = Ways[Idx].Dirs;
			const int32 K = FMath::Clamp(FMath::RoundToInt(float(C.Num(TEXT("at"), 0.5)) * (Ds.Num() - 1)), 0, Ds.Num() - 2);
			const FVector Up = Ds[K];
			FVector Fwd = FVector::VectorPlaneProject(Ds[K + 1] - Ds[K], Up).GetSafeNormal();
			if (C.Bool(TEXT("reverse"), false)) Fwd = -Fwd;
			StopWalk(Me, TEXT("cancelled"));
			if (Me->bMapOpen) Me->ToggleMap();
			if (Me->DrivenCar) Me->ExitCar();
			const FVector Spot = Ctr + Up * (C.Planet->GetRadius() + 16.f);
			TeleportTo(C, Spot + Up * 200.f, Fwd, nullptr);
			Boat->PlaceAt(FTransform(FRotationMatrix::MakeFromXZ(Fwd, Up).ToQuat(), Spot));
			Me->EnterCar(Boat);
			C.Out->SetStringField(TEXT("on"), FString::Printf(TEXT("waterway %d"), Idx + 1));
		}
		else if (APlanetVehicle* V = T.IsEmpty() ? nullptr : ResolveVehicle(C, T))
		{
			FVector Spot;
			if (V == C.Planet->GetBoat())
			{
				// the boat floats: stand on the dock beside it (or swim next to it if it has been taken out)
				FVector DockPos, Facing;
				if (C.Planet->GetDockSpot(DockPos, Facing) && FVector::Dist(DockPos, V->GetActorLocation()) < 900.f) { Me->GoToBoat(); }
				else TeleportTo(C, V->GetActorLocation() + V->GetActorRightVector() * 260.f + V->GetActorUpVector() * 60.f, V->GetActorLocation() - Me->GetActorLocation(), nullptr);
			}
			else if (V->IsWaterCraft())
			{
				// the submarine: on the dock or the shore next to it if there is one, else in the water beside it
				const FVector At = V->GetActorLocation();
				const bool bDry = FindStandSpot(C, At, -V->GetActorRightVector(), V->GetStandOff(), V, Spot)
					&& (Spot - Ctr).Size() > C.Planet->GetRadius() + 60.f;
				if (!bDry) Spot = Ctr + (At + V->GetActorRightVector() * 280.f - Ctr).GetSafeNormal() * (C.Planet->GetRadius() + 60.f);
				TeleportTo(C, Spot, At - Spot, &At);
			}
			else
			{
				if (!FindStandSpot(C, V->GetActorLocation(), -V->GetActorRightVector(), V->GetStandOff(), V, Spot))
					return C.Fail(FString::Printf(TEXT("%s旁边找不到能站的地方%s"), V->GetDisplayName(), V->IsAirborne() ? TEXT("（在天上）") : TEXT("")));
				const FVector At = V->GetActorLocation();
				TeleportTo(C, Spot, At - Spot, &At);
			}
		}
		else if (const int32 W = ResolveWaypoint(C, T); W != INDEX_NONE)
		{
			APlanetWaypoint* Tower = Me->Waypoints[W];
			if (!Tower->IsActive() && !C.Bool(TEXT("force"), false)) return C.Fail(FString::Printf(TEXT("「%s」还没点亮（先 waypoint_unlock，或者加 force=true）"), *Tower->GetPlaceName()));
			StopWalk(Me, TEXT("cancelled"));
			if (C.Bool(TEXT("fade"), false) && Tower->IsActive()) Me->StartTeleport(W);
			else Me->ArriveAt(Tower);
			C.Out->SetStringField(TEXT("waypoint"), Tower->GetPlaceName());
		}
		else
		{
			APlanetInteractable* I = ResolveThing(C, T, IsAny, TEXT("目的地"));
			if (!I) return false;
			if (I->Planet) C.Planet = I->Planet;   // a thing on another planet: stand on that planet's ground
			const FVector At = ThingLocation(I);
			FVector Spot, Prefer = I->GetActorForwardVector();
			FTransform Hip;
			EPlanetSeatPose Pose;
			FVector Exit;
			if (I->GetSeat(Hip, Pose, Exit)) Prefer = Exit - At;
			const FBox Box = I->GetComponentsBoundingBox(true);
			float Standoff = FMath::Clamp(float(Box.IsValid ? Box.GetExtent().Size2D() : 0.f) * 0.6f + 75.f, 80.f, 220.f);
			// A board: stand in front of its face, within reach (a big board's bounds would put you out of reach)
			const APlanetBoard* AsBoard = Cast<APlanetBoard>(I);
			if (AsBoard && !AsBoard->DeskSeat.IsValid()) Standoff = 120.f;
			if (!FindStandSpot(C, At, Prefer, Standoff, I, Spot)) return C.Fail(FString::Printf(TEXT("%s旁边找不到能站的地方"), *I->DisplayName));
			TeleportTo(C, Spot, At - Spot, &At);
			C.Out->SetObjectField(TEXT("object"), ThingJson(C, I, false));
		}
		C.Out->SetObjectField(TEXT("position"), PosJson(C.Planet, Me->GetActorLocation()));
		return true;
	});

	Add(TEXT("turn"), G, TEXT("yaw pitch"), TEXT("yaw? pitch?"), TEXT("转动视线：yaw 向右为正、pitch 向上为正（度，相对当前方向）。人物也会跟着转身"), [](FCtx& C)
	{
		const FVector Grav = C.Move->GetGravityDirection();
		FRotator Rel = APlanetPlayerController::GetGravityRelativeRotation(C.PC->GetControlRotation(), Grav);
		Rel.Yaw += C.Num(TEXT("yaw"), 0.0);
		Rel.Pitch = FMath::Clamp(FRotator::NormalizeAxis(Rel.Pitch) + C.Num(TEXT("pitch"), 0.0), -85.0, 85.0);
		Rel.Roll = 0.f;
		C.PC->SetControlRotation(APlanetPlayerController::GetGravityWorldRotation(Rel, Grav));
		if (!C.Me->DrivenCar && !C.Me->Seat.IsValid())
		{
			const FRotator Body = APlanetPlayerController::GetGravityWorldRotation(FRotator(0.f, Rel.Yaw, 0.f), Grav);
			C.Me->SetActorRotation(Body);
		}
		C.Out->SetNumberField(TEXT("yaw"), Rnd(FRotator::NormalizeAxis(Rel.Yaw), 10));
		C.Out->SetNumberField(TEXT("pitch"), Rnd(Rel.Pitch, 10));
		return true;
	});

	Add(TEXT("look_at"), G, TEXT("target"), TEXT("target? lat? lon? position?"), TEXT("把视线（和准星）对准一个目标：物件、car、boat、传送塔，或 lat/lon、position"), [IsAny](FCtx& C)
	{
		FVector P;
		const FString T = C.Str(TEXT("target"));
		if (C.Has(TEXT("lat")) || C.Has(TEXT("lon"))) P = GroundAt(C, DirFromLatLon(C.Planet, C.Num(TEXT("lat"), 0.0), C.Num(TEXT("lon"), 0.0)));
		else if (C.Vec(TEXT("position"), P)) {}
		else if (APlanetVehicle* V = T.IsEmpty() ? nullptr : ResolveVehicle(C, T)) P = V->GetActorLocation();
		else if (const int32 W = ResolveWaypoint(C, T); W != INDEX_NONE) P = C.Me->Waypoints[W]->GetBeacon();
		else
		{
			APlanetInteractable* I = ResolveThing(C, T, IsAny, TEXT("目标"));
			if (!I) return false;
			P = ThingLocation(I);
		}
		LookAtPoint(C, P);
		return true;
	});

	Add(TEXT("jump"), G, TEXT("hold"), TEXT("hold?"), TEXT("跳一下；hold=秒 = 按住空格这么久：喷气背包一直往上飞，松开后展翼滑翔下来（水里先跃出水面；坐着时 = 站起来）"), [](FCtx& C)
	{
		if (!DoAction(C, PlanetActions::JumpUp)) return false;
		if (C.Has(TEXT("hold"))) C.Me->JumpTapTimer = FMath::Clamp(float(C.Num(TEXT("hold"), 0.3)), 0.05f, 30.f);
		return true;
	});
	Add(TEXT("dash"), G, TEXT(""), TEXT(""), TEXT("朝移动方向（站着就朝视线方向）冲刺约 5 米"), [](FCtx& C) { return DoAction(C, PlanetActions::Dash); });

	Add(TEXT("sprint"), G, TEXT("on"), TEXT("on?"), TEXT("开 / 关奔跑（不给 on 就切换）"), [](FCtx& C)
	{
		const bool bOn = C.Bool(TEXT("on"), !C.Me->bSprinting);
		if (bOn) C.Me->SprintOn(); else C.Me->SprintOff();
		C.Out->SetBoolField(TEXT("sprinting"), C.Me->bSprinting);
		return true;
	});

	Add(TEXT("fly"), G, TEXT("on"), TEXT("on?"), TEXT("开 / 关喷气背包飞行（不给 on 就切换）。飞行中用 move 的 up 升降"), [](FCtx& C)
	{
		APlanetCharacter* Me = C.Me;
		if (Me->DrivenCar) return C.Fail(TEXT("开车的时候飞不了（先 exit）"));
		const bool bOn = C.Bool(TEXT("on"), !Me->IsFlyingMode());
		if (bOn)
		{
			if (Me->Board.IsValid()) Me->StopWriting();
			if (Me->Seat.IsValid()) Me->StandUp();
		}
		Me->bJetpackHold = false;
		if (bOn != Me->IsFlyingMode()) Me->SetFlying(bOn);
		C.Out->SetBoolField(TEXT("flying"), Me->IsFlyingMode());
		return true;
	});

	Add(TEXT("first_person"), G, TEXT("on"), TEXT("on?"), TEXT("切换第一人称 / 第三人称（不给 on 就切换）"), [](FCtx& C)
	{
		if (C.Me->Board.IsValid() || C.Me->IsPanelOpen()) return C.Fail(TEXT("写字或面板打开的时候不能切换视角"));
		C.Me->SetFirstPerson(C.Bool(TEXT("on"), !C.Me->bFirstPerson));
		C.Out->SetBoolField(TEXT("first_person"), C.Me->bFirstPerson);
		return true;
	});

	Add(TEXT("zoom"), G, TEXT("distance"), TEXT("distance"), TEXT("第三人称镜头离人物多远（米，2.5 – 80）"), [](FCtx& C)
	{
		if (!C.Has(TEXT("distance"))) return C.Fail(TEXT("需要参数 distance（米）"));
		if (C.Me->bFirstPerson) C.Me->SetFirstPerson(false);
		C.Me->TargetArmLength = FMath::Clamp(float(C.Num(TEXT("distance"), 6.5)) * 100.f, 250.f, 8000.f);
		C.Out->SetNumberField(TEXT("camera_distance_m"), C.Me->TargetArmLength / 100.0);
		return true;
	});

	// ---------------------------------------------------------------- 物件
	G = TEXT("物件");
	Add(TEXT("pickup"), G, TEXT("target"), TEXT("target?"), TEXT("拿起一件东西。不给 target = 准星对着的或身边最近的；给了就拿那一件（多远都会到手上；在背包里就取出来）。手里已有东西会先收进背包"), [](FCtx& C)
	{
		if (!DoPickup(C, C.Str(TEXT("target")))) return false;
		C.Out->SetObjectField(TEXT("held"), ThingJson(C, C.Me->Held.Get(), false));
		return true;
	});

	Add(TEXT("put_down"), G, TEXT(""), TEXT(""), TEXT("把手里的东西轻轻放在面前的地上 / 桌上"), [](FCtx& C) { return DoAction(C, PlanetActions::PutDown); });

	Add(TEXT("place"), G, TEXT("target on"), TEXT("target? on? lat? lon? position?"),
		TEXT("把一件东西摆到指定位置。target 不给 = 手里的；on=另一件可交互物件的 id/名字（放到它上面，比如 on=木箱、on=沙发；桌子、柜子这些固定家具不是物件，用 position 或 lat/lon）；或 lat/lon、position=[x,y,z]"), [IsProp, IsAny](FCtx& C)
	{
		APlanetCharacter* Me = C.Me;
		APlanetProp* P = C.Has(TEXT("target")) ? Cast<APlanetProp>(ResolveThing(C, C.Str(TEXT("target")), IsProp, TEXT("物件"))) : Me->Held.Get();
		if (!P) return C.Error.IsEmpty() ? C.Fail(TEXT("手里没有东西（或者用 target 指定一件）")) : false;
		if (P->IsStashed()) return C.Fail(TEXT("它在背包里，先 take_out"));
		if (P->IsEaten() || P->IsBroken() || !P->GetBody()) return C.Fail(TEXT("这件东西现在不在了（吃掉或碎了）"));
		FVector Point;
		AActor* Under = nullptr;
		if (C.Has(TEXT("on")))
		{
			APlanetInteractable* O = ResolveThing(C, C.Str(TEXT("on")), [P](APlanetInteractable* X) { return X != P; }, TEXT("放东西的地方"));
			if (!O) return false;
			Under = O;
			const FVector At = ThingLocation(O);
			const FVector Up = C.Planet->GetPropUp(At);
			const FBox Box = O->GetComponentsBoundingBox(true);
			const float Top = Box.IsValid ? FMath::Abs(FVector::DotProduct(Box.GetExtent(), Up.GetAbs())) : 30.f;
			FHitResult Hit;
			FCollisionQueryParams Q(SCENE_QUERY_STAT(PlanetApiPlace), false, Me);
			Q.AddIgnoredActor(P);
			Point = C.World->LineTraceSingleByChannel(Hit, At + Up * (Top + 40.f), At - Up * (Top + 40.f), ECC_Visibility, Q) ? Hit.ImpactPoint : At + Up * Top;
		}
		else if (C.Has(TEXT("lat")) || C.Has(TEXT("lon"))) Point = GroundAt(C, DirFromLatLon(C.Planet, C.Num(TEXT("lat"), 0.0), C.Num(TEXT("lon"), 0.0)));
		else if (!C.Vec(TEXT("position"), Point))
		{
			if (Me->Held.Get() != P) return C.Fail(TEXT("要放到哪里？给 on、lat/lon 或 position"));
			return DoAction(C, PlanetActions::PutDown);
		}
		if (Me->Held.Get() == P) Me->Release(false);
		UPrimitiveComponent* B = P->GetBody();
		const FVector Up = C.Planet->GetPropUp(Point);
		const FBox Box = B->Bounds.GetBox();
		const float Below = FVector::DotProduct(B->GetComponentLocation() - Box.GetCenter(), Up) + FMath::Abs(FVector::DotProduct(Box.GetExtent(), Up.GetAbs()));
		FVector Fwd = FVector::VectorPlaneProject(B->GetForwardVector(), Up);
		if (!Fwd.Normalize()) Fwd = FVector::CrossProduct(Up, FVector(0.3f, 0.5f, 0.8f)).GetSafeNormal();
		B->SetWorldLocationAndRotation(Point + Up * (Below + 1.f), FRotationMatrix::MakeFromXZ(Fwd, Up).ToQuat(), false, nullptr, ETeleportType::TeleportPhysics);
		B->SetPhysicsLinearVelocity(FVector::ZeroVector);
		B->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
		B->WakeAllRigidBodies();
		C.Out->SetObjectField(TEXT("object"), ThingJson(C, P, true));
		return true;
	});

	Add(TEXT("throw"), G, TEXT("at"), TEXT("at?"), TEXT("把手里的东西扔出去（空手时从背包拿一件扔）。at=先把视线对准这个目标再扔"), [IsAny](FCtx& C)
	{
		FString Why;
		if (!C.Me->CanUseAction(PlanetActions::Throw, &Why)) return C.Fail(Why.IsEmpty() ? FString(TEXT("现在扔不了")) : Why);
		if (C.Has(TEXT("at")))
		{
			const FString T = C.Str(TEXT("at"));
			FVector P;
			if (APlanetVehicle* V = ResolveVehicle(C, T); V && !T.IsEmpty()) P = V->GetActorLocation();
			else
			{
				APlanetInteractable* I = ResolveThing(C, T, IsAny, TEXT("目标"));
				if (!I) return false;
				P = ThingLocation(I);
			}
			LookAtPoint(C, P);
		}
		C.Me->UseAction(PlanetActions::Throw);
		return true;
	});

	Add(TEXT("stash"), G, TEXT("target"), TEXT("target?"), TEXT("把东西收进背包。不给 target = 手里的；给了就先拿起那一件再收"), [](FCtx& C)
	{
		if (C.Has(TEXT("target")) && !DoPickup(C, C.Str(TEXT("target")))) return false;
		if (!DoAction(C, PlanetActions::Stash)) return false;
		C.Out->SetObjectField(TEXT("backpack"), BackpackJson(C));
		return true;
	});

	Add(TEXT("take_out"), G, TEXT("item"), TEXT("item?"), TEXT("从背包里拿一件到手上。item=背包里的序号（1 起）、id 或名字；不给 = 最后放进去的那件"), [](FCtx& C)
	{
		APlanetCharacter* Me = C.Me;
		Me->Backpack.RemoveAll([](const TWeakObjectPtr<APlanetProp>& P) { return !P.IsValid(); });
		const FString Item = C.Str(TEXT("item"));
		if (!Item.IsEmpty() && Me->Backpack.Num() > 0)
		{
			int32 Idx = INDEX_NONE;
			if (Item.IsNumeric()) Idx = FCString::Atoi(*Item) - 1;
			else
			{
				Idx = Me->Backpack.IndexOfByPredicate([&](const TWeakObjectPtr<APlanetProp>& P) { return C.Api->IdOf(P.Get()).Equals(Item, ESearchCase::IgnoreCase); });
				if (Idx == INDEX_NONE) Idx = Me->Backpack.IndexOfByPredicate([&](const TWeakObjectPtr<APlanetProp>& P) { return P->DisplayName.Contains(Item); });
			}
			if (!Me->Backpack.IsValidIndex(Idx)) return C.Fail(FString::Printf(TEXT("背包里没有「%s」"), *Item));
			const TWeakObjectPtr<APlanetProp> P = Me->Backpack[Idx];
			Me->Backpack.RemoveAt(Idx);
			Me->Backpack.Add(P);
		}
		if (!DoAction(C, PlanetActions::TakeOut)) return false;
		if (APlanetProp* H = Me->Held.Get()) C.Out->SetObjectField(TEXT("held"), ThingJson(C, H, false));
		C.Out->SetObjectField(TEXT("backpack"), BackpackJson(C));
		return true;
	});

	Add(TEXT("backpack"), G, TEXT(""), TEXT(""), TEXT("背包里有什么、重量和容积"), [](FCtx& C)
	{
		C.Out->SetObjectField(TEXT("backpack"), BackpackJson(C));
		return true;
	});

	Add(TEXT("use"), G, TEXT("target"), TEXT("target?"),
		TEXT("使用一件东西，等于按 E。不给 target = 手里的 / 准星对着的 / 身边的车、船、飞机（和游戏里一样）。给了 target 就直接用那一件，不用走过去：坐椅子、吃、喝、读书、按遥控器、开关门、按开关、开电器、在板子上写字、上车（car / boat / plane）"), [IsAny](FCtx& C)
	{
		APlanetCharacter* Me = C.Me;
		const FString T = C.Str(TEXT("target"));
		if (T.IsEmpty())
		{
			Me->Interact();
			return true;
		}
		if (APlanetVehicle* V = ResolveVehicle(C, T))
		{
			if (Me->DrivenCar == V) return true;
			if (Me->DrivenCar) Me->ExitCar();
			Me->EnterCar(V);
			return true;
		}
		APlanetInteractable* I = ResolveThing(C, T, IsAny, TEXT("东西"));
		if (!I) return false;
		if (Me->DrivenCar) return C.Fail(TEXT("开车的时候用不了别的东西（先 exit）"));
		const FString Prompt = I->GetUsePrompt(Me);
		if (APlanetProp* P = Cast<APlanetProp>(I))
		{
			if (P->IsStashed()) return C.Fail(TEXT("它在背包里，先 take_out"));
			if (P->GetSpec().UseKind == EPlanetPropUse::None) return C.Fail(FString::Printf(TEXT("%s没有可以「用」的功能（可以拿、放、扔）"), *P->DisplayName));
			if (P->IsEaten() || P->IsBroken()) return C.Fail(FString::Printf(TEXT("%s现在不在了（吃掉或碎了）"), *P->DisplayName));
			if (P->GetSpec().UseKind == EPlanetPropUse::Sit)
			{
				if (P->IsTipped()) P->Upright();
				if (Me->Held.Get() == P) Me->Release(false);
				Me->SitOn(P);
				if (Me->Seat.Get() != P) return C.Fail(FString::Printf(TEXT("坐不上%s"), *P->DisplayName));
			}
			else
			{
				if (P->GetSpec().UseKind == EPlanetPropUse::Eat && Me->Held.Get() == P) Me->Release(false);
				P->Use(Me);
			}
		}
		else
		{
			if (Prompt.IsEmpty() && Cast<APlanetMover>(I)) return C.Fail(FString::Printf(TEXT("%s不能直接推拉（用 open / close，或者按它的开关）"), *I->DisplayName));
			I->Use(Me);
		}
		if (!Prompt.IsEmpty()) C.Out->SetStringField(TEXT("did"), Prompt);
		C.Out->SetObjectField(TEXT("object"), ThingJson(C, I, false));
		return true;
	});

	Add(TEXT("respawn"), G, TEXT("target"), TEXT("target"), TEXT("把一件东西放回它最初的位置（吃掉的、摔碎的、丢远了的都能恢复原位）"), [IsProp](FCtx& C)
	{
		APlanetProp* P = Cast<APlanetProp>(ResolveThing(C, C.Str(TEXT("target")), IsProp, TEXT("物件")));
		if (!P) return false;
		if (P->IsStashed()) return C.Fail(TEXT("它在背包里，先 take_out"));
		if (P->IsBroken()) return C.Fail(TEXT("它已经碎了，过一会儿会自己重新出现"));
		if (C.Me->Seat.Get() == P) C.Me->StandUp();
		if (C.Me->Held.Get() == P) C.Me->Release(false);
		P->RespawnAtHome();
		C.Out->SetObjectField(TEXT("object"), ThingJson(C, P, true));
		return true;
	});

	Add(TEXT("upright"), G, TEXT("target"), TEXT("target"), TEXT("把倒了的椅子 / 凳子扶起来"), [IsProp](FCtx& C)
	{
		APlanetProp* P = Cast<APlanetProp>(ResolveThing(C, C.Str(TEXT("target")), IsProp, TEXT("物件")));
		if (!P) return false;
		if (P->IsTipped()) P->Upright();
		C.Out->SetObjectField(TEXT("object"), ThingJson(C, P, false));
		return true;
	});

	Add(TEXT("inspect"), G, TEXT("target"), TEXT("target? yaw? pitch? roll? distance? zoom?"),
		TEXT("观察一件东西（游戏里按 X）：小东西举到眼前并切到第一人称，大件（箱子、椅子）原地用第一人称看。target 不给 = 手里的 / 准星对着的 / 身边最近的。"
		     "已经在观察时再调用可以转着看：yaw（向右转，度）、pitch（向后仰）、roll；distance = 眼睛到它的距离（cm，举在手里时），zoom = 0..1 拉近（原地看大件时）"), [IsProp](FCtx& C)
	{
		APlanetCharacter* Me = C.Me;
		APlanetProp* P = nullptr;
		if (C.Has(TEXT("target")))
		{
			P = Cast<APlanetProp>(ResolveThing(C, C.Str(TEXT("target")), IsProp, TEXT("物件")));
			if (!P) return false;
		}
		if (!Me->IsInspecting() || (P && P != Me->GetInspected()))
		{
			FString Why;
			if (!Me->StartInspect(P, &Why)) return C.Fail(Why);
		}
		APlanetProp* Look = Me->GetInspected();
		if (!Look) return C.Fail(TEXT("没能开始观察"));
		if (C.Has(TEXT("yaw")) || C.Has(TEXT("pitch")) || C.Has(TEXT("roll"))) Me->InspectTurn(C.Num(TEXT("yaw"), 0.0), C.Num(TEXT("pitch"), 0.0), C.Num(TEXT("roll"), 0.0));
		if (C.Has(TEXT("distance")) && Me->bInspectInHand) Me->InspectDist = FMath::Clamp(float(C.Num(TEXT("distance"), Me->InspectDist)), Look->GetBoundRadius() + 13.f, 80.f);
		if (C.Has(TEXT("zoom")) && !Me->bInspectInHand) Me->InspectZoom = FMath::Clamp(float(C.Num(TEXT("zoom"), 0.0)), 0.f, 1.f);
		C.Out->SetObjectField(TEXT("object"), ThingJson(C, Look, true));
		C.Out->SetBoolField(TEXT("in_hand"), Me->bInspectInHand);
		if (Me->bInspectInHand) C.Out->SetNumberField(TEXT("distance_cm"), Rnd(Me->InspectDist, 10));
		else C.Out->SetNumberField(TEXT("zoom"), Rnd(Me->InspectZoom, 100));
		C.Out->SetBoolField(TEXT("first_person"), Me->bFirstPerson);
		return true;
	});
	Add(TEXT("inspect_stop"), G, TEXT(""), TEXT(""), TEXT("结束观察，回到之前的视角（举在眼前的东西留在手里）"), [](FCtx& C)
	{
		const bool bWas = C.Me->IsInspecting();
		C.Me->StopInspect();
		C.Out->SetBoolField(TEXT("was_inspecting"), bWas);
		C.Out->SetBoolField(TEXT("first_person"), C.Me->bFirstPerson);
		return true;
	});

	// ---------------------------------------------------------------- 家里的设施
	G = TEXT("家里的设施");
	// Doors and drawers, and loose things with a lid, a cover or a cap (crates, books, bottles, fruit to cut...)
	auto IsOpenable = [](APlanetInteractable* X) { const APlanetProp* P = Cast<APlanetProp>(X); return Cast<APlanetMover>(X) != nullptr || (P && P->HasOpenParts()); };
	auto DoOpen = [IsOpenable](FCtx& C, bool bOpen)
	{
		APlanetInteractable* T = ResolveThing(C, C.Str(TEXT("target")), IsOpenable, TEXT("能打开的东西（门、抽屉、箱子、书、瓶罐、水果……）"));
		if (!T) return false;
		if (APlanetMover* M = Cast<APlanetMover>(T)) M->SetOpen(bOpen);
		else if (APlanetProp* P = Cast<APlanetProp>(T))
		{
			FString Why;
			if (!C.Me->SetPropOpen(P, bOpen ? 1 : 0, &Why)) return C.Fail(Why);
		}
		C.Out->SetObjectField(TEXT("object"), ThingJson(C, T, true));
		return true;
	};
	Add(TEXT("open"), G, TEXT("target"), TEXT("target"), TEXT("打开门 / 冰箱门 / 抽屉 / 车库门；也能打开小物件（游戏里按 Z）：掀木箱盖、拆纸箱、开工具箱、揭锅盖、翻开书、拉开汽水拉环、拧开牛奶和橙汁的盖子、切开苹果和橙子、打开遥控器电池盖。target 可以用 held（手里的）"),
		[DoOpen](FCtx& C) { return DoOpen(C, true); });
	Add(TEXT("close"), G, TEXT("target"), TEXT("target"), TEXT("关上门 / 冰箱门 / 抽屉 / 车库门，或把打开的小物件合上"), [DoOpen](FCtx& C) { return DoOpen(C, false); });
	Add(TEXT("turn_on"), G, TEXT("target"), TEXT("target"), TEXT("打开电视 / 台灯 / 水龙头 / 墙上开关；或者直接开某个区域的灯：kitchen、living、upstairs、garage、lights（全部）"), [](FCtx& C) { return SetPower(C, 1); });
	Add(TEXT("turn_off"), G, TEXT("target"), TEXT("target"), TEXT("关掉电器、开关或某个区域的灯（同 turn_on）"), [](FCtx& C) { return SetPower(C, 0); });
	Add(TEXT("toggle"), G, TEXT("target"), TEXT("target"), TEXT("切换电器、开关、灯区域或门的开关状态；带盖子的小物件（箱子、书、瓶罐……）是打开 / 合上"), [](FCtx& C) { return SetPower(C, -1); });

	Add(TEXT("lights"), G, TEXT(""), TEXT(""), TEXT("别墅四个灯光区域现在是开还是关"), [](FCtx& C)
	{
		TArray<TSharedPtr<FJsonValue>> Zones;
		for (int32 z = 0; z < 4; ++z)
		{
			FJson E = NewJson();
			E->SetStringField(TEXT("zone"), ZoneKeys[z]);
			E->SetStringField(TEXT("name"), ZoneNames[z]);
			E->SetBoolField(TEXT("on"), C.Planet->IsHomeLightOn(z));
			AddObj(Zones, E);
		}
		C.Out->SetArrayField(TEXT("lights"), Zones);
		return true;
	});

	Add(TEXT("tv_channel"), G, TEXT("channel target"), TEXT("channel? target?"), TEXT("电视换台。channel=0/1/2 直接换到那个台，不给就换下一个；target 不给 = 最近的电视。电视没开会先打开"), [](FCtx& C)
	{
		auto IsTV = [](APlanetInteractable* X) { const APlanetAppliance* A = Cast<APlanetAppliance>(X); return A && A->GetKind() == EPlanetApplianceKind::TV; };
		APlanetAppliance* TV = Cast<APlanetAppliance>(ResolveThing(C, C.Str(TEXT("target"), TEXT("nearest")), IsTV, TEXT("电视")));
		if (!TV) return false;
		const bool bWasOn = TV->IsOn();
		TV->SetOn(true);
		if (C.Has(TEXT("channel")))
		{
			const int32 Want = FMath::Clamp(int32(C.Num(TEXT("channel"), 0)), 0, 2);
			for (int32 k = 0; k < 3 && TV->GetChannel() != Want; ++k) TV->NextChannel();
		}
		else if (bWasOn) TV->NextChannel();
		C.Out->SetObjectField(TEXT("object"), ThingJson(C, TV, false));
		return true;
	});

	Add(TEXT("sit"), G, TEXT("target"), TEXT("target?"), TEXT("坐下或躺下：沙发、床、躺椅、椅子、凳子。不给 target = 最近的空座位"), [](FCtx& C)
	{
		APlanetCharacter* Me = C.Me;
		if (Me->DrivenCar) return C.Fail(TEXT("先下车（exit）"));
		auto IsSeat = [](APlanetInteractable* X)
		{
			FTransform Hip;
			EPlanetSeatPose Pose;
			FVector Exit;
			const APlanetProp* P = Cast<APlanetProp>(X);
			if (P && (P->GetSpec().UseKind != EPlanetPropUse::Sit || P->IsStashed() || P->IsBroken())) return false;
			return (P != nullptr) || X->GetSeat(Hip, Pose, Exit);
		};
		APlanetInteractable* I = ResolveThing(C, C.Str(TEXT("target"), TEXT("nearest")), IsSeat, TEXT("座位"));
		if (!I) return false;
		if (Me->Seat.Get() != I)
		{
			if (I->IsOccupied()) return C.Fail(FString::Printf(TEXT("%s有人坐着"), *I->DisplayName));
			StopWalk(Me, TEXT("cancelled"));
			if (Me->Board.IsValid()) Me->StopWriting();
			if (APlanetProp* P = Cast<APlanetProp>(I))
			{
				if (P->IsTipped()) P->Upright();
				if (Me->Held.Get() == P) Me->Release(false);
			}
			Me->SitOn(I);
			if (Me->Seat.Get() != I) return C.Fail(FString::Printf(TEXT("坐不上%s"), *I->DisplayName));
		}
		C.Out->SetObjectField(TEXT("seat"), ThingJson(C, I, false));
		return true;
	});

	Add(TEXT("stand"), G, TEXT(""), TEXT(""), TEXT("从座位 / 床上起来"), [](FCtx& C)
	{
		if (C.Me->Seat.IsValid()) C.Me->StandUp();
		return true;
	});

	// ---------------------------------------------------------------- 写字板
	G = TEXT("写字板");
	Add(TEXT("write"), G, TEXT("target"), TEXT("target?"), TEXT("走到白板 / 笔记本 / 小黑板 / 便签前进入手写模式（之后用鼠标写）；打字板（公告栏、留言板、告示牌）会打开输入框，用键盘打字。不给 target = 最近的"), [IsBoard](FCtx& C)
	{
		if (C.Me->DrivenCar) return C.Fail(TEXT("先下车（exit）"));
		APlanetBoard* B = Cast<APlanetBoard>(ResolveThing(C, C.Str(TEXT("target"), TEXT("nearest")), IsBoard, TEXT("写字板")));
		if (!B) return false;
		StopWalk(C.Me, TEXT("cancelled"));
		if (C.Me->Board.Get() != B)
		{
			if (C.Me->Board.IsValid()) C.Me->StopWriting();
			C.Me->StartWriting(B);
		}
		if (C.Me->Board.Get() != B) return C.Fail(TEXT("现在进不了书写模式"));
		C.Out->SetObjectField(TEXT("object"), ThingJson(C, B, true));
		return true;
	});
	Add(TEXT("write_stop"), G, TEXT(""), TEXT(""), TEXT("退出手写模式（内容自动保存）"), [](FCtx& C)
	{
		if (C.Me->Board.IsValid()) C.Me->StopWriting();
		return true;
	});
	Add(TEXT("board_draw"), G, TEXT("target points"), TEXT("target points ink? width? erase?"),
		TEXT("直接在板子上画线，不用进入手写模式。points=一笔的点 [[u,v],[u,v],...] 或多笔 [[[u,v],...],[...]]，坐标 0..1（u 向右、v 向下）；也可以写成字符串 \"0.1,0.2;0.5,0.5|0.2,0.8;0.6,0.8\"（; 分点，| 分笔）。ink=第几种颜色（从 0 起）；width=笔粗倍数（0.35–5）；erase=true 用板擦"), [IsBoard](FCtx& C)
	{
		APlanetBoard* B = Cast<APlanetBoard>(ResolveThing(C, C.Str(TEXT("target")), IsBoard, TEXT("写字板")));
		if (!B) return false;
		if (B->IsTyped()) return C.Fail(FString::Printf(TEXT("%s是打字用的板子，用 board_type 写字"), *B->DisplayName));
		TArray<TArray<FVector2D>> Strokes;
		if (!ParseStrokes(C.Args->TryGetField(TEXT("points")), Strokes)) return C.Fail(TEXT("points 格式不对：[[u,v],[u,v],...]，坐标 0..1"));
		if (C.Has(TEXT("ink"))) B->Ink = FMath::Clamp(int32(C.Num(TEXT("ink"), 0)), 0, FMath::Max(0, B->GetSpec().Inks.Num() - 1));
		if (C.Has(TEXT("width"))) B->WidthScale = FMath::Clamp(float(C.Num(TEXT("width"), 1.0)), 0.35f, 5.f);
		const bool bErase = C.Bool(TEXT("erase"), false);
		int32 Segments = 0;
		for (const TArray<FVector2D>& S : Strokes)
		{
			if (S.Num() == 1) { B->Stroke(S[0], S[0], bErase); ++Segments; }
			for (int32 i = 1; i < S.Num(); ++i) { B->Stroke(S[i - 1], S[i], bErase); ++Segments; }
		}
		B->Save();
		C.Out->SetNumberField(TEXT("strokes"), Strokes.Num());
		C.Out->SetNumberField(TEXT("segments"), Segments);
		C.Out->SetStringField(TEXT("saved_as"), FString::Printf(TEXT("Saved/Boards/%s.png"), *B->GetSpec().SaveKey));
		return true;
	});
	Add(TEXT("board_text"), G, TEXT("target text"), TEXT("target text x? y? size? ink?"),
		TEXT("在板子上写一行或几行印刷体文字（\\n 换行，支持中文）。x、y=左上角位置 0..1（默认 0.06, 0.08）；size=字高（厘米，默认板子高度的 1/10）；ink=第几种颜色"), [IsBoard](FCtx& C)
	{
		APlanetBoard* B = Cast<APlanetBoard>(ResolveThing(C, C.Str(TEXT("target")), IsBoard, TEXT("写字板")));
		if (!B) return false;
		const FString Text = C.Str(TEXT("text")).Replace(TEXT("\\n"), TEXT("\n"));
		if (Text.IsEmpty()) return C.Fail(TEXT("需要参数 text"));
		if (B->IsTyped())
		{
			// Typed board: the text goes on as new lines at the end
			SetBoardText(C, B, B->GetTypedText().IsEmpty() ? Text : B->GetTypedText() + TEXT("\n") + Text);
			return true;
		}
		if (C.Has(TEXT("ink"))) B->Ink = FMath::Clamp(int32(C.Num(TEXT("ink"), 0)), 0, FMath::Max(0, B->GetSpec().Inks.Num() - 1));
		const float Size = FMath::Clamp(float(C.Num(TEXT("size"), B->GetSpec().Size.Y * 0.1)), 0.5f, float(B->GetSpec().Size.Y));
		B->DrawText(Text, FVector2D(FMath::Clamp(C.Num(TEXT("x"), 0.06), 0.0, 1.0), FMath::Clamp(C.Num(TEXT("y"), 0.08), 0.0, 1.0)), Size);
		B->Save();
		C.Out->SetStringField(TEXT("saved_as"), FString::Printf(TEXT("Saved/Boards/%s.png"), *B->GetSpec().SaveKey));
		return true;
	});
	Add(TEXT("board_clear"), G, TEXT("target"), TEXT("target"), TEXT("把板子擦干净"), [IsBoard](FCtx& C)
	{
		APlanetBoard* B = Cast<APlanetBoard>(ResolveThing(C, C.Str(TEXT("target")), IsBoard, TEXT("写字板")));
		if (!B) return false;
		if (B->IsTyped()) { SetBoardText(C, B, FString()); return true; }
		B->Clear();
		B->Save();
		return true;
	});
	Add(TEXT("board_type"), G, TEXT("target text"), TEXT("target? text? append? clear?"),
		TEXT("打字板（院子公告栏、车库留言板、海边告示牌、露台留言板、备忘屏 1–3）：给 text 就把板上的字换成它（\\n 换行，支持中文，最多 4000 字）；append=true 接在后面另起一行；clear=true 擦掉；都不给就读出板上的字。字会自动换行，太多时自动缩小。不给 target = 最近的打字板"),
		[](FCtx& C)
	{
		auto IsTypedBoard = [](APlanetInteractable* X) { const APlanetBoard* B = Cast<APlanetBoard>(X); return B && B->IsTyped(); };
		APlanetBoard* B = Cast<APlanetBoard>(ResolveThing(C, C.Str(TEXT("target"), TEXT("nearest")), IsTypedBoard, TEXT("打字板")));
		if (!B) return false;
		if (C.Bool(TEXT("clear"), false)) SetBoardText(C, B, FString());
		else if (C.Has(TEXT("text")))
		{
			const FString Text = C.Str(TEXT("text")).Replace(TEXT("\\n"), TEXT("\n"));
			const bool bAppend = C.Bool(TEXT("append"), false) && !B->GetTypedText().IsEmpty();
			SetBoardText(C, B, bAppend ? B->GetTypedText() + TEXT("\n") + Text : Text);
		}
		else BoardTextJson(C, B);
		return true;
	});

	// ---------------------------------------------------------------- 车、船和飞机
	G = TEXT("车、船和飞机");
	Add(TEXT("enter"), G, TEXT("vehicle"), TEXT("vehicle?"), TEXT("上车、上船、上飞机、骑车、坐热气球、进潜艇：vehicle=car / boat / plane / bike / balloon / sub（不给 = 离得近的那个）。不用先走过去"), [](FCtx& C)
	{
		APlanetVehicle* V = ResolveVehicle(C, C.Str(TEXT("vehicle"), C.Str(TEXT("target"))));
		if (!V) return C.Fail(TEXT("vehicle 只能是 car、boat、plane、bike、balloon 或 sub（这颗星球上要有）"));
		if (C.Me->DrivenCar != V)
		{
			if (V->GetDriver()) return C.Fail(TEXT("已经有人在开了"));
			StopWalk(C.Me, TEXT("cancelled"));
			if (C.Me->bMapOpen) C.Me->ToggleMap();
			if (C.Me->DrivenCar) C.Me->ExitCar();
			if (C.Me->IsFlyingMode()) C.Me->SetFlying(false);
			C.Me->EnterCar(V);
		}
		C.Out->SetStringField(TEXT("vehicle"), V->GetNoun());
		return true;
	});
	Add(TEXT("exit"), G, TEXT(""), TEXT(""), TEXT("下车 / 下船 / 下飞机 / 出舱（在天上下去会掉下去，喷气背包和滑翔翼照样能用；潜艇在水下出舱会浮上水面）"), [](FCtx& C)
	{
		Drive(C.Me).DriveTime = 0.f;
		if (C.Me->DrivenCar) C.Me->ExitCar();
		return true;
	});
	Add(TEXT("drive"), G, TEXT("throttle steer duration"), TEXT("throttle? steer? lift? duration? handbrake? boost?"),
		TEXT("开车 / 开船 / 开飞机 / 骑车 / 开热气球 / 开潜艇：像按住按键一段时间。throttle -1..1（负 = 刹车 / 倒车；飞机在天上 = 减速；热气球 = 往前 / 往后飘）；steer -1..1（右为正）；lift -1..1（空格 / Ctrl）：飞机 正 = 拉升（地面上 54 km/h 以上才离地）负 = 俯冲，热气球 正 = 点火上升 负 = 放气下降（0 = 保持高度），潜艇 正 = 上浮 负 = 下潜；duration 秒（默认 1）；handbrake=true 手刹 / 刹车；boost=true 加速 / 加力。时间到自动松开。飞机在天上松开油门会保持速度和高度"), [](FCtx& C)
	{
		if (!C.Me->DrivenCar) return C.Fail(TEXT("还没上车（先 enter car / boat / plane / bike / balloon / sub）"));
		FPlanetApiDrive& D = Drive(C.Me);
		D.Throttle = FMath::Clamp(float(C.Num(TEXT("throttle"), 0.0)), -1.f, 1.f);
		D.Steer = FMath::Clamp(float(C.Num(TEXT("steer"), 0.0)), -1.f, 1.f);
		D.Lift = FMath::Clamp(float(C.Num(TEXT("lift"), 0.0)), -1.f, 1.f);
		D.bHandbrake = C.Bool(TEXT("handbrake"), false);
		D.bBoost = C.Bool(TEXT("boost"), false);
		D.DriveTime = FMath::Clamp(float(C.Num(TEXT("duration"), 1.0)), 0.001f, 600.f);
		C.Out->SetStringField(TEXT("vehicle"), C.Me->DrivenCar->GetNoun());
		C.Out->SetNumberField(TEXT("speed_kmh"), Rnd(C.Me->DrivenCar->GetSpeedKmh(), 10));
		if (C.Me->DrivenCar->UsesLift())
		{
			if (C.Me->DrivenCar->IsWaterCraft()) C.Out->SetNumberField(TEXT("depth_m"), Rnd(C.Me->DrivenCar->GetDepthMeters(), 10));
			else
			{
				C.Out->SetNumberField(TEXT("altitude_m"), Rnd(C.Me->DrivenCar->GetAltitudeMeters(), 10));
				C.Out->SetBoolField(TEXT("airborne"), C.Me->DrivenCar->IsAirborne());
			}
		}
		return true;
	});

	Add(TEXT("park"), G, TEXT("vehicle"), TEXT("vehicle? lat? lon?"), TEXT("把载具放回原来停的地方，停稳（开丢了、卡住了的时候用）：车回车道、船和潜艇回码头、飞机回草地、自行车回小路边、热气球回草坪。vehicle=car / boat / plane / bike / balloon / sub / all（默认 all）；人在上面会一起回去。船和潜艇还可以给 lat/lon：放到那里的海面上（水要够深）"), [](FCtx& C)
	{
		const FString Which = C.Str(TEXT("vehicle"), C.Str(TEXT("target"), TEXT("all")));
		const bool bAll = OneOf(Which, { TEXT("all"), TEXT("全部") });
		APlanetVehicle* One = bAll ? nullptr : ResolveVehicle(C, Which);
		if (!bAll && !One) return C.Fail(TEXT("vehicle 只能是 car、boat、plane、bike、balloon、sub 或 all"));
		Drive(C.Me).DriveTime = 0.f;
		if (One && (C.Has(TEXT("lat")) || C.Has(TEXT("lon"))))
		{
			if (!One->IsWaterCraft()) return C.Fail(TEXT("只有船和潜艇能用 lat/lon 放到别处"));
			const FVector D = DirFromLatLon(C.Planet, C.Num(TEXT("lat"), 0.0), C.Num(TEXT("lon"), 0.0));
			const FVector Ctr = C.Planet->GetPlanetCenter();
			const float Need = One == C.Planet->GetBoat() ? APlanetBoat::MinDepth : APlanetSub::MinDepth;
			const float Depth = -C.Planet->GetGroundHeight(Ctr + D * C.Planet->GetRadius());
			if (Depth < Need) return C.Fail(FString::Printf(TEXT("那里水深 %.1f m，%s至少要 %.1f m"), Depth / 100.f, One->GetDisplayName(), Need / 100.f));
			FVector Fwd = FVector::VectorPlaneProject(One->GetActorForwardVector(), D);
			if (!Fwd.Normalize()) Fwd = FVector::CrossProduct(D, FVector::UpVector).GetSafeNormal();
			One->SetDriveInput(0.f, 0.f);
			One->PlaceAt(FTransform(FRotationMatrix::MakeFromXZ(Fwd, D).ToQuat(), Ctr + D * C.Planet->GetRadius()));
			C.Out->SetStringField(TEXT("placed"), One->GetNoun());
			C.Out->SetNumberField(TEXT("depth_m"), Rnd(Depth / 100.0, 10));
			return true;
		}
		TArray<TSharedPtr<FJsonValue>> Done;
		for (APlanetVehicle* V : C.Planet->GetVehicles())
		{
			if (One && V != One) continue;
			V->SetDriveInput(0.f, 0.f);
			V->ReturnToStart();
			Done.Add(MakeShared<FJsonValueString>(V->GetNoun()));
		}
		C.Out->SetArrayField(TEXT("parked"), Done);
		return true;
	});

	Add(TEXT("rocket"), G, TEXT("action to"), TEXT("action? to?"),
		TEXT("可回收火箭（九颗星球之间）：action=status（默认：火箭停在哪、在做什么、飞到百分之几，以及 planets 列表）/ ride（人在火箭站时登船，飞去 to 那颗星球：名字、red / ice / mushroom / lava / coral / blossom / candy / moon / home 或序号；不给 to 就是在家去赤砂星、在外面回家；30–40 秒，用 state 的 mode=rocket 看是否还在路上）/ call（把火箭叫到你所在星球的火箭站）"), [](FCtx& C)
	{
		APlanetCharacter* Me = C.Me;
		APlanetRocket* R = C.Planet->GetRocket();
		if (!R) return C.Fail(TEXT("没有火箭"));
		const FString Act = C.Str(TEXT("action"), TEXT("status")).ToLower();
		APlanetWorld* Here = C.Move && C.Move->GetPlanet() ? C.Move->GetPlanet() : C.Planet;
		APlanetRocketStation* St = Here->GetRocketStation();
		if (OneOf(Act, { TEXT("ride"), TEXT("board"), TEXT("go"), TEXT("乘坐"), TEXT("出发") }))
		{
			if (Me->IsOnRocket()) return C.Fail(TEXT("已经在火箭上了"));
			if (!St) return C.Fail(TEXT("这颗星球上没有火箭站"));
			if (!R->IsParkedAt(St)) return C.Fail(FString::Printf(TEXT("火箭不在这里（%s），先 call"), *R->Describe()));
			if (FVector::Dist(Me->GetActorLocation(), St->GetActorLocation()) > 2500.f) return C.Fail(TEXT("离火箭站太远（先 teleport target=rocket）"));
			const FString ToName = C.Str(TEXT("to"));
			APlanetWorld* ToPlanet = !ToName.IsEmpty() ? APlanetWorld::FindPlanetByName(C.Planet, ToName)
				: Here->IsSatellite() ? APlanetWorld::FindMain(C.Planet) : APlanetWorld::FindPlanetByName(C.Planet, TEXT("red"));
			if (!ToPlanet) return C.Fail(FString::Printf(TEXT("没有叫「%s」的星球（rocket 的 planets 列表里有）"), *ToName));
			if (ToPlanet == Here) return C.Fail(TEXT("已经在这颗星球上了"));
			APlanetRocketStation* ToSt = ToPlanet->GetRocketStation();
			if (!ToSt) return C.Fail(FString::Printf(TEXT("%s上没有火箭站"), *ToPlanet->GetPlanetName()));
			StopWalk(Me, TEXT("cancelled"));
			if (Me->IsClockPanelOpen()) Me->ToggleClockPanel();
			if (!R->Launch(Me, ToSt)) return C.Fail(TEXT("现在不能起飞"));
		}
		else if (OneOf(Act, { TEXT("call"), TEXT("呼叫") }))
		{
			if (!St) return C.Fail(TEXT("这颗星球上没有火箭站"));
			if (R->IsParkedAt(St)) { C.Out->SetStringField(TEXT("note"), TEXT("火箭已经在这里")); }
			else if (R->IsBusy()) return C.Fail(FString::Printf(TEXT("火箭正忙：%s"), *R->Describe()));
			else if (!R->Launch(nullptr, St)) return C.Fail(TEXT("现在叫不动"));
		}
		else if (!OneOf(Act, { TEXT("status"), TEXT("状态") })) return C.Fail(TEXT("action 是 status / ride / call"));
		C.Out->SetStringField(TEXT("rocket"), R->Describe());
		C.Out->SetStringField(TEXT("at"), R->GetStation() ? R->GetStation()->GetStationName() : FString());
		if (R->IsBusy() && R->GetDestination()) C.Out->SetStringField(TEXT("to"), R->GetDestination()->GetStationName());
		C.Out->SetNumberField(TEXT("progress"), Rnd(FMath::Max(R->GetTripProgress(), 0.f), 100));
		C.Out->SetBoolField(TEXT("riding"), Me->IsOnRocket());
		C.Out->SetStringField(TEXT("you_are_on"), Here->GetPlanetName());
		if (St) C.Out->SetNumberField(TEXT("station_distance_m"), Rnd(FVector::Dist(Me->GetActorLocation(), St->GetActorLocation()) / 100.0, 10));
		TArray<TSharedPtr<FJsonValue>> List;
		int32 Index = 0;
		for (APlanetWorld* P : APlanetWorld::AllPlanets(C.Planet))
		{
			++Index;
			if (!P) continue;
			TSharedPtr<FJsonObject> O = MakeShared<FJsonObject>();
			O->SetNumberField(TEXT("index"), Index);
			O->SetStringField(TEXT("name"), P->GetPlanetName());
			O->SetStringField(TEXT("about"), P->GetPlanetBlurb());
			O->SetBoolField(TEXT("here"), P == Here);
			O->SetNumberField(TEXT("radius_m"), Rnd(P->GetRadius() / 100.0, 1));
			O->SetNumberField(TEXT("distance_km"), Rnd(FVector::Dist(Here->GetActorLocation(), P->GetActorLocation()) / 100000.0, 10));
			if (St && P->GetRocketStation() && P != Here) O->SetNumberField(TEXT("ride_seconds"), Rnd(St->RideSecondsTo(P->GetRocketStation()), 1));
			List.Add(MakeShared<FJsonValueObject>(O));
		}
		C.Out->SetArrayField(TEXT("planets"), List);
		return true;
	});

	// ---------------------------------------------------------------- 日常动作
	G = TEXT("日常动作");
	Add(TEXT("daily"), G, TEXT("name on"), TEXT("name on? contact?"),
		TEXT("生活技能：name=phone（打电话）/ photo（相机）/ coffee（喝咖啡）/ laptop（用电脑）/ sweep（扫地）/ note（贴 / 撕便签）/ watch（看手表）/ stretch（伸懒腰）。on=true 开始、false 结束，不给就切换。phone 可以加 contact=联系人序号或名字"), [](FCtx& C)
	{
		APlanetCharacter* Me = C.Me;
		const FString Name = C.Str(TEXT("name"));
		int32 Idx = INDEX_NONE;
		for (int32 i = 0; i < PlanetDaily::Num; ++i)
		{
			const PlanetDaily::FDailyInfo& Info = PlanetDaily::Get(i);
			if (Name.Equals(ActivityKeys[int32(Info.Activity)], ESearchCase::IgnoreCase) || Name == Info.Name || Name == Info.Short) Idx = i;
		}
		if (Idx == INDEX_NONE) return C.Fail(TEXT("name 要是这些之一：phone, photo, coffee, laptop, sweep, note, watch, stretch"));
		const EPlanetActivity A = PlanetDaily::Get(Idx).Activity;
		const bool bActive = Me->Activity == A;
		if (C.Has(TEXT("on")) && A != EPlanetActivity::Note && C.Bool(TEXT("on"), true) == bActive)
		{
			C.Out->SetBoolField(TEXT("active"), bActive);
			return true;
		}
		FString Why;
		if (!Me->CanStartDaily(Idx, &Why)) return C.Fail(Why.IsEmpty() ? FString(TEXT("现在做不了这个（面板开着，或者刚刚按过）")) : Why);
		if (A == EPlanetActivity::Phone && !bActive && C.Has(TEXT("contact")))
		{
			const FString Who = C.Str(TEXT("contact"));
			int32 Contact = Who.IsNumeric() ? FCString::Atoi(*Who) : INDEX_NONE;
			for (int32 k = 0; k < PlanetDaily::NumContacts() && Contact == INDEX_NONE; ++k)
			{
				if (FString(PlanetDaily::ContactName(k)).Contains(Who)) Contact = k;
			}
			if (Contact < 0 || Contact >= PlanetDaily::NumContacts()) return C.Fail(FString::Printf(TEXT("没有联系人「%s」"), *Who));
			Me->NextContact = Contact;
		}
		Me->UseDaily(Idx);
		C.Out->SetBoolField(TEXT("active"), Me->Activity == A);
		return true;
	});
	Add(TEXT("stop_activity"), G, TEXT(""), TEXT(""), TEXT("结束正在做的日常动作（挂电话、合上电脑、放下扫帚……）"), [](FCtx& C)
	{
		C.Me->StopActivity();
		return true;
	});
	Add(TEXT("photo"), G, TEXT(""), TEXT("fov?"), TEXT("按一下快门：把当前画面（不带界面）存成 Saved/Photos 下的 PNG，返回文件路径。想用相机取景先 daily photo；fov=视角（15–100，仅相机模式下有效）"), [](FCtx& C)
	{
		if (C.Has(TEXT("fov"))) C.Me->PhotoFOV = FMath::Clamp(float(C.Num(TEXT("fov"), 70.0)), 15.f, 100.f);
		C.Me->TakePhoto();
		C.Out->SetStringField(TEXT("file"), C.Me->PendingPhoto);
		C.Out->SetStringField(TEXT("note"), TEXT("文件在下一帧写入"));
		return true;
	});
	Add(TEXT("screenshot"), G, TEXT(""), TEXT("hud?"), TEXT("截一张当前画面存到 Saved/Api，返回文件路径（下一帧写入）。hud=false 不带界面"), [](FCtx& C)
	{
		const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Api"));
		IFileManager::Get().MakeDirectory(*Dir, true);
		const FString File = Dir / FString::Printf(TEXT("shot_%s_%03d.png"), *FDateTime::Now().ToString(TEXT("%Y%m%d_%H%M%S")), ++C.Api->ShotCounter);
		AHUD* Hud = C.PC->GetHUD();
		if (!C.Bool(TEXT("hud"), true) && Hud && Hud->bShowHUD)
		{
			// the interface is drawn by the HUD: switch it off for the frames the picture is taken in
			Hud->bShowHUD = false;
			FTimerHandle Timer;
			C.World->GetTimerManager().SetTimer(Timer, FTimerDelegate::CreateWeakLambda(Hud, [Hud]() { Hud->bShowHUD = true; }), 0.25f, false);
		}
		FScreenshotRequest::RequestScreenshot(File, true, false);
		C.Out->SetStringField(TEXT("file"), File);
		return true;
	});
	Add(TEXT("say"), G, TEXT("text"), TEXT("text"), TEXT("在屏幕中间显示一句话（几秒后消失）"), [](FCtx& C)
	{
		const FString Text = C.Str(TEXT("text"));
		if (Text.IsEmpty()) return C.Fail(TEXT("需要参数 text"));
		C.Me->Toast(Text);
		return true;
	});

	// Keyboard and mouse, for the things that only have a key (and to try out key bindings from a script)
	Add(TEXT("key"), G, TEXT("key"), TEXT("key hold?"),
		TEXT("模拟按一下键盘 / 鼠标键，和真的按键走同一条路：key=X（观察）、Z（打开 / 合上）、V、E、R、G、1–8、Tab、M、Esc、Space、Shift、LMB（左键）、RMB（右键）……；hold = 按住多少秒（默认 0.1）"), [](FCtx& C)
	{
		FString Name = C.Str(TEXT("key")).TrimStartAndEnd();
		if (Name.IsEmpty()) return C.Fail(TEXT("需要参数 key，比如 key=X"));
		static const TCHAR* Digits[] = { TEXT("Zero"), TEXT("One"), TEXT("Two"), TEXT("Three"), TEXT("Four"), TEXT("Five"), TEXT("Six"), TEXT("Seven"), TEXT("Eight"), TEXT("Nine") };
		static const TCHAR* Alias[][2] = { { TEXT("esc"), TEXT("Escape") }, { TEXT("space"), TEXT("SpaceBar") }, { TEXT("shift"), TEXT("LeftShift") }, { TEXT("ctrl"), TEXT("LeftControl") },
			{ TEXT("lmb"), TEXT("LeftMouseButton") }, { TEXT("rmb"), TEXT("RightMouseButton") }, { TEXT("左键"), TEXT("LeftMouseButton") }, { TEXT("右键"), TEXT("RightMouseButton") },
			{ TEXT("enter"), TEXT("Enter") }, { TEXT("tab"), TEXT("Tab") } };
		if (Name.Len() == 1 && FChar::IsDigit(Name[0])) Name = Digits[Name[0] - TEXT('0')];
		else if (Name.Len() == 1) Name = Name.ToUpper();
		else for (const auto& A : Alias) if (Name.Equals(A[0], ESearchCase::IgnoreCase)) { Name = A[1]; break; }
		const FKey Key{ FName(*Name) };
		if (!Key.IsValid()) return C.Fail(FString::Printf(TEXT("不认识的键「%s」（用 UE 的键名：X、Z、Escape、SpaceBar、LeftShift、LeftMouseButton……）"), *Name));
		const float Hold = FMath::Clamp(float(C.Num(TEXT("hold"), 0.1)), 0.02f, 5.f);
		C.PC->InputKey(FInputKeyEventArgs::CreateSimulated(Key, IE_Pressed, 1.f));
		TWeakObjectPtr<APlayerController> WeakPC = C.PC;
		FTimerHandle Handle;
		C.World->GetTimerManager().SetTimer(Handle, [WeakPC, Key]()
		{
			if (WeakPC.IsValid()) WeakPC->InputKey(FInputKeyEventArgs::CreateSimulated(Key, IE_Released, 0.f));
		}, Hold, false);
		C.Out->SetStringField(TEXT("key"), Key.ToString());
		C.Out->SetNumberField(TEXT("hold_s"), Rnd(Hold, 100));
		return true;
	});
	Add(TEXT("tap"), G, TEXT("x y"), TEXT("x y hold?"),
		TEXT("模拟手指点一下触屏（触屏界面下才有用，Mac 上用 -touchui 启动）：x、y 是画面像素坐标（左上角为 0），hold = 按住多少秒（默认 0.1）"), [](FCtx& C)
	{
		if (!C.Has(TEXT("x")) || !C.Has(TEXT("y"))) return C.Fail(TEXT("需要参数 x 和 y（画面像素坐标）"));
		const FVector2D At(C.Num(TEXT("x"), 0.0), C.Num(TEXT("y"), 0.0));
		const float Hold = FMath::Clamp(float(C.Num(TEXT("hold"), 0.1)), 0.02f, 5.f);
		static uint32 NextHandle = 7;
		const uint32 Finger = NextHandle++ % 10;
		const FInputDeviceId Dev = IPlatformInputDeviceMapper::Get().GetDefaultInputDevice();
		C.PC->InputTouch(Dev, Finger, ETouchType::Began, At, 1.f, 0, 0);
		TWeakObjectPtr<APlayerController> WeakPC = C.PC;
		FTimerHandle Handle;
		C.World->GetTimerManager().SetTimer(Handle, [WeakPC, Dev, Finger, At]()
		{
			if (WeakPC.IsValid()) WeakPC->InputTouch(Dev, Finger, ETouchType::Ended, At, 0.f, 0, 0);
		}, Hold, false);
		C.Out->SetNumberField(TEXT("x"), At.X);
		C.Out->SetNumberField(TEXT("y"), At.Y);
		return true;
	});
	Add(TEXT("swipe"), G, TEXT("x y x2 y2"), TEXT("x y x2 y2 time?"),
		TEXT("模拟一根手指在触屏上拖动（触屏界面下才有用）：从 x,y 按下，time 秒（默认 0.4）里匀速移到 x2,y2 再抬起；用来推摇杆、转视角、在调整键位里拖按钮和滑块"), [](FCtx& C)
	{
		if (!C.Has(TEXT("x")) || !C.Has(TEXT("y")) || !C.Has(TEXT("x2")) || !C.Has(TEXT("y2"))) return C.Fail(TEXT("需要参数 x、y、x2、y2（画面像素坐标）"));
		const FVector2D From(C.Num(TEXT("x"), 0.0), C.Num(TEXT("y"), 0.0)), To(C.Num(TEXT("x2"), 0.0), C.Num(TEXT("y2"), 0.0));
		const float Time = FMath::Clamp(float(C.Num(TEXT("time"), 0.4)), 0.05f, 5.f);
		static uint32 NextHandle = 3;
		const uint32 Finger = NextHandle++ % 10;
		const FInputDeviceId Dev = IPlatformInputDeviceMapper::Get().GetDefaultInputDevice();
		C.PC->InputTouch(Dev, Finger, ETouchType::Began, From, 1.f, 0, 0);
		TWeakObjectPtr<APlayerController> WeakPC = C.PC;
		TWeakObjectPtr<UWorld> WeakWorld = C.World;
		const int32 Steps = FMath::Max(2, FMath::RoundToInt(Time * 30.f));
		TSharedRef<int32> Step = MakeShared<int32>(0);
		TSharedRef<FTimerHandle> Handle = MakeShared<FTimerHandle>();
		C.World->GetTimerManager().SetTimer(*Handle, [WeakPC, WeakWorld, Dev, Finger, From, To, Steps, Step, Handle]()
		{
			if (!WeakPC.IsValid()) return;
			++*Step;
			const FVector2D At = FMath::Lerp(From, To, FMath::Min(1.f, float(*Step) / Steps));
			WeakPC->InputTouch(Dev, Finger, *Step >= Steps ? ETouchType::Ended : ETouchType::Moved, At, 1.f, 0, 0);
			if (*Step >= Steps && WeakWorld.IsValid()) WeakWorld->GetTimerManager().ClearTimer(*Handle);
		}, Time / Steps, true);
		C.Out->SetNumberField(TEXT("steps"), Steps);
		return true;
	});
	Add(TEXT("touch_layout"), G, TEXT("editing"), TEXT("open? save? cancel? reset? fixed_stick?"),
		TEXT("调整键位（触屏界面下才有用，等于 菜单 → 调整键位）：open=true 打开编辑界面；save=true 保存、cancel=true 放弃改动并关上；reset=true 全部恢复默认"
			"（编辑时要再保存，不在编辑时直接存）；fixed_stick=true/false 固定或浮动摇杆。返回是否在编辑、选中了哪个、摇杆模式，"
			"每个触屏按钮现在的位置（像素）、半径、透明度，和存下来的每个控件（离哪两条边多远、大小、透明度）"), [](FCtx& C)
	{
		if (!APlanetPlayerController::IsTouchUI()) return C.Fail(TEXT("没有触屏界面：Mac 上用 -touchui 启动"));
		APlanetPlayerController* PC = C.PC;
		if (C.Bool(TEXT("open"), false)) PC->OpenLayoutEditor();
		if (C.Has(TEXT("fixed_stick"))) PC->SetStickFixed(C.Bool(TEXT("fixed_stick"), false));
		if (C.Bool(TEXT("reset"), false)) PC->ResetTouchLayout();
		if (C.Bool(TEXT("save"), false)) PC->CloseLayoutEditor(true);
		else if (C.Bool(TEXT("cancel"), false)) PC->CloseLayoutEditor(false);
		C.Out->SetBoolField(TEXT("editing"), PC->IsLayoutEditing());
		C.Out->SetStringField(TEXT("selected"), PC->GetLayoutSelected().IsNone() ? FString() : PC->GetLayoutSelected().ToString());
		C.Out->SetBoolField(TEXT("fixed_stick"), PC->IsStickFixed());
		const FVector2D Home = PC->GetStickHome();
		C.Out->SetArrayField(TEXT("stick_home"), { MakeShared<FJsonValueNumber>(Rnd(Home.X, 1)), MakeShared<FJsonValueNumber>(Rnd(Home.Y, 1)) });
		C.Out->SetNumberField(TEXT("stick_alpha"), Rnd(PC->GetStickAlpha(), 100));
		TArray<TSharedPtr<FJsonValue>> Buttons;
		for (const APlanetPlayerController::FTouchButton& B : PC->GetTouchButtons())
		{
			if (B.bHeading) continue;
			TSharedRef<FJsonObject> J = MakeShared<FJsonObject>();
			J->SetStringField(TEXT("id"), B.Id.ToString());
			J->SetStringField(TEXT("label"), B.Label);
			J->SetNumberField(TEXT("x"), Rnd(B.Center.X, 1));
			J->SetNumberField(TEXT("y"), Rnd(B.Center.Y, 1));
			if (B.Radius > 0.f) J->SetNumberField(TEXT("r"), Rnd(B.Radius, 1));
			else { J->SetNumberField(TEXT("half_w"), Rnd(B.Half.X, 1)); J->SetNumberField(TEXT("half_h"), Rnd(B.Half.Y, 1)); }
			if (B.Alpha < 1.f) J->SetNumberField(TEXT("alpha"), Rnd(B.Alpha, 100));
			if (B.bSlider) J->SetNumberField(TEXT("value"), Rnd(B.Value, 1000));
			if (B.bEdit) J->SetBoolField(TEXT("edit"), true);
			Buttons.Add(MakeShared<FJsonValueObject>(J));
		}
		C.Out->SetArrayField(TEXT("buttons"), Buttons);
		TArray<TSharedPtr<FJsonValue>> Saved;
		for (const TPair<FName, APlanetPlayerController::FTouchSlot>& P : PC->GetTouchSlots())
		{
			TSharedRef<FJsonObject> J = MakeShared<FJsonObject>();
			J->SetStringField(TEXT("id"), P.Key.ToString());
			J->SetBoolField(TEXT("moved"), P.Value.bMoved);
			if (P.Value.bMoved)
			{
				J->SetStringField(TEXT("from"), FString(P.Value.bRight ? TEXT("right") : TEXT("left")) + TEXT("/") + (P.Value.bBottom ? TEXT("bottom") : TEXT("top")));
				J->SetNumberField(TEXT("x_u"), Rnd(P.Value.X, 10));
				J->SetNumberField(TEXT("y_u"), Rnd(P.Value.Y, 10));
			}
			J->SetNumberField(TEXT("scale"), Rnd(P.Value.Scale, 100));
			J->SetNumberField(TEXT("alpha"), Rnd(P.Value.Alpha, 100));
			Saved.Add(MakeShared<FJsonValueObject>(J));
		}
		C.Out->SetArrayField(TEXT("slots"), Saved);
		return true;
	});
	Add(TEXT("planets"), G, TEXT("action"), TEXT("action? name? id? open? tab?"),
		TEXT("我的星球（等于 I / 菜单 → 星球 的「我的星球」）：action=list（默认）列出这个人的所有星球和现在在哪颗；new name=… 新建一颗；go id=… 去那颗（重建关卡）；"
			"rename name=… 给现在这颗改名；open=true/false 打开或关上星球面板；tab=0 我的星球 1 拜访别人 2 申请 3 留言簿 4 这里的人"), [](FCtx& C)
	{
		if (!PlanetUser::IsLoggedIn()) return C.Fail(TEXT("先登录"));
		if (C.Has(TEXT("open")) && C.Bool(TEXT("open"), true) != C.Me->IsPlanetsOpen()) C.Me->TogglePlanets();
		if (C.Has(TEXT("tab"))) C.Me->SetPlanetsTab(int32(C.Num(TEXT("tab"), 0.0)));
		const FString Action = C.Str(TEXT("action"), TEXT("list"));
		FString Why;
		if (Action == TEXT("new"))
		{
			PlanetUser::FPlanet P;
			if (!PlanetUser::AddPlanet(C.Str(TEXT("name")), P, Why)) return C.Fail(Why);
			C.Out->SetStringField(TEXT("made"), P.Id);
		}
		else if (Action == TEXT("go"))
		{
			if (!C.Me->GoToPlanet(C.Str(TEXT("id")))) return C.Fail(TEXT("去不了：没有这颗，或者已经在那儿了"));
			C.Out->SetStringField(TEXT("going"), C.Str(TEXT("id")));
		}
		else if (Action == TEXT("rename"))
		{
			if (PlanetUser::IsVisiting()) return C.Fail(TEXT("在别人的星球上"));
			if (!PlanetUser::RenamePlanet(PlanetUser::CurrentPlanet().Id, C.Str(TEXT("name")), Why)) return C.Fail(Why);
		}
		else if (Action != TEXT("list")) return C.Fail(TEXT("action 只能是 list / new / go / rename"));
		const PlanetUser::FPlanet Cur = PlanetUser::CurrentPlanet();
		TArray<TSharedPtr<FJsonValue>> List;
		for (const PlanetUser::FPlanet& P : PlanetUser::GetPlanets())
		{
			TSharedRef<FJsonObject> J = MakeShared<FJsonObject>();
			J->SetStringField(TEXT("id"), P.Id);
			J->SetStringField(TEXT("name"), P.Name);
			J->SetNumberField(TEXT("seed"), P.Seed);
			J->SetBoolField(TEXT("current"), !PlanetUser::IsVisiting() && P.Id == Cur.Id);
			List.Add(MakeShared<FJsonValueObject>(J));
		}
		C.Out->SetArrayField(TEXT("planets"), List);
		C.Out->SetStringField(TEXT("current"), Cur.Id);
		C.Out->SetStringField(TEXT("current_name"), Cur.Name);
		C.Out->SetNumberField(TEXT("seed"), Cur.Seed);
		C.Out->SetBoolField(TEXT("visiting"), PlanetUser::IsVisiting());
		if (PlanetUser::IsVisiting()) C.Out->SetStringField(TEXT("visiting_owner"), PlanetUser::GetVisit().Owner);
		C.Out->SetBoolField(TEXT("panel_open"), C.Me->IsPlanetsOpen());
		return true;
	});
	Add(TEXT("live"), G, TEXT("action"), TEXT("action? text? name?"),
		TEXT("联机房间（同一颗星球上此刻的人：主人和他同意过的访客）：action=status（默认）房间、在线的人（位置、在干什么、离你多远、开的车、"
			"最后一次更新多久前）和最近的聊天；say text=… 说话（/挥手 这样的也行）；chat 打开 / 关上聊天框；emote name=挥手/鼓掌/比心/鞠躬/跳舞；"
			"goto name=… 传送到 TA 身边；follow name=… 跟着 TA 走；stop 不跟了"), [](FCtx& C)
	{
		const FString Action = C.Str(TEXT("action"), TEXT("status"));
		if (Action == TEXT("say"))
		{
			const FString Said = C.Str(TEXT("text"));
			if (Said.TrimStartAndEnd().IsEmpty()) return C.Fail(TEXT("要 text"));
			if (C.Me->GetLiveState() == 0) return C.Fail(TEXT("还没联机，或者不在任何房间里"));
			C.Me->SayLive(Said);
			C.Out->SetStringField(TEXT("sent"), Said);
		}
		else if (Action == TEXT("chat"))
		{
			if (C.Me->IsLiveChatOpen()) C.Me->CloseLiveChat();
			else C.Me->OpenLiveChat();
		}
		else if (Action == TEXT("emote"))
		{
			const int32 E = APlanetCharacter::FindLiveEmote(C.Str(TEXT("name")));
			if (E == INDEX_NONE) return C.Fail(TEXT("name 是 挥手/wave、鼓掌/clap、比心/heart、鞠躬/bow、跳舞/dance"));
			if (!C.Me->StartEmote(E, true)) return C.Fail(TEXT("现在做不了（在车上、水里、空中或坐着）"));
			C.Out->SetStringField(TEXT("emote"), APlanetCharacter::LiveEmoteWord(E));
		}
		else if (Action == TEXT("goto"))
		{
			if (!C.Me->GoToLivePlayer(C.Str(TEXT("name")))) return C.Fail(TEXT("没有这个人（看 players）"));
		}
		else if (Action == TEXT("follow"))
		{
			const FString Name = C.Str(TEXT("name"));
			if (!C.Me->FindLivePlayer(Name)) return C.Fail(TEXT("没有这个人（看 players）"));
			if (C.Me->GetLiveFollow() != Name) C.Me->FollowLive(Name);
		}
		else if (Action == TEXT("stop"))
		{
			C.Me->FollowLive(FString());
		}
		else if (Action != TEXT("status"))
		{
			return C.Fail(TEXT("action 是 status / say / chat / emote / goto / follow / stop"));
		}
		const int32 State = C.Me->GetLiveState();
		C.Out->SetStringField(TEXT("state"), State == 2 ? TEXT("in_room") : State == 1 ? TEXT("connecting") : TEXT("offline"));
		C.Out->SetStringField(TEXT("room"), C.Me->GetLiveRoom());
		C.Out->SetBoolField(TEXT("chat_open"), C.Me->IsLiveChatOpen());
		if (!C.Me->GetLiveFollow().IsEmpty()) C.Out->SetStringField(TEXT("following"), C.Me->GetLiveFollow());
		if (C.Me->GetEmote() >= 0) C.Out->SetStringField(TEXT("emote"), APlanetCharacter::LiveEmoteWord(C.Me->GetEmote()));
		C.Out->SetNumberField(TEXT("others_ms_per_frame"), FMath::RoundToFloat(float(APlanetCharacter::GetLiveCostMs()) * 1000.f) / 1000.f);
		TArray<APlanetCharacter::FLivePlayer> Players;
		C.Me->GetLivePlayers(Players);
		TArray<TSharedPtr<FJsonValue>> Arr;
		for (const APlanetCharacter::FLivePlayer& P : Players)
		{
			if (P.bMe) continue;
			TSharedPtr<FJsonObject> O = MakeShared<FJsonObject>();
			O->SetStringField(TEXT("name"), P.Name);
			O->SetStringField(TEXT("doing"), P.Doing);
			if (!P.Vehicle.IsEmpty()) O->SetStringField(TEXT("vehicle"), P.Vehicle);
			O->SetNumberField(TEXT("distance_m"), FMath::RoundToFloat(P.Distance * 10.f) / 10.f);
			O->SetNumberField(TEXT("age_s"), FMath::RoundToFloat(float(P.Age) * 100.f) / 100.f);
			if (P.Body)
			{
				const FVector L = P.Body->GetActorLocation();
				O->SetArrayField(TEXT("position"), { MakeShared<FJsonValueNumber>(FMath::RoundToFloat(L.X)), MakeShared<FJsonValueNumber>(FMath::RoundToFloat(L.Y)), MakeShared<FJsonValueNumber>(FMath::RoundToFloat(L.Z)) });
			}
			if (!P.Bubble.IsEmpty()) O->SetStringField(TEXT("saying"), P.Bubble);
			Arr.Add(MakeShared<FJsonValueObject>(O));
		}
		C.Out->SetArrayField(TEXT("players"), Arr);
		TArray<TSharedPtr<FJsonValue>> Chat;
		const TArray<APlanetCharacter::FLiveChatLine>& Lines = C.Me->GetLiveChat();
		for (int32 i = FMath::Max(0, Lines.Num() - 12); i < Lines.Num(); ++i)
		{
			Chat.Add(MakeShared<FJsonValueString>(Lines[i].bSystem ? FString::Printf(TEXT("· %s"), *Lines[i].Text) : FString::Printf(TEXT("%s：%s"), *Lines[i].Name, *Lines[i].Text)));
		}
		C.Out->SetArrayField(TEXT("chat"), Chat);
		const FVector Me = C.Me->GetActorLocation();
		C.Out->SetArrayField(TEXT("my_position"), { MakeShared<FJsonValueNumber>(FMath::RoundToFloat(Me.X)), MakeShared<FJsonValueNumber>(FMath::RoundToFloat(Me.Y)), MakeShared<FJsonValueNumber>(FMath::RoundToFloat(Me.Z)) });
		return true;
	});
	Add(TEXT("online"), G, TEXT("action"), TEXT("action? server? password? name? owner? pid? message? id? decision? text?"),
		TEXT("联机（等于 星球 面板）：action=status（默认）看联机状态、申请和上一个异步结果；signin server=… password=… 联机（没有这个名字就建账号）；signout；"
			"find name=… 找人和他的星球；request owner=… pid=… message=… 申请拜访；decide id=… decision=approve/deny/revoke/cancel；"
			"visit owner=… pid=… 下载并去拜访；home 结束拜访回家；note text=… 在正在拜访的星球留言；notes 读现在这颗星球的留言簿；refresh；upload 把所有星球传上去。"
			"网络请求是异步的：过一会儿用 action=status 看 last（上一个结果）"), [](FCtx& C)
	{
		static TSharedPtr<FJsonObject> Last = MakeShared<FJsonObject>();
		auto Remember = [](const FString& What, bool bOk, const FString& Why, TSharedPtr<FJsonObject> Extra = nullptr)
		{
			TSharedPtr<FJsonObject> J = Extra.IsValid() ? Extra : MakeShared<FJsonObject>();
			J->SetStringField(TEXT("what"), What);
			J->SetBoolField(TEXT("ok"), bOk);
			if (!Why.IsEmpty()) J->SetStringField(TEXT("error"), Why);
			Last = J;
		};
		if (!PlanetUser::IsLoggedIn()) return C.Fail(TEXT("先登录"));
		const FString Action = C.Str(TEXT("action"), TEXT("status"));
		auto Pending = [&C](const FString& What)
		{
			Last = MakeShared<FJsonObject>();
			Last->SetStringField(TEXT("what"), What);
			Last->SetBoolField(TEXT("pending"), true);
			C.Out->SetStringField(TEXT("sent"), What);
		};
		if (Action == TEXT("signin"))
		{
			if (C.Has(TEXT("server")))
			{
				FString Why;
				if (!PlanetOnline::SetServer(C.Str(TEXT("server")), Why)) return C.Fail(Why);
			}
			Pending(TEXT("signin"));
			PlanetOnline::SignIn(C.Str(TEXT("password")), true, [Remember](const PlanetOnline::FResult& R)
			{
				Remember(TEXT("signin"), R.bOk, R.Error);
				if (R.bOk) PlanetOnline::UploadAll();
			});
		}
		else if (Action == TEXT("signout")) PlanetOnline::SignOut();
		else if (Action == TEXT("find"))
		{
			Pending(TEXT("find"));
			PlanetOnline::FindPlayer(C.Str(TEXT("name")), [Remember](bool bOk, const FString& Why, const FString& Owner, const TArray<PlanetOnline::FTheirPlanet>& List)
			{
				TSharedPtr<FJsonObject> J = MakeShared<FJsonObject>();
				J->SetStringField(TEXT("owner"), Owner);
				TArray<TSharedPtr<FJsonValue>> Arr;
				for (const PlanetOnline::FTheirPlanet& P : List)
				{
					TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
					O->SetStringField(TEXT("pid"), P.Pid);
					O->SetStringField(TEXT("name"), P.Name);
					O->SetStringField(TEXT("status"), P.Status);
					O->SetNumberField(TEXT("visit_id"), P.VisitId);
					Arr.Add(MakeShared<FJsonValueObject>(O));
				}
				J->SetArrayField(TEXT("planets"), Arr);
				Remember(TEXT("find"), bOk, Why, J);
			});
		}
		else if (Action == TEXT("request"))
		{
			Pending(TEXT("request"));
			PlanetOnline::RequestVisit(C.Str(TEXT("owner")), C.Str(TEXT("pid")), C.Str(TEXT("message")), [Remember](const PlanetOnline::FResult& R) { Remember(TEXT("request"), R.bOk, R.Error); });
		}
		else if (Action == TEXT("decide"))
		{
			Pending(TEXT("decide"));
			PlanetOnline::Decide(int32(C.Num(TEXT("id"), 0)), C.Str(TEXT("decision")), [Remember](const PlanetOnline::FResult& R) { Remember(TEXT("decide"), R.bOk, R.Error); });
		}
		else if (Action == TEXT("visit"))
		{
			C.Me->VisitPlanet(C.Str(TEXT("owner")), C.Str(TEXT("pid")));
			C.Out->SetStringField(TEXT("sent"), TEXT("visit"));
		}
		else if (Action == TEXT("home")) C.Me->LeaveVisit();
		else if (Action == TEXT("note"))
		{
			if (!PlanetUser::IsVisiting()) return C.Fail(TEXT("只能在拜访别人的星球时留言"));
			Pending(TEXT("note"));
			const PlanetUser::FVisit V = PlanetUser::GetVisit();
			PlanetOnline::AddNote(V.Owner, V.Pid, C.Str(TEXT("text")), [Remember](const PlanetOnline::FResult& R) { Remember(TEXT("note"), R.bOk, R.Error); });
		}
		else if (Action == TEXT("notes"))
		{
			Pending(TEXT("notes"));
			const bool bV = PlanetUser::IsVisiting();
			const FString Owner = bV ? PlanetUser::GetVisit().Owner : PlanetUser::GetName();
			const FString Pid = bV ? PlanetUser::GetVisit().Pid : PlanetUser::CurrentPlanet().Id;
			PlanetOnline::GetNotes(Owner, Pid, [Remember](bool bOk, const FString& Why, const TArray<PlanetOnline::FNote>& Notes)
			{
				TSharedPtr<FJsonObject> J = MakeShared<FJsonObject>();
				TArray<TSharedPtr<FJsonValue>> Arr;
				for (const PlanetOnline::FNote& N : Notes)
				{
					TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
					O->SetStringField(TEXT("author"), N.Author);
					O->SetStringField(TEXT("text"), N.Text);
					Arr.Add(MakeShared<FJsonValueObject>(O));
				}
				J->SetArrayField(TEXT("notes"), Arr);
				Remember(TEXT("notes"), bOk, Why, J);
			});
		}
		else if (Action == TEXT("refresh")) PlanetOnline::Refresh();
		else if (Action == TEXT("upload")) PlanetOnline::UploadAll();
		else if (Action != TEXT("status")) return C.Fail(TEXT("action 不认识（见 help online）"));

		C.Out->SetBoolField(TEXT("signed_in"), PlanetOnline::IsSignedIn());
		C.Out->SetStringField(TEXT("server"), PlanetOnline::GetServer());
		C.Out->SetStringField(TEXT("status"), PlanetOnline::GetStatus());
		C.Out->SetBoolField(TEXT("busy"), PlanetOnline::IsBusy());
		C.Out->SetBoolField(TEXT("visiting"), PlanetUser::IsVisiting());
		auto Reqs = [](const TArray<PlanetOnline::FRequest>& In)
		{
			TArray<TSharedPtr<FJsonValue>> Arr;
			for (const PlanetOnline::FRequest& R : In)
			{
				TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
				O->SetNumberField(TEXT("id"), R.Id);
				O->SetStringField(TEXT("who"), R.Who);
				O->SetStringField(TEXT("pid"), R.Pid);
				O->SetStringField(TEXT("planet"), R.Planet);
				O->SetStringField(TEXT("status"), R.Status);
				if (!R.Message.IsEmpty()) O->SetStringField(TEXT("message"), R.Message);
				Arr.Add(MakeShared<FJsonValueObject>(O));
			}
			return Arr;
		};
		C.Out->SetArrayField(TEXT("incoming"), Reqs(PlanetOnline::Incoming()));
		C.Out->SetArrayField(TEXT("outgoing"), Reqs(PlanetOnline::Outgoing()));
		if (Last.IsValid() && Action == TEXT("status")) C.Out->SetObjectField(TEXT("last"), Last);
		C.Out->SetStringField(TEXT("panel_status"), C.Me->GetPlanetsStatus());
		return true;
	});
	Add(TEXT("click"), G, TEXT("x y"), TEXT("x? y? button?"),
		TEXT("模拟鼠标在画面上点一下（走 Slate，和真点一样：会点到文字框、按钮或者 3D 画面）：x、y 是画面像素坐标，不给就是画面中心；button = left（默认）/ right"), [](FCtx& C)
	{
		UGameViewportClient* VC = C.World->GetGameViewport();
		TSharedPtr<SViewport> VW = VC ? VC->GetGameViewportWidget() : nullptr;
		if (!VW.IsValid() || !FSlateApplication::IsInitialized()) return C.Fail(TEXT("没有游戏画面"));
		int32 PX = 0, PY = 0;
		C.PC->GetViewportSize(PX, PY);
		const FVector2D Pixel(C.Num(TEXT("x"), PX * 0.5), C.Num(TEXT("y"), PY * 0.5));
		const FGeometry& Geo = VW->GetCachedGeometry();
		const FVector2D LocalSize = FVector2D(Geo.GetLocalSize());
		const FVector2D Local(Pixel.X * LocalSize.X / FMath::Max(PX, 1), Pixel.Y * LocalSize.Y / FMath::Max(PY, 1));
		const FVector2D Abs = FVector2D(Geo.LocalToAbsolute(Local));
		const FKey Button = C.Str(TEXT("button"), TEXT("left")) == TEXT("right") ? EKeys::RightMouseButton : EKeys::LeftMouseButton;
		FSlateApplication& App = FSlateApplication::Get();
		const FPointerEvent Move(App.CursorPointerIndex, Abs, Abs, TSet<FKey>(), EKeys::Invalid, 0.f, FModifierKeysState());
		App.ProcessMouseMoveEvent(Move);
		const FPointerEvent Down(App.CursorPointerIndex, Abs, Abs, TSet<FKey>({ Button }), Button, 0.f, FModifierKeysState());
		App.ProcessMouseButtonDownEvent(nullptr, Down);
		// Let go a moment later, so the game sees a whole frame with the button down
		FTimerHandle Handle;
		C.World->GetTimerManager().SetTimer(Handle, [Abs, Button]()
		{
			if (!FSlateApplication::IsInitialized()) return;
			FSlateApplication& A = FSlateApplication::Get();
			A.ProcessMouseButtonUpEvent(FPointerEvent(A.CursorPointerIndex, Abs, Abs, TSet<FKey>(), Button, 0.f, FModifierKeysState()));
		}, 0.08f, false);
		C.Out->SetNumberField(TEXT("x"), Pixel.X);
		C.Out->SetNumberField(TEXT("y"), Pixel.Y);
		return true;
	});
	Add(TEXT("cvar"), G, TEXT("name"), TEXT("name value?"),
		TEXT("读或改游戏自己的调试变量（只认 tp. 开头的，比如 tp.MoonLight 月光亮度、tp.MoonGlow 月亮亮度、tp.MobileSkyNight）：不给 value 就是读"), [](FCtx& C)
	{
		const FString Name = C.Str(TEXT("name")).TrimStartAndEnd();
		if (!Name.StartsWith(TEXT("tp."))) return C.Fail(TEXT("只能读写 tp. 开头的变量"));
		IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(*Name);
		if (!V) return C.Fail(FString::Printf(TEXT("没有变量「%s」"), *Name));
		if (C.Has(TEXT("value"))) V->Set(*C.Str(TEXT("value")), ECVF_SetByConsole);
		C.Out->SetStringField(TEXT("name"), Name);
		C.Out->SetStringField(TEXT("value"), V->GetString());
		return true;
	});
	Add(TEXT("mouse"), G, TEXT("dx dy"), TEXT("dx? dy?"),
		TEXT("模拟移动鼠标：dx 向右、dy 向上（10 左右是一小段）。平时是转视角；观察举在眼前的小物件时是转动它"), [](FCtx& C)
	{
		// The look mapping negates Y, so "up" arrives as a negative value
		C.Me->Look(FInputActionValue(FVector2D(C.Num(TEXT("dx"), 0.0), -C.Num(TEXT("dy"), 0.0))));
		return true;
	});
	Add(TEXT("wheel"), G, TEXT("steps"), TEXT("steps"), TEXT("模拟滚轮：正数向前滚（拉近），负数向后。观察物件时调远近，拿着东西时调伸手的距离，平时是镜头缩放"), [](FCtx& C)
	{
		const int32 N = FMath::Clamp(FMath::RoundToInt32(float(C.Num(TEXT("steps"), 1.0))), -30, 30);
		for (int32 i = 0; i < FMath::Abs(N); ++i) C.Me->Zoom(FInputActionValue(N > 0 ? 1.f : -1.f));
		C.Out->SetNumberField(TEXT("steps"), N);
		return true;
	});

	// ---------------------------------------------------------------- 传送塔和时间
	G = TEXT("传送塔和时间");
	Add(TEXT("waypoints"), G, TEXT(""), TEXT(""), TEXT("所有传送塔：id、名字、类型、点亮没有、位置和距离"), [](FCtx& C)
	{
		TArray<TSharedPtr<FJsonValue>> Arr;
		for (APlanetWaypoint* W : C.Me->Waypoints)
		{
			if (!W) continue;
			FJson E = NewJson();
			E->SetStringField(TEXT("id"), W->GetId());
			E->SetStringField(TEXT("name"), W->GetPlaceName());
			E->SetStringField(TEXT("kind"), W->GetKind());
			E->SetBoolField(TEXT("unlocked"), W->IsActive());
			E->SetNumberField(TEXT("distance_m"), Rnd(FVector::Dist(W->GetActorLocation(), C.Me->GetActorLocation()) / 100.0, 10));
			E->SetObjectField(TEXT("position"), PosJson(C.Planet, W->GetActorLocation()));
			AddObj(Arr, E);
		}
		C.Out->SetArrayField(TEXT("waypoints"), Arr);
		return true;
	});
	Add(TEXT("boat_route"), G, TEXT(""), TEXT("lat? lon? position?"), TEXT("船能走的水路：从船现在的位置到 lat/lon 或 position（不给 = 船能开到的最远的水面），每隔约 6 米一个点；reachable=false 表示开不过去"), [](FCtx& C)
	{
		APlanetBoat* Boat = C.Planet->GetBoat();
		if (!Boat) return C.Fail(TEXT("这颗星球上没有船"));
		const FVector Ctr = C.Planet->GetPlanetCenter();
		const float R = C.Planet->GetRadius();
		FVector To = FVector::ZeroVector;
		bool bTo = false;
		if (C.Has(TEXT("lat")) && C.Has(TEXT("lon")))
		{
			const float La = FMath::DegreesToRadians(float(C.Num(TEXT("lat"), 0))), Lo = FMath::DegreesToRadians(float(C.Num(TEXT("lon"), 0)));
			To = FVector(FMath::Cos(La) * FMath::Cos(Lo), FMath::Cos(La) * FMath::Sin(Lo), FMath::Sin(La));
			bTo = true;
		}
		else if (C.Args.IsValid() && C.Args->HasTypedField<EJson::Array>(TEXT("position")))
		{
			const TArray<TSharedPtr<FJsonValue>>& A = C.Args->GetArrayField(TEXT("position"));
			if (A.Num() == 3) { To = (FVector(A[0]->AsNumber(), A[1]->AsNumber(), A[2]->AsNumber()) - Ctr).GetSafeNormal(); bTo = true; }
		}
		TArray<FVector> Dirs;
		bool bReached = false;
		if (!C.Planet->FindBoatRoute((Boat->GetActorLocation() - Ctr).GetSafeNormal(), bTo ? &To : nullptr, Dirs, bReached))
			return C.Fail(TEXT("船不在够深的水里"));
		double Len = 0.0;
		TArray<TSharedPtr<FJsonValue>> Pts;
		for (int32 i = 0; i < Dirs.Num(); ++i)
		{
			const FVector W = Ctr + Dirs[i] * R;
			if (i > 0) Len += FMath::Acos(FMath::Clamp(double(FVector::DotProduct(Dirs[i - 1], Dirs[i])), -1.0, 1.0)) * R / 100.0;
			Pts.Add(MakeShared<FJsonValueArray>(TArray<TSharedPtr<FJsonValue>>{ MakeShared<FJsonValueNumber>(Rnd(W.X, 10)), MakeShared<FJsonValueNumber>(Rnd(W.Y, 10)), MakeShared<FJsonValueNumber>(Rnd(W.Z, 10)) }));
		}
		C.Out->SetBoolField(TEXT("reachable"), bReached);
		C.Out->SetNumberField(TEXT("length_m"), Rnd(Len, 10));
		// Where the boat's own probes (ahead of the bow, both sides amidships) would touch bottom along the way
		{
			int32 Shallow = 0;
			TArray<TSharedPtr<FJsonValue>> Spots;
			for (int32 i = 1; i < Dirs.Num(); ++i)
			{
				const FVector A = Ctr + Dirs[i - 1] * R, B = Ctr + Dirs[i] * R;
				const FVector Up = Dirs[i];
				const FVector T = FVector::VectorPlaneProject(B - A, Up).GetSafeNormal();
				if (T.IsNearlyZero()) continue;
				const FVector S = FVector::CrossProduct(Up, T);
				for (float F = 0.f; F < 1.f; F += 0.25f)
				{
					const FVector P = FMath::Lerp(A, B, F);
					const float Dep = FMath::Min3(-C.Planet->GetGroundHeight(P + T * (APlanetBoat::HalfLength + 30.f)),
						-C.Planet->GetGroundHeight(P + T * APlanetBoat::HalfLength * 0.5f + S * APlanetBoat::HalfBeam),
						-C.Planet->GetGroundHeight(P + T * APlanetBoat::HalfLength * 0.5f - S * APlanetBoat::HalfBeam));
					if (Dep >= APlanetBoat::MinDepth) continue;
					++Shallow;
					if (Spots.Num() < 20)
					{
						FJson E = NewJson();
						E->SetNumberField(TEXT("depth_cm"), Rnd(Dep, 1));
						E->SetObjectField(TEXT("position"), PosJson(C.Planet, P));
						AddObj(Spots, E);
					}
				}
			}
			C.Out->SetNumberField(TEXT("aground_checks"), Shallow);
			C.Out->SetArrayField(TEXT("aground_spots"), Spots);
		}
		if (Dirs.Num()) C.Out->SetObjectField(TEXT("end"), PosJson(C.Planet, Ctr + Dirs.Last() * R));
		C.Out->SetArrayField(TEXT("points"), Pts);
		return true;
	});

	Add(TEXT("waterway_check"), G, TEXT(""), TEXT("max?"),
		TEXT("沿每条水道的中心线（每 2 米）用船自己的探测点（船头前方、船身中部左右两舷）量水深，两个方向都量；列出船会搁浅的地方（max = 最多列多少处，默认 40）"), [](FCtx& C)
	{
		const TArray<APlanetWorld::FWaterway>& Ways = C.Planet->GetWaterways();
		const FVector Ctr = C.Planet->GetPlanetCenter();
		const float R = C.Planet->GetRadius();
		const int32 Max = FMath::Clamp(int32(C.Num(TEXT("max"), 40)), 1, 500);
		const float Need = APlanetBoat::MinDepth;
		TArray<TSharedPtr<FJsonValue>> Bad;
		int32 NumBad = 0, NumPts = 0;
		float Worst = BIG_NUMBER;
		for (int32 w = 0; w < Ways.Num(); ++w)
		{
			const TArray<FVector>& Ds = Ways[w].Dirs;
			for (int32 i = 0; i < Ds.Num(); ++i)
			{
				const FVector P = Ctr + Ds[i] * R;
				const FVector Up = Ds[i];
				const FVector A = Ctr + Ds[FMath::Max(0, i - 1)] * R, B = Ctr + Ds[FMath::Min(Ds.Num() - 1, i + 1)] * R;
				const FVector T = FVector::VectorPlaneProject(B - A, Up).GetSafeNormal();
				if (T.IsNearlyZero()) continue;
				const FVector S = FVector::CrossProduct(Up, T);
				++NumPts;
				float Min = -C.Planet->GetGroundHeight(P);
				for (const float Dir : { 1.f, -1.f })
				{
					const FVector L = T * Dir;
					Min = FMath::Min(Min, -C.Planet->GetGroundHeight(P + L * (APlanetBoat::HalfLength + 30.f)));
					Min = FMath::Min(Min, -C.Planet->GetGroundHeight(P + L * APlanetBoat::HalfLength * 0.5f + S * APlanetBoat::HalfBeam));
					Min = FMath::Min(Min, -C.Planet->GetGroundHeight(P + L * APlanetBoat::HalfLength * 0.5f - S * APlanetBoat::HalfBeam));
				}
				Worst = FMath::Min(Worst, Min);
				if (Min >= Need) continue;
				++NumBad;
				if (Bad.Num() >= Max) continue;
				FJson E = NewJson();
				E->SetNumberField(TEXT("waterway"), w + 1);
				E->SetNumberField(TEXT("at"), Rnd(Ds.Num() > 1 ? double(i) / (Ds.Num() - 1) : 0.0, 1000));
				E->SetNumberField(TEXT("depth_cm"), Rnd(Min, 1));
				E->SetNumberField(TEXT("centre_depth_cm"), Rnd(-C.Planet->GetGroundHeight(P), 1));
				E->SetObjectField(TEXT("position"), PosJson(C.Planet, P));
				AddObj(Bad, E);
			}
		}
		C.Out->SetNumberField(TEXT("waterways"), Ways.Num());
		C.Out->SetNumberField(TEXT("points_checked"), NumPts);
		C.Out->SetNumberField(TEXT("too_shallow"), NumBad);
		C.Out->SetNumberField(TEXT("need_cm"), Need);
		C.Out->SetNumberField(TEXT("shallowest_cm"), NumPts ? Rnd(Worst, 1) : 0.0);
		C.Out->SetArrayField(TEXT("spots"), Bad);
		// How much of the water is too shallow for the boat (by area, ~2 m lattice)
		{
			const int32 N = 60000;
			const float Golden = PI * (3.f - FMath::Sqrt(5.f));
			int32 Bins[5] = { 0, 0, 0, 0, 0 };   // 0-30, 30-55, 55-100, 100-200, 200+ cm
			const float Edges[4] = { 30.f, Need, 100.f, 200.f };
			for (int32 i = 0; i < N; ++i)
			{
				const float Z = 1.f - 2.f * (i + 0.5f) / N, Rr = FMath::Sqrt(1.f - Z * Z);
				const FVector D(FMath::Cos(Golden * i) * Rr, FMath::Sin(Golden * i) * Rr, Z);
				const float Dep = -C.Planet->GetGroundHeight(Ctr + D * R);
				if (Dep <= 0.f) continue;
				int32 b = 0;
				while (b < 4 && Dep >= Edges[b]) ++b;
				++Bins[b];
			}
			FJson H = NewJson();
			H->SetNumberField(TEXT("0-30cm"), Bins[0]);
			H->SetNumberField(TEXT("30-55cm"), Bins[1]);
			H->SetNumberField(TEXT("55-100cm"), Bins[2]);
			H->SetNumberField(TEXT("100-200cm"), Bins[3]);
			H->SetNumberField(TEXT("200cm+"), Bins[4]);
			C.Out->SetObjectField(TEXT("water_depth_points"), H);
		}
		// Is all the water one piece for the boat? Water with room for the whole hull (clear = cm all round)
		for (const float Clear : { 100.f, float(C.Num(TEXT("clear"), 280.0)) })
		{
			TArray<int32> Sizes;
			TArray<FVector> Inside;
			C.Planet->BoatWaterBodies(Clear, Sizes, Inside);
			TArray<TSharedPtr<FJsonValue>> Arr;
			for (int32 b = 0; b < Sizes.Num() && b < 30; ++b)
			{
				if (Sizes[b] < 10) break;
				FJson E = NewJson();
				E->SetNumberField(TEXT("points"), Sizes[b]);
				E->SetObjectField(TEXT("position"), PosJson(C.Planet, Ctr + Inside[b] * R));
				AddObj(Arr, E);
			}
			C.Out->SetArrayField(FString::Printf(TEXT("bodies_clear_%d"), FMath::RoundToInt(Clear)), Arr);
		}
		return true;
	});
	Add(TEXT("waterways"), G, TEXT(""), TEXT("points?"), TEXT("水道：把所有海和湖连起来的人工河道，每条多长、两头和中间在哪（teleport target=waterway2 at=0.5 连船带过去）；points=true 再给出每条的中心线（每 2 米一个点）"), [](FCtx& C)
	{
		const TArray<APlanetWorld::FWaterway>& Ways = C.Planet->GetWaterways();
		const FVector Ctr = C.Planet->GetPlanetCenter();
		const float R = C.Planet->GetRadius();
		const bool bPoints = C.Bool(TEXT("points"), false);
		TArray<TSharedPtr<FJsonValue>> Arr;
		double Total = 0.0;
		for (int32 i = 0; i < Ways.Num(); ++i)
		{
			const TArray<FVector>& Ds = Ways[i].Dirs;
			FJson E = NewJson();
			E->SetNumberField(TEXT("index"), i + 1);
			E->SetNumberField(TEXT("length_m"), Rnd(Ways[i].Length / 100.0, 10));
			E->SetObjectField(TEXT("start"), PosJson(C.Planet, Ctr + Ds[0] * R));
			E->SetObjectField(TEXT("middle"), PosJson(C.Planet, Ctr + Ds[Ds.Num() / 2] * R));
			E->SetObjectField(TEXT("end"), PosJson(C.Planet, Ctr + Ds.Last() * R));
			if (bPoints)
			{
				TArray<TSharedPtr<FJsonValue>> Pts;
				for (const FVector& D : Ds)
				{
					const FVector W = Ctr + D * R;
					Pts.Add(MakeShared<FJsonValueArray>(TArray<TSharedPtr<FJsonValue>>{ MakeShared<FJsonValueNumber>(Rnd(W.X, 10)), MakeShared<FJsonValueNumber>(Rnd(W.Y, 10)), MakeShared<FJsonValueNumber>(Rnd(W.Z, 10)) }));
				}
				E->SetArrayField(TEXT("points"), Pts);
			}
			AddObj(Arr, E);
			Total += Ways[i].Length / 100.0;
		}
		C.Out->SetArrayField(TEXT("waterways"), Arr);
		C.Out->SetNumberField(TEXT("total_length_m"), Rnd(Total, 1));
		return true;
	});
	Add(TEXT("waypoint_unlock"), G, TEXT("target"), TEXT("target"), TEXT("点亮传送塔：target=塔的 id / 名字，或 all（全部）。会存档"), [](FCtx& C)
	{
		const FString T = C.Str(TEXT("target"));
		const bool bAll = OneOf(T, { TEXT("all"), TEXT("全部") });
		const int32 Idx = bAll ? INDEX_NONE : ResolveWaypoint(C, T);
		if (!bAll && Idx == INDEX_NONE) return C.Fail(FString::Printf(TEXT("没有叫「%s」的传送塔（用 waypoints 看列表）"), *T));
		int32 Lit = 0;
		TArray<APlanetWaypoint*> All;
		for (int32 i = 0; i < C.Me->Waypoints.Num(); ++i)
		{
			APlanetWaypoint* W = C.Me->Waypoints[i];
			if (!W) continue;
			All.Add(W);
			if ((bAll || i == Idx) && !W->IsActive()) { W->SetActive(true, true); ++Lit; }
		}
		APlanetWaypoint::SaveUnlocked(All);
		C.Out->SetNumberField(TEXT("newly_unlocked"), Lit);
		return true;
	});
	Add(TEXT("map"), G, TEXT("open"), TEXT("open? select?"), TEXT("打开 / 关闭星图（不给 open 就切换）。select=传送塔的 id 或名字：打开星图并把星球转到那座塔"), [](FCtx& C)
	{
		const int32 Sel = C.Has(TEXT("select")) ? ResolveWaypoint(C, C.Str(TEXT("select"))) : INDEX_NONE;
		if (C.Has(TEXT("select")) && Sel == INDEX_NONE) return C.Fail(FString::Printf(TEXT("没有叫「%s」的传送塔（用 waypoints 看列表）"), *C.Str(TEXT("select"))));
		const bool bWant = Sel != INDEX_NONE || C.Bool(TEXT("open"), !C.Me->bMapOpen);
		if (bWant != C.Me->bMapOpen) C.Me->ToggleMap();
		if (Sel != INDEX_NONE) C.Me->SelectWaypoint(Sel, true);
		C.Out->SetBoolField(TEXT("map_open"), C.Me->bMapOpen);
		return true;
	});
	Add(TEXT("time"), G, TEXT(""), TEXT(""), TEXT("现在的时间：天空跟随哪座城市、当地时间、太阳高度、夜晚程度"), [](FCtx& C)
	{
		C.Out->SetObjectField(TEXT("time"), TimeJson(C));
		return true;
	});
	Add(TEXT("style"), G, TEXT("name"), TEXT("name? ink? ink_width? bands? step? ambient? saturation? exposure?"),
		TEXT("画风：name=toon（卡通：色块明暗 + 描边）或 real（写实），不给就切换，会存档。微调卡通画风（不存档）：ink 描边浓淡 0–1、ink_width 描边粗细、bands 色块强度 0–1、step 每级明暗差几档、ambient 阴影有多亮（天光强度）、saturation 色彩浓度、exposure 整体亮度（档）"), [](FCtx& C)
	{
		if (C.Has(TEXT("name")))
		{
			const FString Name = C.Str(TEXT("name"));
			if (OneOf(Name, { TEXT("toon"), TEXT("cartoon"), TEXT("卡通"), TEXT("动画") })) C.Planet->SetToonStyle(true);
			else if (OneOf(Name, { TEXT("real"), TEXT("realistic"), TEXT("写实") })) C.Planet->SetToonStyle(false);
			else if (OneOf(Name, { TEXT("toggle"), TEXT("切换") })) C.Planet->SetToonStyle(!C.Planet->IsToonStyle());
			else return C.Fail(FString::Printf(TEXT("没有画风「%s」（toon 卡通 / real 写实）"), *Name));
		}
		// every other number is a parameter of the cartoon pass, by its name in M_Toon (snake_case or as written)
		bool bTuned = false;
		FJson Params = NewJson();
		for (const auto& Arg : C.Args->Values)
		{
			if (Arg.Key == TEXT("name")) continue;
			double V = 0.0;
			if (!Arg.Value.IsValid() || !Arg.Value->TryGetNumber(V))
			{
				if (!Arg.Value.IsValid() || !FCString::IsNumeric(*Arg.Value->AsString())) return C.Fail(FString::Printf(TEXT("%s 要给一个数"), *Arg.Key));
				V = FCString::Atod(*Arg.Value->AsString());
			}
			FString Param;
			bool bUp = true;
			for (const TCHAR Ch : Arg.Key)
			{
				if (Ch == TEXT('_')) { bUp = true; continue; }
				Param.AppendChar(bUp ? FChar::ToUpper(Ch) : Ch);
				bUp = false;
			}
			if (!C.Planet->SetToonParam(*Param, float(V))) return C.Fail(FString::Printf(TEXT("卡通画风没有参数「%s」"), *Arg.Key));
			Params->SetNumberField(Arg.Key, V);
			bTuned = true;
		}
		if (!C.Has(TEXT("name")) && !bTuned) C.Planet->SetToonStyle(!C.Planet->IsToonStyle());
		C.Out->SetStringField(TEXT("style"), C.Planet->IsToonStyle() ? TEXT("toon") : TEXT("real"));
		if (bTuned) C.Out->SetObjectField(TEXT("tuned"), Params);
		return true;
	});

	Add(TEXT("sound"), G, TEXT("volume"), TEXT("volume? mute? recent?"),
		TEXT("声音：volume=总音量 0–1，mute=true/false 静音，都会存档；不给参数就只看状态。返回最近播放的音效（recent 条，默认 12）和正在响的循环声（风、海浪、引擎……）"), [](FCtx& C)
	{
		if (C.Has(TEXT("volume"))) PlanetAudio::SetVolume(C.Me, float(C.Num(TEXT("volume"), 0.8)));
		if (C.Has(TEXT("mute"))) PlanetAudio::SetMuted(C.Me, C.Bool(TEXT("mute"), false));
		C.Out->SetNumberField(TEXT("volume"), Rnd(PlanetAudio::GetVolume(C.Me), 100));
		C.Out->SetBoolField(TEXT("muted"), PlanetAudio::IsMuted(C.Me));
		C.Out->SetBoolField(TEXT("audio_device"), PlanetAudio::HasDevice(C.Me));
		const double Now = C.Me->GetWorld()->GetTimeSeconds();
		const TArray<PlanetAudio::FRecent>& R = PlanetAudio::GetRecent();
		const int32 Want = FMath::Clamp(int32(C.Num(TEXT("recent"), 12)), 0, 64);
		TArray<TSharedPtr<FJsonValue>> Arr;
		for (int32 i = FMath::Max(0, R.Num() - Want); i < R.Num(); ++i)
		{
			FJson E = NewJson();
			E->SetStringField(TEXT("name"), R[i].Name);
			E->SetNumberField(TEXT("seconds_ago"), Rnd(Now - R[i].Time, 10));
			E->SetNumberField(TEXT("volume"), Rnd(R[i].Volume, 100));
			if (!R[i].b2D) E->SetNumberField(TEXT("distance_m"), Rnd(FVector::Dist(R[i].At, C.Me->GetActorLocation()) / 100.0, 10));
			Arr.Add(MakeShared<FJsonValueObject>(E));
		}
		C.Out->SetArrayField(TEXT("recent"), Arr);
		TArray<TPair<FString, float>> Loops;
		PlanetAudio::GetActiveLoops(Loops);
		TArray<TSharedPtr<FJsonValue>> LArr;
		for (const TPair<FString, float>& L : Loops)
		{
			FJson E = NewJson();
			E->SetStringField(TEXT("name"), L.Key);
			E->SetNumberField(TEXT("volume"), Rnd(L.Value, 100));
			LArr.Add(MakeShared<FJsonValueObject>(E));
		}
		C.Out->SetArrayField(TEXT("loops"), LArr);
		return true;
	});

	Add(TEXT("clock"), G, TEXT("city"), TEXT("city"), TEXT("让天空跟随某座城市的真实时间：city=城市英文名或中文名（见 cities），local = 这台电脑的时间。会存档"), [](FCtx& C)
	{
		const FString City = C.Str(TEXT("city"));
		if (City.IsEmpty()) return C.Fail(TEXT("需要参数 city（用 cities 看列表，local = 本机时间）"));
		int32 Idx = INDEX_NONE;
		if (!OneOf(City, { TEXT("local"), TEXT("本机"), TEXT("本机时间") }))
		{
			Idx = PlanetClock::FindCity(City);
			const TArray<FPlanetCity>& Cities = PlanetClock::Cities();
			for (int32 i = 0; i < Cities.Num() && Idx == INDEX_NONE; ++i)
			{
				if (City.Equals(Cities[i].Key, ESearchCase::IgnoreCase) || City == Cities[i].Name) Idx = i;
			}
			if (Idx == INDEX_NONE) return C.Fail(FString::Printf(TEXT("没有城市「%s」（用 cities 看列表）"), *City));
		}
		C.Planet->SetClockCity(Idx);
		C.Out->SetObjectField(TEXT("time"), TimeJson(C));
		return true;
	});
	Add(TEXT("god"), G, TEXT("say"), TEXT("say? offline? open?"),
		TEXT("和世界对话（等于在 Y / 对话 框里说话）：say=要说的话，offline=true 不用大模型、只用关键词理解；open=true/false 打开或收起对话框。大模型（Claude、硅基流动或其他 AI）的回答是异步的，查地点的中间步骤也会一句句出现，用 god_state 看结果"), [](FCtx& C)
	{
		if (C.Has(TEXT("open")) && C.Bool(TEXT("open"), true) != C.Me->IsGodOpen()) C.Me->ToggleGod();
		const FString Say = C.Str(TEXT("say"));
		if (!Say.IsEmpty())
		{
			if (PlanetGod::LooksLikeKey(Say) || Say.StartsWith(TEXT("sk-"))) return C.Fail(TEXT("钥匙请在游戏的对话框里自己输入，不经过 API"));
			C.Me->GodSay(Say, C.Bool(TEXT("offline"), false));
		}
		C.Out->SetBoolField(TEXT("busy"), C.Me->IsGodBusy());
		const TArray<FString>& Lines = C.Me->GetGodLines();
		C.Out->SetStringField(TEXT("last"), Lines.Num() ? Lines.Last() : FString());
		return true;
	});
	Add(TEXT("settings"), G, TEXT("provider"), TEXT("open? provider? preset? url? model? test?"),
		TEXT("用户设置（等于按 O / 菜单 → 用户设置）：open=true/false 打开或关上面板；provider=siliconflow / claude / custom（其他 AI：任何 OpenAI 兼容的服务）/ offline 选许愿用的大模型；"
			"preset=DeepSeek / 通义千问 / Kimi / 智谱 / 豆包 / OpenAI / Gemini / OpenRouter / Ollama（本机）选其他 AI 的一家（填好地址，切到 custom）；url=其他 AI 的地址（https，本机或局域网可以 http）；"
			"model=模型名（空字符串 = 默认）；test=true 测试连接（异步，再调一次 settings 看 status）。钥匙只能在游戏里自己粘贴，不经过 API"), [](FCtx& C)
	{
		if (C.Has(TEXT("key")) || C.Has(TEXT("api_key"))) return C.Fail(TEXT("钥匙请在游戏的用户设置里自己粘贴，不经过 API"));
		if (C.Has(TEXT("open")) && C.Bool(TEXT("open"), true) != C.Me->IsSettingsOpen()) C.Me->ToggleSettings();
		if (C.Has(TEXT("provider")))
		{
			const FString P = C.Str(TEXT("provider")).ToLower();
			if (P == TEXT("siliconflow") || P == TEXT("硅基流动")) PlanetGod::SetProvider(EGodProvider::SiliconFlow);
			else if (P == TEXT("claude")) PlanetGod::SetProvider(EGodProvider::Claude);
			else if (P == TEXT("offline") || P == TEXT("none") || P == TEXT("不用")) PlanetGod::SetProvider(EGodProvider::Offline);
			else if (P == TEXT("custom") || P == TEXT("其他") || P == TEXT("其他 ai") || P == TEXT("openai-compatible")) PlanetGod::SetProvider(EGodProvider::Custom);
			else return C.Fail(TEXT("provider 只能是 siliconflow / claude / custom / offline"));
		}
		if (C.Has(TEXT("preset")))
		{
			const FString Want = C.Str(TEXT("preset"));
			int32 Found = INDEX_NONE;
			for (int32 i = 0; i < PlanetGod::Presets().Num(); ++i) if (FString(PlanetGod::Presets()[i].Name).StartsWith(Want, ESearchCase::IgnoreCase)) { Found = i; break; }
			if (Found == INDEX_NONE) return C.Fail(TEXT("没有这一家：DeepSeek / 通义千问 / Kimi / 智谱 / 豆包 / OpenAI / Gemini / OpenRouter / Ollama"));
			PlanetGod::ApplyPreset(Found);
		}
		if (C.Has(TEXT("url")))
		{
			FString Err;
			if (!PlanetGod::SetCustomUrl(C.Str(TEXT("url")), Err)) return C.Fail(Err);
			PlanetGod::SetProvider(EGodProvider::Custom);
		}
		if (C.Has(TEXT("model"))) PlanetGod::SetModelFor(PlanetGod::GetProvider(), C.Str(TEXT("model")));
		if (C.Bool(TEXT("test"), false)) C.Me->TestModelConnection();
		const EGodProvider P = PlanetGod::GetProvider();
		C.Out->SetBoolField(TEXT("open"), C.Me->IsSettingsOpen());
		C.Out->SetStringField(TEXT("provider"), P == EGodProvider::Offline ? TEXT("offline") : P == EGodProvider::Claude ? TEXT("claude") : P == EGodProvider::Custom ? TEXT("custom") : TEXT("siliconflow"));
		C.Out->SetStringField(TEXT("provider_label"), PlanetGod::ProviderLabel(P));
		if (P == EGodProvider::Custom) C.Out->SetStringField(TEXT("url"), PlanetGod::GetCustomUrl());
		C.Out->SetStringField(TEXT("model"), PlanetGod::GetModelFor(P));
		C.Out->SetStringField(TEXT("default_model"), P == EGodProvider::Offline ? FString() : PlanetGod::DefaultModel(P));
		C.Out->SetBoolField(TEXT("has_key"), !PlanetGod::GetKeyFor(P).IsEmpty());
		C.Out->SetStringField(TEXT("key"), PlanetGod::KeyHint(P));
		C.Out->SetBoolField(TEXT("testing"), C.Me->IsSettingsTesting());
		C.Out->SetStringField(TEXT("status"), C.Me->GetSettingsStatus());
		return true;
	});
	Add(TEXT("god_state"), G, TEXT(""), TEXT("lines?"), TEXT("和世界对话的状态：最近的对话、是否在等大模型、有没有钥匙（只说有没有）、用的哪家和哪个模型、存下来的改动"), [](FCtx& C)
	{
		C.Out->SetBoolField(TEXT("open"), C.Me->IsGodOpen());
		C.Out->SetBoolField(TEXT("busy"), C.Me->IsGodBusy());
		C.Out->SetBoolField(TEXT("has_key"), PlanetGod::HasApiKey());
		C.Out->SetStringField(TEXT("provider"), PlanetGod::HasApiKey() ? PlanetGod::GetProviderName() : FString(TEXT("offline")));
		C.Out->SetStringField(TEXT("model"), PlanetGod::GetModel());
		{
			TArray<TSharedPtr<FJsonValue>> Pl;
			for (const PlanetGod::FSavedPlace& Sp : PlanetGod::GetPlaces())
			{
				TSharedRef<FJsonObject> J = MakeShared<FJsonObject>();
				J->SetStringField(TEXT("name"), Sp.Name);
				J->SetNumberField(TEXT("lat"), FMath::RoundToDouble(Sp.Lat * 1000.0) / 1000.0);
				J->SetNumberField(TEXT("lon"), FMath::RoundToDouble(Sp.Lon * 1000.0) / 1000.0);
				Pl.Add(MakeShared<FJsonValueObject>(J));
			}
			C.Out->SetArrayField(TEXT("places"), Pl);
		}
		const TArray<FString>& Lines = C.Me->GetGodLines();
		TArray<TSharedPtr<FJsonValue>> Arr;
		const int32 Want = FMath::Clamp(int32(C.Num(TEXT("lines"), 8)), 1, 40);
		for (int32 i = FMath::Max(0, Lines.Num() - Want); i < Lines.Num(); ++i) Arr.Add(MakeShared<FJsonValueString>(Lines[i]));
		C.Out->SetArrayField(TEXT("lines"), Arr);
		TArray<TSharedPtr<FJsonValue>> Ed;
		for (const APlanetWorld::FGodEdit& E : C.Planet->GetGodEdits())
		{
			FJson J = NewJson();
			J->SetNumberField(TEXT("batch"), E.Batch);
			J->SetStringField(TEXT("op"), E.Op);
			J->SetStringField(TEXT("kind"), E.Kind);
			J->SetObjectField(TEXT("at"), PosJson(C.Planet, C.Planet->GetSurfacePoint(E.Dir)));
			if (E.Op == TEXT("terrain")) J->SetNumberField(TEXT("height_m"), Rnd(E.HeightCm / 100.0, 10));
			if (E.RadiusCm > 0.f) J->SetNumberField(TEXT("radius_m"), Rnd(E.RadiusCm / 100.0, 10));
			if (E.Op == TEXT("place")) J->SetNumberField(TEXT("count"), E.Count);
			J->SetStringField(TEXT("said"), E.Said);
			Ed.Add(MakeShared<FJsonValueObject>(J));
		}
		C.Out->SetArrayField(TEXT("edits"), Ed);
		C.Out->SetNumberField(TEXT("lamps"), C.Planet->GetGodLampCount());
		return true;
	});
	Add(TEXT("user"), G, TEXT(""), TEXT(""), TEXT("谁在玩：有没有登录、名字、这个名字的星球（seed）、这台设备上有几个账号、登录界面是否开着"), [](FCtx& C)
	{
		C.Out->SetBoolField(TEXT("logged_in"), PlanetUser::IsLoggedIn());
		C.Out->SetStringField(TEXT("name"), PlanetUser::GetName());
		C.Out->SetNumberField(TEXT("seed"), PlanetUser::GetSeed());
		C.Out->SetNumberField(TEXT("planet_seed"), C.Planet->GetSeed());
		C.Out->SetNumberField(TEXT("accounts"), PlanetUser::NumAccounts());
		C.Out->SetBoolField(TEXT("login_open"), C.Me->IsLoginOpen());
		// The game window ignoring real input (the login screen's UI-only mode left behind would lock you out)
		UGameViewportClient* VC = C.Me->GetWorld() ? C.Me->GetWorld()->GetGameViewport() : nullptr;
		C.Out->SetBoolField(TEXT("input_ignored"), VC && VC->IgnoreInput());
		return true;
	});
	Add(TEXT("planet_survey"), G, TEXT("from"), TEXT("from count? seeds?"),
		TEXT("开发用：把星球按一串 seed 依次重建，报告每个的陆地比例、陡坡、码头、孤立水域（关卡里别的东西不跟着动，测完请重新登录或重启）。from=起始 seed，count=个数（默认 10，最多 40）；或 seeds=[...]"), [](FCtx& C)
	{
		TArray<int32> Seeds;
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (C.Args.IsValid() && C.Args->TryGetArrayField(TEXT("seeds"), Arr))
		{
			for (const TSharedPtr<FJsonValue>& V : *Arr) Seeds.Add(int32(V->AsNumber()));
		}
		else
		{
			const int32 From = int32(C.Num(TEXT("from"), 1000));
			const int32 Count = FMath::Clamp(int32(C.Num(TEXT("count"), 10)), 1, 40);
			for (int32 i = 0; i < Count; ++i) Seeds.Add(From + i);
		}
		if (Seeds.Num() > 40) Seeds.SetNum(40);
		TArray<TSharedPtr<FJsonValue>> Out;
		for (const int32 S : Seeds)
		{
			const APlanetWorld::FSeedStats St = C.Planet->SurveySeed(S);
			FJson J = NewJson();
			J->SetNumberField(TEXT("seed"), St.Seed);
			J->SetBoolField(TEXT("home"), St.bHome);
			J->SetBoolField(TEXT("dock_planned"), St.bDockPlanned);
			J->SetBoolField(TEXT("dock"), St.bDock);
			J->SetNumberField(TEXT("water_bits"), St.WaterBits);
			J->SetNumberField(TEXT("land"), Rnd(St.Land, 1000));
			J->SetNumberField(TEXT("steep20"), Rnd(St.Steep20, 1000));
			J->SetNumberField(TEXT("steep35"), Rnd(St.Steep35, 1000));
			Out.Add(MakeShared<FJsonValueObject>(J));
		}
		C.Out->SetArrayField(TEXT("planets"), Out);
		return true;
	});
	Add(TEXT("login"), G, TEXT("name"), TEXT("name password?"),
		TEXT("登录（等于在登录界面输入）：name=名字（新名字会新建账号和星球），password=密码（可不填）。成功后整个关卡会为这个人重建一遍，等 state 再次 ok"), [](FCtx& C)
	{
		FString Msg;
		const bool bOk = C.Me->SubmitLogin(C.Str(TEXT("name")), C.Str(TEXT("password")), Msg);
		C.Out->SetStringField(TEXT("message"), Msg);
		if (!bOk) return C.Fail(Msg);
		C.Out->SetNumberField(TEXT("seed"), PlanetUser::GetSeed());
		return true;
	});
	Add(TEXT("loading_preview"), G, TEXT("show"), TEXT("show? stage? progress?"),
		TEXT("把加载画面（进游戏、登录、换人时那张）盖在正在运行的游戏上看看：show=true/false，stage=显示的步骤文字，progress=0..1 进度"), [](FCtx& C)
	{
		const bool bShow = C.Bool(TEXT("show"), true);
		if (C.Has(TEXT("stage")) || C.Has(TEXT("progress"))) PlanetLoading::SetStage(C.Str(TEXT("stage")), float(C.Num(TEXT("progress"), 0.5)));
		PlanetLoading::Preview(bShow);
		C.Out->SetBoolField(TEXT("shown"), bShow);
		return true;
	});
	Add(TEXT("intro"), G, TEXT(""), TEXT("play? at?"),
		TEXT("进游戏的开场动画（镜头从太空俯冲到你身后）：play=true 再播一遍；at=0..1 停在那一刻看（负数恢复播放）；返回 playing 和进度 t（0..1）"), [](FCtx& C)
	{
		if (C.Bool(TEXT("play"), false)) C.Me->ReplayIntro();
		if (C.Has(TEXT("at"))) C.Me->HoldIntro(float(C.Num(TEXT("at"), -1.0)));
		C.Out->SetBoolField(TEXT("playing"), C.Me->IsIntroPlaying() || C.Me->GetIntro() < 0.f);
		C.Out->SetNumberField(TEXT("t"), C.Me->GetIntro());
		return true;
	});
	Add(TEXT("logout"), G, TEXT(""), TEXT(""), TEXT("退出登录、回到登录界面（等于 U / 菜单 → 换人），关卡会重建"), [](FCtx& C)
	{
		C.Me->SwitchUser();
		return true;
	});
	Add(TEXT("cities"), G, TEXT(""), TEXT(""), TEXT("世界时钟里的所有城市"), [](FCtx& C)
	{
		TArray<TSharedPtr<FJsonValue>> Arr;
		const FDateTime Utc = FDateTime::UtcNow();
		for (const FPlanetCity& City : PlanetClock::Cities())
		{
			FJson E = NewJson();
			E->SetStringField(TEXT("key"), City.Key);
			E->SetStringField(TEXT("name"), City.Name);
			E->SetStringField(TEXT("region"), City.Region);
			E->SetNumberField(TEXT("utc_offset_hours"), PlanetClock::UtcOffset(City, Utc));
			E->SetStringField(TEXT("local_time"), PlanetClock::LocalTime(City, Utc).ToString(TEXT("%H:%M")));
			AddObj(Arr, E);
		}
		C.Out->SetArrayField(TEXT("cities"), Arr);
		return true;
	});
	Add(TEXT("fast_forward"), G, TEXT("on"), TEXT("on"), TEXT("开 / 关时间快进预览（等于按住 T）：一天在十几秒里过完；关掉后回到真实时间"), [](FCtx& C)
	{
		const bool bOn = C.Bool(TEXT("on"), true);
		C.Planet->SetTimeFastForward(bOn);
		C.Out->SetBoolField(TEXT("fast_forward"), bOn);
		return true;
	});

	return List;
}

const FPlanetApi::FCommand* FPlanetApi::Find(const FString& Name)
{
	static const TMap<FString, FString> Aliases = {
		{ TEXT("help"), TEXT("commands") }, { TEXT("goto"), TEXT("teleport") }, { TEXT("tp"), TEXT("teleport") }, { TEXT("drop"), TEXT("put_down") },
		{ TEXT("grab"), TEXT("pickup") }, { TEXT("pick_up"), TEXT("pickup") }, { TEXT("activity"), TEXT("daily") }, { TEXT("look"), TEXT("turn") },
		{ TEXT("stand_up"), TEXT("stand") }, { TEXT("get_in"), TEXT("enter") }, { TEXT("get_out"), TEXT("exit") }, { TEXT("list"), TEXT("objects") },
		{ TEXT("find"), TEXT("search") }, { TEXT("where"), TEXT("search") }, { TEXT("ls"), TEXT("objects") }, { TEXT("room"), TEXT("rooms") },
		{ TEXT("go"), TEXT("visit") }, { TEXT("items"), TEXT("catalog") }, { TEXT("on"), TEXT("turn_on") }, { TEXT("off"), TEXT("turn_off") },
	};
	const FString* Alias = Aliases.Find(Name);
	const FString& Key = Alias ? *Alias : Name;
	for (const FCommand& Cmd : Commands()) if (Cmd.Name == Key) return &Cmd;
	return nullptr;
}

TSharedRef<FJsonObject> FPlanetApi::Run(UPlanetApi* Api, const FString& Name, const TSharedPtr<FJsonObject>& Args)
{
	FJson Root = NewJson();
	const FString Key = Name.TrimStartAndEnd().ToLower();
	Root->SetStringField(TEXT("cmd"), Key);
	const FCommand* Cmd = Find(Key);
	if (!Cmd)
	{
		Root->SetBoolField(TEXT("ok"), false);
		Root->SetStringField(TEXT("error"), FString::Printf(TEXT("没有「%s」这个指令（用 commands 看全部指令）"), *Key));
		return Root;
	}
	Root->SetStringField(TEXT("cmd"), Cmd->Name);

	FCtx C;
	C.Api = Api;
	C.Args = Args.IsValid() ? Args : TSharedPtr<FJsonObject>(MakeShared<FJsonObject>());
	C.World = Api->GetGameInstance() ? Api->GetGameInstance()->GetWorld() : nullptr;
	if (C.World)
	{
		C.PC = Cast<APlanetPlayerController>(C.World->GetFirstPlayerController());
		C.Me = C.PC ? Cast<APlanetCharacter>(C.PC->GetPawn()) : nullptr;
		C.Move = C.Me ? C.Me->GetPlanetMovement() : nullptr;
		C.Planet = C.Move ? C.Move->GetHomePlanet() : nullptr;   // the API's places, rooms and things are on the home planet
	}
	if (Cmd->bNeedsPlayer && (!C.Me || !C.Planet || !C.PC))
	{
		Root->SetBoolField(TEXT("ok"), false);
		Root->SetStringField(TEXT("error"), TEXT("游戏世界还没准备好（人物还没出生）。先进入游戏再调用"));
		return Root;
	}
	Api->RefreshIds();
	const FString Msg0 = C.Me ? C.Me->DailyMsg : FString(), Toast0 = C.Me ? C.Me->ToastText : FString();
	const float MsgT0 = C.Me ? C.Me->DailyMsgTime : 0.f, ToastT0 = C.Me ? C.Me->ToastTime : 0.f;

	const double T0 = FPlatformTime::Seconds();
	const bool bOk = Cmd->Fn(C);
	const double Ms = (FPlatformTime::Seconds() - T0) * 1000.0;
	Root->SetBoolField(TEXT("ok"), bOk);
	if (bOk)
	{
		// fields=a,b: only those keys of the result (objects and search apply it to each item instead)
		if (!C.bFieldsUsed && C.Has(TEXT("fields"))) KeepFields(*C.Out, C.Str(TEXT("fields")));
		Root->SetObjectField(TEXT("result"), C.Out);
	}
	else Root->SetStringField(TEXT("error"), C.Error.IsEmpty() ? FString(TEXT("没有成功")) : C.Error);
	if (C.Me)
	{
		// what the game said in reply ("拿起了苹果", "背包满了"...)
		if (C.Me->DailyMsgTime > MsgT0 + 0.01f || C.Me->DailyMsg != Msg0) Root->SetStringField(TEXT("message"), C.Me->DailyMsg);
		if (C.Me->ToastTime > ToastT0 + 0.01f || C.Me->ToastText != Toast0) Root->SetStringField(TEXT("toast"), C.Me->ToastText);
	}
	Root->SetNumberField(TEXT("ms"), Rnd(Ms, 100));

	// keep a short history (not of history itself, nor of the server polling a wait)
	if (Cmd->Name != TEXT("history") && !C.Has(TEXT("_elapsed")))
	{
		FJson H = NewJson();
		H->SetStringField(TEXT("cmd"), Cmd->Name);
		H->SetObjectField(TEXT("args"), C.Args.ToSharedRef());
		H->SetBoolField(TEXT("ok"), bOk);
		if (!bOk) H->SetStringField(TEXT("error"), Root->GetStringField(TEXT("error")));
		H->SetNumberField(TEXT("ms"), Rnd(Ms, 100));
		H->SetStringField(TEXT("at"), FDateTime::Now().ToString(TEXT("%H:%M:%S")));
		TArray<TSharedPtr<FJsonObject>>& Hist = History();
		Hist.Add(H);
		if (Hist.Num() > 200) Hist.RemoveAt(0, Hist.Num() - 200);
	}
	return Root;
}

FString FPlanetApi::DocsMarkdown()
{
	FString Md = TEXT("# TinyPlanet API 指令表\n\n")
		TEXT("这份文档由游戏自动生成（`GET /api/docs`）。参数后面带 `?` 的是可选的。\n")
		TEXT("`target` 可以填物件的 id（如 `prop12`、`tv1`）、名字或名字的一部分（如 `沙发`，重名时取离人物最近的）、")
		TEXT("`focus`（准星对着的）、`held`（手里的）、`nearest`（最近的）。\n")
		TEXT("名字找不到时也认类别（`饮品`、`文具`）和常用说法（`喝的`、`杯子`、`cup`、`book`）；想限定房间就写 `杯子@kitchen`、`客厅的遥控器` 或加 `room=bedroom`")
		TEXT("（房间列表见 `rooms`）。找不到时错误信息会给出相近的名字。\n\n")
		TEXT("每个回答都带 `ms`（指令用了几毫秒）。任何指令都可以加 `fields=a,b` 只要结果里的这几项；HTTP 请求加 `?compact=1`（或请求头 `X-Compact: 1`）返回不带缩进的 JSON。\n");
	FString Group;
	for (const FCommand& Cmd : Commands())
	{
		if (Cmd.Group != Group)
		{
			Group = Cmd.Group;
			Md += FString::Printf(TEXT("\n## %s\n\n| 指令 | 参数 | 说明 |\n|---|---|---|\n"), *Group);
		}
		Md += FString::Printf(TEXT("| `%s` | %s | %s |\n"), *Cmd.Name, Cmd.Params.IsEmpty() ? TEXT("—") : *FString::Printf(TEXT("`%s`"), *Cmd.Params), *Cmd.Help.Replace(TEXT("|"), TEXT("\\|")));
	}
	return Md;
}

// ==========================================================================================
// Keeping things going between calls
// ==========================================================================================

void APlanetCharacter::ApiTick(float DeltaSeconds)
{
	FPlanetApiDrive* D = ApiDrive.Get();
	if (!D) return;
	UCharacterMovementComponent* M = GetCharacterMovement();
	const FVector Up = -M->GetGravityDirection();

	if (D->DriveTime > 0.f)
	{
		D->DriveTime -= DeltaSeconds;
		const bool bEnd = D->DriveTime <= 0.f || !DrivenCar;
		if (DrivenCar)
		{
			DrivenCar->SetDriveInput(bEnd ? 0.f : D->Throttle, bEnd ? 0.f : D->Steer);
			DrivenCar->SetLift(bEnd ? 0.f : D->Lift);
			DrivenCar->SetHandbrake(!bEnd && D->bHandbrake);
			DrivenCar->SetBoost(!bEnd && (D->bBoost || bSprinting));
		}
		if (bEnd) D->DriveTime = 0.f;
	}

	const bool bCanMove = Controller && !DrivenCar && !Seat.IsValid() && !Board.IsValid() && !IsPanelOpen();
	if (D->MoveTime > 0.f)
	{
		D->MoveTime -= DeltaSeconds;
		if (bCanMove)
		{
			const FVector GravDir = M->GetGravityDirection();
			const FRotator Rel = APlanetPlayerController::GetGravityRelativeRotation(Controller->GetControlRotation(), GravDir);
			const FQuat Yaw = APlanetPlayerController::GetGravityWorldRotation(FRotator(0.f, Rel.Yaw, 0.f), GravDir).Quaternion();
			AddMovementInput(Yaw.GetForwardVector(), D->MoveIn.Y);
			AddMovementInput(Yaw.GetRightVector(), D->MoveIn.X);
		}
		if (D->MoveTime <= 0.f && D->bMoveSprint) { SprintOff(); D->bMoveSprint = false; }
	}
	if (D->VertTime > 0.f)
	{
		D->VertTime -= DeltaSeconds;
		if (bCanMove && IsFlyingMode())
		{
			VerticalInput = D->Vert;
			AddMovementInput(Up, D->Vert);
			// coming down close to the ground: land (like holding the descend key)
			FHitResult Hit;
			FCollisionQueryParams Params(SCENE_QUERY_STAT(PlanetApiLand), false, this);
			if (D->Vert < -0.1f && GetWorld()->LineTraceSingleByChannel(Hit, GetActorLocation(), GetActorLocation() - Up * 160.f, ECC_Visibility, Params))
			{
				SetFlying(false);
				D->VertTime = 0.f;
			}
		}
		if (D->VertTime <= 0.f) VerticalInput = 0.f;
	}

	if (D->bWalking)
	{
		const FVector To = FVector::VectorPlaneProject(D->WalkTarget - GetActorLocation(), Up);
		const float Dist = To.Size();
		D->WalkTimeLeft -= DeltaSeconds;
		if (!bCanMove) FPlanetApi::StopWalk(this, TEXT("cancelled"));
		else if (Dist <= D->WalkRadius) FPlanetApi::StopWalk(this, TEXT("arrived"));
		else if (D->WalkTimeLeft <= 0.f) FPlanetApi::StopWalk(this, TEXT("timeout"));
		else
		{
			AddMovementInput(To / Dist, 1.f);
			D->StuckTimer += DeltaSeconds;
			if (D->StuckTimer >= 1.2f)
			{
				// hardly moved for more than a second: a wall, a table, the sea shore
				if (FVector::Dist(GetActorLocation(), D->StuckFrom) < 25.f) FPlanetApi::StopWalk(this, TEXT("blocked"));
				D->StuckFrom = GetActorLocation();
				D->StuckTimer = 0.f;
			}
		}
	}
}
