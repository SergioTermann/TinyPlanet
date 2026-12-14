#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "PlanetHUD.generated.h"

class APlanetWorld;
class APlanetCharacter;

UCLASS()
class TINYPLANET_API APlanetHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;

	/** Which entry of the world clock panel is under a screen position (-1 = this computer's clock). */
	bool ClockPanelHit(const FVector2D& ScreenPos, int32& OutCity) const;
	/** What on the star map is under a screen position: Kind 0 = a tower (icon or list row), 1 = the teleport button, 2 = close. */
	bool MapHit(const FVector2D& ScreenPos, int32& OutIndex, int32& OutKind) const;

private:
	float S = 1.f;   // UI scale
	void Text(const FString& Str, float X, float Y, float Size, const FLinearColor& Color, bool bBold = false, bool bCentre = false);
	FVector2D Measure(const FString& Str, float Size, bool bBold = false) const;
	void Rect(float X, float Y, float W, float H, const FLinearColor& Color);
	void Frame(float X, float Y, float W, float H, const FLinearColor& Color, float Thick = 1.f);
	void DrawClockPanel(APlanetWorld* Planet, const APlanetCharacter* C);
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
	void DrawViewfinder(const APlanetCharacter* C);
	void DrawPhotoThumb(const APlanetCharacter* C);
	void DrawWatch(const APlanetCharacter* C, APlanetWorld* Planet);
	APlanetWorld* FindPlanet() const;
	void DrawMap(APlanetWorld* Planet, const APlanetCharacter* C);
	void DrawMiniMap(APlanetWorld* Planet, const APlanetCharacter* C);
	void DrawFade(const APlanetCharacter* C);
	void Diamond(const FVector2D& C, float R, const FLinearColor& Fill, const FLinearColor& Edge);

	struct FHit { FBox2D Box; int32 City; };
	TArray<FHit> ClockHits;
	struct FMapHit { FBox2D Box; int32 Index; int32 Kind; };
	TArray<FMapHit> MapHits;
};
