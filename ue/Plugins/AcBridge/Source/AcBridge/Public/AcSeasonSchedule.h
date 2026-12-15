#pragma once

#include "AcSeasonTypes.h"
#include "Containers/UnrealString.h"
#include "Misc/DateTime.h"
#include "Misc/Optional.h"

namespace AcCore
{
	struct FRegionCalendar;
}

/**
 * The season schedule (ADR 0062 section 11): which season the setting asks for at a moment. Stateless; the season
 * domain evaluates it every tick and owns the ease.
 */
namespace AcSeasonSchedule
{
	/** The server's calendar at its synchronized game time, as the Dereth pace reads it. */
	struct FDerethClock
	{
		/** The region calendar's month (its "season" entry), zero-based from Morningthaw. */
		int32 Month = 0;
		/** Game seconds until the next lore quarter begins; the game clock runs at real seconds. */
		double SecondsToNextQuarter = 0.0;
	};

	/** Why the schedule asks for what it does. */
	enum class ESource : uint8
	{
		Off,
		Chosen,
		World,
		Schedule,
	};

	struct FResult
	{
		/** The presented season: the calendar season through the built-season map, or Default for Off. */
		EAcSeason Presented = EAcSeason::Default;
		/** The season of the year; unset for Off. */
		TOptional<EAcCalendarSeason> Calendar;
		ESource Source = ESource::Off;
		/** When the schedule next turns, and to what; unset when nothing turns it (Off, Choose, a world pin). */
		TOptional<FDateTime> NextChange;
		EAcCalendarSeason NextSeason = EAcCalendarSeason::Winter;
	};

	/** The fixed UTC epoch the timed paces count from; it is Winter. */
	FDateTime Epoch();

	/** Whether Mattekar has built Season's seasonal look; Summer uses the standard world look instead. */
	bool IsBuilt(EAcCalendarSeason Season);
	/** Whether Season intentionally presents the standard world look (EAcSeason::Default), the same as Off. */
	bool UsesDefaultLook(EAcCalendarSeason Season);
	/** Whether the player can pick Season in Settings > Season > Choose (built or using the standard world look). */
	bool IsChoosable(EAcCalendarSeason Season);
	/** The built-season map. */
	EAcSeason Present(EAcCalendarSeason Season);

	/** The real (meteorological, northern) season of a UTC date: Dec-Feb Winter, Mar-May Spring, and so on. */
	EAcCalendarSeason RealSeason(const FDateTime& Utc);

	/** The Dereth pace's reading of Calendar at GameTime; none for a calendar without twelve months or days. */
	TOptional<FDerethClock> ReadDerethClock(const AcCore::FRegionCalendar& Calendar, double GameTime);

	/** The calendar season a world pins (Dark Destiny: Spring), keyed by its DAT source identity. */
	TOptional<EAcCalendarSeason> FindWorldPin(const FString& SourceIdentity);

	/** The season Setting asks for at UtcNow; Dereth is the server's clock (unset until synchronized). */
	FResult Resolve(const FAcSeasonSetting& Setting, const FDateTime& UtcNow, const TOptional<FDerethClock>& Dereth,
		const TOptional<EAcCalendarSeason>& WorldPin);

	/**
	 * One-dimensional season steps for AdjustDraftChoice("Season") (the editor toolset's): Off, Automatic (at the
	 * kept pace), then Choose Winter, Spring, Summer and Autumn. Settings itself shows the two-level Season rows.
	 */
	ACBRIDGE_API FAcSeasonSetting StepSettingRow(const FAcSeasonSetting& Current, int32 Delta);

	ACBRIDGE_API const TCHAR* LexToString(EAcCalendarSeason Season);
	ACBRIDGE_API const TCHAR* LexToString(EAcSeasonMode Mode);
	ACBRIDGE_API const TCHAR* LexToString(EAcSeasonPace Pace);
}
