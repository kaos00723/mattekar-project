#pragma once

#include "AcSeasonTypes.h"
#include "Containers/UnrealString.h"

class FConfigFile;

/**
 * The saved Season choice (#8025, ADR 0062): Off, Winter or Spring, kept as the optional SeasonChoice token in the
 * MattekarUser v7 layer beside the legacy bWinterEnabled checkbox. The token is not a UPROPERTY, so no shipped
 * default can hide a legacy true and the config writer never elides it.
 */
namespace MattekarSeasonChoice
{
	inline constexpr const TCHAR* Key = TEXT("SeasonChoice");

	/** What a profile on disk asks for. */
	struct FResolved
	{
		EAcSeason Season = EAcSeason::Default;
		/** An unknown token, kept verbatim until the player changes or resets Season; empty otherwise. */
		FString PreservedToken;
		/** The profile holds a SeasonChoice token (valid or not); false when only the legacy checkbox speaks. */
		bool bExplicit = false;
	};

	const TCHAR* ToToken(EAcSeason Season);
	/** Off, Winter or Spring (case and surrounding space ignored); false for anything else. */
	bool ParseToken(const FString& Token, EAcSeason& OutSeason);

	/**
	 * Resolve the choice by actual key presence: a valid token wins (an explicit Off beats a legacy true); with no
	 * token the legacy checkbox decides (true is Winter, false or absent Off); an unknown token presents Off and is
	 * preserved.
	 */
	FResolved Resolve(const FConfigFile& UserLayer, const TCHAR* Section, bool bLegacyWinter);

	/**
	 * Write the explicit choice (or the preserved unknown token) and mirror bWinterEnabled true only for Winter, so
	 * an older build's checkbox falls back safely.
	 */
	void Write(FConfigFile& UserLayer, const TCHAR* Section, EAcSeason Season, const FString& PreservedToken);
}
