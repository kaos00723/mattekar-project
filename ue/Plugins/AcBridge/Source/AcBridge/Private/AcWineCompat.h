#pragma once

#include "Containers/UnrealString.h"

class IConsoleVariable;

// Proton and Wine (Linux players run the Windows build through vkd3d-proton).
//
// MATTEKAR-W ("ground flickering a lot") and MATTEKAR-X ("grass appearing and disappearing"), both from one player on
// Proton with an RTX 3080, did not reproduce on Windows at the same place and settings. The suspect is GPU instance
// occlusion culling (r.InstanceCulling.OcclusionCull, an engine Preview feature DefaultEngine.ini turns on for the
// GPU-scene world art, #4568): it hides grass, trees and scenery behind last frame's depth, so a translation-layer
// fault in that path reads as ground cover popping in and out. On Wine this turns it off (the engine default), for
// the test channel first because the fix cannot be checked on Linux here. The switch is ac.Wine.InstanceOcclusionCull.
namespace AcWineCompat
{
	/** The Wine version this process runs under (ntdll's wine_get_version), or empty when it runs on Windows. */
	FString GetWineVersion();

	enum class EInstanceOcclusionCull : uint8
	{
		/** Leave the project's r.InstanceCulling.OcclusionCull alone. */
		Leave,
		Off,
		On,
	};

	/**
	 * What the workaround does for an install. Switch is ac.Wine.InstanceOcclusionCull: -1 decides by itself (off on
	 * Wine for the test channel, else left alone), 0 turns occlusion culling off on Wine, 1 keeps it on. Windows is
	 * never touched.
	 */
	EInstanceOcclusionCull ResolveInstanceOcclusionCull(bool bWine, const FString& Channel, int32 Switch);

	/**
	 * Sets Cull (r.InstanceCulling.OcclusionCull) for Decision; bApplied says whether an earlier call set it. Leave after
	 * an override hands it back to whatever lower priority set it. Returns whether the override is now applied.
	 */
	bool ApplyInstanceOcclusionCull(IConsoleVariable& Cull, EInstanceOcclusionCull Decision, bool bApplied);

	/** Registers the switch's sink and applies it once: after the ini cvars, before the first frame. */
	void Startup();
	void Shutdown();
}
