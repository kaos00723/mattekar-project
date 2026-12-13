#pragma once

#include "Math/UnrealMathUtility.h"
#include "Math/Vector.h"

/**
 * Winter's warm windows (ADR 0062 section 7, #7916): the pure rules the window lights follow. A town's rooms glow
 * warm from late afternoon through the night while Winter is effective, seen through the window openings.
 */
namespace AcWinterWindows
{
	/** Axis-aligned openings only. Exclude doors, shop counters, roof holes and diagonal archways. */
	inline bool IsWindow(const FVector& Size)
	{
		const double Width = FMath::Max(Size.X, Size.Y);
		return FMath::Min(Size.X, Size.Y) < 0.01 && Width >= 0.55 && Width <= 2.35 &&
			Size.Z >= 0.8 && Size.Z <= 1.85;
	}

	/** The least depth (cm, across the cell's own frame) of a shell that holds a room rather than a door or arch reveal. */
	constexpr double MinRoomDepthCm = 120.0;

	/**
	 * Whether a windowless cell with a shell of LocalSizeCm is a room worth a lamp (#8096). A lamp in a shallow
	 * door or arch reveal lights only that reveal, which then glows orange from the street.
	 */
	inline bool IsRoom(const FVector& LocalSizeCm)
	{
		return FMath::Min(LocalSizeCm.X, LocalSizeCm.Y) >= MinRoomDepthCm;
	}

	/** The sine of the sun's elevation where the windows begin to glow (about 22 deg: late afternoon). */
	constexpr float GlowStartSunHeight = 0.375f;
	/** The sine of the sun's elevation where they are full (about 6 deg: the sun about to set), and on through the night. */
	constexpr float GlowFullSunHeight = 0.105f;

	/** How lit a winter town's windows are under a sun at SunHeight (sine of its elevation; 0 or below at night). */
	inline float DuskWeight(float SunHeight)
	{
		return 1.0f - FMath::SmoothStep(GlowFullSunHeight, GlowStartSunHeight, SunHeight);
	}

	/**
	 * The share of the window lamp a room gets, stable for FullCellId: about a quarter of rooms stay dark (0), the
	 * rest take 0.55..1, so a street reads lived in rather than every pane at full.
	 */
	inline float RoomShare(uint32 FullCellId)
	{
		uint32 Hash = FullCellId * 2654435761u;
		Hash ^= Hash >> 15;
		Hash *= 0x2C1B3C6Du;
		Hash ^= Hash >> 12;
		const float Unit = static_cast<float>(Hash & 0xFFFFu) / 65535.0f;
		constexpr float DarkShare = 0.25f;
		return Unit < DarkShare ? 0.0f : 0.55f + 0.45f * (Unit - DarkShare) / (1.0f - DarkShare);
	}

	/** Eases Current toward Target over about a second and a half, so the lamps come up rather than switch. */
	inline float Ease(float Current, float Target, float DeltaSeconds)
	{
		constexpr float PerSecond = 0.7f;
		const float Step = PerSecond * FMath::Max(DeltaSeconds, 0.0f);
		return Current < Target ? FMath::Min(Current + Step, Target) : FMath::Max(Current - Step, Target);
	}
}
