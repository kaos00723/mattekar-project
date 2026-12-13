#pragma once

#include "CoreMinimal.h"

// ACBD-HISM material ABI. P1B initializes the ADR 0016 snow slots; ADR 0030 P3 owns their
// reactive updates and material consumption. The block builder (UAcBiomeDressingDomain) allocates
// the shared prefix plus its material's extension per HISM group, and the surface-response
// presentation resolver writes
// the snow-history slots each tick; the two live in separate translation units, so the layout is
// defined once here to keep the contract from drifting apart.
static constexpr int32 SurfaceSnowHistoryCustomData = 0;
static constexpr int32 SurfaceSnowHistoryModeCustomData = 1;
static constexpr int32 VariationCustomData = 2;
/** The shared prefix every dressing HISM carries and surface response registers. */
static constexpr int32 BiomeCustomDataFloats = 3;
// ACBD-HISM-v2 appends material-specific floats after the shared prefix. Dressing groups (the
// M_BiomeFoliage family and everything else that is not the volcanic wall) carry the ADR 0049
// ground-cover tint at 3, a signed shade offset (0: unchanged); the volcanic wall keeps its own
// extension (AcVolcanicWall::CustomDataFloats).
static constexpr int32 FieldTintCustomData = 3;
// ACBD-HISM-v3 (ADR 0062, #7915) appends the winter cover at 4: the season cover affinity of the terrain at the
// instance root, 0..1, computed once as the block streams (UAcWorldStreamer::SampleWinterCover) and independent of
// the effective season. M_BiomeFoliage multiplies it by MPC_AcWorld.SeasonWinter for the components whose winter
// role (custom primitive float BiomeWinterRolePrimitiveData) asks for a response. The volcanic wall has no float 4.
static constexpr int32 WinterCoverCustomData = 4;
static constexpr int32 DressingCustomDataFloats = 5;

// M_BiomeFoliage's custom primitive float 1: how a dressing component responds to winter. 0 (the default, and every
// component that never sets it) is no response. Float 0 stays BiomeGrassSurface.
static constexpr int32 BiomeWinterRolePrimitiveData = 1;
enum class EAcBiomeWinterRole : uint8
{
	/** Stones, litter, mushrooms and anything unclassified keep their look. */
	None = 0,
	/** Grass goes to straw and settles shorter, so only straw tips stand above settled snow. */
	Grass = 1,
	/** Woody scrub and evergreen shrubs mute to a dry olive-brown and keep their height. */
	DormantLeaf = 2,
	/** Bright flowers are culled; a few dull stems remain. */
	Flower = 3,
	/** Ferns, herbs and weeds die back: most are culled, the few that stay stand as pale dried stems. */
	Herb = 4,
};
