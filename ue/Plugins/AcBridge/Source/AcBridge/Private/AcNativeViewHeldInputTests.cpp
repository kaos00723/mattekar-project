#if WITH_DEV_AUTOMATION_TESTS

#include "AcBridgeInputTestAccess.h"
#include "AcHudLayoutTestViewport.h"
#include "GameFramework/PlayerInput.h"
#include "InputKeyEventArgs.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "UObject/StrongObjectPtr.h"

THIRD_PARTY_INCLUDES_START
#include "ac_bridge_protocol.h"
THIRD_PARTY_INCLUDES_END

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcNativeViewHeldInputTest,
	"Mattekar.Input.NativeViewHeldInput",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcNativeViewHeldInputTest::RunTest(const FString& Parameters)
{
	using Access = FAcBridgeInputTestAccess;
	TStrongObjectPtr<UAcBridgeInput> Input(NewObject<UAcBridgeInput>());
	Input->CurrentCombatMode = EAcInputCombatModes::MeleeOrMissile;
	const int32 OldForward = Access::AddBinding(*Input, TEXT("move.forward"), EKeys::W);
	const int32 OldJump = Access::AddBinding(*Input, TEXT("move.jump"), EKeys::SpaceBar);
	const int32 OldAttack = Access::AddBinding(*Input, TEXT("combat.attack_high"), EKeys::Delete);
	const int32 OldStrafe = Access::AddBinding(*Input, TEXT("move.strafe_left"), EKeys::Q);
	Access::Press(*Input, OldForward);
	Access::Press(*Input, OldJump);
	Access::Press(*Input, OldAttack);
	Access::Press(*Input, OldStrafe);
	TestTrue(TEXT("The held attack started at its configured height"),
		Input->bAttackKeyHeld && Input->CombatAttackHeight == AC_ATK_HEIGHT_HIGH);
	const uint64 ActivationBeforeSwitch = Input->ActionActivationSerial;

	TArray<UAcBridgeInput::FRuntimeBinding> PreviousBindings = MoveTemp(Input->RuntimeBindings);
	const int32 NewStrafe = Access::AddBinding(*Input, TEXT("move.strafe_right"), EKeys::E);
	const int32 NewTurn = Access::AddBinding(*Input, TEXT("move.turn_left"), EKeys::Q);
	const int32 NewForward = Access::AddBinding(*Input, TEXT("move.forward"), EKeys::W);
	const int32 NewAttack = Access::AddBinding(*Input, TEXT("combat.attack_high"), EKeys::Delete);
	const int32 NewJump = Access::AddBinding(*Input, TEXT("move.jump"), EKeys::SpaceBar);
	TArray<UAcBridgeInput::FRuntimeBinding> NextBindings = MoveTemp(Input->RuntimeBindings);
	Input->RuntimeBindings = MoveTemp(PreviousBindings);
	for (const FKey& Held : {EKeys::W, EKeys::SpaceBar, EKeys::Delete, EKeys::Q, EKeys::G})
	{
		Input->KeysRequiringRelease.Add(Held);
	}
	Input->bAwaitingPhysicalRelease = true;
	Input->bReleaseOnlyHeldControls = true;
	Input->CarryNativeViewHolds(NextBindings);
	Input->RuntimeBindings = MoveTemp(NextBindings);

	TestEqual(TEXT("Only the unchanged movement buttons remain down"),
		Input->GetHeldButtonMaskForDiagnostics(), uint32(AC_IN_FORWARD | AC_IN_JUMP));
	TestTrue(TEXT("The charge and its original height survive"),
		Access::IsBindingActive(*Input, NewAttack) && Input->bAttackKeyHeld &&
		Input->CombatAttackHeight == AC_ATK_HEIGHT_HIGH);
	TestTrue(TEXT("Retained movement follows its new binding indices"),
		Access::IsBindingActive(*Input, NewForward) && Access::IsBindingActive(*Input, NewJump));
	Access::Press(*Input, NewForward);
	Access::Press(*Input, NewAttack);
	Access::Press(*Input, NewTurn);
	TestEqual(TEXT("Neither a retained nor a remapped down key starts again"),
		Input->ActionActivationSerial, ActivationBeforeSwitch);
	Access::Press(*Input, NewStrafe);
	TestTrue(TEXT("A fresh key works while the earlier keys are still held"),
		Access::IsBindingActive(*Input, NewStrafe));

	Input->NotifyPhysicalKeyReleased(EKeys::W);
	Input->NotifyPhysicalKeyReleased(EKeys::SpaceBar);
	Input->NotifyPhysicalKeyReleased(EKeys::Delete);
	TestEqual(TEXT("The physical release clears only its retained movement"),
		Input->GetHeldButtonMaskForDiagnostics(), uint32(AC_IN_STRAFE_RIGHT));
	TestFalse(TEXT("Physical release ends the carried charge"), Input->bAttackKeyHeld);
	Input->NotifyPhysicalKeyReleased(EKeys::Q);
	Access::Press(*Input, NewTurn);
	TestTrue(TEXT("The remapped key works after it is released"), Access::IsBindingActive(*Input, NewTurn));

	Input->BeginPhysicalReleaseGate(TEXT("a test"), FAcInputBindingSet());
	TestEqual(TEXT("The ordinary release path still clears every button"),
		Input->GetHeldButtonMaskForDiagnostics(), uint32(0));
	return true;
}

