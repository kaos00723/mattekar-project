#include "MattekarSeasonChoice.h"

#include "Misc/ConfigCacheIni.h"

static constexpr EAcCalendarSeason ChoiceSeasons[] = {
	EAcCalendarSeason::Winter, EAcCalendarSeason::Spring, EAcCalendarSeason::Summer, EAcCalendarSeason::Autumn};
static constexpr EAcSeasonMode SeasonModes[] = {EAcSeasonMode::Automatic, EAcSeasonMode::Choose, EAcSeasonMode::Off};
static constexpr EAcSeasonPace SeasonPaces[] = {
	EAcSeasonPace::Real, EAcSeasonPace::Dereth, EAcSeasonPace::Month, EAcSeasonPace::Day, EAcSeasonPace::SixHours};

const TCHAR* MattekarSeasonChoice::ToChoiceToken(const TOptional<EAcCalendarSeason>& Season)
{
	if (!Season.IsSet())
	{
		return TEXT("Off");
	}
	switch (*Season)
	{
	case EAcCalendarSeason::Winter: return TEXT("Winter");
	case EAcCalendarSeason::Spring: return TEXT("Spring");
	case EAcCalendarSeason::Summer: return TEXT("Summer");
	default: return TEXT("Autumn");
	}
}

bool MattekarSeasonChoice::ParseChoiceToken(const FString& Token, TOptional<EAcCalendarSeason>& OutSeason)
{
	const FString Trimmed = Token.TrimStartAndEnd();
	if (Trimmed.Equals(ToChoiceToken({}), ESearchCase::IgnoreCase))
	{
		OutSeason.Reset();
		return true;
	}
	for (const EAcCalendarSeason Season : ChoiceSeasons)
	{
		if (Trimmed.Equals(ToChoiceToken(Season), ESearchCase::IgnoreCase))
		{
			OutSeason = Season;
			return true;
		}
	}
	return false;
}

const TCHAR* MattekarSeasonChoice::ToScheduleToken(EAcSeasonMode Mode)
{
	switch (Mode)
	{
	case EAcSeasonMode::Choose: return TEXT("Manual");
	case EAcSeasonMode::Off: return TEXT("Off");
	default: return TEXT("Auto");
	}
}

const TCHAR* MattekarSeasonChoice::ToPaceToken(EAcSeasonPace Pace)
{
	switch (Pace)
	{
	case EAcSeasonPace::Dereth: return TEXT("Dereth");
	case EAcSeasonPace::Month: return TEXT("Month");
	case EAcSeasonPace::Day: return TEXT("Day");
	case EAcSeasonPace::SixHours: return TEXT("SixHours");
	default: return TEXT("Real");
	}
}

template <typename EnumType, int32 Count>
static bool ParseEnumToken(const FString& Token, const EnumType (&Values)[Count], const TCHAR* (*ToToken)(EnumType),
	EnumType& OutValue)
{
	const FString Trimmed = Token.TrimStartAndEnd();
	for (const EnumType Value : Values)
	{
		if (Trimmed.Equals(ToToken(Value), ESearchCase::IgnoreCase))
		{
			OutValue = Value;
			return true;
		}
	}
	return false;
}

