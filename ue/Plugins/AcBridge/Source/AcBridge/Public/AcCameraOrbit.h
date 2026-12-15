#pragma once

#include "AcOriginalViewCameraControls.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Math/IntPoint.h"
#include "Math/Rotator.h"
#include "Math/RotationMatrix.h"
#include "Math/Transform.h"
#include "Math/Vector2D.h"
#include "Misc/Optional.h"

/** Resolve an optional comparison-shot camera value without changing live-input defaults. */
struct FAcCameraOverrideRange final
{
	static float Resolve(float OverrideValue, float LiveValue, float Minimum, float Maximum)
	{
		return OverrideValue >= Minimum && OverrideValue <= Maximum ? OverrideValue : LiveValue;
	}
};

/**
 * The close-camera dissolve of the local character for a camera this far from its pivot. It ramps from
 * opaque at FadeStart to FadeMax at FadeEnd, the ghost a close zoom keeps. A camera pushed in further
 * by a wall reaches the head itself, where a ghost of the near face, ears or helm fills the view
 * (#8286), so it then ramps on to fully hidden between HideStartCm and HideEndCm.
 */
struct FAcCameraProximityFade final
{
	static constexpr float HideStartCm = 100.0f;
	static constexpr float HideEndCm = 50.0f;

	static float Dissolve(float DistanceCm, float FadeStartCm, float FadeEndCm, float FadeMax)
	{
		const float Start = FMath::Max(FadeStartCm, 1.0f);
		const float End = FMath::Clamp(FadeEndCm, 0.0f, Start - 1.0f);
		const float Max = FMath::Clamp(FadeMax, 0.0f, 1.0f);
		const float Approach = FMath::Clamp((Start - DistanceCm) / (Start - End), 0.0f, 1.0f);
		const float Inside = FMath::Clamp((HideStartCm - DistanceCm) / (HideStartCm - HideEndCm), 0.0f, 1.0f);
		return FMath::Lerp(Approach * Max, 1.0f, Inside);
	}
};

/** Click/drag arbitration shared by ordinary and OS double-click presses. */
class FAcCameraOrbitGesture final
{
public:
	void Begin(const FVector2D& Position, double Now)
	{
		bHeld = true;
		bDragging = false;
		PressPosition = Position;
		PressSeconds = Now;
		Travel = FVector2D::ZeroVector;
	}

	/** #3490: this move takes a held press past the drag threshold (Move would start dragging). */
	bool CrossesDragThreshold(const FVector2D& Delta) const
	{
		return bHeld && !bDragging && (Travel + Delta).SizeSquared() > FMath::Square(DragThreshold);
	}

	bool Move(const FVector2D& Delta)
	{
		if (!bHeld) { return false; }
		Travel += Delta;
		if (Travel.SizeSquared() > FMath::Square(DragThreshold))
		{
			bDragging = true;
			LastClickSeconds = -1.0;
		}
		return bDragging;
	}

	// 0 = no click, 1 = select, 2 = select and use.
	int32 End(bool bOverWorld)
	{
		int32 ClickCount = 0;
		if (bHeld && !bDragging && bOverWorld)
		{
			const bool bDouble = LastClickSeconds >= 0.0 &&
				PressSeconds - LastClickSeconds < 0.35 &&
				FVector2D::DistSquared(PressPosition, LastClickPosition) <= FMath::Square(6.0);
			ClickCount = bDouble ? 2 : 1;
			LastClickSeconds = bDouble ? -1.0 : PressSeconds;
			LastClickPosition = PressPosition;
		}
		else { LastClickSeconds = -1.0; }
		bHeld = false;
		bDragging = false;
		return ClickCount;
	}

	void Cancel() { *this = FAcCameraOrbitGesture(); }
	bool IsHeld() const { return bHeld; }
	bool IsDragging() const { return bDragging; }
	/** Where the held press went down (screen space). */
	const FVector2D& GetPressPosition() const { return PressPosition; }

private:
	static constexpr double DragThreshold = 6.0;

	bool bHeld = false;
	bool bDragging = false;
	FVector2D PressPosition = FVector2D::ZeroVector;
	FVector2D LastClickPosition = FVector2D::ZeroVector;
	FVector2D Travel = FVector2D::ZeroVector;
	double PressSeconds = 0.0;
	double LastClickSeconds = -1.0;
};

