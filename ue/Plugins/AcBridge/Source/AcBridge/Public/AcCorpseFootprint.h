#pragma once

#include "Containers/Map.h"
#include "Math/Vector.h"
#include "Math/Vector2D.h"

/**
 * The plan box of a corpse lying in grass, from where its rig's bones lie (#2833), kept steady (#7893).
 * Bones are read every frame while the death pose plays; one that reads wrong for a frame (unposed, at
 * a world or component origin, not finite) made the pressed patch jump or balloon, and the grass
 * flickered between flat and standing. So a bone counts only when it is finite and lies, along the
 * ground, within twice the creature's own reach of its origin, and the corpse's box is held: it
 * takes a new measurement only when it covers more ground while the corpse lies where it fell, so a
 * frame that reads the rig unposed (a smaller box) changes nothing.
 */
class FAcCorpseBoneBoxV1 final
{
public:
	/**
	 * How far past the creature's own reach (its reference pose) a bone may lie, along the ground, before it
	 * is a misread: a body lying flat reaches farther from its origin than it stands (a Dire Ursuin's
	 * farthest bone lies about 1.6 times its reference reach).
	 */
	static constexpr double StrayReachScale = 2.0;

	/**
	 * ReachCm: how far the creature's bones reach from its origin (its reference pose, scaled).
	 * PadCm: how far past a bone the body reaches (a limb's thickness and ends).
	 */
	FAcCorpseBoneBoxV1(double ReachCm, double PadCm);

	/** Adds a bone, as its offset from the corpse's origin, on the corpse's plan axes; skips a misread one. */
	void AddBone(const FVector& OffsetCm, const FVector& AxisX, const FVector& AxisY);
	bool IsEmpty() const { return !bAny; }
	/** The box along and across the corpse's facing; it never reaches past the stray limit plus pad. */
	FVector2D GetMin() const { return Min; }
	FVector2D GetMax() const { return Max; }

private:
	double ReachCm = 0.0;
	double PadCm = 0.0;
	FVector2D Min{TNumericLimits<double>::Max()};
	FVector2D Max{TNumericLimits<double>::Lowest()};
	bool bAny = false;
};

/** Each corpse's held box, by object id. */
class FAcCorpseFootprintHoldsV1 final
{
public:
	/** A corpse whose actor moved or turned this much has a new place to lie; its box starts over. */
	static constexpr double MovedCm = 50.0;
	static constexpr float TurnedRadians = 0.1f;

	/**
	 * Offers this frame's box (InOutMin/InOutMax, on the corpse's axes about InOutOriginAbsoluteCm and
	 * InOutYawRadians) to the corpse's hold, which keeps the largest box it has seen there, and returns
	 * the held box and the place it is held about.
	 */
	void Hold(uint32 ObjectId, FVector& InOutOriginAbsoluteCm, float& InOutYawRadians, FVector2D& InOutMin,
		FVector2D& InOutMax);
	/**
	 * Keeps the corpse's held box this frame without a new measurement (its rig is not posed yet), returning
	 * it as Hold does. False, with the outputs untouched, when the corpse has no hold.
	 */
	bool Keep(uint32 ObjectId, FVector& OutOriginAbsoluteCm, float& OutYawRadians, FVector2D& OutMin,
		FVector2D& OutMax);
	/** Forgets the corpses not held since the previous call; call once per frame before the holds. */
	void BeginFrame();
	/** Drops one object's hold: its id now names another object, whose patch is measured afresh. */
	void Forget(uint32 ObjectId) { Held.Remove(ObjectId); }
	void Reset() { Held.Reset(); }
	int32 Num() const { return Held.Num(); }

private:
	struct FHeld
	{
		FVector OriginAbsoluteCm{FVector::ZeroVector};
		float YawRadians = 0.0f;
		FVector2D Min{FVector2D::ZeroVector};
		FVector2D Max{FVector2D::ZeroVector};
		bool bSeen = false;
	};
	TMap<uint32, FHeld> Held;
};
