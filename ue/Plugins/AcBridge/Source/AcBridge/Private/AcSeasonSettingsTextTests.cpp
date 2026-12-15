#include "AcSeasonSettingsText.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "Misc/AutomationTest.h"
#include "Misc/Timespan.h"

// ADR 0062 section 11: the status line under the Season rows, for each way the schedule can answer: off, chosen, a
// world's pin, a season not built yet, and the next change counted in days, in hours, and under an hour.

static FAcSeasonSetting SeasonSettingOf(EAcSeasonMode Mode, EAcSeasonPace Pace = EAcSeasonPace::Real,
	EAcCalendarSeason Chosen = EAcCalendarSeason::Winter)
{
	FAcSeasonSetting Setting;
	Setting.Mode = Mode;
	Setting.Pace = Pace;
	Setting.Chosen = Chosen;
	return Setting;
}

/** The status line for Setting at Now, with no Dereth clock and no world pin unless given. */
static FString SeasonStatusAt(const FAcSeasonSetting& Setting, const FDateTime& Now,
	const TOptional<EAcCalendarSeason>& WorldPin = {})
{
	const AcSeasonSchedule::FResult Schedule = AcSeasonSchedule::Resolve(Setting, Now, {}, WorldPin);
	return AcSeasonSettingsText::Status(Setting, Schedule, Now).ToString();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSeasonSettingsStatusTextTest,
	"Mattekar.Seasons.SettingsStatusText",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSeasonSettingsStatusTextTest::RunTest(const FString&)
{
	const FDateTime MidDecember(2026, 12, 13, 12);
	const FAcSeasonSetting Automatic;

	TestEqual(TEXT("Off"), SeasonStatusAt(SeasonSettingOf(EAcSeasonMode::Off), MidDecember),
		FString(TEXT("Seasons are off. The world keeps its usual look.")));
	TestEqual(TEXT("a chosen season stays"),
		SeasonStatusAt(SeasonSettingOf(EAcSeasonMode::Choose, EAcSeasonPace::Real, EAcCalendarSeason::Winter),
			MidDecember),
		FString(TEXT("Now: Winter -- stays until you change it")));
	TestEqual(TEXT("a chosen Autumn stays"),
		SeasonStatusAt(SeasonSettingOf(EAcSeasonMode::Choose, EAcSeasonPace::Real, EAcCalendarSeason::Autumn),
			MidDecember),
		FString(TEXT("Now: Autumn -- stays until you change it")));
	TestEqual(TEXT("a chosen Summer shows the standard world look"),
		SeasonStatusAt(SeasonSettingOf(EAcSeasonMode::Choose, EAcSeasonPace::Real, EAcCalendarSeason::Summer),
			MidDecember),
		FString(TEXT("Now: Summer (standard world look) -- stays until you change it")));
	TestEqual(TEXT("a world's pin names the world"), SeasonStatusAt(Automatic, MidDecember, EAcCalendarSeason::Spring),
		FString(TEXT("Set by this world: Spring")));
	TestEqual(TEXT("Off is off under a world's pin too"),
		SeasonStatusAt(SeasonSettingOf(EAcSeasonMode::Off), MidDecember, EAcCalendarSeason::Spring),
		FString(TEXT("Seasons are off. The world keeps its usual look.")));

	// The real seasons: Spring on 1 March, 78 calendar days from 13 December.
	const FDateTime FirstOfMarch(2027, 3, 1);
	TestEqual(TEXT("the next change in days, with its date"), SeasonStatusAt(Automatic, MidDecember),
		FString::Printf(TEXT("Now: Winter -- Spring arrives %s (in 78 days)"),
			*AcSeasonSettingsText::ChangeDate(FirstOfMarch).ToString()));
	if (FInternationalization::Get().GetCurrentLocale()->GetName().StartsWith(TEXT("en")))
	{
		TestEqual(TEXT("the date is the short month and day"), AcSeasonSettingsText::ChangeDate(FirstOfMarch).ToString(),
			FString(TEXT("Mar 1")));
		TestEqual(TEXT("on its UTC date, late in the day too"),
			AcSeasonSettingsText::ChangeDate(FDateTime(2027, 3, 1, 23, 30)).ToString(), FString(TEXT("Mar 1")));
	}
	TestEqual(TEXT("built Autumn, then the next change"), SeasonStatusAt(Automatic, FDateTime(2026, 11, 19, 12)),
		FString::Printf(TEXT("Now: Autumn -- Winter arrives %s (in 12 days)"),
			*AcSeasonSettingsText::ChangeDate(FDateTime(2026, 12, 1)).ToString()));
	TestEqual(TEXT("Summer on the schedule shows the standard world look, then the next change"),
		SeasonStatusAt(Automatic, FDateTime(2026, 8, 20, 12)),
		FString::Printf(TEXT("Now: Summer (standard world look) -- Autumn arrives %s (in 12 days)"),
			*AcSeasonSettingsText::ChangeDate(FDateTime(2026, 9, 1)).ToString()));

	// Every 6 hours from the Winter epoch: under two days the change is counted in hours, then under an hour.
	const FAcSeasonSetting SixHours = SeasonSettingOf(EAcSeasonMode::Automatic, EAcSeasonPace::SixHours);
	const FDateTime Epoch = AcSeasonSchedule::Epoch();
	TestEqual(TEXT("hours"), SeasonStatusAt(SixHours, Epoch + FTimespan::FromHours(1.0)),
		FString(TEXT("Now: Winter -- Spring arrives in 5 hours")));
	TestEqual(TEXT("one hour"), SeasonStatusAt(SixHours, Epoch + FTimespan::FromHours(5.0)),
		FString(TEXT("Now: Winter -- Spring arrives in 1 hour")));
	TestEqual(TEXT("under an hour"), SeasonStatusAt(SixHours, Epoch + FTimespan(5, 31, 0)),
		FString(TEXT("Now: Winter -- Spring arrives in under an hour")));

	// The hours-to-days boundary, on a schedule answer of the test's own.
	AcSeasonSchedule::FResult Turning;
	Turning.Presented = AcSeasonSchedule::Present(EAcCalendarSeason::Winter);
	Turning.Calendar = EAcCalendarSeason::Winter;
	Turning.Source = AcSeasonSchedule::ESource::Schedule;
	Turning.NextSeason = EAcCalendarSeason::Spring;
	Turning.NextChange = MidDecember + FTimespan::FromHours(47.0);
	TestEqual(TEXT("47 hours are hours"), AcSeasonSettingsText::Status(Automatic, Turning, MidDecember).ToString(),
		FString(TEXT("Now: Winter -- Spring arrives in 47 hours")));
	Turning.NextChange = MidDecember + FTimespan::FromHours(48.0);
	TestEqual(TEXT("48 hours are days"), AcSeasonSettingsText::Status(Automatic, Turning, MidDecember).ToString(),
		FString::Printf(TEXT("Now: Winter -- Spring arrives %s (in 2 days)"),
			*AcSeasonSettingsText::ChangeDate(*Turning.NextChange).ToString()));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
