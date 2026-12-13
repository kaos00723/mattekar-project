#pragma once

#include "HAL/Platform.h"

// #8100: the server sets the player Hidden (0x4000) for a teleport and clears it once the client's LoginComplete
// arrives. While it is set the player's animation and movement are skipped (retail's UpdatePositionInternal), so a
// Hidden state that outlives its teleport freezes the player in place. This names it once in the log.
class FAcNativeHiddenWatch final
{
public:
	static constexpr uint32 HiddenState = 0x4000u;
	static constexpr double WarnAfterSeconds = 10.0;

	/** Returns true once when the player has stayed Hidden with no teleport pending for WarnAfterSeconds. */
	bool Observe(uint32 PhysicsState, bool bTeleportPending, double Now)
	{
		if (!(PhysicsState & HiddenState) || bTeleportPending)
		{
			HiddenSince = -1.0;
			bWarned = false;
			return false;
		}
		if (HiddenSince < 0.0)
		{
			HiddenSince = Now;
		}
		if (bWarned || Now - HiddenSince < WarnAfterSeconds)
		{
			return false;
		}
		bWarned = true;
		return true;
	}

	double GetHiddenSeconds(double Now) const { return HiddenSince < 0.0 ? 0.0 : Now - HiddenSince; }

private:
	double HiddenSince = -1.0;
	bool bWarned = false;
};
