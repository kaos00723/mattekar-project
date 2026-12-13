#pragma once

#include "Containers/ArrayView.h"
#include "Math/Vector.h"

/**
 * Winter breath (#7944, ADR 0062): the small puffs players, NPCs and creatures breathe out of doors while Winter
 * stands. The pure rules the domain (UAcWinterBreathDomain) applies: who breathes, where the head is, how often a
 * breath comes and how a puff grows and fades.
 */
namespace AcWinterBreath
{
	/** The most characters that breathe at once, nearest the camera first. */
	constexpr int32 Budget = 16;
	/** Breath is not drawn past this distance from the camera (UE cm). */
	constexpr double MaxDistanceCm = 3000.0;
	/** The most puffs alive at once across every breather. */
	constexpr int32 MaxPuffs = 48;
	/** A puff's life (seconds). */
	constexpr float PuffLifeSeconds = 1.7f;

	/** AC's local +Y forward becomes -Y in a mirrored UE rig. */
	inline const FVector RigForward(0.0, -1.0, 0.0);

	/**
	 * Whether an AC CreatureType breathes. Unknown types (INDEX_NONE: a player, custom server content) do. The
	 * undead, constructs, spirits, elementals, insects, fish and objects do not.
	 */
	bool IsBreathingCreatureType(int32 CreatureType);

	/**
	 * The head among a runtime rig's parts, from their reference positions in the rig's own space (Z up,
	 * -Y forward), or INDEX_NONE when the rig has no head to speak of (fewer than two parts).
	 * The head is the part highest and furthest forward: a biped's head tops it, and a quadruped's leads it.
	 */
	int32 FindHeadPart(TConstArrayView<FVector> PartPositions);

	/** Seconds between breaths: slow at rest, quicker while running (speed in UE cm/s). */
	float BreathPeriodSeconds(float SpeedCmPerSecond);

	/** A puff's opacity over its life (Age in seconds): a quick swell, then a long fade, 0 at both ends. */
	float PuffOpacity(float AgeSeconds);

	/** A puff's radius over its life as a share of its full size: small out of the mouth, spreading as it goes. */
	float PuffGrowth(float AgeSeconds);
}
