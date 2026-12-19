#include "AcSettingsWidget.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcHudLayoutTestViewport.h"
#include "AcSettingsModel.h"
#include "AcSettingsWidgetTestAccess.h"
#include "AcUiSlateTestHost.h"
#include "AcUiPresentation.h"
#include "AcUiTheme.h"
#include "Kit/AcUiCheckBox.h"
#include "Kit/AcUiStepper.h"
#include "MattekarSettingsSubsystem.h"

#include "Blueprint/WidgetTree.h"
#include "Engine/GameInstance.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/IConsoleManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

// #8689: a deep link to Settings > Interface > Background Color focuses its arrow only while the row shows (ACUI is
// the draft's theme); otherwise the page's own fallback takes the keyboard, never the hidden row.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSettingsAcuiGroundDeepLinkTest,
	"Mattekar.Settings.AcuiGround.DeepLink",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSettingsAcuiGroundDeepLinkTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	if (!FSlateApplication::IsInitialized())
	{
		AddWarning(TEXT("No Slate application: the deep link's focus is skipped"));
		return true;
	}
	FHudLayoutTestViewport Viewport;
	UAcSettingsWidget* Widget = CreateWidget<UAcSettingsWidget>(Viewport.World, UAcSettingsWidget::StaticClass());
	if (!TestNotNull(TEXT("the Settings shell is built"), Widget))
	{
		return false;
	}
	FAcSettingsWidgetTestAccess::Initialize(*Widget);
	UGameInstance* GameInstance = NewObject<UGameInstance>();
	UMattekarSettingsSubsystem* Settings = NewObject<UMattekarSettingsSubsystem>(GameInstance);
	UAcSettingsModel* Model = NewObject<UAcSettingsModel>(Settings);
	FAcSettingsWidgetTestAccess::SetSubsystemModel(*Settings, Model);
	// Its preview held, so nothing reaches this editor's settings.
	Settings->SetPreviewSuspended(true);
	ON_SCOPE_EXIT
	{
		Widget->SetSettingsSubsystem(nullptr);
		Widget->RemoveFromParent();
		FAcSettingsWidgetTestAccess::SetSubsystemModel(*Settings, nullptr);
		Settings->SetPreviewSuspended(false);
	};
	Widget->SetSettingsSubsystem(Settings);
	const FName Interface(TEXT("Interface"));
	const FName Ground(TEXT("AcuiGround"));
	Widget->ShowSettings(true, Interface);
	FAcUiSlateTestHost Host(Widget->TakeWidget(), FVector2D(1920.0, 1080.0));
	ON_SCOPE_EXIT { static_cast<UWidget*>(Widget)->ReleaseSlateResources(true); };
	UAcUiStepper* Stepper = Widget->WidgetTree->FindWidget<UAcUiStepper>(TEXT("AcuiGroundChoice"));
	if (!TestNotNull(TEXT("Interface has the Background Color row"), Stepper))
	{
		return false;
	}
	const auto LinkFocusesGround = [&]()
	{
		Model->SetDeepLink(Interface, Ground);
		Widget->ShowSettings(true, Interface);
		Host.Prepass();
		const UWidget* Increase = Stepper->GetIncreaseButton();
		return Increase && Increase->HasKeyboardFocus();
	};

	Settings->SetDraftUiStyle(EAcUiStyle::Acui);
	FAcSettingsWidgetTestAccess::RefreshFromModel(*Widget);
	TestTrue(TEXT("with ACUI the theme, the link lands on Background Color"), LinkFocusesGround());

	Settings->SetDraftUiStyle(EAcUiStyle::Classic);
	FAcSettingsWidgetTestAccess::RefreshFromModel(*Widget);
	TestFalse(TEXT("with another theme the hidden row does not take the keyboard"), LinkFocusesGround());
	return true;
}