MattekarSeasonChoice::FResolved MattekarSeasonChoice::Resolve(
	const FConfigFile& UserLayer, const TCHAR* Section, bool bLegacyWinter)
{
	FResolved Resolved;
	FString ChoiceToken;
	FString ScheduleToken;
	FString PaceToken;
	const bool bHasChoice = UserLayer.GetString(Section, Key, ChoiceToken);
	const bool bHasSchedule = UserLayer.GetString(Section, ScheduleKey, ScheduleToken);
	const bool bHasPace = UserLayer.GetString(Section, PaceKey, PaceToken);
	Resolved.bExplicit = bHasChoice || bHasSchedule || bHasPace;
	FAcSeasonSetting& Setting = Resolved.Setting;

	if (bHasPace && !ParseEnumToken(PaceToken, SeasonPaces, &ToPaceToken, Setting.Pace))
	{
		Resolved.Preserved.Pace = PaceToken;
	}

	if (!bHasChoice)
	{
		// Before the schedule: the legacy checkbox speaks, and an untouched profile is Automatic.
		if (bLegacyWinter)
		{
			Setting.Mode = EAcSeasonMode::Choose;
			Setting.Chosen = EAcCalendarSeason::Winter;
		}
		else
		{
			// Automatic; a schedule this build does not know is kept, as beside SeasonChoice=Auto.
			EAcSeasonMode Mode = EAcSeasonMode::Automatic;
			if (bHasSchedule && !ParseEnumToken(ScheduleToken, SeasonModes, &ToScheduleToken, Mode))
			{
				Resolved.Preserved.Schedule = ScheduleToken;
			}
		}
		return Resolved;
	}
	if (ChoiceToken.TrimStartAndEnd().Equals(AutomaticChoiceToken, ESearchCase::IgnoreCase))
	{
		// Automatic; a schedule this build does not know is kept.
		EAcSeasonMode Mode = EAcSeasonMode::Automatic;
		if (bHasSchedule && !ParseEnumToken(ScheduleToken, SeasonModes, &ToScheduleToken, Mode))
		{
			Resolved.Preserved.Schedule = ScheduleToken;
		}
		return Resolved;
	}
	TOptional<EAcCalendarSeason> Chosen;
	if (!ParseChoiceToken(ChoiceToken, Chosen))
	{
		// An unknown choice presents Off, as before the schedule.
		Setting.Mode = EAcSeasonMode::Off;
		Resolved.Preserved.Choice = ChoiceToken;
		return Resolved;
	}
	// A season is Choose and Off is Off whatever the schedule says: a newer build writes them only beside Manual and
	// Off, so any other pairing is an older build's later edit.
	if (Chosen.IsSet())
	{
		Setting.Mode = EAcSeasonMode::Choose;
		Setting.Chosen = *Chosen;
	}
	else
	{
		Setting.Mode = EAcSeasonMode::Off;
	}
	return Resolved;
}

FAcSeasonPreservedTokens MattekarSeasonChoice::KeepPreserved(
	const FAcSeasonSetting& Setting, const FAcSeasonPreservedTokens& Preserved)
{
	FAcSeasonPreservedTokens Kept;
	if (Setting.Mode == EAcSeasonMode::Automatic)
	{
		Kept.Schedule = Preserved.Schedule;
	}
	if (Setting.Pace == EAcSeasonPace::Real)
	{
		Kept.Pace = Preserved.Pace;
	}
	if (Setting.Mode == EAcSeasonMode::Off)
	{
		Kept.Choice = Preserved.Choice;
	}
	return Kept;
}

void MattekarSeasonChoice::Write(FConfigFile& UserLayer, const TCHAR* Section, const FAcSeasonSetting& Setting,
	const FAcSeasonPreservedTokens& Preserved)
{
	const FAcSeasonPreservedTokens Kept = KeepPreserved(Setting, Preserved);
	const bool bChoose = Setting.Mode == EAcSeasonMode::Choose;
	const TOptional<EAcCalendarSeason> Chosen = bChoose ? TOptional<EAcCalendarSeason>(Setting.Chosen) : NullOpt;
	UserLayer.SetString(Section, ScheduleKey,
		!Kept.Schedule.IsEmpty() ? *Kept.Schedule : ToScheduleToken(Setting.Mode));
	UserLayer.SetString(Section, PaceKey, !Kept.Pace.IsEmpty() ? *Kept.Pace : ToPaceToken(Setting.Pace));
	const TCHAR* ChoiceToken = Setting.Mode == EAcSeasonMode::Automatic ? AutomaticChoiceToken : ToChoiceToken(Chosen);
	UserLayer.SetString(Section, Key, !Kept.Choice.IsEmpty() ? *Kept.Choice : ChoiceToken);
	const bool bWinter = bChoose && Setting.Chosen == EAcCalendarSeason::Winter;
	UserLayer.SetString(Section, TEXT("bWinterEnabled"), bWinter ? TEXT("True") : TEXT("False"));
}
