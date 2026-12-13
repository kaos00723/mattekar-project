#pragma once

#include "HAL/Platform.h"

#include "AcSeasonCover.ush"

// ADR 0062 / #7911: how much settled snow each AC terrain type takes in Winter, 0..1. The table itself lives in
// AcSeasonCover.ush (Shaders/Private), which the terrain splat's settled-snow node includes too, so the C++ readers
// and the shader read one table.
namespace AcSeasonTerrainCover
{
	inline constexpr int32 TerrainTypeCount = AC_SEASON_TERRAIN_TYPES;
	/** The table's two cover levels: grass, semi-barren rock and forest floor; and the broken cover on dirt. */
	inline constexpr float Full = 1.0f;
	inline constexpr float Partial = 0.5f;

	/** Winter's cover for TerrainType; 0 for a type outside the Region's 32. */
	inline float Winter(uint8 TerrainType)
	{
		return TerrainType < TerrainTypeCount ? AcSeasonWinterCoverTable[TerrainType] : 0.0f;
	}

	/**
	 * #7913: cover at or above this makes a terrain type Snow climate for the weather paths, so a storm over it falls
	 * as snow and settles. Partial (dirty) cover counts: a storm over winter mud snows too. Only climate None is
	 * reclassified; dust, ash and existing snow keep their own.
	 */
	inline constexpr float SnowClimateCover = Partial;

	constexpr bool IsSeasonalSnowClimate(bool bAuthoredSnow, float Cover, bool bProtectedLandblock)
	{
		return bAuthoredSnow || (!bProtectedLandblock && Cover >= SnowClimateCover);
	}

	static_assert(IsSeasonalSnowClimate(false, Full, false) && IsSeasonalSnowClimate(false, Partial, false),
		"full and partial winter cover are snow climate");
	static_assert(!IsSeasonalSnowClimate(false, 0.0f, false), "uncovered terrain keeps its climate");
	static_assert(!IsSeasonalSnowClimate(false, Full, true), "a protected landblock (desert, volcanic) keeps its own");
	static_assert(IsSeasonalSnowClimate(true, 0.0f, true), "existing snow terrain stays snow everywhere");
}
