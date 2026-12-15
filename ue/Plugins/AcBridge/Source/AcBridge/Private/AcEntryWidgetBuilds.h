#pragma once

#include "CoreGlobals.h"
#include "HAL/Platform.h"

/**
 * #8357: the closed windows each domain builds as the world is entered (inventory, social, journal, character sheet)
 * cost 40-90 ms together on the entry frame. Their tick-time builds take turns, one window a frame; a domain refused
 * this frame builds on a later one. A window the player opens is built at once by its own path, never through this.
 */
namespace AcEntryWidgetBuilds
{
	/** True when the tick may build now: nothing is missing, or no other window was built this frame. */
	inline bool MayBuild(bool bMissing)
	{
		static uint64 LastBuildFrame = MAX_uint64;
		if (!bMissing)
		{
			return true;
		}
		if (LastBuildFrame == GFrameCounter)
		{
			return false;
		}
		LastBuildFrame = GFrameCounter;
		return true;
	}
}
