#pragma once

#include "Containers/Array.h"

namespace AcCore
{
	class FShadowState;
}
struct AcBridgeFrame;
struct FAcNativeNearbyObject;

/** #8743: the farthest a nearby object is listed, as Find Target's longest detection range. */
inline constexpr float GAcNativeNearbyRangeMeters = 240.0f;
/** #8743: the most nearby objects listed, nearest first. */
inline constexpr int32 GAcNativeNearbyMaxObjects = 512;

/**
 * #8743: the named objects a built world frame shows near the player, nearest first (then by id) within
 * GAcNativeNearbyRangeMeters: everything placed in the world (creatures, players, doors, portals, signs, corpses,
 * items on the ground) except the player, hidden objects, missiles and what is carried or wielded. Out of world, or
 * with no player, the list is empty.
 */
void AcBuildNativeNearby(const AcCore::FShadowState& State, const AcBridgeFrame& Frame,
	TArray<FAcNativeNearbyObject>& Out);
