#pragma once

#include "AcCore/AcMotionSequence.h"
#include "AcCore/AcObjectUpdate.h"
#include "HAL/Platform.h"

#include <cmath>
#include <optional>

// #8100: the player's animation cursor stops where its update skips the motion step, and retail's gates for that
// (portal space, an unloaded cell, parenting, the Frozen and Hidden states, an asleep object) leave nothing else in
// the log. A clip with a frame rate held at one frame while every update skips its step for WarnAfterSeconds is a
// stall: this names it once, with that gate. A stepped cycle is never a stall even when the sampled frame repeats:
// a short loop wraps back to its initial frame exactly, so a pump in step with it samples the same frame each time.
// A stepped link is: it plays once and hands over to the next clip, so a link that stepped updates hold on one frame
// for WarnAfterSeconds is being put back on that frame every update, and that is named too (gate=stepped).
class FAcNativeMotionStallWatch final
{
public:
	static constexpr double WarnAfterSeconds = 10.0;

	/** Returns true once when the cursor has not moved for WarnAfterSeconds while it should have. */
	bool Observe(const std::optional<AcCore::FMotionCursor>& Cursor, uint32 PlaybackGeneration,
		AcCore::EMotionStepGate Gate, bool bTeleportPending, double Now)
	{
		const bool bCanStall = Cursor && std::abs(Cursor->Clip.FrameRate) > 0.0f &&
			(Gate != AcCore::EMotionStepGate::Stepped || !Cursor->bCyclic);
		if (!bCanStall || bTeleportPending || !IsSameCursor(*Cursor, PlaybackGeneration))
		{
			Reset();
			if (bCanStall && !bTeleportPending)
			{
				Last = Cursor;
				LastGeneration = PlaybackGeneration;
				StalledSince = Now;
			}
			return false;
		}
		if (bWarned || Now - StalledSince < WarnAfterSeconds)
		{
			return false;
		}
		bWarned = true;
		return true;
	}

	double GetStalledSeconds(double Now) const { return Last ? Now - StalledSince : 0.0; }

	static const TCHAR* GetGateName(AcCore::EMotionStepGate Gate)
	{
		switch (Gate)
		{
		case AcCore::EMotionStepGate::Stepped: return TEXT("stepped");
		case AcCore::EMotionStepGate::NotUpdated: return TEXT("not_updated");
		case AcCore::EMotionStepGate::WaitingForTeleport: return TEXT("waiting_for_teleport");
		case AcCore::EMotionStepGate::CellUnresolved: return TEXT("cell_unresolved");
		case AcCore::EMotionStepGate::Parented: return TEXT("parented");
		case AcCore::EMotionStepGate::Frozen: return TEXT("frozen");
		case AcCore::EMotionStepGate::TimeGap: return TEXT("time_gap");
		case AcCore::EMotionStepGate::Inactive: return TEXT("inactive");
		case AcCore::EMotionStepGate::Hidden: return TEXT("hidden");
		}
		return TEXT("unknown");
	}

private:
	bool IsSameCursor(const AcCore::FMotionCursor& Cursor, uint32 PlaybackGeneration) const
	{
		return Last && LastGeneration == PlaybackGeneration && Last->Clip.AnimationId == Cursor.Clip.AnimationId &&
			Last->Frame == Cursor.Frame;
	}

	void Reset()
	{
		Last.reset();
		LastGeneration = 0;
		StalledSince = 0.0;
		bWarned = false;
	}

	std::optional<AcCore::FMotionCursor> Last;
	uint32 LastGeneration = 0;
	double StalledSince = 0.0;
	bool bWarned = false;
};