/** #8164: why a left press did not start a camera orbit, reported once that press is dragged (an orbit attempt). */
class FAcCameraOrbitRefusal final
{
public:
	void Note(const FString& InReason)
	{
		Reason = InReason;
		Travel = FVector2D::ZeroVector;
	}

	void Clear() { Reason.Reset(); }

	/** Why the current left press was refused; empty when it was not, or once its drag was reported. */
	const FString& GetReason() const { return Reason; }

	/** A move while the refused press may still be held: its reason once the press has been dragged past the
	 *  orbit's threshold, at most once per press and once per MinReportSeconds; else empty. */
	FString TakeDragReason(const FVector2D& Delta, bool bLeftHeld, double Now)
	{
		if (Reason.IsEmpty())
		{
			return FString();
		}
		if (!bLeftHeld)
		{
			Clear();
			return FString();
		}
		Travel += Delta;
		if (Travel.SizeSquared() <= FMath::Square(DragThreshold))
		{
			return FString();
		}
		FString Taken = MoveTemp(Reason);
		Clear();
		return TakeReport(Now) ? Taken : FString();
	}

	/** A drag the orbit gave up partway: report now, rate-limited like a refused press. */
	bool TakeReport(double Now)
	{
		if (LastReportSeconds >= 0.0 && Now - LastReportSeconds < MinReportSeconds)
		{
			return false;
		}
		LastReportSeconds = Now;
		return true;
	}

private:
	static constexpr double DragThreshold = 6.0;
	static constexpr double MinReportSeconds = 10.0;

	FString Reason;
	FVector2D Travel = FVector2D::ZeroVector;
	double LastReportSeconds = -1.0;
};

/** #8422: what a left release saw, for saying why it latched no select. */
struct FAcWorldClickRelease final
{
	/** The press reached the click gesture (it was not refused before it). */
	bool bPressAccepted = false;
	/** The click gesture was still held at the release: an accepted press not cancelled since. */
	bool bPressHeld = false;
	/** The press was dragged past the click threshold: a drag, not a click. */
	bool bDragged = false;
	/** Why the press was refused, as the press gates noted it. */
	FString PressRefusal;
	/** What holds gameplay input back at the release; empty when nothing does. */
	FString Suppression;
	bool bMouseLook = false;
	/** What kept the release from reaching the game viewport in Slate. */
	FString ViewportBlocker;
	/** The HUD panels under the release; empty when none is. */
	FString HudAtRelease;

	/** Why a left release latched no select, or empty when it latched one or was a drag (#8422). */
	FString DescribeDroppedClick(int32 ClickCount) const
	{
		if (ClickCount > 0 || bDragged)
		{
			return FString();
		}
		if (!bPressAccepted)
		{
			return PressRefusal.IsEmpty() ? FString(TEXT("the press never reached the game"))
				: FString::Printf(TEXT("the press was refused: %s"), *PressRefusal);
		}
		const FString Cause = DescribeReleaseCause();
		if (!bPressHeld)
		{
			// An accepted press cancelled while held: input held back mid-press, mouse-look, a right press, an item drag.
			return Cause.IsEmpty() ? FString(TEXT("the click was cancelled before its release"))
				: FString::Printf(TEXT("the click was cancelled before its release (%s)"), *Cause);
		}
		return Cause.IsEmpty() ? FString(TEXT("no reason recorded")) : Cause;
	}

private:
	FString DescribeReleaseCause() const
	{
		if (!Suppression.IsEmpty())
		{
			return FString::Printf(TEXT("input held back by %s"), *Suppression);
		}
		if (bMouseLook)
		{
			return TEXT("mouse-look held");
		}
		if (!ViewportBlocker.IsEmpty())
		{
			return ViewportBlocker;
		}
		if (!HudAtRelease.IsEmpty())
		{
			return FString::Printf(TEXT("released on a HUD panel (%s)"), *HudAtRelease);
		}
		return FString();
	}
};

/**
 * #8422: rate limit for a diagnostic that repeats: a new reason logs after MinSeconds, the same reason only after
 * RepeatSeconds, so a stuck state still shows up and an ordinary click on a window does not fill the log.
 */
class FAcRepeatLogThrottle final
{
public:
	FAcRepeatLogThrottle(double InMinSeconds, double InRepeatSeconds)
		: MinSeconds(InMinSeconds), RepeatSeconds(InRepeatSeconds)
	{
	}

