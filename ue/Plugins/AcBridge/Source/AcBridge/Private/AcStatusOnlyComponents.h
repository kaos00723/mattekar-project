#pragma once

#include "AcStatusOnlyPanel.h"
#include "Containers/Set.h"
#include "Templates/Function.h"

/**
 * #8700: the spell component counts the Status Only window shows, so a player running a second account parked
 * there can check its comps without restoring the window. Counts come from the inventory model the rest of the UI
 * reads (no server query); the components are told apart by weenie class.
 */
namespace AcStatusOnlyComponents
{
	using ELevel = EAcStatusOnlyComponentLevel;
	using FCounts = FAcStatusOnlyComponentCounts;

	/** The low-count threshold (ac.StatusOnly.ComponentWarnBelow), never under 0. */
	int32 GetWarnBelow();

	ELevel LevelFor(int64 Count, int32 WarnBelow);

	/**
	 * The counts to show. A group shows while the character carries some, and once seen it stays (at 0, Empty) for
	 * the rest of the session, so the last scarab of a tier going warns rather than silently dropping its line.
	 * InOutSeen holds the groups seen so far (the caller resets it for another character).
	 */
	FCounts Collect(TFunctionRef<int64(int64 Wcid)> CountHeld, int32 WarnBelow, TSet<int64>& InOutSeen);
}
