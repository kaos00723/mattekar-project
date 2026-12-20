#pragma once

#include "HAL/Platform.h"

// #8949: a world sound that was asked for and did not play logs one Warning per failure class, at most once per
// interval, so a player's /bug log names why the game was silent without the 5 s status flood.
enum class EAcAudioDropClass : uint8
{
	NotArmed,       // native: the audio owner never armed, so every drained sound is discarded
	Unresolved,     // the Wave DID did not resolve to a playable wave (lookup miss)
	DeviceDeclined, // the audio device declined the voice (audio off, playback disallowed, start failed)
	EmitterLost,    // no position for the emitting object
	Muted,          // played, but at zero volume (Master or the bus volume is 0)
	Count
};

struct FAcAudioDropWarning
{
	static constexpr double IntervalSeconds = 60.0;

	/** True when a Warning for this class may log now; OutSuppressed is how many drops it covers since the last one. */
	bool Admit(double NowSeconds, uint64& OutSuppressed)
	{
		++Pending;
		if (bLogged && NowSeconds < NextSeconds)
		{
			OutSuppressed = 0;
			return false;
		}
		OutSuppressed = Pending;
		Pending = 0;
		bLogged = true;
		NextSeconds = NowSeconds + IntervalSeconds;
		return true;
	}

private:
	double NextSeconds = 0.0;
	uint64 Pending = 0;
	bool bLogged = false;
};
