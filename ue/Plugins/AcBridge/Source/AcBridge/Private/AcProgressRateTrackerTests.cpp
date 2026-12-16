#include "AcProgressRateTracker.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcCoreCharacterProjection.h"
#include "AcExperienceProgress.h"
#include "AcNativeCharacterData.h"
#include "Misc/AutomationTest.h"

// #8324: the experience bar's session tracking (gains only, a rolling 10 minutes and the session, paused out of world,
// a new session for another character or an Enlightenment), the bar's shape by Mode and character, its tooltip's
// session block and the report line, and the projection that carries luminance and the session's own level table.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcProgressRateTrackerTest,
	"Mattekar.UI.Experience.RateTracker",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcProgressRateTrackerTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	constexpr uint32 Player = 0x50000001;
	FAcProgressRateTracker Tracker;
	TestFalse(TEXT("no character yet: no session"), Tracker.HasSession());
	Tracker.Observe(1000.0, Player, 5000, 100);
	FAcProgressRates Rates = Tracker.GetRates(1030.0);
	TestTrue(TEXT("the first values are the baseline, not a gain"), Rates.SessionXp == 0 && Rates.SessionLuminance == 0);
	TestFalse(TEXT("no rate in the first minute"), Rates.SessionXpPerHour.IsSet() || Rates.RecentXpPerHour.IsSet());

	// 30 minutes in: 6,000 XP and 600 luminance earned, 4,000 XP and 400 luminance of it in the last 10 minutes.
	Tracker.Observe(1000.0 + 600.0, Player, 7000, 300);
	Tracker.Observe(1000.0 + 1500.0, Player, 9000, 500);
	Tracker.Observe(1000.0 + 1700.0, Player, 11000, 700);
	Rates = Tracker.GetRates(1000.0 + 1800.0);
	TestEqual(TEXT("the session's XP"), Rates.SessionXp, static_cast<int64>(6000));
	TestEqual(TEXT("the session's luminance"), Rates.SessionLuminance, static_cast<int64>(600));
	TestEqual(TEXT("30 minutes"), Rates.SessionSeconds, 1800.0, 1e-6);
	TestEqual(TEXT("XP per hour over the session"), Rates.SessionXpPerHour.Get(0.0), 12000.0, 1e-6);
	TestEqual(TEXT("XP per hour over the last 10 minutes"), Rates.RecentXpPerHour.Get(0.0), 24000.0, 1e-6);
	TestEqual(TEXT("luminance per hour over the last 10 minutes"), Rates.RecentLuminancePerHour.Get(0.0), 2400.0, 1e-6);

	// Spending: unassigned XP leaves the total alone; luminance spent at a Seer lowers the bank, no gain or loss, and
	// the next gain counts from the lower bank.
	Tracker.Observe(1000.0 + 1750.0, Player, 11000, 50);
	Tracker.Observe(1000.0 + 1790.0, Player, 11000, 150);
	Rates = Tracker.GetRates(1000.0 + 1800.0);
	TestEqual(TEXT("a spend is no loss; the gain after it counts"), Rates.SessionLuminance, static_cast<int64>(700));

	// Out of world for an hour: the clock stops, so the rates hold.
	Tracker.Pause(1000.0 + 1800.0);
	Tracker.Observe(1000.0 + 1800.0 + 3600.0, Player, 11000, 150);
	Rates = Tracker.GetRates(1000.0 + 1800.0 + 3600.0);
	TestEqual(TEXT("the session's time leaves out time out of world"), Rates.SessionSeconds, 1800.0, 1e-6);
	TestEqual(TEXT("the session's rate holds across a relog"), Rates.SessionXpPerHour.Get(0.0), 12000.0, 1e-6);

	// The window forgets gains older than 10 minutes of play.
	Rates = Tracker.GetRates(1000.0 + 1800.0 + 3600.0 + 700.0);
	TestEqual(TEXT("no gain in the last 10 minutes"), Rates.RecentXpPerHour.Get(-1.0), 0.0, 1e-6);

	// The player's reset: a new session from the values now.
	Tracker.Reset(10000.0);
	Rates = Tracker.GetRates(10000.0 + 120.0);
	TestTrue(TEXT("reset clears the session"), Rates.SessionXp == 0 && Rates.SessionLuminance == 0 &&
		FMath::IsNearlyEqual(Rates.SessionSeconds, 120.0));
	Tracker.Observe(10000.0 + 120.0, Player, 12000, 150);
	TestEqual(TEXT("a gain after the reset counts from the values at the reset"),
		Tracker.GetRates(10000.0 + 120.0).SessionXp, static_cast<int64>(1000));

	// An Enlightenment (the total back to zero) or another character: a new session, no negative gain.
	Tracker.Observe(10000.0 + 200.0, Player, 0, 0);
	TestEqual(TEXT("a lower total starts over"), Tracker.GetRates(10000.0 + 200.0).SessionXp, static_cast<int64>(0));
	Tracker.Observe(10000.0 + 300.0, Player, 500, 0);
	TestEqual(TEXT("and counts from there"), Tracker.GetRates(10000.0 + 300.0).SessionXp, static_cast<int64>(500));
	Tracker.Observe(10000.0 + 400.0, Player + 1, 900000, 0);
	TestEqual(TEXT("another character starts over"), Tracker.GetRates(10000.0 + 400.0).SessionXp, static_cast<int64>(0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcExperienceShapeTest,
	"Mattekar.UI.Experience.Shape",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcExperienceShapeTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	// A short table: the last level (4) is the highest. Dark Destiny's DATs end theirs at 126, retail's at 275.
	const TArray<int64> Thresholds = {0, 0, 1000, 2777, 5000};
	const FAcExperienceProgress Mid = AcExperienceProgress::Compute(2, 1500, 0, Thresholds);
	const FAcExperienceProgress Top = AcExperienceProgress::Compute(4, 6000, 0, Thresholds);
	const FAcExperienceProgress Unknown = AcExperienceProgress::Compute(9, 6000, 0, TArray<int64>());
	const FAcLuminanceProgress Locked = AcExperienceProgress::ComputeLuminance(0, 0);
	const FAcLuminanceProgress Banked = AcExperienceProgress::ComputeLuminance(250000, 1000000);
	TestFalse(TEXT("no cap: locked"), Locked.bUnlocked);
	TestEqual(TEXT("a quarter banked"), Banked.Fraction, 0.25, 1e-9);
	TestTrue(TEXT("at the cap: full"), AcExperienceProgress::ComputeLuminance(1500000, 1500000).IsFull());

	using EMode = EAcExperienceBarMode;
	const auto Shape = [](EMode Mode, const FAcExperienceProgress& Xp, const FAcLuminanceProgress& Lum)
	{
		return AcExperienceProgress::ResolveShape(Mode, Xp, Lum);
	};
	TestTrue(TEXT("Auto, no luminance: XP alone"), Shape(EMode::Auto, Mid, Locked) == FAcExperienceBarShape{true, false});
	TestTrue(TEXT("Auto, no luminance at the highest level: XP alone"),
		Shape(EMode::Auto, Top, Locked) == FAcExperienceBarShape{true, false});
	TestTrue(TEXT("Auto, luminance: split"), Shape(EMode::Auto, Mid, Banked).IsSplit());
	TestTrue(TEXT("Auto, luminance at the table's highest level: luminance alone"),
		Shape(EMode::Auto, Top, Banked) == FAcExperienceBarShape{false, true});
	TestTrue(TEXT("Auto, a level the table does not know is not the highest: split"),
		Shape(EMode::Auto, Unknown, Banked).IsSplit());
	TestTrue(TEXT("XP forced: XP alone"), Shape(EMode::Experience, Mid, Banked) == FAcExperienceBarShape{true, false});
	TestTrue(TEXT("Luminance forced: luminance alone, even locked"),
		Shape(EMode::Luminance, Mid, Locked) == FAcExperienceBarShape{false, true});

	// At the highest level ACE adds no XP, so its rates go; a server that still awards it shows them.
	FAcProgressRates Rates;
	TestFalse(TEXT("highest level, nothing earned: no XP rates"), AcExperienceProgress::ShowsXpRates(Top, Rates));
	Rates.SessionXp = 10;
	TestTrue(TEXT("highest level, XP earned anyway: XP rates"), AcExperienceProgress::ShowsXpRates(Top, Rates));
	TestTrue(TEXT("below it: XP rates"), AcExperienceProgress::ShowsXpRates(Mid, FAcProgressRates()));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcExperienceSessionTooltipTest,
	"Mattekar.UI.Experience.SessionTooltip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcExperienceSessionTooltipTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	const TArray<int64> Thresholds = {0, 0, 1000, 2777, 5000};
	const FAcExperienceProgress Mid = AcExperienceProgress::Compute(2, 1777, 7, Thresholds);
	const FAcLuminanceProgress Banked = AcExperienceProgress::ComputeLuminance(250000, 1000000);
	FAcProgressRates Rates;
	Rates.SessionSeconds = 4320.0;
	Rates.SessionXp = 3000;
	Rates.SessionLuminance = 60000;
	Rates.RecentXpPerHour = 2000.0;
	Rates.SessionXpPerHour = 2500.0;
	Rates.RecentLuminancePerHour = 0.0;
	Rates.SessionLuminancePerHour = 50000.0;
	// A passing hover: the short form, the session's block behind Ctrl.
	TestEqual(TEXT("the short tooltip"), AcExperienceProgress::BuildBarTooltip(Mid, Banked, &Rates, false).ToText().ToString(),
		FString(TEXT(
		"Level 2\n"
		"Earned this level: 777 of 1,777 (43.7%)\n"
		"XP to level 3: 1,000\n"
		"Total XP: 1,777\n"
		"Unassigned XP: 7\n"
		"Luminance: 250,000 of 1,000,000 (25.0%)\n"
		"Hold Ctrl for this session's rates.")));
	TestEqual(TEXT("the whole tooltip, Ctrl held"), AcExperienceProgress::BuildBarTooltip(Mid, Banked, &Rates, true).ToText().ToString(),
		FString(TEXT(
		"Level 2\n"
		"Earned this level: 777 of 1,777 (43.7%)\n"
		"XP to level 3: 1,000\n"
		"Total XP: 1,777\n"
		"Unassigned XP: 7\n"
		"Luminance\n"
		"Banked: 250,000 of 1,000,000 (25.0%)\n"
		"This session\n"
		"Time: 1h 12m\n"
		"XP earned: 3,000\n"
		"XP per hour, last 10 min: 2,000\n"
		"XP per hour, this session: 2,500\n"
		"Level 3 in: 30m\n"
		"Luminance earned: 60,000\n"
		"Luminance per hour, last 10 min: 0\n"
		"Luminance per hour, this session: 50,000\n"
		"Bank full in: 15h 0m\n"
		"Right-click to reset tracking or report it.")));
	const FAcLuminanceProgress Full = AcExperienceProgress::ComputeLuminance(1000000, 1000000);
	const FString FullText = AcExperienceProgress::BuildBarTooltip(Mid, Full, nullptr, false).ToText().ToString();
	TestTrue(TEXT("a full bank warns"), FullText.Contains(TEXT("Your luminance bank is full.")));
	TestFalse(TEXT("no session: no session block"), FullText.Contains(TEXT("This session")));
	TestFalse(TEXT("and no Ctrl hint"), FullText.Contains(TEXT("Hold Ctrl")));
	FAcProgressRates Early;
	Early.SessionSeconds = 20.0;
	TestTrue(TEXT("no rate in the first minute reads as a dash"),
		AcExperienceProgress::BuildBarTooltip(Mid, Banked, &Early, true).ToText().ToString().Contains(
			TEXT("XP per hour, this session: --")));

	TestEqual(TEXT("the report line"), AcExperienceProgress::BuildReport(Mid, Banked, Rates), FString(TEXT(
		"XP: 3,000 in 1h 12m (2,500/h, last 10 min 2,000/h). Level 3 in 30m. "
		"Luminance: 60,000 in 1h 12m (50,000/h, last 10 min 0/h). Bank full in 15h 0m.")));
	const FAcExperienceProgress Top = AcExperienceProgress::Compute(4, 6000, 0, Thresholds);
	FAcProgressRates Capped = Rates;
	Capped.SessionXp = 0;
	TestEqual(TEXT("at the highest level with no XP earned, the report is luminance alone"),
		AcExperienceProgress::BuildReport(Top, Full, Capped), FString(TEXT(
		"Luminance: 60,000 in 1h 12m (50,000/h, last 10 min 0/h). Bank full.")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcExperienceProjectionTest,
	"Mattekar.UI.Experience.Projection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcExperienceProjectionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	constexpr uint32 Player = 0x50001234;
	FAcNativeCharacterData Source{};
	Source.PlayerId = Player;
	Source.Qualities.Attributes.WireMask = 0x1FF;
	Source.Qualities.Properties.Integers.Entries[0x19] = 126;
	auto& LongIntegers = Source.Qualities.Properties.LongIntegers.Entries;
	LongIntegers[1] = 4286609098;
	LongIntegers[2] = 1234;
	LongIntegers[6] = 36000;
	LongIntegers[7] = 1250000;
	FAcCoreCharacterTables Tables{};
	for (size_t Index = 0; Index < Tables.Qualities.VitalFormulas.size(); ++Index)
	{
		Tables.Qualities.VitalFormulas[Index].Divisor = 1;
	}
	// The session's own DATs' table (a custom server's may end at another level than retail's).
	Tables.Qualities.CharacterLevelExperience = {0, 0, 1000, 4286609098};
	FAcCharacterSnapshotState Projected{};
	FAcCharacterBuffSplitState Split{};
	if (!TestTrue(TEXT("the character projects"), AcProjectNativeCharacter(Source, Tables, 1, 1, Projected, Split)))
	{
		return false;
	}
	TestEqual(TEXT("banked luminance"), Projected.AvailableLuminance, static_cast<int64>(36000));
	TestEqual(TEXT("the server's cap"), Projected.MaximumLuminance, static_cast<int64>(1250000));
	TestTrue(TEXT("the session's level table"), Projected.LevelThresholds == TArray<int64>({0, 0, 1000, 4286609098}));
	return true;
}

#endif
