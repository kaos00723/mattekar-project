#include "AcPreWorldSeasons.h"

#include "HAL/IConsoleManager.h"
#include "Math/UnrealMathUtility.h"

static TAutoConsoleVariable<int32> CVarSeasonsNotice(
	TEXT("ac.Seasons.Notice"), -1,
	TEXT("Character select's one-time \"Seasons are here!\" notice (#8196): -1 automatic (once per player, in a ")
	TEXT("player's game), 0 never, 1 always (review and tooling; it records nothing). ac.Seasons.Available 0 and ")
	TEXT("Original View still hide it."),
	ECVF_Default);

namespace AcPreWorldSeasons
{
	int32 NoticeOverride()
	{
		return CVarSeasonsNotice.GetValueOnGameThread();
	}

	bool ShouldShowNotice(const FNoticeGate& Gate)
	{
		if (!Gate.bRosterReady || !Gate.bSeasonsAvailable || Gate.bOriginalView || Gate.Override == 0)
		{
			return false;
		}
		if (Gate.Override > 0 || Gate.bShowing)
		{
			return true;
		}
		return Gate.bAutoShowAllowed && Gate.bSettingsIdle && !Gate.bSeen;
	}

	bool ShouldRecordNoticeAnswer(const FNoticeAnswerGate& Gate)
	{
		// Only the automatic rule records, only when the player answers a showing card, and only once a save cannot
		// carry a settings draft's previews: merely showing the card or answering a forced one never spends it.
		return Gate.bShowing && Gate.Override < 0 && !Gate.bSeen && Gate.bAutoShowAllowed && Gate.bSettingsIdle;
	}

	FHatSocket HatSocket()
	{
		// On mattekar_emblem.png (512 px): the brim sits at (156, 166), low on the crown between the horns, tilted
		// back along the head (the maintainer's pick). The hat's brim is centred at (128, 214) of its 256 px square.
		FHatSocket Socket;
		Socket.Anchor = FVector2D(156.0 / 512.0, 166.0 / 512.0);
		Socket.Pivot = FVector2D(128.0 / 256.0, 214.0 / 256.0);
		Socket.WidthShare = 0.36f;
		Socket.RotationDegrees = -10.0f;
		return Socket;
	}

	float HatWobbleDegrees(double Seconds)
	{
		// A slow jaunty sway, about +-4 degrees over 3.2 s...
		const double Sway = 4.0 * FMath::Sin(Seconds * (2.0 * PI / 3.2));
		// ...and every 7 s a quick double wiggle: two 0.25 s shakes of up to 5 degrees under a half-sine swell, so it
		// starts and ends at rest.
		constexpr double WigglePeriod = 7.0;
		constexpr double WiggleLength = 0.5;
		const double Into = FMath::Fmod(Seconds, WigglePeriod);
		double Wiggle = 0.0;
		if (Into >= 0.0 && Into < WiggleLength)
		{
			Wiggle = 5.0 * FMath::Sin(Into / WiggleLength * PI) * FMath::Sin(Into * (2.0 * PI / 0.25));
		}
		return static_cast<float>(Sway + Wiggle);
	}

	FVector2D HatOffset(const FHatSocket& Socket, float EmblemSize)
	{
		const double HatSize = Socket.WidthShare * EmblemSize;
		return Socket.Anchor * EmblemSize - Socket.Pivot * HatSize;
	}

	// A small integer hash (lowbias32), so each flake keeps its own lane, size and pace.
	static uint32 HashFlake(uint32 Value)
	{
		Value ^= Value >> 16;
		Value *= 0x7feb352dU;
		Value ^= Value >> 15;
		Value *= 0x846ca68bU;
		Value ^= Value >> 16;
		return Value;
	}

	static float Unit(uint32 Seed, uint32 Salt)
	{
		return static_cast<float>(HashFlake(Seed * 4u + Salt) & 0xFFFFu) / 65535.0f;
	}

	FFlake FlakeAt(int32 Index, double Seconds, const FVector2D& Size)
	{
		const uint32 Seed = static_cast<uint32>(Index) + 1u;
		// Near flakes are larger, brighter and faster, so the few there are still read as depth.
		const float Depth = Unit(Seed, 0);
		const float Speed = FMath::Lerp(14.0f, 42.0f, Depth);
		const float Sway = FMath::Lerp(6.0f, 22.0f, Unit(Seed, 1));
		const float Phase = Unit(Seed, 2) * 2.0f * PI;
		const float Lane = Unit(Seed, 3);
		FFlake Flake;
		Flake.Diameter = FMath::Lerp(3.0f, 6.0f, Depth);
		Flake.Opacity = FMath::Lerp(0.45f, 0.9f, Depth);
		// Each falls from just above the area to just below it, then starts over in its lane.
		const double Travel = Size.Y + 2.0 * Flake.Diameter;
		const double Fallen = FMath::Fmod(static_cast<double>(Phase) / (2.0 * PI) * Travel + Seconds * Speed, Travel);
		Flake.Position.Y = Fallen - Flake.Diameter;
		Flake.Position.X = Lane * Size.X + Sway * FMath::Sin(Seconds * 0.6 + Phase);
		return Flake;
	}
}
