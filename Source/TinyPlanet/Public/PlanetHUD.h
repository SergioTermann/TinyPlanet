#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "Async/Future.h"
#include "PlanetHUD.generated.h"

class APlanetWorld;
class APlanetCharacter;

UCLASS()
class TINYPLANET_API APlanetHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	/** Which entry of the world clock panel is under a screen position (-1 = this computer's clock). */
	bool ClockPanelHit(const FVector2D& ScreenPos, int32& OutCity) const;
	/** What on the star map is under a screen position: Kind 0 = a tower (icon or list row), 1 = the teleport button, 2 = close. */
	bool MapHit(const FVector2D& ScreenPos, int32& OutIndex, int32& OutKind) const;
	/** Which slot of the skill bar is under a screen position: 0-7 = the slots, 8 = the page tabs. */
	bool BarHit(const FVector2D& ScreenPos, int32& OutIndex) const;

private:
	float S = 1.f;   // UI scale
	void Text(const FString& Str, float X, float Y, float Size, const FLinearColor& Color, bool bBold = false, bool bCentre = false);
	FVector2D Measure(const FString& Str, float Size, bool bBold = false) const;
	void Rect(float X, float Y, float W, float H, const FLinearColor& Color);
	void Frame(float X, float Y, float W, float H, const FLinearColor& Color, float Thick = 1.f);
	void DrawClockPanel(APlanetWorld* Planet, const APlanetCharacter* C);
	void DrawRocketPanel(const APlanetCharacter* C);
	void DrawWriting(const APlanetCharacter* C);
	void DrawPrompt(const APlanetCharacter* C);
	void DrawDailyBar(const APlanetCharacter* C);
	void DrawDailyIcon(int32 Index, const FVector2D& Center, float R, const FLinearColor& Col);
	void DrawActionIcon(int32 Index, const FVector2D& Center, float R, const FLinearColor& Col);
	void DrawBackpack(const APlanetCharacter* C);
	void DrawItemCard(const APlanetCharacter* C);
	/** The open page of a book in your hands. */
	void DrawBookPage(const APlanetCharacter* C);
	/** Breaks Str into lines no wider than MaxW (works for Chinese: it can break anywhere). */
	TArray<FString> Wrap(const FString& Str, float Size, float MaxW) const;
	void DrawCall(const APlanetCharacter* C);
	/** The live room: name tags and speech bubbles over the others, the chat lines, who is here (PlanetHUD.cpp). */
	void DrawLive(const APlanetCharacter* C);
	void DrawViewfinder(const APlanetCharacter* C);
	void DrawPhotoThumb(const APlanetCharacter* C);
	void DrawWatch(const APlanetCharacter* C, APlanetWorld* Planet);
	APlanetWorld* FindPlanet() const;
	void DrawMap(APlanetWorld* Planet, const APlanetCharacter* C);
	void DrawMiniMap(APlanetWorld* Planet, const APlanetCharacter* C);
	void DrawFade(const APlanetCharacter* C);
	void DrawIntro(const APlanetCharacter* C);   // the way in: the loading screen's sky lifting off the dive
	void Diamond(const FVector2D& C, float R, const FLinearColor& Fill, const FLinearColor& Edge);

	struct FHit { FBox2D Box; int32 City; };
	TArray<FHit> ClockHits;
	struct FMapHit { FBox2D Box; int32 Index; int32 Kind; };
	TArray<FMapHit> MapHits;
	struct FBarHit { FBox2D Box; int32 Index; };
	TArray<FBarHit> BarHits;
	/** Touch screen: the stick, the buttons (PlanetTouch.cpp). */
	void DrawTouch(const APlanetCharacter* C);
	// The game mark (a small ringed planet) centred at X,Y, Size across; PlanetTouch.cpp
	void DrawLogoMark(float X, float Y, float Size);
	bool bTouch = false;
	float SafeL = 0.f, SafeR = 0.f;

	// ---------- Minimap (PlanetMiniMap.cpp) ----------
	/** A flat map frame on the planet: azimuthal equidistant around Up, north up; Half = half the width it covers (cm). */
	struct FMiniFrame { FVector Up = FVector::ZeroVector, North = FVector::ZeroVector, East = FVector::ZeroVector; float Half = 0.f; int32 Stamp = 0; };
	/** The map picture (terrain, water, buildings, trees, roads) around an anchor, painted on a worker thread. */
	UPROPERTY(Transient) TObjectPtr<UTexture2D> MiniTex;
	FMiniFrame MiniShown;      // the frame MiniTex was painted in
	FMiniFrame MiniPending;    // the frame the running job paints
	TFuture<TArray<FColor>> MiniJob;
	int32 MiniZoom = 1;
	float MiniView = 0.f;      // shown view radius (cm), eased towards the zoom level's
	TArray<FVector4> MiniTrees;
	void StartMiniMapJob(APlanetWorld* Planet, const FMiniFrame& F);
public:
	/** Waits for the minimap painter (it reads the planet's ground on a worker thread) before the ground changes. */
	void WaitMiniMap() { if (MiniJob.IsValid()) MiniJob.Wait(); }
private:
};
