#include "AcSettingsWidget.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcHudLayoutTestViewport.h"
#include "AcSeasonSchedule.h"
#include "AcSettingsModel.h"
#include "AcSettingsWidgetTestAccess.h"
#include "AcTooltipWidget.h"
#include "AcUiSlateTestHost.h"
#include "AcWorldSet.h"
#include "Kit/AcUiStepper.h"
#include "Kit/AcUiTabStrip.h"
#include "MattekarSettingsSubsystem.h"
#include "Util/AcConsoleVariableOverride.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "Engine/GameInstance.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/AutomationTest.h"
#include "Misc/DateTime.h"
#include "Misc/ScopeExit.h"

// ADR 0062 section 11: Settings > Presentation's two-level Season rows -- the mode strip, Automatic's pace, Choose's
// seasons (Summer using the standard world look) and the status line -- driven as the player drives them, on a test-owned settings
// subsystem and model, with ac.Seasons.Available on and the schedule's clock moved to a fixed date.

namespace AcSettingsSeasonTests
{
	/** The Settings shell on Presentation, over a settings subsystem and model of the test's own. */
	struct FShell
	{
		FHudLayoutTestViewport Viewport;
		UAcSettingsWidget* Widget = nullptr;
		UMattekarSettingsSubsystem* Settings = nullptr;
		UAcSettingsModel* Model = nullptr;
		UAcUiTabStrip* Mode = nullptr;
		UAcUiTabStrip* Wear = nullptr;
		UWidget* PaceRow = nullptr;
		UWidget* WearRow = nullptr;
		UTextBlock* Status = nullptr;

		bool Open(FAutomationTestBase& Test)
		{
			Widget = CreateWidget<UAcSettingsWidget>(Viewport.World, UAcSettingsWidget::StaticClass());
			if (!Test.TestNotNull(TEXT("the Settings shell is built"), Widget))
			{
				return false;
			}
			FAcSettingsWidgetTestAccess::Initialize(*Widget);
			UGameInstance* GameInstance = NewObject<UGameInstance>();
			Settings = NewObject<UMattekarSettingsSubsystem>(GameInstance);
			Model = NewObject<UAcSettingsModel>(Settings);
			FAcSettingsWidgetTestAccess::SetSubsystemModel(*Settings, Model);
			// Its preview held, so nothing reaches this editor's settings.
			Settings->SetPreviewSuspended(true);
			Widget->SetSettingsSubsystem(Settings);
			Widget->ShowSettings(true, TEXT("Presentation"));
			UWidgetTree& Tree = *Widget->WidgetTree;
			Mode = Tree.FindWidget<UAcUiTabStrip>(TEXT("SeasonMode"));
			Wear = Tree.FindWidget<UAcUiTabStrip>(TEXT("SeasonChosen"));
			PaceRow = Tree.FindWidget(TEXT("SeasonPace"));
			WearRow = Tree.FindWidget(TEXT("SeasonWear"));
			Status = Tree.FindWidget<UTextBlock>(TEXT("SeasonStatus"));
			return Test.TestTrue(TEXT("Presentation has the Season rows"), Mode && Wear && PaceRow && WearRow && Status &&
				Mode->GetTabCount() == 3 && Wear->GetTabCount() == 4);
		}

		void Close()
		{
			if (Widget)
			{
				Widget->SetSettingsSubsystem(nullptr);
				Widget->RemoveFromParent();
			}
			if (Settings)
			{
				FAcSettingsWidgetTestAccess::SetSubsystemModel(*Settings, nullptr);
				Settings->SetPreviewSuspended(false);
			}
		}

		/** A segment pressed as a click presses it, then the rows refreshed from the model. */
		void Press(UAcUiTabStrip& Strip, int32 Index) const
		{
			if (UButton* Tab = Strip.GetTabButton(Index))
			{
				Tab->OnClicked.Broadcast();
			}
			FAcSettingsWidgetTestAccess::RefreshFromModel(*Widget);
		}

		void StepPace(int32 Delta) const
		{
			Settings->AdjustDraftChoice(TEXT("SeasonPace"), Delta);
			FAcSettingsWidgetTestAccess::RefreshFromModel(*Widget);
		}

		const FAcSeasonSetting& Draft() const { return Model->GetDraft().Season; }
	};

	bool IsShown(const UWidget* Widget)
	{
		return Widget != nullptr && Widget->GetVisibility() != ESlateVisibility::Collapsed;
	}

