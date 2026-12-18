#include "AcSettingsWidget.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcHudLayoutTestViewport.h"
#include "AcSettingsModel.h"
#include "AcSettingsWidgetTestAccess.h"
#include "AcUiSlateTestHost.h"
#include "AcUiTheme.h"
#include "Kit/AcUiStepper.h"
#include "MattekarSettingsSubsystem.h"

#include "Blueprint/WidgetTree.h"
#include "Engine/GameInstance.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/IConsoleManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

// #8689: a deep link to Settings > Interface > Background Color focuses its arrow only while the row shows (ACUI is
// the draft's theme and offered); otherwise the page's own fallback takes the keyboard, never the hidden row.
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
	IConsoleVariable* Acui = IConsoleManager::Get().FindConsoleVariable(TEXT("ac.Ui.Acui"));
	if (!TestNotNull(TEXT("ac.Ui.Acui exists"), Acui))
	{
		return false;
	}
	const int32 AcuiBefore = Acui->GetInt();
	Acui->Set(1, ECVF_SetByConsole);
	ON_SCOPE_EXIT { Acui->Set(AcuiBefore, ECVF_SetByConsole); };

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

	Settings->SetDraftUiStyle(EAcUiStyle::Acui);
	Acui->Set(0, ECVF_SetByConsole);
	FAcSettingsWidgetTestAccess::RefreshFromModel(*Widget);
	TestFalse(TEXT("nor where ACUI is not offered"), LinkFocusesGround());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
