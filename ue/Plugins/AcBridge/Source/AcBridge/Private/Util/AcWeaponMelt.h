#pragma once

#include "Containers/Array.h"
#include "Math/Vector.h"

/**
 * A wielded fire weapon quickly melts the snow at its wielder's feet (#8687). Heat is how much fire the player holds:
 * 1 for one fire weapon, 2 for two (dual wield), between for a minor weapon or one fading in or out. While the player
 * stands still a melt patch under them deepens at a rate set by the heat toward a cap also set by it, below a
 * fire spell's crater (0.75..1). Stepping away leaves the patch to refill like any other scour while a new one starts at
 * the feet. UAcSpellGroundDomain publishes the patches as scour slots behind the spells' own. Pure, for tests.
 */
namespace AcWeaponMelt
{
	/** Patches kept at once: the one under the feet and the spots stood in that are refilling behind (enough for a
	 * refill's worth of stops; on Low quality only the newest that fit its 8 scour slots show). */
	inline constexpr int32 MaxPatches = 12;

	/** A patch left shallower than this is dropped at once: the scour mask shows nothing so faint. */
	inline constexpr float MinKeptStrength = 0.15f;

	struct FTuning
	{
		/** Melt strength gained per second under one and under two fire weapons. */
		float RisePerSecondOne = 0.2f;
		float RisePerSecondTwo = 0.35f;
		/** The deepest the melt gets under one and under two (a fire spell's crater is 0.75..1). The scour mask shows
		 *  little below about 0.4, so depth reads as how much of the patch has melted through. */
		float CapOne = 0.65f;
		float CapTwo = 0.72f;
		/** How wide the melt spreads under one and under two, cm (a fire spell's crater is 135..360). */
		float RadiusCmOne = 90.0f;
		float RadiusCmTwo = 125.0f;
		/** Moving farther than this from the patch's centre starts a new one, cm. */
		float StepCm = 45.0f;
		/** How long a patch left behind takes to refill, s. */
		double RefillSeconds = 30.0;
	};

	struct FPatch
	{
		/** The melt's centre: the feet while they stand on it, so a shuffle or a stop's settling carries it along. */
		FVector AbsoluteCm{FVector::ZeroVector};
		/** Where it started: moving StepCm from here leaves it. */
		FVector StartAbsoluteCm{FVector::ZeroVector};
		float GroundZ = 0.0f;
		/** Melt strength under the feet, or when the patch was left. */
		float Strength = 0.0f;
		/** How wide it spreads at full strength, cm: set by the heat while under the feet. */
		float RadiusCm = 0.0f;
		/** When the patch was left to refill (world seconds); negative while the player still stands on it. */
		double LeftSeconds = -1.0;

		bool IsUnderFeet() const { return LeftSeconds < 0.0; }
	};

	struct FState
	{
		/** Oldest first; the last is under the feet while one is. */
		TArray<FPatch, TInlineAllocator<MaxPatches>> Patches;
	};

	/** The melt strength Heat reaches: 0 with no heat, CapOne at 1, CapTwo at 2 and above, linear between. */
	float CapFor(float Heat, const FTuning& Tuning);

	/** How fast the melt deepens under Heat, per second: interpolated the same way as CapFor. */
	float RiseFor(float Heat, const FTuning& Tuning);

	/** How wide the melt spreads under Heat, cm: RadiusCmOne up to one weapon, toward RadiusCmTwo at two. */
	float RadiusFor(float Heat, const FTuning& Tuning);

	/** Advance State by Dt to Now. bOnSnow says whether open snow lies under the feet (FeetAbsoluteCm, GroundZ under
	 *  them); without heat or snow the patch under the feet is left to refill. */
	void Advance(FState& State, float Heat, bool bOnSnow, const FVector& FeetAbsoluteCm, float GroundZ, double Now,
		float Dt, const FTuning& Tuning);

	/** A patch's melt strength at Now (0 once refilled). */
	float StrengthAt(const FPatch& Patch, double Now, const FTuning& Tuning);

	/** Snow a wielder carries (DepthM, metres) after Seconds under Heat: it melts at MeltPerSecondPerHeat x Heat and
	 *  builds no further, so a fire weapon keeps the player and their gear clear. Unchanged with no heat. */
	float MeltCarriedSnow(float DepthM, float Heat, float Seconds, float MeltPerSecondPerHeat);
}
