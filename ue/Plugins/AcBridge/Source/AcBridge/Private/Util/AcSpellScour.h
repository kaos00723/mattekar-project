#pragma once

#include "Containers/Array.h"
#include "Math/Vector.h"
#include "Math/Vector2D.h"
#include <cmath>
#include "AcSpellScour.ush"

class UMaterialParameterCollectionInstance;

/**
 * Shared world-space seasonal ground scour mask (#8503; AcSpellScour.ush):
 * UAcSpellGroundDomain publishes pooled cast-ring, travel-track and impact-crater stamps into MPC_AcWorld,
 * and every seasonal ground-layer consumer (terrain snow, Winter drifts, grass frost tips, Autumn leaf beds
 * and river-bend snags) samples the same mask through MF_AcSpellScour.
 */
namespace AcSpellScour
{
	/** Slots MPC_AcWorld carries at once (SpellScourA0.., SpellScourB0..). Mirrored by spell_scour_material.py. */
	inline constexpr int32 MaxSlots = AC_SPELL_SCOUR_MAX_SLOTS;

	/** One rebased scour stamp ready for MPC_AcWorld. */
	struct FSlot
	{
		FVector2D Start{FVector2D::ZeroVector};
		FVector2D End{FVector2D::ZeroVector};
		float GroundZ = 0.0f;
		float RadiusCm = 0.0f;
		float Strength = 0.0f;
		float RingInnerRatio = 0.0f;
		float TrackStartStrength = 0.0f;
		FVector2D BlastDirection{FVector2D::ZeroVector};
		/** Intensity of the pushed-up snow rim riding ahead of the clearing front (0..1). */
		float RimStrength = 0.0f;
	};

	/** What MPC_AcWorld carries: packed active slots and one bounding circle around them in rebased world XY cm. */
	struct FState
	{
		TArray<FSlot, TInlineAllocator<MaxSlots>> Slots;
		FVector2D BoundsCenter{FVector2D::ZeroVector};
		float BoundsRadius = 0.0f;
	};

	/** Snappy cubic ease-out burst (0..1) over ExpandSeconds so each stamp blasts outward instead of popping. */
	float BlastEaseOut(double AgeSeconds, double ExpandSeconds);

	/** Strength decay envelope (0..1) over a scour stamp's refill lifetime: holds clearly, then heals smoothly. */
	float RefillEnvelope(double AgeSeconds, double LifeSeconds);

	/** Compute the bounding circle covering every active slot (plus rim reach) in State (radius 0 when empty). */
	void UpdateBounds(FState& State);

	/** Read active scour stamps from MPC_AcWorld; empty when it carries none. */
	void Read(const UMaterialParameterCollectionInstance& WorldMpc, FState& OutState);

	/** Write active scour stamps and bounds into MPC_AcWorld; empty state zeroes bounds so shaders skip in one branch. */
	void Write(UMaterialParameterCollectionInstance& WorldMpc, const FState& State);

	/** CPU evaluator matching MF_AcSpellScour exactly, returning both scour (0..1) and displaced rim (0..1). */
	void EvaluateWithRim(const FState& State, const FVector& WorldPosCm, const FVector& OriginCm,
		float& OutScour, float& OutRim);

	/** CPU evaluator returning only the shaped scour fraction (0..1). */
	float Evaluate(const FState& State, const FVector& WorldPosCm, const FVector& OriginCm);
}
