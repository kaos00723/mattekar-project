#if WITH_DEV_AUTOMATION_TESTS

#include "AcBridgeSubsystem.h"
#include "AcFrameContext.h"
#include "AcHudLayoutTestViewport.h"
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
	TestTrue(TEXT("unfocused hint directs player to focus window"),
		Empty.FormatHint().ToString().Contains(TEXT("Focus this window")));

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
	Live.bManualMode = true;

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
	TestTrue(TEXT("manual mode uses the Restore button without a focus hint"), Live.FormatHint().IsEmpty());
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
	TestTrue(TEXT("panel reflects focus hint"), Panel->GetHintText().ToString().Contains(TEXT("Focus this window")));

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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcStatusOnlyDirectHibernateResumeTest,
	"Mattekar.UI.StatusOnly.DirectHibernateManualHintAndToggle",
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

	FAcFrameContextV2 Ctx;
	Ctx.bInWorld = true;

	// Direct ac.StatusOnly.Hibernate 1 bypasses domain ownership; panel must report manual mode
	// instead of promising focus-to-resume, and ToggleManualHibernate must actually resume it.
	Subsystem->SetWorldPresentationHibernated(true);
	TestTrue(TEXT("direct hibernation activates subsystem state"), Subsystem->IsWorldPresentationHibernated());

	const FAcStatusOnlyPanelSnapshot DirectSnapshot = Domain->BuildPanelSnapshot(Ctx);
	TestTrue(TEXT("direct hibernation reports manual mode on panel"), DirectSnapshot.bManualMode);
	TestTrue(TEXT("direct hibernation uses the Restore button without a focus hint"),
		DirectSnapshot.FormatHint().IsEmpty());

	Domain->ToggleManualHibernate();
	TestFalse(TEXT("ToggleManualHibernate resumes direct hibernation immediately"),
		Subsystem->IsWorldPresentationHibernated());
	TestEqual(TEXT("ToggleManualHibernate sets ForceResume override"),
		static_cast<uint8>(Domain->GetManualOverride()),
		static_cast<uint8>(EAcStatusOnlyManualOverride::ForceResume));

	// Domain-owned automatic unfocused hibernation promises focus-to-resume; ForceHibernate reports manual mode.
	Domain->bOwnedHibernation = true;
	Domain->ManualOverride = EAcStatusOnlyManualOverride::None;
	const FAcStatusOnlyPanelSnapshot AutoSnapshot = Domain->BuildPanelSnapshot(Ctx);
	TestFalse(TEXT("domain-owned auto hibernation is not manual mode"), AutoSnapshot.bManualMode);
	TestTrue(TEXT("domain-owned auto hibernation promises focus-to-resume"),
		AutoSnapshot.FormatHint().ToString().Contains(TEXT("Focus this window")));

	Domain->ManualOverride = EAcStatusOnlyManualOverride::ForceHibernate;
	const FAcStatusOnlyPanelSnapshot ForcedSnapshot = Domain->BuildPanelSnapshot(Ctx);
	TestTrue(TEXT("ForceHibernate reports manual mode"), ForcedSnapshot.bManualMode);
	TestTrue(TEXT("ForceHibernate uses the Restore button without a focus hint"), ForcedSnapshot.FormatHint().IsEmpty());

	return true;
}

#endif
