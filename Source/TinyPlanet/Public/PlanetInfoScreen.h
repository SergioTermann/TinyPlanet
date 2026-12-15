#pragma once

#include "CoreMinimal.h"
#include "PlanetInteract.h"
#include "Interfaces/IHttpRequest.h"
#include "PlanetInfoScreen.generated.h"

class UStaticMeshComponent;
class UPointLightComponent;
class UMaterialInstanceDynamic;
class UTextureRenderTarget2D;
class UCanvas;

/**
 * A floating holographic screen by the villa's front door: Beijing time (to the second), today's date, and the
 * live Beijing weather from Open-Meteo (temperature, feels-like, humidity, wind, PM2.5, sunrise / sunset and a
 * three-day forecast). Weather refreshes every 10 minutes; using the screen (E) fetches it again right away.
 * Only Beijing's coordinates are sent; nothing about the player.
 */
UCLASS()
class TINYPLANET_API APlanetInfoScreen : public APlanetInteractable
{
	GENERATED_BODY()

public:
	APlanetInfoScreen();
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual FString GetUsePrompt(const APlanetCharacter* By) const override;
	virtual void Use(APlanetCharacter* By) override;

	/** Builds it: Xf = the spot on the ground, X = the way the screen faces. */
	void Init(APlanetWorld* InPlanet, const FTransform& Xf);

	/** A short summary of what it shows (for the API). */
	FString Describe() const;

	static constexpr float PanelW = 200.f, PanelH = 112.5f;  // cm (16:9)
	static constexpr float PanelZ = 162.f;                   // panel centre above the ground

private:
	struct FDay { int32 Code = -1; float Min = 0.f, Max = 0.f; };
	struct FWeather
	{
		bool bHave = false;
		float Temp = 0.f, Feels = 0.f, Wind = 0.f, WindDir = 0.f;
		int32 Humidity = 0, Code = -1;
		bool bDay = true;
		FString Sunrise, Sunset;      // "07:28"
		FDay Days[3];
		float Pm25 = -1.f;            // -1 = not known yet
		FDateTime FetchedBeijing;     // when the weather last arrived (Beijing time)
	};

	void Fetch();
	void OnWeather(FHttpRequestPtr Req, FHttpResponsePtr Resp, bool bOk);
	void OnAir(FHttpRequestPtr Req, FHttpResponsePtr Resp, bool bOk);
	void Draw();
	void DrawIcon(UCanvas* C, const FVector2D& At, float R, int32 Code, bool bDay) const;
	static FDateTime BeijingNow();

	UPROPERTY(Transient) TObjectPtr<USceneComponent> Float;          // the bobbing panel
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> Screen;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> Frame;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> Base;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> GlowParts;
	UPROPERTY(Transient) TObjectPtr<UPointLightComponent> Light;
	UPROPERTY(Transient) TObjectPtr<UTextureRenderTarget2D> ScreenRT;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> ScreenMID;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> GlowMID;

	FWeather W;
	FString Status = TEXT("正在获取北京天气…");
	float Time = 0.f;
	float FetchTimer = 0.f;           // counts down to the next fetch
	int32 Pending = 0;                // requests in flight
	bool bFailed = false;
	int64 LastDrawnSecond = -1;
	TArray<FHttpRequestPtr> Requests;
};
