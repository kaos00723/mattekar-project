#pragma once

#include "Containers/Array.h"
#include "Misc/Optional.h"

/** #8324: what the character earned this session and how fast, as the experience bar's tooltip shows it. */
struct FAcProgressRates
{
	/** The session's playing time: time in world since it began (time out of world does not count). */
	double SessionSeconds = 0.0;
	int64 SessionXp = 0;
	int64 SessionLuminance = 0;
	/**
	 * Per hour over the last FAcProgressRateTracker::WindowSeconds of the session (all of it while shorter) and over
	 * the whole session; unset until the session has run FAcProgressRateTracker::MinimumSeconds.
	 */
	TOptional<double> RecentXpPerHour;
	TOptional<double> SessionXpPerHour;
	TOptional<double> RecentLuminancePerHour;
	TOptional<double> SessionLuminancePerHour;
};

/**
 * #8324: the experience bar's session tracking (the plugin trackers' XP/hour, with luminance). It watches the
 * character's total XP and its banked luminance and counts only gains: spending XP never lowers the total, and a
 * drop in the luminance bank (spent at a Seer) is no gain and no loss. A lower total XP (an Enlightenment, which
 * resets the character to level 1) or another character starts the session over. Time with no character (out of
 * world, a relog) is paused, so the same character's session carries across a relog. The clock is the caller's
 * (seconds, any origin), so tests drive it.
 */
class FAcProgressRateTracker
{
public:
	/** The rolling window the "recent" rates cover. */
	static constexpr double WindowSeconds = 600.0;
	/** No rate before the session has run this long: a first quest reward would read as a huge rate. */
	static constexpr double MinimumSeconds = 60.0;

	/** The character's values now (a valid character only). */
	void Observe(double Now, uint32 PlayerIid, int64 TotalXp, int64 AvailableLuminance);
	/** No character now: the session's clock stops until the next Observe. */
	void Pause(double Now);
	/** Start the session over from the values last observed (the player's "Reset tracking"). */
	void Reset(double Now);
	FAcProgressRates GetRates(double Now) const;
	/** A session has a baseline (a character was observed). */
	bool HasSession() const { return bHasBaseline; }

private:
	struct FGain
	{
		/** On the session's clock (ActiveSecondsAt). */
		double Time = 0.0;
		int64 Xp = 0;
		int64 Luminance = 0;
	};

	void StartSession(double Now, uint32 InPlayerIid, int64 TotalXp, int64 AvailableLuminance);
	double ActiveSecondsAt(double Now) const;

	bool bHasBaseline = false;
	bool bRunning = false;
	uint32 PlayerIid = 0;
	int64 LastTotalXp = 0;
	int64 LastLuminance = 0;
	/** The session's clock: the seconds run before the last resume, and when that was. */
	double ActiveSeconds = 0.0;
	double ResumedAt = 0.0;
	int64 SessionXp = 0;
	int64 SessionLuminance = 0;
	/** Gains inside the window, oldest first. */
	TArray<FGain> Recent;
};