	/** Move the schedule's clock so that its now is about Utc (ac.Seasons.ScheduleClockOffsetHours). */
	void SetClock(FAcConsoleVariableOverride& Offset, const FDateTime& Utc)
	{
		Offset.Set(FString::SanitizeFloat((Utc - FDateTime::UtcNow()).GetTotalHours()));
	}
}

// Each mode shows only its own row under the Season row (Automatic its pace, Choose its seasons, Off neither), with
// the status line under them all. A mode keeps the other parts of the setting; Choose starts on the season the world
// wears (Winter when that one is not built or nothing is worn); the pace steps without wrapping; Cancel puts it all
// back.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSettingsSeasonModeTest,
	"Mattekar.UI.Settings.Season.ModeShowsItsSubRow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSettingsSeasonModeTest::RunTest(const FString&)
{
	using namespace AcSettingsSeasonTests;
	AddExpectedMessage(TEXT("is not a valid local player"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains,
		-1, false);
	if (AcSeasonSchedule::FindWorldPin(AcWorldSet::GetSourceIdentity()).IsSet())
	{
		AddWarning(TEXT("This editor's world pins a season, which Automatic would show: the test is skipped"));
		return true;
	}
	FAcConsoleVariableOverride Available;
	FAcConsoleVariableOverride Clock;
	if (!TestTrue(TEXT("the switch exists"), Available.Apply(TEXT("ac.Seasons.Available"), TEXT("1"))) ||
		!TestTrue(TEXT("the schedule's clock offset exists"), Clock.Apply(TEXT("ac.Seasons.ScheduleClockOffsetHours"),
			TEXT("0"))))
	{
		return false;
	}
	ON_SCOPE_EXIT
	{
		Clock.Restore();
		Available.Restore();
	};
	// Mid-April: the real seasons' Spring, far from a boundary.
	SetClock(Clock, FDateTime(2027, 4, 15, 12));
	FShell Shell;
	ON_SCOPE_EXIT { Shell.Close(); };
	if (!Shell.Open(*this))
	{
		return false;
	}

	TestTrue(TEXT("Automatic, the default, is the selected mode"), Shell.Mode->GetSelectedIndex() == 0 &&
		Shell.Draft() == FAcSeasonSetting{});
	TestTrue(TEXT("Automatic shows its pace row, not the seasons"), IsShown(Shell.PaceRow) && !IsShown(Shell.WearRow));
	TestTrue(TEXT("and the status line"), IsShown(Shell.Status) && !Shell.Status->GetText().IsEmpty());

	Shell.StepPace(1);
	TestEqual(TEXT("the pace steps from the real seasons to Dereth's calendar"), Shell.Draft().Pace,
		EAcSeasonPace::Dereth);
	const UAcUiStepper* Pace = Shell.Widget->WidgetTree->FindWidget<UAcUiStepper>(TEXT("SeasonPaceChoice"));
	TestTrue(TEXT("and the row says so"), Pace != nullptr && Pace->GetChoiceBlock() != nullptr &&
		Pace->GetChoiceBlock()->GetText().ToString().Contains(TEXT("With Dereth's calendar")));
	TestTrue(TEXT("a changed pace dirties the draft"), Shell.Model->IsDirty());
	Shell.StepPace(-10);
	TestEqual(TEXT("its first end holds"), Shell.Draft().Pace, EAcSeasonPace::Real);
	Shell.StepPace(10);
	TestEqual(TEXT("and so does its last"), Shell.Draft().Pace, EAcSeasonPace::SixHours);
	Shell.StepPace(-10);

	Shell.Press(*Shell.Mode, 1);
	TestEqual(TEXT("Choose is selected"), Shell.Draft().Mode, EAcSeasonMode::Choose);
	TestEqual(TEXT("starting on the season the world wears now"), Shell.Draft().Chosen, EAcCalendarSeason::Spring);
	TestTrue(TEXT("Choose shows its seasons, not the pace"), IsShown(Shell.WearRow) && !IsShown(Shell.PaceRow));
	TestTrue(TEXT("both strips show the draft"), Shell.Mode->GetSelectedIndex() == 1 &&
		Shell.Wear->GetSelectedIndex() == static_cast<int32>(EAcCalendarSeason::Spring));
	Shell.Press(*Shell.Wear, 0);
	TestEqual(TEXT("a season segment chooses it"), Shell.Draft().Chosen, EAcCalendarSeason::Winter);
	Shell.Press(*Shell.Wear, 1);
	TestEqual(TEXT("and another"), Shell.Draft().Chosen, EAcCalendarSeason::Spring);

	Shell.StepPace(1);
	Shell.Press(*Shell.Mode, 2);
	TestEqual(TEXT("Off is selected"), Shell.Draft().Mode, EAcSeasonMode::Off);
	TestTrue(TEXT("keeping the chosen season and the pace"), Shell.Draft().Chosen == EAcCalendarSeason::Spring &&
		Shell.Draft().Pace == EAcSeasonPace::Dereth);
	TestTrue(TEXT("Off shows neither row"), !IsShown(Shell.PaceRow) && !IsShown(Shell.WearRow));
	TestEqual(TEXT("the status line says seasons are off"), Shell.Status->GetText().ToString(),
		FString(TEXT("Seasons are off. The world keeps its usual look.")));
	Shell.Press(*Shell.Mode, 1);
	TestEqual(TEXT("Choose from Off, where nothing is worn, starts on Winter"), Shell.Draft().Chosen,
		EAcCalendarSeason::Winter);
	TestEqual(TEXT("and the status line says it stays"), Shell.Status->GetText().ToString(),
		FString(TEXT("Now: Winter -- stays until you change it")));
	Shell.Press(*Shell.Wear, 1);
	Shell.Press(*Shell.Mode, 0);
	TestTrue(TEXT("Automatic again keeps its pace and the chosen season"), IsShown(Shell.PaceRow) &&
		Shell.Draft().Pace == EAcSeasonPace::Dereth && Shell.Draft().Chosen == EAcCalendarSeason::Spring);

	// Summer under the real seasons uses the standard world look and is choosable: Choose starts on Summer.
	SetClock(Clock, FDateTime(2027, 7, 15, 12));
	Shell.StepPace(-10);
	Shell.Press(*Shell.Mode, 1);
	TestEqual(TEXT("Choose during Summer starts on Summer"), Shell.Draft().Chosen, EAcCalendarSeason::Summer);
	TestEqual(TEXT("the wear strip selects Summer"), Shell.Wear->GetSelectedIndex(),
		static_cast<int32>(EAcCalendarSeason::Summer));
	TestEqual(TEXT("and the status line says Summer uses the standard world look"), Shell.Status->GetText().ToString(),
		FString(TEXT("Now: Summer (standard world look) -- stays until you change it")));

	// Autumn under the real seasons is built: Choose starts on Autumn, and Autumn can be picked directly.
	Shell.Press(*Shell.Mode, 0);
	SetClock(Clock, FDateTime(2027, 10, 15, 12));
	Shell.Press(*Shell.Mode, 1);
	TestEqual(TEXT("Choose during Autumn starts on Autumn"), Shell.Draft().Chosen, EAcCalendarSeason::Autumn);
	TestEqual(TEXT("the wear strip selects Autumn"), Shell.Wear->GetSelectedIndex(),
		static_cast<int32>(EAcCalendarSeason::Autumn));
	TestEqual(TEXT("and the status line says Autumn stays"), Shell.Status->GetText().ToString(),
		FString(TEXT("Now: Autumn -- stays until you change it")));
	Shell.Press(*Shell.Wear, static_cast<int32>(EAcCalendarSeason::Winter));
	Shell.Press(*Shell.Wear, static_cast<int32>(EAcCalendarSeason::Autumn));
	TestEqual(TEXT("pressing Autumn picks it"), Shell.Draft().Chosen, EAcCalendarSeason::Autumn);

	Shell.Model->RestoreDraft();
	FAcSettingsWidgetTestAccess::RefreshFromModel(*Shell.Widget);
	TestTrue(TEXT("Cancel restores Automatic with the real seasons"), Shell.Draft() == FAcSeasonSetting{} &&
		!Shell.Model->IsDirty());
	TestTrue(TEXT("and the rows follow"), Shell.Mode->GetSelectedIndex() == 0 && IsShown(Shell.PaceRow) &&
		!IsShown(Shell.WearRow));
	return true;
}

// Choose's seasons: all four calendar seasons are choosable, Winter/Spring/Autumn are built, and Summer uses the
// standard world look (presents Default, same as Off) with a tooltip explaining that.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSettingsSeasonChooseSegmentsTest,
	"Mattekar.UI.Settings.Season.ChooseSegments",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSettingsSeasonChooseSegmentsTest::RunTest(const FString&)
{
	using namespace AcSettingsSeasonTests;
	AddExpectedMessage(TEXT("is not a valid local player"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains,
		-1, false);
	FAcConsoleVariableOverride Available;
	if (!TestTrue(TEXT("the switch exists"), Available.Apply(TEXT("ac.Seasons.Available"), TEXT("1"))))
	{
		return false;
	}
	ON_SCOPE_EXIT { Available.Restore(); };
	FShell Shell;
	ON_SCOPE_EXIT { Shell.Close(); };
	if (!Shell.Open(*this))
	{
		return false;
	}
	Shell.Press(*Shell.Mode, 1);
	Shell.Press(*Shell.Wear, static_cast<int32>(EAcCalendarSeason::Winter));
	if (!TestTrue(TEXT("Choose Winter shows the seasons"), IsShown(Shell.WearRow) &&
		Shell.Draft().Chosen == EAcCalendarSeason::Winter))
	{
		return false;
	}
	for (int32 Index = 0; Index < Shell.Wear->GetTabCount(); ++Index)
	{
		const EAcCalendarSeason Season = static_cast<EAcCalendarSeason>(Index);
		const bool bChoosable = AcSeasonSchedule::IsChoosable(Season);
		const bool bDefaultLook = AcSeasonSchedule::UsesDefaultLook(Season);
		const UButton* Tab = Shell.Wear->GetTabButton(Index);
		const FString What = AcSeasonSchedule::LexToString(Season);
		if (!TestNotNull(*(What + TEXT(" has a segment")), Tab))
		{
			return false;
		}
		TestEqual(*(What + TEXT(": on exactly when choosable")), Shell.Wear->IsTabEnabled(Index), bChoosable);
		TestEqual(*(What + TEXT(": the keyboard reaches it exactly when choosable")), Tab->GetIsEnabled() &&
			Tab->GetCachedWidget().IsValid() && Tab->GetCachedWidget()->IsEnabled(), bChoosable);
		const FString ExpectedTooltip = !bChoosable ? FString(TEXT("Not built yet."))
			: bDefaultLook ? FString(TEXT("The standard world look, the same as Off.")) : FString();
		TestEqual(*(What + TEXT(": its tooltip")), UAcTooltipWidget::GetText(Tab).ToString(), ExpectedTooltip);
	}
	TestTrue(TEXT("Summer uses the default look without being marked built; the other three are built"),
		!AcSeasonSchedule::IsBuilt(EAcCalendarSeason::Summer) &&
		AcSeasonSchedule::UsesDefaultLook(EAcCalendarSeason::Summer) &&
		AcSeasonSchedule::IsChoosable(EAcCalendarSeason::Summer) &&
		AcSeasonSchedule::Present(EAcCalendarSeason::Summer) == EAcSeason::Default &&
		AcSeasonSchedule::IsBuilt(EAcCalendarSeason::Winter) &&
		AcSeasonSchedule::IsBuilt(EAcCalendarSeason::Spring) &&
		AcSeasonSchedule::IsBuilt(EAcCalendarSeason::Autumn));
	Shell.Press(*Shell.Wear, static_cast<int32>(EAcCalendarSeason::Spring));
	TestEqual(TEXT("Spring is a choice"), Shell.Draft().Chosen, EAcCalendarSeason::Spring);
	Shell.Press(*Shell.Wear, static_cast<int32>(EAcCalendarSeason::Summer));
	TestEqual(TEXT("Summer is a choice"), Shell.Draft().Chosen, EAcCalendarSeason::Summer);
	TestEqual(TEXT("and the strip selects Summer"), Shell.Wear->GetSelectedIndex(),
		static_cast<int32>(EAcCalendarSeason::Summer));
	TestEqual(TEXT("and the status line explains Summer's standard world look"), Shell.Status->GetText().ToString(),
		FString(TEXT("Now: Summer (standard world look) -- stays until you change it")));
	Shell.Press(*Shell.Wear, static_cast<int32>(EAcCalendarSeason::Autumn));
	TestEqual(TEXT("Autumn is a choice"), Shell.Draft().Chosen, EAcCalendarSeason::Autumn);
	TestEqual(TEXT("and the strip selects Autumn"), Shell.Wear->GetSelectedIndex(),
		static_cast<int32>(EAcCalendarSeason::Autumn));

	// A saved choice of Summer refreshes as selected on the strip.
	FAcSeasonSetting Saved = Shell.Draft();
	Saved.Chosen = EAcCalendarSeason::Summer;
	Shell.Settings->SetDraftSeason(Saved);
	FAcSettingsWidgetTestAccess::RefreshFromModel(*Shell.Widget);
	TestEqual(TEXT("a saved Summer shows Summer selected"), Shell.Wear->GetSelectedIndex(),
		static_cast<int32>(EAcCalendarSeason::Summer));
	Shell.Press(*Shell.Wear, static_cast<int32>(EAcCalendarSeason::Winter));
	TestEqual(TEXT("and another season picked then shows"), Shell.Wear->GetSelectedIndex(), 0);
	return true;
}

// A deep link to Presentation's "Season" (OpenSettings(TEXT("Presentation"), TEXT("Season")), as character select's
// season notice opens it) is accepted and puts the keyboard on the mode strip's selected segment (which the shared
// deep-link path scrolls into view); the former Graphics deep link is rejected and Graphics carries no Season row.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSettingsSeasonDeepLinkTest,
	"Mattekar.UI.Settings.Season.DeepLinkFocusesMode",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSettingsSeasonDeepLinkTest::RunTest(const FString&)
{
	using namespace AcSettingsSeasonTests;
	if (!FSlateApplication::IsInitialized())
	{
		AddWarning(TEXT("No Slate application: the focus checks are skipped"));
		return true;
	}
	AddExpectedMessage(TEXT("is not a valid local player"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains,
		-1, false);
	FAcConsoleVariableOverride Available;
	if (!TestTrue(TEXT("the switch exists"), Available.Apply(TEXT("ac.Seasons.Available"), TEXT("1"))))
	{
		return false;
	}
	ON_SCOPE_EXIT { Available.Restore(); };
	FShell Shell;
	ON_SCOPE_EXIT { Shell.Close(); };
	if (!Shell.Open(*this))
	{
		return false;
	}
	const FName Presentation(TEXT("Presentation"));
	const FName Graphics(TEXT("Graphics"));
	const FName Season(TEXT("Season"));
	TestEqual(TEXT("Presentation/Season deep link is accepted"),
		FAcSettingsWidgetTestAccess::ResolveOpenCategory(*Shell.Settings, Presentation, Season), Presentation);
	TestEqual(TEXT("former Graphics/Season deep link is rejected"),
		FAcSettingsWidgetTestAccess::ResolveOpenCategory(*Shell.Settings, Graphics, Season), FName(NAME_None));

	Shell.Widget->ShowSettings(true, Graphics);
	TArray<UWidget*> GraphicsChildren;
	if (UWidget* GraphicsRows = FAcSettingsWidgetTestAccess::Rows(*Shell.Widget))
	{
		UWidgetTree::GetChildWidgets(GraphicsRows, GraphicsChildren);
	}
	TestFalse(TEXT("Graphics page no longer carries a Season row"),
		GraphicsChildren.ContainsByPredicate([](const UWidget* Child)
		{
			return Child && Child->GetFName() == TEXT("Season");
		}));

	Shell.Widget->ShowSettings(true, Presentation);
	Shell.Mode = Shell.Widget->WidgetTree->FindWidget<UAcUiTabStrip>(TEXT("SeasonMode"));
	if (!TestNotNull(TEXT("Presentation keeps the Season mode strip"), Shell.Mode))
	{
		return false;
	}

	Shell.Press(*Shell.Mode, 1);
	FAcUiSlateTestHost Host(Shell.Widget->TakeWidget(), FVector2D(1920.0, 1080.0));
	ON_SCOPE_EXIT { static_cast<UWidget*>(Shell.Widget)->ReleaseSlateResources(true); };
	// What OpenSettings does once the menu is open: the link recorded, then the page shown.
	Shell.Model->SetDeepLink(Presentation, Season);
	Shell.Widget->ShowSettings(true, Presentation);
	Host.Prepass();
	const UButton* Selected = Shell.Mode->GetTabButton(Shell.Mode->GetSelectedIndex());
	TestTrue(TEXT("the keyboard is on the selected mode, Choose"), Shell.Mode->GetSelectedIndex() == 1 &&
		Selected != nullptr && Selected->HasKeyboardFocus());

	// Off the switch the rows are hidden: the link falls back to the page's category button.
	Available.Set(TEXT("0"));
	FAcSettingsWidgetTestAccess::RefreshFromModel(*Shell.Widget);
	Shell.Widget->ShowSettings(true, Presentation);
	Host.Prepass();
	TestTrue(TEXT("off the switch no Season control takes the keyboard"), Selected && !Selected->HasKeyboardFocus());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
