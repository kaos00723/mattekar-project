#pragma once

#include "AcProgressRateTracker.h"
#include "Containers/ArrayView.h"
#include "Internationalization/Text.h"
#include "Kit/AcUiRichTooltip.h"

/** #2624: what the character's level progress can say. */
enum class EAcExperienceState : uint8
{
	/** The level's place in the level table is not known (no table, or a level outside it). */
	Unknown,
	/** Part of the way through a level that has a next one. */
	Progress,
	/** The table's last level: nothing follows it. */
	HighestLevel,
};

/**
 * #2624: where the character stands in its level, from its level, total XP and the client's level table
 * (the DAT's XpTable, CharacterLevelXPList: the total XP each level begins at, exported by datpipe into
 * character_definitions_v1.json's level_thresholds). Shared by the HUD's experience bar and the Character
 * sheet's level meter, so the two always agree.
 */
struct FAcExperienceProgress
{
	EAcExperienceState State = EAcExperienceState::Unknown;
	int32 Level = 0;
	int64 TotalXp = 0;
	int64 AvailableXp = 0;
	/** Progress: the XP earned since this level began (0 to RequiredThisLevel). */
	int64 EarnedThisLevel = 0;
	/** Progress: the XP between this level's start and the next's. */
	int64 RequiredThisLevel = 0;
	/** Progress: the XP still needed for the next level. */
	int64 Remaining = 0;
	/** The share filled: EarnedThisLevel of RequiredThisLevel (0 to 1); 1 at the highest level; 0 unknown. */
	double Fraction = 0.0;
};

/** #8324: the experience bar's Mode (its Edit HUD option): Auto by the character, or one bar forced. */
enum class EAcExperienceBarMode : uint8
{
	Auto,
	Experience,
	Luminance,
};

/** #8324: the character's luminance bank, as the bar fills it. */
struct FAcLuminanceProgress
{
	/** The server set a cap for the bank (Nalicana's test done; gone again after an Enlightenment). */
	bool bUnlocked = false;
	int64 Available = 0;
	int64 Maximum = 0;
	/** Available of Maximum (0 to 1). */
	double Fraction = 0.0;

	/** The bank is at its cap: what the character earns now is lost. */
	bool IsFull() const { return bUnlocked && Available >= Maximum; }
};

/** #8324: which bars the experience bar shows (both: two stacked bars, luminance over XP). */
struct FAcExperienceBarShape
{
	bool bShowXp = true;
	bool bShowLuminance = false;

	bool IsSplit() const { return bShowXp && bShowLuminance; }
	bool operator==(const FAcExperienceBarShape& Other) const
	{
		return bShowXp == Other.bShowXp && bShowLuminance == Other.bShowLuminance;
	}
};

namespace AcExperienceProgress
{
	/** Pure: the bank's fill from the character's Int64 6 and 7 (no cap: locked, empty). */
	FAcLuminanceProgress ComputeLuminance(int64 Available, int64 Maximum);

	/**
	 * Pure: the bars Mode shows. Auto: XP alone until the character can earn luminance, then both, then luminance alone
	 * at the highest level of the session's level table (the server's DATs set it, never a constant; a level the table
	 * does not know is not the highest). Experience or Luminance: that bar alone, whatever the character.
	 */
	FAcExperienceBarShape ResolveShape(EAcExperienceBarMode Mode, const FAcExperienceProgress& Xp,
		const FAcLuminanceProgress& Luminance);

	/**
	 * The XP rates are worth showing: below the highest level, or when the session earned XP anyway (a server that
	 * keeps awarding it at its cap; ACE stops adding XP there, so it would only ever read zero).
	 */
	bool ShowsXpRates(const FAcExperienceProgress& Xp, const FAcProgressRates& Rates);

	/** "45m", "1h 12m", "under 1m". */
	FText FormatDuration(double Seconds);

	/**
	 * The bar's tooltip: BuildTooltip's lines, then the luminance bank once unlocked (a warning when it is full). With
	 * Rates, a hint to hold Ctrl; with bFullDetail (Ctrl held) instead "This session" (time, what was earned, per hour
	 * over the last 10 minutes and the session, and the time to the next level or to a full bank), then how to reach
	 * the bar's menu. The short form keeps a passing hover over the thin bar small.
	 */
	FAcUiRichTooltipContent BuildBarTooltip(const FAcExperienceProgress& Xp, const FAcLuminanceProgress& Luminance,
		const FAcProgressRates* Rates, bool bFullDetail);

	/** The one line "Report to fellowship" posts: the session's XP and luminance, rates and times, in plain ASCII. */
	FString BuildReport(const FAcExperienceProgress& Xp, const FAcLuminanceProgress& Luminance,
		const FAcProgressRates& Rates);

	/** Pure: Level's progress at TotalXp against Thresholds (each level's starting total, by level). */
	FAcExperienceProgress Compute(int32 Level, int64 TotalXp, int64 AvailableXp, TConstArrayView<int64> Thresholds);

	/**
	 * Fraction as a percentage with one decimal, rounded toward zero ("61.7%"), so a level never reads
	 * "100.0%" before it is reached.
	 */
	FText FormatPercent(double Fraction);

	/**
	 * The experience bar's tooltip, in the Character sheet's words: "Level N", then "Earned this level"
	 * ("X of Y (Z%)") and "XP to level N+1" (or the highest level, or that the next isn't known), then
	 * "Total XP" and "Unassigned XP", every number exact with grouped digits.
	 */
	FAcUiRichTooltipContent BuildTooltip(const FAcExperienceProgress& Progress);
}
