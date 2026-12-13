#pragma once

#include "Containers/UnrealString.h"
#include "HAL/Platform.h"

// #7745: Dark Destiny's DATs carry the landscape scenery renumbered (Setup + 0x2000), so retail's Remastered
// replacements never matched it. Its scenery is mostly Turbine's foliage from before the later retail rework. Where that
// earlier art is the same plant as the reworked one (the firs, the saplings, the green broadleafs, the rock vignettes and
// the scenery that never changed), it presents as the retail Remastered model; the earlier coloured broadleafs, bushes
// and flowers keep their own art until they have their own remasters (#7964, #7965). Classic world art always shows
// Dark Destiny's own models.
namespace AcDarkDestinyScenery
{
	/** The retail Setup whose Remastered model presents Dark Destiny Setup SetupId, or 0 when its own art stays. */
	uint32 FindRetailSetup(uint32 SetupId);

	/** Whether a world source identity ("portal-cell-language" DAT iterations) is a Dark Destiny release. */
	bool IsDarkDestinySource(const FString& SourceIdentity);

	/** FindRetailSetup on a Dark Destiny world; 0 on any other world. */
	uint32 FindRetailSetupForWorld(uint32 SetupId);

	/**
	 * The Setup the per-model presentation checks (winter cover, sandstone variation, the volcanic treatments) key
	 * on: the retail Setup a mapped Dark Destiny Setup presents as, else SetupId itself.
	 */
	uint32 PresentationSetup(uint32 SetupId);
}
