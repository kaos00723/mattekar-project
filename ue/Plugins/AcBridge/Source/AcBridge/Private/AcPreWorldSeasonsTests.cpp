// #8196: character select's Seasons notice gate, the hat's socket and the snowfall.

#include "AcPreWorldSeasons.h"

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAcPreWorldSeasonsNoticeGateTest,
	"Mattekar.Seasons.PreWorld.NoticeGate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcPreWorldSeasonsNoticeGateTest::RunTest(const FString& Parameters)
{
	AcPreWorldSeasons::FNoticeGate Player;
	Player.bRosterReady = true;
	Player.bSeasonsAvailable = true;
	Player.bAutoShowAllowed = true;
	Player.bSettingsIdle = true;
	TestTrue(TEXT("A player's first character list shows it"), AcPreWorldSeasons::ShouldShowNotice(Player));
	TestTrue(TEXT("and records it as seen"), AcPreWorldSeasons::ShouldRecordNotice(Player));

	AcPreWorldSeasons::FNoticeGate Seen = Player;
	Seen.bSeen = true;
	TestFalse(TEXT("Once seen it does not come back"), AcPreWorldSeasons::ShouldShowNotice(Seen));
	Seen.bShowing = true;
	TestTrue(TEXT("but the screen that showed it keeps it until answered"), AcPreWorldSeasons::ShouldShowNotice(Seen));
	TestFalse(TEXT("without recording it again"), AcPreWorldSeasons::ShouldRecordNotice(Seen));

	AcPreWorldSeasons::FNoticeGate Unavailable = Player;
	Unavailable.bSeasonsAvailable = false;
	TestFalse(TEXT("Not where seasons are not offered"), AcPreWorldSeasons::ShouldShowNotice(Unavailable));
	AcPreWorldSeasons::FNoticeGate OriginalView = Player;
	OriginalView.bOriginalView = true;
	TestFalse(TEXT("Not in Original View"), AcPreWorldSeasons::ShouldShowNotice(OriginalView));
	TestFalse(TEXT("which records nothing"), AcPreWorldSeasons::ShouldRecordNotice(OriginalView));
	AcPreWorldSeasons::FNoticeGate Waiting = Player;
	Waiting.bRosterReady = false;
	TestFalse(TEXT("Not before the character list is up"), AcPreWorldSeasons::ShouldShowNotice(Waiting));
	TestFalse(TEXT("so a wait never spends it"), AcPreWorldSeasons::ShouldRecordNotice(Waiting));
	AcPreWorldSeasons::FNoticeGate Drafting = Player;
	Drafting.bSettingsIdle = false;
	TestFalse(TEXT("Not first shown while a settings draft is open"), AcPreWorldSeasons::ShouldShowNotice(Drafting));
	TestFalse(TEXT("so its save never commits a draft's previews"), AcPreWorldSeasons::ShouldRecordNotice(Drafting));
	Drafting.bShowing = true;
	Drafting.bSeen = true;
	TestTrue(TEXT("A card already up stays while a draft opens"), AcPreWorldSeasons::ShouldShowNotice(Drafting));
	AcPreWorldSeasons::FNoticeGate ForcedThenAuto = Player;
	ForcedThenAuto.bShowing = true;
	ForcedThenAuto.bSettingsIdle = false;
	TestTrue(TEXT("A forced card left to the automatic rule stays up"), AcPreWorldSeasons::ShouldShowNotice(ForcedThenAuto));
	TestFalse(TEXT("but is not recorded while a draft is open"), AcPreWorldSeasons::ShouldRecordNotice(ForcedThenAuto));
	ForcedThenAuto.bSettingsIdle = true;
	ForcedThenAuto.bAutoShowAllowed = false;
	TestFalse(TEXT("nor in the editor"), AcPreWorldSeasons::ShouldRecordNotice(ForcedThenAuto));
	AcPreWorldSeasons::FNoticeGate Editor = Player;
	Editor.bAutoShowAllowed = false;
	TestFalse(TEXT("Not by itself in the editor or an unattended run"), AcPreWorldSeasons::ShouldShowNotice(Editor));

	AcPreWorldSeasons::FNoticeGate Forced = Editor;
	Forced.bSeen = true;
	Forced.Override = 1;
	TestTrue(TEXT("ac.Seasons.Notice 1 shows it anywhere"), AcPreWorldSeasons::ShouldShowNotice(Forced));
	Forced.bSeen = false;
	TestFalse(TEXT("and never records it"), AcPreWorldSeasons::ShouldRecordNotice(Forced));
	Forced.bOriginalView = true;
	TestFalse(TEXT("Original View still wins over the override"), AcPreWorldSeasons::ShouldShowNotice(Forced));
	AcPreWorldSeasons::FNoticeGate Never = Player;
	Never.Override = 0;
	TestFalse(TEXT("ac.Seasons.Notice 0 hides it"), AcPreWorldSeasons::ShouldShowNotice(Never));
	TestFalse(TEXT("and records nothing"), AcPreWorldSeasons::ShouldRecordNotice(Never));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAcPreWorldSeasonsHatSocketTest,
	"Mattekar.Seasons.PreWorld.HatSocket",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcPreWorldSeasonsHatSocketTest::RunTest(const FString& Parameters)
{
	const AcPreWorldSeasons::FHatSocket Socket = AcPreWorldSeasons::HatSocket();
	constexpr float EmblemSize = 220.0f;
	const FVector2D Offset = AcPreWorldSeasons::HatOffset(Socket, EmblemSize);
	const double HatSize = Socket.WidthShare * EmblemSize;
	// The hat's pivot lands on the anchor, whatever size the emblem is drawn at.
	TestTrue(TEXT("The pivot lands on the anchor"),
		(Offset + Socket.Pivot * HatSize).Equals(Socket.Anchor * EmblemSize, 0.001));
	const FVector2D Doubled = AcPreWorldSeasons::HatOffset(Socket, EmblemSize * 2.0f);
	TestTrue(TEXT("and the offset scales with the emblem"), Doubled.Equals(Offset * 2.0, 0.001));

	// The wobble stays small, moves, and its wiggle starts and ends at rest (no jump at either edge).
	float Largest = 0.0f;
	for (int32 Step = 0; Step < 2800; ++Step)
	{
		Largest = FMath::Max(Largest, FMath::Abs(AcPreWorldSeasons::HatWobbleDegrees(Step * 0.005)));
	}
	TestTrue(TEXT("The wobble never leans more than 9 degrees"), Largest <= 9.0f);
	TestTrue(TEXT("and it does move"), Largest >= 4.0f);
	const float BeforeWiggle = AcPreWorldSeasons::HatWobbleDegrees(6.9999);
	const float AtWiggle = AcPreWorldSeasons::HatWobbleDegrees(7.0);
	const float AfterWiggle = AcPreWorldSeasons::HatWobbleDegrees(7.5);
	const float SwayAfter = 4.0f * FMath::Sin(7.5 * (2.0 * PI / 3.2));
	TestTrue(TEXT("The wiggle eases in"), FMath::Abs(AtWiggle - BeforeWiggle) < 0.05f);
	TestTrue(TEXT("and out"), FMath::Abs(AfterWiggle - SwayAfter) < 0.05f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAcPreWorldSeasonsSnowfallTest,
	"Mattekar.Seasons.PreWorld.Snowfall",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcPreWorldSeasonsSnowfallTest::RunTest(const FString& Parameters)
{
	const FVector2D Area(1600.0, 900.0);
	bool bAllInside = true;
	bool bAllFall = true;
	for (int32 Index = 0; Index < AcPreWorldSeasons::FlakeCount; ++Index)
	{
		for (double Seconds : {0.0, 1.0, 17.5, 3600.0})
		{
			const AcPreWorldSeasons::FFlake Flake = AcPreWorldSeasons::FlakeAt(Index, Seconds, Area);
			// A flake is never drawn more than its sway outside the area, and never in a band off its top or bottom.
			bAllInside &= Flake.Position.Y >= -Flake.Diameter - 0.001 && Flake.Position.Y <= Area.Y + Flake.Diameter + 0.001;
			bAllInside &= Flake.Position.X >= -24.0 && Flake.Position.X <= Area.X + 24.0;
			bAllInside &= Flake.Diameter >= 3.0f && Flake.Diameter <= 6.0f && Flake.Opacity > 0.0f && Flake.Opacity < 1.0f;
		}
		// Over a short step every flake moves down (a wrap would be a jump to the top).
		const AcPreWorldSeasons::FFlake Before = AcPreWorldSeasons::FlakeAt(Index, 2.0, Area);
		const AcPreWorldSeasons::FFlake After = AcPreWorldSeasons::FlakeAt(Index, 2.05, Area);
		bAllFall &= After.Position.Y > Before.Position.Y || After.Position.Y < Before.Position.Y - Area.Y * 0.5;
	}
	TestTrue(TEXT("Every flake stays in the area"), bAllInside);
	TestTrue(TEXT("Every flake falls"), bAllFall);
	const AcPreWorldSeasons::FFlake First = AcPreWorldSeasons::FlakeAt(0, 5.0, Area);
	const AcPreWorldSeasons::FFlake Second = AcPreWorldSeasons::FlakeAt(1, 5.0, Area);
	TestFalse(TEXT("Flakes do not fall in step"), First.Position.Equals(Second.Position, 1.0));
	return true;
}

#endif
