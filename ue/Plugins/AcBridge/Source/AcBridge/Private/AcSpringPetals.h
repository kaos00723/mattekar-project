#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/Map.h"
#include "Math/RandomStream.h"
#include "Math/Vector.h"
#include "Templates/Function.h"

/**
 * Spring's petal falls (#8031, ADR 0062): a visible blooming crown near the camera now and then sheds a few petals
 * from its own shoots; each turns as it falls and, only where the ground under it was verified, comes to rest as a
 * sparse trace that fades. No ambient field and no wind of its own: the petals drift with the existing wind.
 * The simulation is plain data so the budgets and lifetimes are tested without a world; UAcSpringPetalDomain feeds
 * it the crowns it may emit from and draws what it holds.
 */
namespace AcSpringPetals
{
	/** Crowns farther than this from the camera shed nothing. */
	inline constexpr double NearDistanceCm = 4500.0;
	/** The nearest crowns considered each tick; the rest wait their turn. */
	inline constexpr int32 MaxCrowns = 12;
	/** Petals in the air at once, per crown and in all. */
	inline constexpr int32 MaxFallingPerCrown = 14;
	inline constexpr int32 MaxFalling = 90;
	/** Petals at rest at once, per crown and in all. */
	inline constexpr int32 MaxRestingPerCrown = 16;
	inline constexpr int32 MaxResting = 120;
	/** A burst's quiet gap at full bloom, in seconds; thinner bloom waits longer. */
	inline constexpr float MinBurstGapSeconds = 1.2f;
	inline constexpr float MaxBurstGapSeconds = 3.5f;
	/** A petal with no verified ground under it fades out after this long in the air. */
	inline constexpr float MaxFallSeconds = 9.0f;
	/** A resting petal's life, the last FadeSeconds of it fading. */
	inline constexpr float RestSeconds = 24.0f;
	inline constexpr float FadeSeconds = 4.0f;
	/** Mean sink rate of a petal, cm/s, and the share of the wind it takes. */
	inline constexpr float SinkCmPerSecond = 65.0f;
	inline constexpr float WindShare = 0.35f;

	/** One shoot a crown can shed from: a world position (cm) and its sway phase, 0..1. */
	struct FShoot
	{
		FVector Location = FVector::ZeroVector;
		float Phase = 0.0f;
		/** The shoot starts opening at this fraction of peak bloom, before easing. */
		float Opening = 0.0f;
	};

	/** A crown that may shed this tick: visible, near, outdoors and blooming. */
	struct FCrown
	{
		uint64 Id = 0;
		/** Blossom on the tree, 0..1, the season's weight already applied. */
		float Bloom = 0.0f;
		TArray<FShoot> Shoots;
	};

	struct FPetal
	{
		uint64 CrownId = 0;
		FVector Location = FVector::ZeroVector;
		FVector Velocity = FVector::ZeroVector;
		float Age = 0.0f;
		float Phase = 0.0f;
		float SpinRadians = 0.0f;
		float SpinRate = 0.0f;
		/** The verified ground under the petal (UE z, cm); none means it never rests. */
		float GroundZ = 0.0f;
		bool bHasGround = false;
		bool bResting = false;
	};

	/**
	 * Where a petal released at From would come to rest: true with the ground's z only on verified nearby ground (the
	 * terrain, not a roof, a wall top or water).
	 */
	using FGroundQuery = TFunctionRef<bool(const FVector& From, float& OutGroundZ)>;

	class FSimulation
	{
	public:
		/**
		 * Advance by Dt at time Now. Crowns are the ones allowed to shed; a petal whose crown is missing from them (unloaded,
		 * hidden, out of range, no longer blooming) goes at once with every trace it left. Disabled clears everything.
		 */
		void Tick(double Now, float Dt, TConstArrayView<FCrown> Crowns, const FVector& Wind, bool bEnabled, FGroundQuery Ground);
		/** Keep cached positions in step with a world-origin rebase. */
		void Shift(const FVector& Offset);
		void Reset();

		TConstArrayView<FPetal> GetPetals() const { return Petals; }
		int32 CountFalling() const;
		int32 CountResting() const;
		/** 0..1: how much of the petal is drawn (fading in the air or at rest). */
		static float Visibility(const FPetal& Petal);

		void SetSeed(int32 Seed) { Random.Initialize(Seed); }

	private:
		struct FCrownState
		{
			double NextBurst = 0.0;
		};

		void Emit(double Now, const FCrown& Crown, FCrownState& State, FGroundQuery Ground);
		void Advance(float Dt, const FVector& Wind, FGroundQuery Ground);

		TArray<FPetal> Petals;
		TMap<uint64, FCrownState> CrownStates;
		FRandomStream Random{0x5EED};
	};
}
