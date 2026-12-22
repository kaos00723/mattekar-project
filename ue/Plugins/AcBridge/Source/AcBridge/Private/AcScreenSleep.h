#pragma once

#include "Templates/Function.h"

// #9170: Settings > Graphics' Let the Screen Turn Off. Off (the default), the engine keeps both the screen and the PC
// awake by moving the mouse nowhere every 50 seconds. On, that stops and the game asks Windows to keep only the PC
// awake, so the screen follows the player's own Windows power settings.

/** Moves between the engine's inhibitor and the PC-only request, once per change: UEngine::EnableScreenSaver counts. */
class FAcScreenSleep final
{
public:
	/** The two system calls, replaced by tests. */
	struct FCalls
	{
		/** Ask for the PC to stay awake, or drop the request. False when the system refused or has no such request. */
		TFunction<bool(bool bHold)> HoldSystemAwake;
		/** UEngine::EnableScreenSaver: true stops the engine's mouse moves, false starts them again. */
		TFunction<void(bool bEnable)> EnableScreenSaver;
	};

	explicit FAcScreenSleep(FCalls InCalls);

	/** Safe to call with the same value any number of times. Game thread only: the request belongs to its thread. */
	void Apply(bool bLetScreenTurnOff);

	/**
	 * Apply on the process's one instance. Does nothing in the editor (PIE included), a commandlet or a server, where
	 * the engine never started its inhibitor.
	 */
	static void ApplyToProcess(bool bLetScreenTurnOff);

private:
	FCalls Calls;
	bool bScreenMayTurnOff = false;
};
