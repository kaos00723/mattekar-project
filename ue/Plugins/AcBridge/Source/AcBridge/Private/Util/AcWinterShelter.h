#pragma once

#include "AcMusicParameters.h"
#include "HAL/Platform.h"
#include "Math/UnrealMathUtility.h"
#include "Templates/Function.h"

#include "AcSeasonCover.ush"

// #8155: Winter's climate shelter, the one local signal every Winter cue follows: 0 takes Winter as today, 1 takes no
// Winter snow at all (no ground or roof cover, dusted crowns, drifts, prints, crunch or snowfall). Each landblock's
// value comes from the warm regions the world data names (the named-region table, Resources/Music/named_regions_v1.json,
// built from the cell DAT): the share of warm-region land among all land in a Gaussian window of its neighbours, so
// the sea between islands is neutral and a warm island's coast is as sheltered as its interior, while land beside a
// warm region blends smoothly. The field lives on the landblock-corner lattice of AcSpringAridity (its Sample and
// BlockCorners), so the near terrain, the far tiles and every point sample agree, with no seam at a landblock edge.
// #8138: the desert's aridity (AcSpringAridity) is the second term, joined block by block in Combine.
namespace AcWinterShelter
{
	inline constexpr int32 Radius = 3;
	inline constexpr float Sigma = 1.5f;
	/** Where an on-or-off Winter decision (the weather's snow climate, the snow gates, footstep crunch) turns. */
	inline constexpr float ShelteredAt = 0.5f;

	/**
	 * The named regions whose climate is warm in Winter (ac-wiki): Aphus Lassel and the Vesayen Isles (Freebooter
	 * Isle included) are tropical, and Marae Lassel is jungle, swamp and savanna. The Halaetan Isles keep their snow:
	 * the wiki gives them a harsh wintry climate with fringes of ice.
	 */
	inline bool IsWarmRegion(EAcMusicNamedRegion Region)
	{
		return Region == EAcMusicNamedRegion::AphusLassel || Region == EAcMusicNamedRegion::VesayenIsles ||
			Region == EAcMusicNamedRegion::MaraeLassel;
	}

	/** A landblock's ground as fractions of its own vertices: land (not water), and the land that lies in a warm region. */
	struct FBlockClimate
	{
		float WarmLand = 0.0f;
		float Land = 0.0f;
	};

	/** A block's ground; a missing or out-of-world block is no land. */
	using FClimateLookup = TFunctionRef<FBlockClimate(int32 BlockX, int32 BlockY)>;

	/** The shelter of block (BlockX, BlockY), 0..1: its window's warm share of land, eased so a warm island reads whole. */
	inline float BlockValue(int32 BlockX, int32 BlockY, FClimateLookup Ground)
	{
		float WarmLand = 0.0f;
		float Land = 0.0f;
		for (int32 DX = -Radius; DX <= Radius; ++DX)
		{
			for (int32 DY = -Radius; DY <= Radius; ++DY)
			{
				const float W = FMath::Exp(-static_cast<float>(DX * DX + DY * DY) / (2.0f * Sigma * Sigma));
				const FBlockClimate Block = Ground(BlockX + DX, BlockY + DY);
				WarmLand += W * Block.WarmLand;
				Land += W * Block.Land;
			}
		}
		return Land > 0.0f ? AcSeasonSmoothStep(0.15f, 0.85f, WarmLand / Land) : 0.0f;
	}

	/**
	 * #8138: a block's shelter from its warm-region value and its Spring aridity (AcSpringAridity::BlockValue). A desert,
	 * and the grass towns inside it, keep no Winter snow, like the sand around them; its edge eases into the temperate
	 * snow as the aridity does. Either term alone shelters a place.
	 */
	inline float Combine(float Warm, float Arid)
	{
		return FMath::Max(AcSeasonClamp01(Warm), AcSeasonClamp01(Arid));
	}

	/** Winter's terrain affinity, cover or load at a place with shelter Shelter: reduced to nothing as it reaches 1. */
	inline float Apply(float Value, float Shelter)
	{
		return Value * (1.0f - AcSeasonClamp01(Shelter));
	}
}
