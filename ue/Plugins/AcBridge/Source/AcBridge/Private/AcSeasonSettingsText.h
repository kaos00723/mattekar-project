#pragma once

#include "AcSeasonSchedule.h"
#include "AcSeasonTypes.h"
#include "Internationalization/Text.h"
#include "Misc/DateTime.h"

/** The Season settings' words (ADR 0062 section 11): the mode, pace and season names, and the status line. */
namespace AcSeasonSettingsText
{
	FText ModeName(EAcSeasonMode Mode);
	FText PaceName(EAcSeasonPace Pace);
	FText SeasonName(EAcCalendarSeason Season);
	/** The day a season arrives, in the player's culture's short month-day form ("Mar 1"), on the schedule's UTC date. */
	FText ChangeDate(const FDateTime& Utc);
	/**
	 * The status line under the Season rows, for Setting as Schedule resolves it at Now (UTC): what the world wears
	 * and why, and when the schedule next turns it ("in 78 days"; under two days in hours).
	 */
	FText Status(const FAcSeasonSetting& Setting, const AcSeasonSchedule::FResult& Schedule, const FDateTime& Now);
}
