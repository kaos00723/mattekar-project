#pragma once

#include "Containers/UnrealString.h"

class IConsoleVariable;

/**
 * #7685: a GPU page fault left an Aftermath dump that could not say which resource the faulting address belonged to,
 * because resource tracking was off. Tracking is on by default for the test channel only, until test reports show
 * its cost; set before the RHI starts, since Aftermath reads it once there. The player's own ini or command line wins.
 */
namespace MattekarGpuCrashDiagnostics
{
	/**
	 * Turns Variable on when Channel is test and nothing has set it yet; returns whether it did. Exported for the
	 * other test-channel switches (ac.Seasons.Available, ADR 0062).
	 */
	MATTEKARSETTINGSBOOTSTRAP_API bool ApplyTestChannelDefault(IConsoleVariable& Variable, const FString& Channel);

	/** Applies the test-channel default to r.GPUCrashDebugging.Aftermath.ResourceTracking for this install. */
	void ApplyAtStartup();
}