	bool ShouldLog(const FString& Reason, double Now)
	{
		const double Since = Now - LastSeconds;
		if (LastSeconds >= 0.0 && (Since < MinSeconds || (Reason == LastReason && Since < RepeatSeconds)))
		{
			return false;
		}
		LastSeconds = Now;
		LastReason = Reason;
		return true;
	}

private:
	double MinSeconds = 0.0;
	double RepeatSeconds = 0.0;
	double LastSeconds = -1.0;
	FString LastReason;
};

/** Presentation-only world yaw. Never feeds the client's character heading. */
class FAcCameraOrbitYaw final
{
public:
	static bool HasPlayerMotion(const FVector& PreviousLocation, const FVector& Location,
		float PreviousYaw, float Yaw)
	{
		const double DistanceSquared = FVector::DistSquaredXY(PreviousLocation, Location);
		const float Turn = FMath::Abs(FMath::FindDeltaAngleDegrees(PreviousYaw, Yaw));
		// Ignore sub-sample noise and discontinuities. A/D turning counts even in place.
		return (DistanceSquared > 0.01 && DistanceSquared < 1000000.0) ||
			(Turn > 0.05f && Turn < 90.0f);
	}

	/**
	 * The player's interpreted motion says it is going somewhere: walking, running or backing up, strafing, turning,
	 * or falling (a run-jump publishes Fall while it carries the player on). A stance change steps the pose about
	 * 20 cm, with a matching physics velocity, while the motion stays Ready, so an orbit the player set holds through
	 * it (retail never recenters an orbit at all). AnimState is the published style << 16 | forward command.
	 */
	static bool IsLocomotion(uint32 AnimState, float SideSpeed, float TurnSpeed)
	{
		const uint32 ForwardCommand = AnimState & 0xFFFFu;
		const bool bForward = ForwardCommand == WalkForwardCommand || ForwardCommand == WalkBackwardCommand ||
			ForwardCommand == RunForwardCommand || ForwardCommand == FallCommand;
		return bForward || SideSpeed != 0.0f || TurnSpeed != 0.0f;
	}

	float Update(float FollowYaw, float DeltaYaw, bool bRotated, bool bDragging,
		bool bMouseLook, bool bMoving, double Now, float DeltaSeconds)
	{
		if (bMouseLook)
		{
			bFreeOrbit = false;
			bReturning = false;
		}
		if (!bFreeOrbit)
		{
			Yaw = FollowYaw;
			bReturning = false;
		}
		if (bRotated && !bMouseLook)
		{
			bFreeOrbit = true;
			bReturning = false;
			Yaw = FRotator::NormalizeAxis(Yaw + DeltaYaw);
			LastRotationSeconds = Now;
		}
		if (bFreeOrbit && !bDragging && bMoving && Now - LastRotationSeconds >= 1.0)
		{
			if (!bReturning)
			{
				ReturnOffsetYaw = FMath::FindDeltaAngleDegrees(FollowYaw, Yaw);
				bReturning = true;
			}
			ReturnOffsetYaw *= FMath::Exp(-3.0f * FMath::Max(DeltaSeconds, 0.0f));
			// Keep the return offset character-local. This applies A/D turns at full rate
			// while only the leftover free-orbit angle is smoothed away.
			Yaw = FRotator::NormalizeAxis(FollowYaw + ReturnOffsetYaw);
			if (FMath::Abs(ReturnOffsetYaw) < 0.1f)
			{
				Yaw = FollowYaw;
				bFreeOrbit = false;
				bReturning = false;
			}
		}
		return Yaw;
	}

	bool IsFreeOrbit() const { return bFreeOrbit; }

	/** #3698: end a free orbit; the next Update follows the character again. */
	void Recenter()
	{
		bFreeOrbit = false;
		bReturning = false;
	}

private:
	static constexpr uint32 WalkForwardCommand = 0x0005;
	static constexpr uint32 WalkBackwardCommand = 0x0006;
	static constexpr uint32 RunForwardCommand = 0x0007;
	static constexpr uint32 FallCommand = 0x0015;

	float Yaw = 0.0f;
	float ReturnOffsetYaw = 0.0f;
	double LastRotationSeconds = 0.0;
	bool bFreeOrbit = false;
	bool bReturning = false;
};

