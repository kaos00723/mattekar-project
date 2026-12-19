#if WITH_DEV_AUTOMATION_TESTS

#include "AcBridgeInputTestAccess.h"
#include "AcHudLayoutTestViewport.h"
#include "AcInputActionCatalog.h"
#include "Engine/GameViewportClient.h"
#include "GameFramework/PlayerController.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "UObject/StrongObjectPtr.h"

// #8412: right-drag stopped turning the camera after the chat entry had the keyboard. Focusing the entry sets a Game
// and UI input mode, which leaves the viewport capturing on every button press; only an Enter put the gameplay
// capture mode back, so leaving the entry with Escape or a world click kept the wrong one.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcInputTextEntryCaptureTest,
	"Mattekar.Input.TextEntryRestoresGameplayCapture",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcInputTextEntryCaptureTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using Access = FAcBridgeInputTestAccess;
	FHudLayoutTestViewport Fixture;
	UGameViewportClient& Viewport = *Fixture.World->GetGameViewport();
	APlayerController* Controller = Fixture.World->SpawnActor<APlayerController>();
	if (!TestNotNull(TEXT("the world has a player"), Controller))
	{
		return false;
	}
	ON_SCOPE_EXIT { Controller->Destroy(); };
	TStrongObjectPtr<UAcBridgeInput> Input(NewObject<UAcBridgeInput>());
	Access::SetBoundPlayerController(*Input, Controller);
	FAcInputBindingSet Bindings;
	Bindings.ResetToDefaults();
	Access::SetCommittedBindings(*Input, Bindings);
	Access::SetInWorld(*Input, true);
	Viewport.SetMouseCaptureMode(EMouseCaptureMode::CaptureDuringRightMouseDown);

	Access::SetTextEntryFocused(*Input, true);
	// What the chat entry's FInputModeGameAndUI does to the viewport.
	Viewport.SetMouseCaptureMode(EMouseCaptureMode::CaptureDuringMouseDown);
	TestTrue(TEXT("the text field holds gameplay input back"), Input->IsGameplayInputSuppressed());
	TestFalse(TEXT("the text field does not hold background item appraisal back"),
		Input->IsBackgroundAppraisalInputSuppressed());

	Access::SetTextEntryFocused(*Input, false);
	TestTrue(TEXT("letting go of the field puts the right-button look capture back"),
		Viewport.GetMouseCaptureMode() == EMouseCaptureMode::CaptureDuringRightMouseDown);

	// The field lets go while the free camera holds input: its capture stays until the free camera hands back,
	// which does not restore the gameplay mode itself.
	Access::SetTextEntryFocused(*Input, true);
	Viewport.SetMouseCaptureMode(EMouseCaptureMode::CaptureDuringMouseDown);
	Input->SetCinematicInputBlocked(true);
	TestTrue(TEXT("other suppression flags still hold background item appraisal back"),
		Input->IsBackgroundAppraisalInputSuppressed());
	Access::SetTextEntryFocused(*Input, false);
	TestTrue(TEXT("the free camera keeps its capture while it runs"),
		Viewport.GetMouseCaptureMode() == EMouseCaptureMode::CaptureDuringMouseDown);
	Input->SetCinematicInputBlocked(false);
	Access::RestorePendingGameplayCapture(*Input);
	TestTrue(TEXT("the right-button look capture comes back once the free camera ends"),
		Viewport.GetMouseCaptureMode() == EMouseCaptureMode::CaptureDuringRightMouseDown);

	// Out of the world (a character-creation name field) the pre-world screens own the capture mode.
	Access::SetInWorld(*Input, false);
	Access::SetTextEntryFocused(*Input, true);
	Viewport.SetMouseCaptureMode(EMouseCaptureMode::CaptureDuringMouseDown);
	Access::SetTextEntryFocused(*Input, false);
	TestTrue(TEXT("a pre-world field letting go leaves the pre-world capture alone"),
		Viewport.GetMouseCaptureMode() == EMouseCaptureMode::CaptureDuringMouseDown);
	Access::SetInWorld(*Input, true);
	Access::RestorePendingGameplayCapture(*Input);
	TestTrue(TEXT("entering the world puts the right-button look capture back"),
		Viewport.GetMouseCaptureMode() == EMouseCaptureMode::CaptureDuringRightMouseDown);
	return true;
}

#endif
