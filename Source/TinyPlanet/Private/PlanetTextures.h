#pragma once

// Textures painted in code at startup (the project ships no image assets).

#include "CoreMinimal.h"

class UTexture2D;

namespace PlanetTextures
{
	/**
	 * Foliage atlas, 2 x 2 cells (UV 0..0.5 / 0.5..1), each a sprig on a transparent background, near-white so the
	 * mesh's vertex colour gives the hue:
	 *   cell 0 (u 0-0.5, v 0-0.5): broadleaf sprig, cell 1 (u 0.5-1, v 0-0.5): a denser broadleaf cluster,
	 *   cell 2 (u 0-0.5, v 0.5-1): pine twig with needles, cell 3 (u 0.5-1, v 0.5-1): small round (birch) leaves.
	 * In every cell the twig starts at the bottom centre (v = cell bottom) and grows up (towards smaller v).
	 */
	UTexture2D* FoliageAtlas();

	/** UV rectangle of an atlas cell: Min (top-left) and Max. */
	inline void Cell(int32 Index, FVector2f& OutMin, FVector2f& OutMax)
	{
		OutMin = FVector2f((Index % 2) * 0.5f, (Index / 2) * 0.5f);
		OutMax = OutMin + FVector2f(0.5f, 0.5f);
	}
}