// #8689: the ACUI-only rows of Settings > Interface (Background Color, and the ACUI Compass's Compass Impassable Terrain
// and Compass Contour Lines) show only while ACUI is the draft's theme, so a theme picked this session counts before
// Apply. Hiding a row keeps its value.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSettingsAcuiOnlyRowsTest,
	"Mattekar.Settings.AcuiGround.AcuiOnlyRows",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSettingsAcuiOnlyRowsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FHudLayoutTestViewport Viewport;
	UAcSettingsWidget* Widget = CreateWidget<UAcSettingsWidget>(Viewport.World, UAcSettingsWidget::StaticClass());
	if (!TestNotNull(TEXT("the Settings shell is built"), Widget))
	{
		return false;
	}
	FAcSettingsWidgetTestAccess::Initialize(*Widget);
	UGameInstance* GameInstance = NewObject<UGameInstance>();
	UMattekarSettingsSubsystem* Settings = NewObject<UMattekarSettingsSubsystem>(GameInstance);
	UAcSettingsModel* Model = NewObject<UAcSettingsModel>(Settings);
	FAcSettingsWidgetTestAccess::SetSubsystemModel(*Settings, Model);
	// Its preview held, so nothing reaches this editor's settings.
	Settings->SetPreviewSuspended(true);
	ON_SCOPE_EXIT
	{
		Widget->SetSettingsSubsystem(nullptr);
		Widget->RemoveFromParent();
		FAcSettingsWidgetTestAccess::SetSubsystemModel(*Settings, nullptr);
		Settings->SetPreviewSuspended(false);
	};
	Widget->SetSettingsSubsystem(Settings);
	Widget->ShowSettings(true, TEXT("Interface"));
	const TSharedRef<SWidget> Slate = Widget->TakeWidget();
	const TCHAR* const AcuiOnly[] = {TEXT("AcuiGround"), TEXT("CompassImpassableTerrain"), TEXT("CompassContourLines")};
	const auto Shown = [&](const TCHAR* Row)
	{
		const UWidget* Found = Widget->WidgetTree->FindWidget(Row);
		return Found && Found->IsVisible();
	};
	const auto ExpectRows = [&](const TCHAR* What, bool bShown)
	{
		FAcSettingsWidgetTestAccess::RefreshFromModel(*Widget);
		for (const TCHAR* Row : AcuiOnly)
		{
			if (TestNotNull(*FString::Printf(TEXT("Interface has the %s row"), Row), Widget->WidgetTree->FindWidget(Row)))
			{
				TestEqual(*FString::Printf(TEXT("%s: %s"), What, Row), Shown(Row), bShown);
			}
		}
		TestTrue(*FString::Printf(TEXT("%s: Rotate Compass with Character shows on every theme"), What),
			Shown(TEXT("RotateCompassWithCharacter")));
	};

	// The draft, not the applied theme: nothing is applied in this test.
	Settings->SetDraftUiStyle(EAcUiStyle::Acui);
	ExpectRows(TEXT("ACUI picked, not yet applied"), true);
	Settings->SetDraftCompassImpassableTerrain(false);
	Settings->SetDraftUiStyle(EAcUiStyle::Mattekar);
	ExpectRows(TEXT("Mattekar picked"), false);
	Settings->SetDraftUiStyle(EAcUiStyle::Classic);
	ExpectRows(TEXT("Classic picked"), false);
	TestFalse(TEXT("a hidden row keeps its value"), Model->GetDraft().bCompassImpassableTerrain);
	Settings->SetDraftUiStyle(EAcUiStyle::Acui);
	ExpectRows(TEXT("ACUI picked again"), true);
	const UAcUiCheckBox* Impassable = Widget->WidgetTree->FindWidget<UAcUiCheckBox>(TEXT("CompassImpassableTerrainCheck"));
	TestTrue(TEXT("the shown row has its value back, unchanged"), Impassable && !Impassable->IsChecked());
	return true;
}

// #8689: under ACUI the card's skin title bar rules its head, so Mattekar's header rule (a band across that bar, above
// the title) collapses; another theme shows it again on the same widget once the theme repaints.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSettingsAcuiHeaderRuleTest,
	"Mattekar.Settings.AcuiGround.HeaderRule",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSettingsAcuiHeaderRuleTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	IConsoleVariable* SkinVariable = IConsoleManager::Get().FindConsoleVariable(TEXT("ac.Ui.Skin"));
	IConsoleVariable* Forced = IConsoleManager::Get().FindConsoleVariable(TEXT("ac.Ui.Style"));
	if (!TestNotNull(TEXT("ac.Ui.Skin exists"), SkinVariable) || !TestNotNull(TEXT("ac.Ui.Style exists"), Forced))
	{
		return false;
	}
	const FString SkinBefore = SkinVariable->GetString();
	const int32 ForcedBefore = Forced->GetInt();
	// Set and restore each at its own source priority, so the test leaves none of them raised to SetByConsole.
	const auto SetByOf = [](const IConsoleVariable& Variable)
	{
		return static_cast<EConsoleVariableFlags>(Variable.GetFlags() & ECVF_SetByMask);
	};
	const EConsoleVariableFlags SkinSetBy = SetByOf(*SkinVariable);
	const EConsoleVariableFlags ForcedSetBy = SetByOf(*Forced);
	const TOptional<EAcUiStyle> OverrideBefore = AcUiPresentation::GetUiStyleOverride();
	ON_SCOPE_EXIT
	{
		Forced->Set(ForcedBefore, ForcedSetBy);
		SkinVariable->Set(*SkinBefore, SkinSetBy);
		AcUiPresentation::SetUiStyleOverride(OverrideBefore);
		AcUiTheme::Reload();
	};
	Forced->Set(-1, ForcedSetBy);
	SkinVariable->Set(TEXT(""), SkinSetBy);
	AcUiPresentation::SetUiStyleOverride(EAcUiStyle::Acui);
	AcUiTheme::Reload();

	FHudLayoutTestViewport Viewport;
	UAcSettingsWidget* Widget = CreateWidget<UAcSettingsWidget>(Viewport.World, UAcSettingsWidget::StaticClass());
	if (!TestNotNull(TEXT("the Settings shell is built"), Widget))
	{
		return false;
	}
	FAcSettingsWidgetTestAccess::Initialize(*Widget);
	TSharedRef<SWidget> Slate = Widget->TakeWidget();
	ON_SCOPE_EXIT { static_cast<UWidget*>(Widget)->ReleaseSlateResources(true); };
	(void)Slate;
	const UWidget* Rule = Widget->WidgetTree->FindWidget(TEXT("SettingsRule"));
	if (!TestNotNull(TEXT("the card has its header rule"), Rule))
	{
		return false;
	}
	TestEqual(TEXT("under ACUI the header rule is collapsed"), Rule->GetVisibility(), ESlateVisibility::Collapsed);

	AcUiPresentation::SetUiStyleOverride(EAcUiStyle::Mattekar);
	AcUiTheme::Reload();
	TestEqual(TEXT("under Mattekar it shows again"), Rule->GetVisibility(), ESlateVisibility::Visible);

	AcUiPresentation::SetUiStyleOverride(EAcUiStyle::Classic);
	AcUiTheme::Reload();
	TestEqual(TEXT("and under Classic"), Rule->GetVisibility(), ESlateVisibility::Visible);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
