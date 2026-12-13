#pragma once

#include "Misc/Optional.h"
#include "Templates/SharedPointer.h"

struct FAcFrameContextV2;

namespace AcCore
{
	struct FRegionCalendar;
}

namespace AcRegionCalendarSource
{
	/**
	 * The region calendar of the portal DAT Original View reads (re/wire/game-time.md), read once per process and
	 * shared by the retail map's date label and the season schedule's Dereth pace; null when it cannot be read.
	 */
	const AcCore::FRegionCalendar* Find();

	/**
	 * The frame's synchronized game time: the client's Timer::cur_time from the bridge, or the native session's own
	 * synchronized clock; unset before it is known.
	 */
	TOptional<double> ReadGameTime(const FAcFrameContextV2& Ctx);
}

#if WITH_DEV_AUTOMATION_TESTS
/** Stand a fixture calendar (or none) in for the portal DAT's, and go back to reading the DAT. */
struct FAcRegionCalendarSourceTestAccess
{
	static void Set(const TSharedPtr<const AcCore::FRegionCalendar>& Calendar);
	static void Reset();
};
#endif
