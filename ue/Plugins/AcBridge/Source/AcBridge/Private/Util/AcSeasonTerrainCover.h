#pragma once

#include "HAL/Platform.h"

// ADR 0062 / #7911: how much settled snow each AC terrain type takes in Winter, 0..1. Retail's own winter DATs
// remapped the Region's terrain-type -> texture table (a remap over unchanged world data); this is Mattekar's table
// for the same model, tuned by eye. Full cover on grass, semi-barren rock and forest floor; a broken, dirty cover on
// mud and packed or patchy dirt; none on sand, bare rock, swamp, volcanic, moss, olthoi or water. Snow and ice
// (2 Ice, 15 Snow, 27 BlueIce) are 0: they are already snowy and today's systems own them. Roads are cleared by the
// consumer, not here. The terrain-type numbering is the Region's (datpipe's terrain type names).
namespace AcSeasonTerrainCover
{
	inline constexpr int32 TerrainTypeCount = 32;
	inline constexpr float Full = 1.0f;
	inline constexpr float Partial = 0.5f;

	inline constexpr float WinterCover[TerrainTypeCount] = {
		0.0f,    // 0 BarrenRock
		Full,    // 1 Grassland
		0.0f,    // 2 Ice (already snowy)
		Full,    // 3 LushGrass
		0.0f,    // 4 MarshSparseSwamp
		Partial, // 5 MudRichDirt
		0.0f,    // 6 ObsidianPlain
		Partial, // 7 PackedDirt
		Partial, // 8 PatchyDirt
		Full,    // 9 PatchyGrassland
		0.0f,    // 10 sand-yellow
		0.0f,    // 11 sand-grey
		0.0f,    // 12 sand-rockStrewn
		0.0f,    // 13 SedimentaryRock
		Full,    // 14 SemiBarrenRock
		0.0f,    // 15 Snow (already snowy)
		0.0f,    // 16 WaterRunning
		0.0f,    // 17 WaterStandingFresh
		0.0f,    // 18 WaterShallowSea
		0.0f,    // 19 WaterShallowStillSea
		0.0f,    // 20 WaterDeepSea
		Full,    // 21 forestfloor
		0.0f,    // 22 FauxWaterRunning
		0.0f,    // 23 SeaSlime
		0.0f,    // 24 Argila
		0.0f,    // 25 Volcano1
		0.0f,    // 26 Volcano2
		0.0f,    // 27 BlueIce (already snowy)
		0.0f,    // 28 Moss
		0.0f,    // 29 DarkMoss
		0.0f,    // 30 olthoi
		0.0f,    // 31 DesolateLands
	};

	/** Winter's cover for TerrainType; 0 for a type outside the Region's 32. */
	inline float Winter(uint8 TerrainType)
	{
		return TerrainType < TerrainTypeCount ? WinterCover[TerrainType] : 0.0f;
	}
}
