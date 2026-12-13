#include "MattekarSeasonChoice.h"

#include "Misc/ConfigCacheIni.h"

const TCHAR* MattekarSeasonChoice::ToToken(EAcSeason Season)
{
	switch (Season)
	{
	case EAcSeason::Winter: return TEXT("Winter");
	case EAcSeason::Spring: return TEXT("Spring");
	default: return TEXT("Off");
	}
}

bool MattekarSeasonChoice::ParseToken(const FString& Token, EAcSeason& OutSeason)
{
	const FString Trimmed = Token.TrimStartAndEnd();
	for (const EAcSeason Season : {EAcSeason::Default, EAcSeason::Winter, EAcSeason::Spring})
	{
		if (Trimmed.Equals(ToToken(Season), ESearchCase::IgnoreCase))
		{
			OutSeason = Season;
			return true;
		}
	}
	return false;
}

MattekarSeasonChoice::FResolved MattekarSeasonChoice::Resolve(
	const FConfigFile& UserLayer, const TCHAR* Section, bool bLegacyWinter)
{
	FResolved Resolved;
	FString Token;
	if (!UserLayer.GetString(Section, Key, Token))
	{
		Resolved.Season = bLegacyWinter ? EAcSeason::Winter : EAcSeason::Default;
		return Resolved;
	}
	Resolved.bExplicit = true;
	if (!ParseToken(Token, Resolved.Season))
	{
		Resolved.Season = EAcSeason::Default;
		Resolved.PreservedToken = Token;
	}
	return Resolved;
}

void MattekarSeasonChoice::Write(
	FConfigFile& UserLayer, const TCHAR* Section, EAcSeason Season, const FString& PreservedToken)
{
	const bool bPreserve = !PreservedToken.IsEmpty() && Season == EAcSeason::Default;
	UserLayer.SetString(Section, Key, bPreserve ? *PreservedToken : ToToken(Season));
	UserLayer.SetString(Section, TEXT("bWinterEnabled"), Season == EAcSeason::Winter ? TEXT("True") : TEXT("False"));
}