#if PLATFORM_WINDOWS && WITH_EDITOR
// #9209: a view switch carries a held movement key only while the OS says it is down. A key the engine alone saw is not
// held (#7746), unless a diagnostic that injected it says what the OS would have.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcViewSwitchPhysicalHoldTest, "Mattekar.Input.ViewSwitchCarriesPhysicalHold",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcViewSwitchPhysicalHoldTest::RunTest(const FString& Parameters)
{
	using Access = FAcBridgeInputTestAccess;
	FHudLayoutTestViewport Fixture;
	APlayerController* Controller = Fixture.World->SpawnActor<APlayerController>();
	if (!TestNotNull(TEXT("the world has a player"), Controller))
	{
		return false;
	}
	ON_SCOPE_EXIT { Controller->Destroy(); };
	Controller->InitInputSystem();
	if (!TestNotNull(TEXT("with its player input"), Controller->PlayerInput.Get()))
	{
		return false;
	}
	TStrongObjectPtr<UAcBridgeInput> Input(NewObject<UAcBridgeInput>());
	Access::SetBoundPlayerController(*Input, Controller);
	// A bound key nobody holds at the test machine's keyboard.
	const FKey Key = EKeys::LeftAlt;
	const int32 Forward = Access::AddBinding(*Input, TEXT("move.forward"), Key);
	Controller->PlayerInput->InputKey(FInputKeyEventArgs::CreateSimulated(Key, IE_Pressed, 1.0f));
	Controller->PlayerInput->ProcessInputStack(TArray<UInputComponent*>(), 1.0f / 60.0f, false);
	TestTrue(TEXT("PlayerInput holds the key"), Controller->IsInputKeyDown(Key));

	Access::Press(*Input, Forward);
	TestEqual(TEXT("the key walks"), Access::HeldButtons(*Input), uint32(AC_IN_FORWARD));
	Access::SwitchView(*Input);
	TestEqual(TEXT("a key Windows reads up does not walk on through a switch"), Access::HeldButtons(*Input), 0u);

	Input->SetDiagnosticPhysicalKeyHeld(Key, true);
	Access::Press(*Input, Forward);
	for (int32 Switch = 0; Switch < 2; ++Switch)
	{
		Access::SwitchView(*Input);
		Access::ReconcileReleaseGate(*Input);
		TestEqual(TEXT("a held key walks on through each switch"), Access::HeldButtons(*Input), uint32(AC_IN_FORWARD));
	}
	Input->SetDiagnosticPhysicalKeyHeld(Key, false);
	Access::ReconcileReleaseGate(*Input);
	TestFalse(TEXT("its release opens the gate"), Access::IsAwaitingRelease(*Input, Key));
	Access::SwitchView(*Input);
	TestEqual(TEXT("and the next switch asks Windows again"), Access::HeldButtons(*Input), 0u);
	return true;
}
#endif

#endif
