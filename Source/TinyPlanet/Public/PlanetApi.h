#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "PlanetApi.generated.h"

class FJsonObject;
class IHttpRouter;
struct FHttpServerRequest;

/**
 * One scripting API for everything the explorer can do and everything in the world that can be used:
 * moving, teleporting, picking things up, the backpack, doors, switches, the TV, seats, boards, the car
 * and the boat, the everyday activities, teleport towers and the world clock.
 *
 * Every function is a named command that takes a JSON object of arguments and returns a JSON object
 * (see PlanetApi.cpp for the command table). The same commands can be called from:
 *   - C++ / Blueprints:   UPlanetApi::Get(World)->Call("sit", "{\"target\":\"沙发\"}")
 *   - the in-game console: tp sit 沙发
 *   - HTTP on this machine: curl "http://127.0.0.1:8765/api/sit?target=沙发"   (see PlanetApiServer.cpp)
 */
UCLASS()
class TINYPLANET_API UPlanetApi : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/**
	 * Runs one command. ArgsJson is a JSON object ("" = no arguments).
	 * Returns JSON text: {"ok":true,"cmd":"...","result":{...}} or {"ok":false,"cmd":"...","error":"..."}.
	 */
	UFUNCTION(BlueprintCallable, Category = "TinyPlanet|API")
	FString Call(const FString& Command, const FString& ArgsJson);

	TSharedRef<FJsonObject> CallJson(const FString& Command, const TSharedPtr<FJsonObject>& Args);

	/** Runs a console-style line: "sit 沙发", "move forward=1 duration=2", "use {\"target\":\"tv1\"}". */
	TSharedRef<FJsonObject> CallLine(const FString& Line);

	/** The port the HTTP server listens on (0 = not running). */
	UFUNCTION(BlueprintPure, Category = "TinyPlanet|API")
	int32 GetPort() const { return Port; }

	static UPlanetApi* Get(const UObject* WorldContext);
	static FString ToText(const TSharedRef<FJsonObject>& Json, bool bPretty);

	/** Stable ids for the things in the world ("prop12", "tv1", "seat3"...), handed out in spawn order. */
	FString IdOf(AActor* Actor);
	AActor* FindById(const FString& Id) const;
	void RefreshIds();

private:
	void StartServer();
	void StopServer();
	bool HandleHttp(const FHttpServerRequest& Request, const TFunction<void(TUniquePtr<struct FHttpServerResponse>&&)>& OnComplete);

	int32 Port = 0;
	TSharedPtr<IHttpRouter> Router;
	FDelegateHandle Preprocessor;

	TMap<TWeakObjectPtr<AActor>, FString> Ids;
	TMap<FString, TWeakObjectPtr<AActor>> ById;
	TMap<FString, int32> IdCounters;
	int32 ShotCounter = 0;
	friend class FPlanetApi;
};