/** The stock mouse input filter and the active player turn command. */
class FAcOriginalViewMouseInput final
{
public:
	void Begin(double Now);
	void ClearGesture();
	void Queue(const FVector2f& Counts) { PendingCounts += Counts; }
	TOptional<FVector2f> Poll(double Now);
	FVector2f Accept(const FVector2f& Counts, double Now, float Sensitivity, float Smoothing, bool bInvert,
		bool bTurnsPlayer, double FrameSeconds, float AdjustmentSpeed);
	float GetTurnRate() const { return TurnRate; }
	float StartVerticalAdjustment(float Extent, double Now, double FrameSeconds, float AdjustmentSpeed);
	void FinishVerticalAdjustment() { LastVerticalAdjustment.Reset(); }

private:
	FVector2f PendingCounts = FVector2f::ZeroVector;
	FVector2f PriorFiltered = FVector2f::ZeroVector;
	double LastPointerSeconds = -1.0;
	double LastSampleSeconds = -1.0;
	TOptional<double> LastRotateAdjustment;
	TOptional<double> LastVerticalAdjustment;
	FIntPoint Streak = FIntPoint::ZeroValue;
	float TurnRate = 0.0f;
};

/** Smooth the rig, then derive its camera pose: never lerp across the orbit chord. */
class FAcCameraOrbitRig final
{
public:
	void Reset()
	{
		bInitialized = false;
		bRecoveringCollision = false;
	}

	void Update(const FVector& TargetPivot, const FRotator& TargetRotation,
		float TargetArmLength, float TargetShoulderOffset, float Dt)
	{
		if (!bInitialized || Dt <= 0.0f)
		{
			Pivot = TargetPivot;
			Rotation = TargetRotation;
			ArmLength = TargetArmLength;
			ShoulderOffset = TargetShoulderOffset;
			bInitialized = true;
		}
		else
		{
			// The mirrored character transform is already presentation-interpolated. Follow that
			// rendered pose exactly so player and camera translate together; filtering the pivot a
			// second time makes their relative offset swing with movement speed (especially in jumps).
			Pivot = TargetPivot;
			Rotation = FMath::RInterpTo(Rotation, TargetRotation, Dt, 18.0f);
			ArmLength = FMath::FInterpTo(ArmLength, TargetArmLength, Dt, 10.0f);
			ShoulderOffset = FMath::FInterpTo(ShoulderOffset, TargetShoulderOffset, Dt, 10.0f);
		}
	}
	const FVector& GetPivot() const { return Pivot; }
	const FRotator& GetRotation() const { return Rotation; }
	FVector GetCameraLocation() const
	{
		return Pivot - Rotation.Vector() * ArmLength +
			FRotationMatrix(Rotation).GetUnitAxis(EAxis::Y) * ShoulderOffset;
	}
	float ResolveCollisionDistance(float Distance, bool bOccluded, float Dt)
	{
		if (bOccluded)
		{
			ResolvedDistance = Distance;
			bRecoveringCollision = true;
		}
		else if (bRecoveringCollision && Dt > 0.0f && Distance > ResolvedDistance)
		{
			ResolvedDistance = FMath::FInterpTo(ResolvedDistance, Distance, Dt, 10.0f);
			if (Distance - ResolvedDistance < 0.1f)
			{
				ResolvedDistance = Distance;
				bRecoveringCollision = false;
			}
		}
		else
		{
			// Ordinary zoom already has arm smoothing. Only collision recovery needs
			// this second stage; free zoom-in and zoom-out must have the same response.
			ResolvedDistance = Distance;
			bRecoveringCollision = false;
		}
		return ResolvedDistance;
	}
	/** #3713: a view that ignores collision (outdoor map mode) takes Distance as it is and ends any recovery. */
	float IgnoreCollision(float Distance)
	{
		ResolvedDistance = Distance;
		bRecoveringCollision = false;
		return Distance;
	}

private:
	FVector Pivot = FVector::ZeroVector;
	FRotator Rotation = FRotator::ZeroRotator;
	float ArmLength = 0.0f;
	float ShoulderOffset = 0.0f;
	bool bInitialized = false;
	float ResolvedDistance = 0.0f;
	bool bRecoveringCollision = false;
};
