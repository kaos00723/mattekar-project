#pragma once

#include "Containers/Array.h"
#include "UObject/SoftObjectPath.h"

/**
 * The fixed assets the first in-world frames load synchronously: the weather rig, the sky, the
 * contact and wading effects, the water and far-terrain materials, the foliage tier sets and the
 * menu-bar icons. The pre-world domain loads them asynchronously while the roster is up, so world
 * entry finds them resident instead of stalling the portal-space frames on them (#8327).
 *
 * Each owner still loads its own assets by path; a path left here after a rename only costs a
 * failed async request (the world-entry preload test names it).
 */
namespace AcWorldEntryAssets
{
	TArray<FSoftObjectPath> Gather();
}
