#pragma once

// PIE adopts the saved pair's quality levels into the editor (AdoptPairScalabilityInEditor), and a
// settings test may set its own. Left in place, every later test ran at that tier: a developer's
// saved Low profile turned ac.TerrainRadius, foliage.LODDistanceScale and r.ViewDistanceScale down
// under tests written for the editor's tier (#8798). This records the live quality levels as each
// automation test starts and puts them back when it ends.
namespace AcAutomationScalabilityHold
{
	void Startup();
	void Shutdown();
}
