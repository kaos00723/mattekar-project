#include "AcUiThemePickerLayer.h"

#include "AcPreWorldScreen.h"
#include "AcUiTheme.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Overlay.h"
#include "HAL/IConsoleManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "UObject/Package.h"

#if WITH_DEV_AUTOMATION_TESTS

// #7636: character select offers the theme picker by itself once, at a settled character list, after the keybind
// prompt, and never in the editor or an unattended run; the world's one-time line shows only while the shipped look
// is in effect.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcUiThemePickerGateTest,
	"Mattekar.UI.ThemePicker.Gate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcUiThemePickerGateTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	AcUiThemePicker::FGate Due;
	Due.Mode = EAcPreWorldPresentationMode::CharacterList;
	Due.bRosterReady = true;
	Due.bSettingsIdle = true;
	Due.bAutoOpenAllowed = true;
	Due.bKeybindPromptDone = true;
	TestTrue(TEXT("offered at a settled character list after the keybind prompt"), AcUiThemePicker::ShouldOffer(Due));
	const auto Without = [&Due](TFunctionRef<void(AcUiThemePicker::FGate&)> Change)
	{
		AcUiThemePicker::FGate Gate = Due;
		Change(Gate);
		return AcUiThemePicker::ShouldOffer(Gate);
	};
	TestFalse(TEXT("not once chosen"), Without([](AcUiThemePicker::FGate& Gate) { Gate.bChosen = true; }));
	TestFalse(TEXT("not before the keybind prompt"), Without([](AcUiThemePicker::FGate& Gate) { Gate.bKeybindPromptDone = false; }));
	TestFalse(TEXT("not while creating"), Without([](AcUiThemePicker::FGate& Gate) { Gate.Mode = EAcPreWorldPresentationMode::Creating; }));
	TestFalse(TEXT("not over unapplied settings"), Without([](AcUiThemePicker::FGate& Gate) { Gate.bSettingsIdle = false; }));
	TestFalse(TEXT("not in the editor"), Without([](AcUiThemePicker::FGate& Gate) { Gate.bAutoOpenAllowed = false; }));

	AcUiThemePicker::FHintGate Hint;
	Hint.bInWorld = true;
	Hint.bDefaultTheme = true;
	Hint.bSettingsIdle = true;
	Hint.bAutoOpenAllowed = true;
	TestTrue(TEXT("the line shows in the world on the shipped look"), AcUiThemePicker::ShouldShowHint(Hint));
	AcUiThemePicker::FHintGate Shown = Hint;
	Shown.bShown = true;
	TestFalse(TEXT("once"), AcUiThemePicker::ShouldShowHint(Shown));
	AcUiThemePicker::FHintGate Picked = Hint;
	Picked.bDefaultTheme = false;
	TestFalse(TEXT("not for a player who picked another theme"), AcUiThemePicker::ShouldShowHint(Picked));
	AcUiThemePicker::FHintGate Lobby = Hint;
	Lobby.bInWorld = false;
	TestFalse(TEXT("not at character select"), AcUiThemePicker::ShouldShowHint(Lobby));
	AcUiThemePicker::FHintGate Busy = Hint;
	Busy.bSettingsIdle = false;
	TestFalse(TEXT("not over unapplied settings"), AcUiThemePicker::ShouldShowHint(Busy));
	AcUiThemePicker::FHintGate Unattended = Hint;
	Unattended.bAutoOpenAllowed = false;
	TestFalse(TEXT("not in the editor or an unattended run"), AcUiThemePicker::ShouldShowHint(Unattended));
	return true;
}

// #8689: Settings opens the picker on a saved ACUI this install does not offer. It shows Mattekar, and Cancel puts
// the saved ACUI back into the draft rather than Mattekar, so a later Apply keeps it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcUiThemePickerHiddenSavedTest,
	"Mattekar.UI.ThemePicker.HiddenSaved",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcUiThemePickerHiddenSavedTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	IConsoleVariable* Acui = IConsoleManager::Get().FindConsoleVariable(TEXT("ac.Ui.Acui"));
	if (!TestNotNull(TEXT("ac.Ui.Acui exists"), Acui))
	{
		return false;
	}
	const int32 AcuiBefore = Acui->GetInt();
	Acui->Set(0, ECVF_SetByConsole);
	ON_SCOPE_EXIT { Acui->Set(AcuiBefore, ECVF_SetByConsole); };

	// Any concrete user widget owns it: the layer reads only its owning player, which a test has none of.
	UUserWidget* Owner = NewObject<UAcPreWorldScreen>(GetTransientPackage());
	UWidgetTree* Tree = NewObject<UWidgetTree>(Owner);
	UOverlay* Stack = Tree->ConstructWidget<UOverlay>(UOverlay::StaticClass(), TEXT("Stack"));
	UOverlay* Frame = Tree->ConstructWidget<UOverlay>(UOverlay::StaticClass(), TEXT("Frame"));
	TArray<EAcUiStyle> Previews;
	TOptional<EAcUiStyle> Answered;
	FAcUiThemePickerHost Host;
	Host.NamePrefix = TEXT("TestTheme");
	Host.DeclineName = TEXT("Cancel");
	Host.DeclineLabel = FText::FromString(TEXT("Cancel"));
	Host.Preview = [&Previews](EAcUiStyle Style) { Previews.Add(Style); };
	Host.Answer = [&Answered](bool bContinue, EAcUiStyle Style)
	{
		(void)bContinue;
		Answered = Style;
		return false;
	};
	UAcUiThemePickerLayer* Picker = NewObject<UAcUiThemePickerLayer>(Owner);
	Picker->Build(*Owner, *Tree, *Stack, *Frame, MoveTemp(Host));

	Picker->Open(EAcUiStyle::Acui);
	TestTrue(TEXT("it opens on Mattekar"), Picker->Describe().Contains(TEXT("selected=mattekar")));
	TestFalse(TEXT("ACUI cannot be picked"), Picker->Select(EAcUiStyle::Acui));
	TestTrue(TEXT("Classic can"), Picker->Select(EAcUiStyle::Classic));
	TestTrue(TEXT("Cancel answers"), Picker->Answer(false));
	TestTrue(TEXT("the saved ACUI is previewed back"), Previews.Num() > 0 && Previews.Last() == EAcUiStyle::Acui);
	TestTrue(TEXT("and handed to the host"), Answered.IsSet() && Answered.GetValue() == EAcUiStyle::Acui);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
