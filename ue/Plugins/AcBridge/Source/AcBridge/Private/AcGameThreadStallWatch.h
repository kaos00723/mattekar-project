#pragma once

#include "HAL/Platform.h"

/**
 * #8694: a player's game thread sat in one engine frame for 13 s and the log could not say where. The bridge's
 * tick-gap warning only fires after the frame ends, with no stack. A watchdog thread (AcGameThreadStallWatchdog)
 * notices the stall while it is happening, logs the game thread's callstack once, and records the stall in the
 * operation history a /bug report attaches.
 *
 * This is the watchdog's decision, kept pure so it can be tested without a thread or a clock.
 */
class FAcGameThreadStallWatch final
{
public:
	enum class EEvent : uint8
	{
		None,
		/** The game thread has not finished a frame for the threshold: capture its stack now, once. */
		Began,
		/** The stalled game thread finished a frame again; OutSeconds is how long that frame took. */
		Ended,
	};

	/** The watchdog itself went this long between checks: the whole process (or the machine) was suspended. */
	static constexpr double SuspendGapSeconds = 3.0;

	/**
	 * One check, at Now on the clock the game thread stamps LastBeatSeconds with at the end of each frame.
	 * bExempt is a legitimate long frame (a map load, a debugger attached): it never begins a stall, and the time
	 * it covers does not count toward one. A stall already reported still ends when the game thread beats again.
	 */
	EEvent Check(double Now, double LastBeatSeconds, double ThresholdSeconds, bool bExempt, double& OutSeconds);

private:
	double LastCheckSeconds = 0.0;
	/** Time before this does not count toward a stall: an exempt frame, or a whole-process suspend. */
	double IgnoreBeforeSeconds = 0.0;
	/** The beat the reported stall started from; negative while none is reported. */
	double StalledBeatSeconds = -1.0;
};

namespace AcGameThreadStallWatchdog
{
	/** Module startup: begins stamping frames and starts the watchdog thread. */
	void Startup();
	void Shutdown();
}
