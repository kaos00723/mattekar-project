#pragma once

#include "Containers/UnrealString.h"
#include "HAL/Platform.h"

/**
 * The season the world presents (ADR 0062). Default is today's world, which the settings show as Off; later seasons
 * append, never renumber.
 */
enum class EAcSeason : uint8
{
	Default,
	Winter,
	Spring,
	Autumn,
};

/** A season of the year (ADR 0062 section 11), whether or not Mattekar has built its look yet. */
enum class EAcCalendarSeason : uint8
{
	Winter,
	Spring,
	Summer,
	Autumn,
};

/** How the season is chosen (ADR 0062 section 11): the schedule, the player's pick, or none. */
enum class EAcSeasonMode : uint8
{
	Automatic,
	Choose,
	Off,
};

/** How Automatic turns the seasons (ADR 0062 section 11). */
enum class EAcSeasonPace : uint8
{
	Real,
	Dereth,
	Month,
	Day,
	SixHours,
};

/** The player's season setting: the mode, Automatic's pace (kept while another mode is on) and Choose's season. */
struct FAcSeasonSetting
{
	EAcSeasonMode Mode = EAcSeasonMode::Automatic;
	EAcSeasonPace Pace = EAcSeasonPace::Real;
	EAcCalendarSeason Chosen = EAcCalendarSeason::Winter;

	bool operator==(const FAcSeasonSetting& Other) const
	{
		return Mode == Other.Mode && Pace == Other.Pace && Chosen == Other.Chosen;
	}
	bool operator!=(const FAcSeasonSetting& Other) const { return !(*this == Other); }
};

/**
 * Unknown saved season tokens (a newer build's), each kept verbatim and written back until the player changes the
 * part of the setting it presents as: an unknown SeasonChoice presents Off, an unknown SeasonSchedule Automatic and
 * an unknown SeasonPace Real.
 */
struct FAcSeasonPreservedTokens
{
	FString Schedule;
	FString Pace;
	FString Choice;

	bool IsEmpty() const { return Schedule.IsEmpty() && Pace.IsEmpty() && Choice.IsEmpty(); }
	bool operator==(const FAcSeasonPreservedTokens& Other) const
	{
		return Schedule == Other.Schedule && Pace == Other.Pace && Choice == Other.Choice;
	}
	bool operator!=(const FAcSeasonPreservedTokens& Other) const { return !(*this == Other); }
};
