#if WITH_DEV_AUTOMATION_TESTS

#include "AcBridgeSubsystem.h"
#include "AcFrameContext.h"
#include "AcHudLayoutTestViewport.h"
#include "AcStatusOnlyComponents.h"
#include "AcStatusOnlyDomain.h"
#include "AcStatusOnlyPanel.h"
#include "AcTextStyle.h"
#include "AcUiPresentation.h"
#include "AcUiZBands.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcStatusOnlySnapshotFormattingTest,
	"Mattekar.UI.StatusOnly.SnapshotFormatting",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcStatusOnlySnapshotFormattingTest::RunTest(const FString&)
{
	FAcStatusOnlyPanelSnapshot Empty;
	TestEqual(TEXT("empty character name falls back cleanly"),
		Empty.FormatCharacterName().ToString(), FString(TEXT("Adventurer")));
	TestEqual(TEXT("invalid vital formats as dashes"),
		FAcStatusOnlyPanelSnapshot::FormatVitalValue(false, 100, 200).ToString(), FString(TEXT("-- / --")));
	TestEqual(TEXT("zero max vital fraction is zero"),
		FAcStatusOnlyPanelSnapshot::ComputeVitalFraction(50, 0), 0.0f);
	TestEqual(TEXT("empty target reads No target"),
		Empty.FormatTarget().ToString(), FString(TEXT("No target")));
	TestEqual(TEXT("indoor location reads Interior without hex id"),
		Empty.FormatLocation().ToString(), FString(TEXT("Interior")));
	TestEqual(TEXT("invalid link reads Unavailable"),
		Empty.FormatLink().ToString(), FString(TEXT("Unavailable")));
	TestEqual(TEXT("invalid VRAM reads Unavailable"),
		Empty.FormatVram().ToString(), FString(TEXT("Unavailable")));

	FAcStatusOnlyPanelSnapshot Live;
	Live.CharacterName = TEXT("Asheron");
	Live.bVitalsValid = true;
	Live.HealthCurrent = 250;
	Live.HealthMax = 500;
	Live.bHasTarget = true;
	Live.TargetName = TEXT("Drudge Skulker");
	Live.bTargetHealthValid = true;
	Live.TargetHealthFraction = 0.724f;
	Live.bHasCoordinates = true;
	Live.NorthSouth = 42.3;
	Live.EastWest = -33.7;
	Live.bLinkValid = true;
	Live.bLinkConnected = true;
	Live.bLatencyValid = true;
	Live.LatencyMs = 24;
	Live.bVramValid = true;
	Live.VramUsedMb = 640.4f;
	Live.VramBudgetMb = 15420.0f;
	Live.bRendererHibernated = true;

	TestEqual(TEXT("character name preserved"), Live.FormatCharacterName().ToString(), FString(TEXT("Asheron")));
	TestTrue(TEXT("vital fraction computes half"),
		FMath::IsNearlyEqual(FAcStatusOnlyPanelSnapshot::ComputeVitalFraction(250, 500), 0.5f));
	TestEqual(TEXT("target includes rounded health percent"),
		Live.FormatTarget().ToString(), FString(TEXT("Drudge Skulker (72%)")));
	TestEqual(TEXT("outdoor coordinates format north-south then east-west"),
		Live.FormatLocation().ToString(), FString(TEXT("42.3N, 33.7W")));
	TestEqual(TEXT("connected link includes latency"),
		Live.FormatLink().ToString(), FString(TEXT("Connected (24 ms)")));
	TestTrue(TEXT("VRAM includes used and budget in MB"),
		Live.FormatVram().ToString().Contains(TEXT("640 MB")) && Live.FormatVram().ToString().Contains(TEXT("MB")));
	TestEqual(TEXT("hibernated phase label"),
		Live.FormatRendererPhase().ToString(), FString(TEXT("3D rendering paused")));
	TestFalse(TEXT("location never leaks hex prefix"), Live.FormatLocation().ToString().Contains(TEXT("0x")));

	Live.bInPortalSpace = true;
	TestEqual(TEXT("portal space overrides coordinates"),
		Live.FormatLocation().ToString(), FString(TEXT("In portal space")));

	Live.bLinkConnected = false;
	TestEqual(TEXT("disconnected link reports Disconnected"),
		Live.FormatLink().ToString(), FString(TEXT("Disconnected")));

	TestEqual(TEXT("combat stances format cleanly"),
		FAcStatusOnlyPanelSnapshot::FormatStance(EAcInputCombatModes::Magic).ToString(), FString(TEXT("Magic")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcStatusOnlyPanelWidgetTest,
	"Mattekar.UI.StatusOnly.PanelWidgetAndViewportMount",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcStatusOnlyPanelWidgetTest::RunTest(const FString&)
{
	FHudLayoutTestViewport TestViewport;
	UGameViewportClient* Viewport = TestViewport.World ? TestViewport.World->GetGameViewport() : nullptr;
	if (!TestNotNull(TEXT("test viewport exists"), Viewport))
	{
		return false;
	}

	TSharedRef<SAcStatusOnlyPanel> Panel = SNew(SAcStatusOnlyPanel);
	Viewport->AddViewportWidgetContent(Panel, AcUiZBands::StatusOnlyPanel);
	ON_SCOPE_EXIT
	{
		Viewport->RemoveViewportWidgetContent(Panel);
	};

	FAcStatusOnlyPanelSnapshot Snapshot;
	Snapshot.CharacterName = TEXT("Rizutopa");
	Snapshot.bVitalsValid = true;
	Snapshot.HealthCurrent = 310;
	Snapshot.HealthMax = 350;
	Snapshot.StaminaCurrent = 280;
	Snapshot.StaminaMax = 300;
	Snapshot.ManaCurrent = 400;
	Snapshot.ManaMax = 400;
	Snapshot.CombatMode = EAcInputCombatModes::Melee;
	Snapshot.bHasTarget = true;
	Snapshot.TargetName = TEXT("Banderling Scout");
	Snapshot.bTargetHealthValid = true;
	Snapshot.TargetHealthFraction = 0.50f;
	Snapshot.bHasCoordinates = true;
	Snapshot.NorthSouth = -33.6;
	Snapshot.EastWest = 72.8;
	Snapshot.bLinkValid = true;
	Snapshot.bLinkConnected = true;
	Snapshot.bLatencyValid = true;
	Snapshot.LatencyMs = 15;
	Snapshot.bVramValid = true;
	Snapshot.VramUsedMb = 580.0f;
	Snapshot.VramBudgetMb = 16000.0f;
	Snapshot.bRendererHibernated = true;
	Snapshot.RecentChat.Add({TEXT("[VTank]: Following leader."), AcTextStyle::Info()});
	Snapshot.RecentChat.Add({TEXT("You say, \"Ready.\""), AcTextStyle::Text()});

	Panel->UpdateSnapshot(Snapshot);
	TestEqual(TEXT("panel reflects character name"), Panel->GetCharacterNameText().ToString(), FString(TEXT("Rizutopa")));
	TestEqual(TEXT("panel reflects target"), Panel->GetTargetText().ToString(), FString(TEXT("Banderling Scout (50%)")));
	TestEqual(TEXT("panel reflects coordinates"), Panel->GetLocationText().ToString(), FString(TEXT("33.6S, 72.8E")));
	TestEqual(TEXT("panel reflects link"), Panel->GetLinkText().ToString(), FString(TEXT("Connected (15 ms)")));
	TestTrue(TEXT("panel reflects VRAM"), Panel->GetVramText().ToString().Contains(TEXT("580 MB")));

	// Exercise live High Contrast refresh path cleanly and restore prior override.
	const TOptional<bool> PriorHighContrast = AcUiPresentation::GetHighContrastOverride();
	ON_SCOPE_EXIT
	{
		AcUiPresentation::SetHighContrastOverride(PriorHighContrast);
	};
	AcUiPresentation::SetHighContrastOverride(true);
	Panel->RefreshTheme();
	AcUiPresentation::SetHighContrastOverride(false);
	Panel->RefreshTheme();

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcStatusOnlyBurdenRowTest,
	"Mattekar.UI.StatusOnly.BurdenRow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcStatusOnlyBurdenRowTest::RunTest(const FString&)
{
	TSharedRef<SAcStatusOnlyPanel> Panel = SNew(SAcStatusOnlyPanel);
	FAcStatusOnlyPanelSnapshot Snapshot;
	Panel->UpdateSnapshot(Snapshot);
	TestEqual(TEXT("unknown burden reads Unavailable"), Panel->GetBurdenText().ToString(), FString(TEXT("Unavailable")));
	TestEqual(TEXT("unknown burden is muted"), Panel->GetBurdenTextColor(), AcTextStyle::TextMuted());

	Snapshot.bBurdenValid = true;
	Snapshot.BurdenCurrent = 3000;
	Snapshot.BurdenCapacity = 6000;
	Panel->UpdateSnapshot(Snapshot);
	TestEqual(TEXT("a light load shows weight over capacity and the percent"),
		Panel->GetBurdenText().ToString(), FString(TEXT("3,000 / 6,000 (50%)")));
	TestEqual(TEXT("a light load reads as plain text"), Panel->GetBurdenTextColor(), AcTextStyle::Text());

	Snapshot.BurdenCurrent = 6000;
	Panel->UpdateSnapshot(Snapshot);
	TestEqual(TEXT("exactly a full load is not flagged"), Panel->GetBurdenTextColor(), AcTextStyle::Text());

	Snapshot.BurdenCurrent = 8040;
	Panel->UpdateSnapshot(Snapshot);
	TestEqual(TEXT("over capacity shows past 100%"), Panel->GetBurdenText().ToString(), FString(TEXT("8,040 / 6,000 (134%)")));
	TestEqual(TEXT("over capacity is flagged in the warning colour"), Panel->GetBurdenTextColor(), AcTextStyle::Warning());

	Snapshot.BurdenCurrent = 12000;
	Panel->UpdateSnapshot(Snapshot);
	TestEqual(TEXT("twice the capacity is flagged in the negative colour"),
		Panel->GetBurdenTextColor(), AcTextStyle::Negative());

	// The flag follows a contrast change, as the other rows do.
	const TOptional<bool> PriorHighContrast = AcUiPresentation::GetHighContrastOverride();
	ON_SCOPE_EXIT
	{
		AcUiPresentation::SetHighContrastOverride(PriorHighContrast);
	};
	AcUiPresentation::SetHighContrastOverride(true);
	Panel->RefreshTheme();
	TestEqual(TEXT("high contrast keeps the flag in that theme's negative colour"),
		Panel->GetBurdenTextColor(), AcTextStyle::Negative());
	return true;
}

static FString AcStatusOnlyDescribeCounts(const TArray<FAcStatusOnlyComponentCount>& Counts)
{
	TArray<FString> Parts;
	for (const FAcStatusOnlyComponentCount& Count : Counts)
	{
		const TCHAR* Level = Count.Level == EAcStatusOnlyComponentLevel::Empty ? TEXT("!")
			: Count.Level == EAcStatusOnlyComponentLevel::Low ? TEXT("?") : TEXT("");
		Parts.Add(FString::Printf(TEXT("%s %lld%s"), *Count.Label.ToString(), Count.Count, Level));
	}
	return FString::Join(Parts, TEXT(", "));
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcStatusOnlyComponentCountsTest,
	"Mattekar.UI.StatusOnly.ComponentCounts",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcStatusOnlyComponentCountsTest::RunTest(const FString&)
{
	// Red 90 and Blue 25 tapers, Iron 8, Lead 40 and Mana 15 scarabs; the Prismatic Taper and the other tiers none.
	TMap<int64, int64> Held = {{1650, 90}, {1643, 25}, {689, 8}, {691, 40}, {37155, 15}, {9999, 500}};
	const auto CountHeld = [&Held](int64 Wcid) { return Held.FindRef(Wcid); };
	TSet<int64> Seen;

	AcStatusOnlyComponents::FCounts Counts = AcStatusOnlyComponents::Collect(CountHeld, 10, Seen);
	TestEqual(TEXT("colored tapers are summed; no Prismatic line while none was carried"),
		AcStatusOnlyDescribeCounts(Counts.Tapers), FString(TEXT("Colored 115")));
	TestEqual(TEXT("only the tiers carried, in tier order, under 10 low"),
		AcStatusOnlyDescribeCounts(Counts.Scarabs), FString(TEXT("Lead 40, Iron 8?, Mana 15")));

	// Casting spends some: the last Iron scarab goes and the red tapers run low.
	Held.Add(689, 0);
	Held.Add(1650, 0);
	Held.Add(1643, 4);
	Counts = AcStatusOnlyComponents::Collect(CountHeld, 10, Seen);
	TestEqual(TEXT("a dwindling taper total warns"), AcStatusOnlyDescribeCounts(Counts.Tapers), FString(TEXT("Colored 4?")));
	TestEqual(TEXT("a tier used up stays at 0, marked empty"),
		AcStatusOnlyDescribeCounts(Counts.Scarabs), FString(TEXT("Lead 40, Iron 0!, Mana 15")));

	Seen.Reset();
	Counts = AcStatusOnlyComponents::Collect(CountHeld, 10, Seen);
	TestEqual(TEXT("another character starts with only what it carries"),
		AcStatusOnlyDescribeCounts(Counts.Scarabs), FString(TEXT("Lead 40, Mana 15")));

	Counts = AcStatusOnlyComponents::Collect(CountHeld, 0, Seen);
	TestEqual(TEXT("a threshold of 0 never warns about a count left"),
		AcStatusOnlyDescribeCounts(Counts.Tapers), FString(TEXT("Colored 4")));

	TSet<int64> NoneSeen;
	const auto Nothing = [](int64) { return int64(0); };
	TestTrue(TEXT("a character carrying no components shows no block"),
		AcStatusOnlyComponents::Collect(Nothing, 10, NoneSeen).IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcStatusOnlyComponentsPanelTest,
	"Mattekar.UI.StatusOnly.ComponentsBlock",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcStatusOnlyComponentsPanelTest::RunTest(const FString&)
{
	TSharedRef<SAcStatusOnlyPanel> Panel = SNew(SAcStatusOnlyPanel);
	FAcStatusOnlyPanelSnapshot Snapshot;
	Panel->UpdateSnapshot(Snapshot);
	TestFalse(TEXT("no counts, no Components block"), Panel->IsComponentsBlockShown());

	Snapshot.Components.Tapers.Add({FText::FromString(TEXT("Colored")), 1240, EAcStatusOnlyComponentLevel::Plenty});
	Snapshot.Components.Scarabs.Add({FText::FromString(TEXT("Lead")), 42, EAcStatusOnlyComponentLevel::Plenty});
	Snapshot.Components.Scarabs.Add({FText::FromString(TEXT("Iron")), 3, EAcStatusOnlyComponentLevel::Low});
	Snapshot.Components.Scarabs.Add({FText::FromString(TEXT("Copper")), 0, EAcStatusOnlyComponentLevel::Empty});
	Panel->UpdateSnapshot(Snapshot);
	TestTrue(TEXT("counts show the block"), Panel->IsComponentsBlockShown());
	TestEqual(TEXT("taper chip groups its digits"), Panel->GetComponentChipText(false, 0).ToString(), FString(TEXT("Colored 1,240")));
	TestEqual(TEXT("second scarab chip"), Panel->GetComponentChipText(true, 1).ToString(), FString(TEXT("Iron 3")));
	TestTrue(TEXT("an unused chip is hidden"), Panel->GetComponentChipText(true, 3).IsEmpty());
	TestEqual(TEXT("a low count reads in the warning colour"),
		Panel->GetComponentChipCountColor(true, 1), AcTextStyle::Warning());
	TestEqual(TEXT("none left reads in the negative colour"),
		Panel->GetComponentChipCountColor(true, 2), AcTextStyle::Negative());
	TestEqual(TEXT("plenty reads as plain text"), Panel->GetComponentChipCountColor(true, 0), AcTextStyle::Text());

	Snapshot.Components = FAcStatusOnlyComponentCounts();
	Panel->UpdateSnapshot(Snapshot);
	TestFalse(TEXT("the block goes when the counts do"), Panel->IsComponentsBlockShown());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcStatusOnlyDirectHibernateResumeTest,
	"Mattekar.UI.StatusOnly.DirectHibernateManualToggle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcStatusOnlyDirectHibernateResumeTest::RunTest(const FString&)
{
	UAcBridgeSubsystem* Subsystem = NewObject<UAcBridgeSubsystem>();
	UAcStatusOnlyDomain* Domain = NewObject<UAcStatusOnlyDomain>();
	Domain->Subsystem = Subsystem;

	ON_SCOPE_EXIT
	{
		if (Subsystem->IsWorldPresentationHibernated())
		{
			Subsystem->SetWorldPresentationHibernated(false);
		}
	};

	// The toggle also resumes direct ac.StatusOnly.Hibernate 1, which bypasses domain ownership.
	Subsystem->SetWorldPresentationHibernated(true);
	TestTrue(TEXT("direct hibernation activates subsystem state"), Subsystem->IsWorldPresentationHibernated());

	Domain->ToggleManualHibernate();
	TestFalse(TEXT("ToggleManualHibernate resumes direct hibernation immediately"),
		Subsystem->IsWorldPresentationHibernated());
	TestEqual(TEXT("ToggleManualHibernate sets ForceResume override"),
		static_cast<uint8>(Domain->GetManualOverride()),
		static_cast<uint8>(EAcStatusOnlyManualOverride::ForceResume));

	return true;
}

#endif
