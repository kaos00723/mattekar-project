#pragma once

#include "Containers/ArrayView.h"
#include "HAL/Platform.h"
#include "Math/UnrealMathUtility.h"
#include "Util/AcSeasonTerrainCover.h"

// ADR 0062 / #7915: winter vegetation. A plant's winter response is a material response, never a second
// placement set: each eligible instance carries its winter cover eligibility (the season cover affinity of the
// terrain at its root, 0..1), computed once when it streams and independent of the effective season, and the
// materials multiply it by MPC_AcWorld.SeasonWinter. Default writes 0 there, so every response reduces exactly to
// today's output and a season toggle needs no restream.
namespace AcSeasonVegetation
{
	/**
	 * Scenery HISM custom float 2 on the winter-responsive models below (the conifers' needle dusting, the
	 * broadleaf trees' bare crowns, the flowering bushes' bloom cull, the fern's dieback). Float 2 is otherwise only the
	 * sandstone placement seed (AcSandstoneVariation), a disjoint model set; floats 0/1 stay the snow history and
	 * mode. The snow-laden firs already carry resting snow and stay out.
	 */
	inline constexpr int32 SceneryWinterCoverCustomData = 2;

	/** Whether ModelId's Remastered material reads the winter cover in SceneryWinterCoverCustomData. */
	inline bool IsWinterResponsiveScenery(uint32 ModelId)
	{
		switch (ModelId)
		{
		// Conifers (needle dusting), with the perky green fir's alias 0x02000F06 and the bent evergreens.
		case 0x02000256: case 0x02000257: case 0x02000258: case 0x020002D3: case 0x02000F06:
		case 0x020002D8: case 0x020002D9: case 0x020002DA: case 0x020002DB: case 0x020003A1:
		case 0x020003EA: case 0x020003EB:
		// Broadleaf trees (bare crowns): the wind broadleaf, the leaf-atlas small broadleaf family,
		// the twin-trunk, weeping and birch family (0x020002DC is the small twin's alias), the wetland trees and
		// the Sho apple tree (a static placement in Shoushi, which reads WinterCap affinity instead).
		case 0x02000246: case 0x02000240: case 0x020002F1: case 0x020002F2: case 0x020002F3:
		case 0x020002F4: case 0x020002F5: case 0x02000251: case 0x020002D7: case 0x020002DC:
		case 0x020004BE: case 0x0200062B: case 0x0200062C: case 0x020003ED: case 0x020003EE:
		case 0x020003EF: case 0x02000A38: case 0x020012FC: case 0x020012FD: case 0x02000322:
		// Flowering bushes (bloom cull).
		case 0x020007A2: case 0x020007A3: case 0x020007A4:
		// The world fern (dieback, M_ForestTallFern). The fern beside the boulder (0x02001065) stays out: its
		// stone section is M_BiomeStone, which reads float 2 as the dressing's variation seed.
		case 0x02001064:
			return true;
		default:
			return false;
		}
	}

	/**
	 * The winter cover at an AC landblock-local point (metres): the bilinear blend of AcSeasonTerrainCover::Winter
	 * over the four terrain vertices of its cell, so a plant on a cover edge takes a fractional weight. TerrainWords
	 * is the landblock's Dimension x Dimension vertex grid, indexed [X * Dimension + Y] as the streamer stores it.
	 * Fails dry (0) on a malformed grid.
	 */
	inline float RootCover(TConstArrayView<uint16> TerrainWords, int32 Dimension, float CellSizeM,
		double LocalXM, double LocalYM)
	{
		if (Dimension < 2 || CellSizeM <= 0.0f || TerrainWords.Num() != Dimension * Dimension)
		{
			return 0.0f;
		}
		const double MaxCoordinate = static_cast<double>(Dimension - 1);
		const double GridX = FMath::Clamp(LocalXM / CellSizeM, 0.0, MaxCoordinate);
		const double GridY = FMath::Clamp(LocalYM / CellSizeM, 0.0, MaxCoordinate);
		const int32 X0 = FMath::Min(FMath::FloorToInt32(GridX), Dimension - 2);
		const int32 Y0 = FMath::Min(FMath::FloorToInt32(GridY), Dimension - 2);
		const float TX = static_cast<float>(GridX - X0);
		const float TY = static_cast<float>(GridY - Y0);
		auto Cover = [&TerrainWords, Dimension](int32 X, int32 Y)
		{
			return AcSeasonTerrainCover::Winter(static_cast<uint8>((TerrainWords[X * Dimension + Y] >> 2) & 0x1f));
		};
		const float Low = FMath::Lerp(Cover(X0, Y0), Cover(X0, Y0 + 1), TY);
		const float High = FMath::Lerp(Cover(X0 + 1, Y0), Cover(X0 + 1, Y0 + 1), TY);
		return FMath::Clamp(FMath::Lerp(Low, High, TX), 0.0f, 1.0f);
	}
}
