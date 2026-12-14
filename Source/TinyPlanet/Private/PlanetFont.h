// Shared runtime font for canvas text (HUD + render-target boards).
// FCanvasTextItem only draws when FSlateFontInfo::FontObject is a UFont, and the
// engine's default Slate style has none — so wrap the default composite font
// (Roboto + DroidSansFallback for CJK) in a transient runtime-cached UFont.
#pragma once

#include "CoreMinimal.h"
#include "Engine/Font.h"
#include "Styling/CoreStyle.h"
#include "UObject/StrongObjectPtr.h"

namespace PlanetFont
{
	inline UFont* RuntimeFont()
	{
		static TStrongObjectPtr<UFont> Font;
		if (!Font.IsValid())
		{
			UFont* F = NewObject<UFont>(GetTransientPackage(), TEXT("PlanetRuntimeFont"));
			F->FontCacheType = EFontCacheType::Runtime;
			const FSlateFontInfo Def = FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 12);
			if (const FCompositeFont* CF = Def.GetCompositeFont())
			{
				F->CompositeFont = *CF;
			}
			F->LegacyFontSize = 12;
			F->LegacyFontName = TEXT("Regular");
			Font.Reset(F);
		}
		return Font.Get();
	}

	inline FSlateFontInfo Get(float Size, bool bBold = false)
	{
		return FSlateFontInfo(RuntimeFont(), FMath::Max(6.f, Size), bBold ? FName(TEXT("Bold")) : FName(TEXT("Regular")));
	}
}
