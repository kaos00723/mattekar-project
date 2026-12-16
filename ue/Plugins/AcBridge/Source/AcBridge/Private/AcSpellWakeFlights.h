#pragma once

#include "AcSpellWakeTable.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "Math/Vector.h"
#include "Util/AcWindWake.h"

/**
 * The paths spell projectiles have flown, as the wakes they leave in the wind (#4951): each flight is laid down as
 * straight stretches, the newest growing with the projectile, a new one starting where it turns. A stretch outlives
 * its projectile until the slowest plant it stirred has rung down, so a bolt that missed, or was gone a frame after
 * it struck, still leaves its wake along the path it flew. Positions are absolute world cm (world plus the origin
 * rebase), so a rebase does not move a wake. Pure: the domain feeds it each frame (UAcSpellWakeDomain).
 */
class FAcSpellWakeFlights
{
public:
	/** Seconds a stretch is kept after the projectile left its end: a slow bough has rung down by then. */
	static constexpr double LifetimeSeconds = 5.0;
	/** Over its last this many seconds a stretch's strength fades, so dropping it never shows. */
	static constexpr double FadeSeconds = 1.5;
	/** Seconds a previously flying projectile may sit motionless before counting as struck (<= 2 frames at 30 fps). */
	static constexpr double StallImpactSeconds = 0.06;

	/** One genuine flight step observed on a moving projectile this frame (#8503). */
	struct FStep
	{
		FVector StartAbsoluteCm{FVector::ZeroVector};
		FVector EndAbsoluteCm{FVector::ZeroVector};
		FVector Direction{FVector::ZeroVector};
		FAcSpellWake Wake;
	};

	/** Where ObjectId is now (absolute world cm), at Now (world seconds), and the wake its weenie leaves.
	 *  Returns true (filling OutStep when given) when the projectile moved as a genuine flight step this frame. */
	bool Observe(uint32 ObjectId, const FVector& AbsoluteCm, double Now, const FAcSpellWake& Wake,
		FStep* OutStep = nullptr);

	/** A burst of air at one spot (absolute world cm) at Now: a wake with no length, so Wake.Spread 1 pushes straight
	 *  out from it as a ring. It is kept, fades and is dropped as a flown stretch is. */
	void Burst(const FVector& AbsoluteCm, double Now, const FAcSpellWake& Wake);

	/** Where a flight that flew ended: its projectile struck, or the client dropped it, there (#8207). */
	struct FEnded
	{
		/** Projectile object id so the caller can suppress ghost restarts while the spent object lingers. */
		uint32 ObjectId = 0;
		/** Absolute world cm. */
		FVector AbsoluteCm{FVector::ZeroVector};
		/** The way its last stretch flew, unit; zero when that stretch had no length. */
		FVector Direction{FVector::ZeroVector};
		FAcSpellWake Wake;
	};

	/** End an active flight right now (on Explode script or NODRAW collision) without waiting for object removal.
	 *  Returns true and fills OutEnded when a qualifying flight was ended. */
	bool EndFlight(uint32 ObjectId, const FVector* ImpactAbsoluteCm, FEnded& OutEnded, bool bRequireFlew = true);

	/** End every flight not observed since the last Build where it was last seen, drop the stretches that have rung
	 *  down, and write the newest AcWindWake::MaxSlots into OutState in world cm (absolute less OriginCm), their
	 *  strengths scaled by Scale. Each ended flight that had flown is added to OutEnded when given. */
	void Build(double Now, const FVector& OriginCm, float Scale, AcWindWake::FState& OutState,
		TArray<FEnded>* OutEnded = nullptr);

	void Reset();
	bool IsEmpty() const { return Flights.IsEmpty() && Finished.IsEmpty(); }

private:
	struct FStretch
	{
		FVector Start{FVector::ZeroVector};
		FVector End{FVector::ZeroVector};
		double StartSeconds = 0.0;
		double EndSeconds = 0.0;
		FAcSpellWake Wake;
	};

	struct FFlight
	{
		FStretch Current;
		bool bSeen = false;
		/** It has moved as a flight does: a projectile that never flew struck nothing. */
		bool bFlew = false;
	};

	/** Keep Stretch while it has been laid down (it has a length). */
	void Finish(const FStretch& Stretch);

	TMap<uint32, FFlight> Flights;
	TArray<FStretch> Finished;
};

