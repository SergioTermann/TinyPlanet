// The command table behind UPlanetApi (see PlanetApi.cpp). FPlanetApi is a friend of APlanetCharacter, so the
// commands can call the same functions the keys do.
#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"

class UPlanetApi;
class APlanetCharacter;
class APlanetWorld;
class APlanetPlayerController;
class APlanetInteractable;
class APlanetVehicle;
class UPlanetMovementComponent;
struct FPlanetApiDrive;

class FPlanetApi
{
public:
	/** Everything a command needs: who and where, its arguments, and where the answer goes. */
	struct FCtx
	{
		UPlanetApi* Api = nullptr;
		UWorld* World = nullptr;
		APlanetCharacter* Me = nullptr;
		APlanetWorld* Planet = nullptr;
		APlanetPlayerController* PC = nullptr;
		UPlanetMovementComponent* Move = nullptr;
		TSharedPtr<FJsonObject> Args;
		TSharedRef<FJsonObject> Out = MakeShared<FJsonObject>();
		FString Error;
		/** A command that applied `fields` to each item itself; Run then leaves the result alone. */
		bool bFieldsUsed = false;

		bool Fail(const FString& Why) { Error = Why; return false; }
		bool Has(const TCHAR* Key) const { return Args.IsValid() && Args->HasField(Key); }
		/** Arguments arrive as JSON values or (console, URL query) as text: these read either. */
		FString Str(const TCHAR* Key, const FString& Def = FString()) const;
		double Num(const TCHAR* Key, double Def) const;
		bool Bool(const TCHAR* Key, bool Def) const;
		/** [x, y, z] or "x,y,z". */
		bool Vec(const TCHAR* Key, FVector& OutV) const;
		FVector Up() const;
	};

	struct FCommand
	{
		FString Name, Group, Params, Help;
		/** Argument names that bare words on a console line fill in, in order ("sit 沙发" -> target=沙发). */
		TArray<FString> Positional;
		TFunction<bool(FCtx&)> Fn;
		bool bNeedsPlayer = true;
	};

	static const TArray<FCommand>& Commands();
	static const FCommand* Find(const FString& Name);
	static TSharedRef<FJsonObject> Run(UPlanetApi* Api, const FString& Name, const TSharedPtr<FJsonObject>& Args);
	/** The command reference as Markdown (GET /api/docs). */
	static FString DocsMarkdown();

	static const TCHAR* KindOf(const APlanetInteractable* I);
	static void StopWalk(APlanetCharacter* Me, const TCHAR* Status);
	/** The recent calls (newest last), for the history command. */
	static TArray<TSharedPtr<FJsonObject>>& History();

private:
	static FVector ThingLocation(const APlanetInteractable* I);
	static TSharedRef<FJsonObject> PosJson(const APlanetWorld* P, const FVector& W);
	static FVector DirFromLatLon(const APlanetWorld* P, double LatDeg, double LonDeg);
	static TSharedRef<FJsonObject> ThingJson(FCtx& C, APlanetInteractable* I, bool bDetail);
	static TSharedRef<FJsonObject> TimeJson(FCtx& C);
	static TSharedRef<FJsonObject> BackpackJson(FCtx& C);
	static void FillState(FCtx& C, FJsonObject& J);

	static APlanetInteractable* ResolveThing(FCtx& C, const FString& Key, TFunctionRef<bool(APlanetInteractable*)> Filter, const TCHAR* What);
	static APlanetVehicle* ResolveVehicle(FCtx& C, const FString& Key);
	static int32 ResolveWaypoint(FCtx& C, const FString& Key);
	/** The top surface along a direction from the planet centre: terrain, a roof, the dock, or the sea. */
	static FVector GroundAt(FCtx& C, const FVector& Dir);
	/** A free place to stand next to something, in view of it. OutCenter = capsule centre. */
	static bool FindStandSpot(FCtx& C, const FVector& Around, const FVector& Prefer, float Standoff, AActor* Ignore, FVector& OutCenter);
	static void LookAtPoint(FCtx& C, const FVector& Point);
	static void TeleportTo(FCtx& C, const FVector& Center, const FVector& Facing, const FVector* LookAt);
	static FPlanetApiDrive& Drive(APlanetCharacter* Me);

	static bool DoAction(FCtx& C, int32 Index);
	/** Typed boards: replace the text (keeping an open text box in step), save, and report it. */
	static void SetBoardText(FCtx& C, class APlanetBoard* B, const FString& Text);
	static void BoardTextJson(FCtx& C, const class APlanetBoard* B);
	static bool DoPickup(FCtx& C, const FString& Target);
	static bool SetPower(FCtx& C, int32 Want);
	static bool ParseStrokes(const TSharedPtr<FJsonValue>& V, TArray<TArray<FVector2D>>& Strokes);

	// PlanetApiQuery.cpp: rooms, categories, fuzzy names and the commands built on them
	static FCommand& AddCommand(TArray<FCommand>& List, const TCHAR* Name, const TCHAR* Group, const TCHAR* Positional, const TCHAR* Params, const TCHAR* Help, TFunction<bool(FCtx&)> Fn);
	static void AddQueryCommands(TArray<FCommand>& List);
	static int32 RoomOfThing(FCtx& C, const APlanetInteractable* I);
	static FString CategoryOf(const APlanetInteractable* I);
	/** How well a query names a thing: 100 exact name, 80 part of the name, 70 the name inside the query,
	 *  60 category or kind, 55 a common word for it ("喝的", "cup"), 35 description or material, 0 not at all. */
	static int32 MatchScore(const APlanetInteractable* I, const FString& Query, FString* OutField = nullptr);
	/** "沙发@living", "living:沙发", "客厅的沙发" -> name and room (INDEX_NONE when there is none). */
	static void SplitRoomQuery(const FString& Key, FString& OutName, int32& OutRoom);
	/** "是不是想找：A、B、C？" for a name that matched nothing. */
	static FString Suggest(FCtx& C, const FString& Query, TFunctionRef<bool(APlanetInteractable*)> Filter);
	/** Keep only the listed top-level keys ("id,name,room"). */
	static void KeepFields(FJsonObject& J, const FString& Fields);
	static bool IsSwitchable(const APlanetInteractable* I);
	static bool IsUsable(const APlanetInteractable* I, APlanetCharacter* Me);
	static bool IsCarryable(const APlanetInteractable* I);
};
