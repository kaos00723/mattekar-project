#pragma once

#include "AcSeasonTypes.h"
#include "Containers/UnrealString.h"
#include "Misc/Optional.h"

class FConfigFile;

/**
 * The saved season setting (ADR 0062 sections 1 and 11): the optional SeasonSchedule, SeasonPace and SeasonChoice
 * tokens in the MattekarUser v7 layer beside the legacy bWinterEnabled checkbox. The tokens are not UPROPERTYs, so
 * no shipped default can hide a legacy true and the config writer never elides them. Persisted tokens are a
 * contract: additive only, never repurposed.
 */
namespace MattekarSeasonChoice
{
	inline constexpr const TCHAR* Key = TEXT("SeasonChoice");
	inline constexpr const TCHAR* ScheduleKey = TEXT("SeasonSchedule");
	inline constexpr const TCHAR* PaceKey = TEXT("SeasonPace");
	/** SeasonChoice under Automatic: an older build shows it as Off and keeps it, so its own Off stays distinct. */
	inline constexpr const TCHAR* AutomaticChoiceToken = TEXT("Auto");

	/** What a profile on disk asks for. */
	struct FResolved
	{
		FAcSeasonSetting Setting;
		FAcSeasonPreservedTokens Preserved;
		/** The profile holds any season token (valid or not); false when only the legacy checkbox speaks. */
		bool bExplicit = false;
	};

	/** SeasonChoice's token for a chosen season, or Off for none. */
	const TCHAR* ToChoiceToken(const TOptional<EAcCalendarSeason>& Season);
	/** Off (unset), Winter, Spring, Summer or Autumn (case and surrounding space ignored); false for anything else. */
	bool ParseChoiceToken(const FString& Token, TOptional<EAcCalendarSeason>& OutSeason);
	const TCHAR* ToScheduleToken(EAcSeasonMode Mode);
	const TCHAR* ToPaceToken(EAcSeasonPace Pace);

	/**
	 * Resolve the setting by actual key presence (ADR 0062 section 11). SeasonChoice decides the mode: a season is
	 * Choose with that season and Off is Off whatever SeasonSchedule says (an older build's edit wins), Auto is
	 * Automatic; with no SeasonChoice the legacy checkbox decides (true is Choose Winter, anything else Automatic).
	 * No SeasonPace is Real. An unknown token presents as its part's fallback (SeasonChoice Off, SeasonSchedule
	 * beside Auto Automatic, SeasonPace Real) and is preserved.
	 */
	FResolved Resolve(const FConfigFile& UserLayer, const TCHAR* Section, bool bLegacyWinter);

	/**
	 * Keep each preserved token only while the part of Setting it presents as is unchanged, so a player's change drops
	 * it.
	 */
	FAcSeasonPreservedTokens KeepPreserved(const FAcSeasonSetting& Setting, const FAcSeasonPreservedTokens& Preserved);

	/**
	 * Write the three tokens (a preserved unknown one verbatim). SeasonChoice holds the chosen season under Choose,
	 * Auto under Automatic and Off under Off, and bWinterEnabled mirrors a chosen Winter, so an older build shows the
	 * player's chosen season and Off for Automatic.
	 */
	void Write(FConfigFile& UserLayer, const TCHAR* Section, const FAcSeasonSetting& Setting,
		const FAcSeasonPreservedTokens& Preserved);
}
