#pragma once

#include "Math/Vector2D.h"

// #8196: character select's Seasons touches. A one-time notice says seasons are here and opens Settings on the
// Season control, and while it is Winter the screen snows and the emblem's mattekar wears a hat. The rules are
// pure, so the tests read them without a screen.
namespace AcPreWorldSeasons
{
	/** ac.Seasons.Notice: -1 automatic, 0 never, 1 always (tooling and review; it records nothing). */
	int32 NoticeOverride();

	struct FNoticeGate
	{
		/**
		 * The character list is up and in view: not waiting, not stale, not creating, no delete prompt, and no
		 * first-run prompt (brightness, keybinds, theme) covering the screen.
		 */
		bool bRosterReady = false;
		/** ac.Seasons.Available. */
		bool bSeasonsAvailable = false;
		/** Original View is presenting: seasons never show there, so there is nothing to adjust. */
		bool bOriginalView = false;
		/** The notice has been answered once by this player (MattekarUser.ini). */
		bool bSeen = false;
		/** This screen has the notice up already: it stays until the player answers it. */
		bool bShowing = false;
		/** A player's game, not the editor or an unattended run (the first-run prompts' rule). */
		bool bAutoShowAllowed = false;
		/** No settings draft is open: first showing waits for a draft to settle (as the first-run prompts do). */
		bool bSettingsIdle = false;
		/** ac.Seasons.Notice. */
		int32 Override = -1;
	};

	/** Whether the notice shows now. */
	bool ShouldShowNotice(const FNoticeGate& Gate);

	/** Inputs for deciding whether answering the notice ("Got it" or "Season options") records it as seen. */
	struct FNoticeAnswerGate
	{
		/** This screen had the notice up when the player answered it. */
		bool bShowing = false;
		/** The notice has already been recorded as seen (MattekarUser.ini). */
		bool bSeen = false;
		/** A player's game, not the editor or an unattended run (the first-run prompts' rule). */
		bool bAutoShowAllowed = false;
		/**
		 * No settings draft is open: recording saves the live settings object, which holds a draft's previews.
		 */
		bool bSettingsIdle = false;
		/** ac.Seasons.Notice. */
		int32 Override = -1;
	};

	/** Whether answering the notice now records it as seen (never for a forced one, in the editor, or mid-draft). */
	bool ShouldRecordNoticeAnswer(const FNoticeAnswerGate& Gate);

	/**
	 * The hat's socket on the emblem, for whoever paints the hat: the emblem art is square, and the hat's PNG
	 * (mattekar_emblem_winter_hat.png beside the emblem, square, transparent) is placed so its pivot lands on
	 * the anchor, sized to WidthShare of the emblem's width and turned RotationDegrees (clockwise positive).
	 */
	struct FHatSocket
	{
		/** The point on the emblem the hat sits on, 0..1 from its top-left (the crown between the horns). */
		FVector2D Anchor{0.0, 0.0};
		/** The point in the hat's own square that lands on Anchor, 0..1 from its top-left (the brim's middle). */
		FVector2D Pivot{0.0, 0.0};
		/** The hat's side as a share of the emblem's side. */
		float WidthShare = 0.0f;
		float RotationDegrees = 0.0f;
	};
	FHatSocket HatSocket();
	/**
	 * The hat's idle wobble, Seconds into it: degrees added to the socket's angle about the brim (a slow sway of
	 * about 4 degrees each way, and a quick double wiggle every 7 s). Never more than 9 degrees either way.
	 */
	float HatWobbleDegrees(double Seconds);
	/** The hat image's top-left offset inside an emblem of EmblemSize, for the socket's anchor and pivot. */
	FVector2D HatOffset(const FHatSocket& Socket, float EmblemSize);

	/** One snowflake at a time: where flake Index of Count is, in a Size area, Seconds into the snowfall. */
	struct FFlake
	{
		FVector2D Position{0.0, 0.0};
		float Diameter = 0.0f;
		float Opacity = 0.0f;
	};
	FFlake FlakeAt(int32 Index, double Seconds, const FVector2D& Size);
	/** A few: the scene is decoration, so it stays light. */
	constexpr int32 FlakeCount = 36;
}