/**
 * When a caster's casting windup charges another stage: retail's windup adds its emitters a stage at a time
 * (MagicPowerUp01..10, FAcSpellCastingTable), and each new stage sends a burst of air out from the orb
 * (UAcSpellWakeDomain). A stage's emitters can arrive over a few frames, so only emitters newer than the last seen that
 * reach a higher stage are new, or any new ones once the caster's windup was over (its next windup). A caster is one
 * incarnation of a census owner (its object id and owner serial, CasterKey), and a census epoch resets the whole (Reset).
 * A caster missing from the census a moment keeps its place, so its windup's stage is not sent again when it returns.
 * Pure: the domain feeds it each frame.
 */
class FAcSpellWindupBursts
{
public:
	/** A caster unseen this long is forgotten (s): a census gap is shorter, a finished windup's lingering emitters longer. */
	static constexpr double ForgetSeconds = 2.0;

	/** One windup stage emitter on a caster this frame: its census instance and its stage (0 to 1). */
	struct FStageEmitter
	{
		uint32 Instance = 0;
		float Stage = 0.0f;
	};

	/** A census owner's incarnation. */
	static uint64 CasterKey(uint32 ObjectId, uint32 OwnerSerial)
	{
		return (static_cast<uint64>(ObjectId) << 32) | OwnerSerial;
	}

	/**
	 * A present caster's stage emitters at Now, and whether it plays a windup animation. True when they charge a new stage,
	 * OutStage. Out of the windup animation, or with no stage emitter, its windup is over even while the last one's
	 * emitters linger: the next new ones are a new windup, whatever their stage.
	 */
	bool Observe(uint64 Caster, TConstArrayView<FStageEmitter> Emitters, bool bWindupAnimation, double Now, float& OutStage);
	/** Forget every caster unseen for ForgetSeconds. */
	void Forget(double Now);
	void Reset() { Casters.Reset(); }

private:
	struct FCaster
	{
		uint32 NewestInstance = 0;
		float Stage = 0.0f;
		/** Seen with no stage emitter, or out of the windup animation, since its last burst: the next new ones are a new
		 *  windup. */
		bool bIdle = false;
		double SeenSeconds = 0.0;
	};
	TMap<uint64, FCaster> Casters;
};

/**
 * Per-incarnation lifecycle tracking for spell projectiles (#8503): tracks which active missiles received
 * PScriptType::Launch (for fallback wakes) and which have already emitted their strike (so lingering spent missiles
 * never double-fire), scoped to particle-census owner serial and frame presence so a reused object ID never inherits
 * a prior projectile's Launch tag or Impacted suppression. Pure: fed by UAcSpellWakeDomain each tick.
 */
class FAcSpellWakeProjectileTracker
{
public:
	static constexpr double LaunchKeepSeconds = 15.0;
	static constexpr double LaunchUnseenKeepSeconds = 2.0;
	static constexpr double ImpactKeepSeconds = 5.0;

	/** Record PScriptType::Launch for ObjectId: clears any stale Impacted suppression for a reused ID. */
	void MarkLaunched(uint32 ObjectId, uint32 OwnerSerial, double Now);
	/** Record that ObjectId (at OwnerSerial, 0 if unknown) already emitted its strike. */
	void MarkImpacted(uint32 ObjectId, uint32 OwnerSerial, double Now);
	/** Update an object observed in the current frame; invalidates stale entries if OwnerSerial changed. */
	void ObserveFrameMissile(uint32 ObjectId, uint32 OwnerSerial);
	/** Whether ObjectId (at OwnerSerial) currently carries an active spell Launch tag. */
	bool IsLaunched(uint32 ObjectId, uint32 OwnerSerial) const;
	/** Whether ObjectId (at OwnerSerial) has already emitted its strike for this incarnation. */
	bool IsImpacted(uint32 ObjectId, uint32 OwnerSerial) const;
	/** Drop expired entries and any previously-seen projectile that left the frame (prevents ID reuse leaks). */
	void Prune(double Now, const TSet<uint32>& PresentMissiles);
	void Reset();

private:
	struct FEntry
	{
		uint32 OwnerSerial = 0;
		double TimeSeconds = 0.0;
		bool bSeenInFrame = false;
	};

	static bool SerialConflicts(uint32 StoredSerial, uint32 ObservedSerial)
	{
		return StoredSerial != 0u && ObservedSerial != 0u && StoredSerial != ObservedSerial;
	}

	TMap<uint32, FEntry> Launched;
	TMap<uint32, FEntry> Impacted;
};
