#include "AcBridgeInput.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcBridgeInputTestAccess.h"
#include "AcInputActionCatalog.h"
#include "GenericPlatform/GenericApplication.h"
#include "Misc/AutomationTest.h"

#include "ac_bridge_protocol.h"

// #8410: either Shift is the gait modifier (walk, and a short jump with Space) in the Modern and Classic presets.
// Before, only LeftShift was bound, so holding RightShift ran and jumped at full strength.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcInputRightShiftGaitTest, "Mattekar.Input.RightShiftGaitModifier",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcInputRightShiftGaitTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using Access = FAcBridgeInputTestAccess;
	for (const EAcInputPreset Preset : {EAcInputPreset::Modern, EAcInputPreset::Classic})
	{
		const FString Name = Preset == EAcInputPreset::Classic ? TEXT("Classic") : TEXT("Modern");
		FAcInputBindingSet Bindings;
		Bindings.ResetToPreset(Preset);

		// The preset's movement keys, as RebuildMappings binds them from the committed set.
		UAcBridgeInput* Input = NewObject<UAcBridgeInput>();
		UAcLobbyDomain* Lobby = NewObject<UAcLobbyDomain>();
		Access::SetNativeLobby(*Input, *Lobby);
		int32 RightShiftRun = INDEX_NONE;
		int32 Jump = INDEX_NONE;
		int32 Forward = INDEX_NONE;
		for (const TCHAR* ActionId : {TEXT("move.run"), TEXT("move.jump"), TEXT("move.forward")})
		{
			for (const EAcInputBindingSlot Slot : {EAcInputBindingSlot::Primary, EAcInputBindingSlot::Secondary})
			{
				const FAcInputChord* Chord = Bindings.Find(ActionId, EAcInputBindingDevice::KeyboardMouse, Slot);
				if (!Chord || !Chord->IsValid())
				{
					continue;
				}
				const int32 Index = Access::AddBinding(*Input, ActionId, Chord->Key);
				if (Chord->Key == EKeys::RightShift)
				{
					RightShiftRun = Index;
				}
				else if (Chord->Key == EKeys::SpaceBar)
				{
					Jump = Index;
				}
				else if (Chord->Key == EKeys::W)
				{
					Forward = Index;
				}
			}
		}
		if (!TestTrue(Name + TEXT(": RightShift is a gait modifier key"), RightShiftRun != INDEX_NONE) ||
			!TestTrue(Name + TEXT(": Space jumps and W walks forward"), Jump != INDEX_NONE && Forward != INDEX_NONE))
		{
			continue;
		}

		// RightShift held, as Slate reports the modifiers while it is down.
		const FModifierKeysState RightShiftDown(false, true, false, false, false, false, false, false, false);
		Input->NotifyModifierKeysChanged(RightShiftDown);
		Access::RecordNativeMovementKey(*Input, EKeys::RightShift, IE_Pressed);
		Access::Press(*Input, RightShiftRun);
		TestTrue(Name + TEXT(": holding RightShift holds the gait modifier"), Input->IsRunKeyHeld());

		Access::Press(*Input, Forward);
		Access::Press(*Input, Jump);
		const uint32 Held = Access::HeldButtons(*Input);
		TestTrue(Name + TEXT(": RightShift+W walks"), (Held & (AC_IN_RUN | AC_IN_FORWARD)) == (AC_IN_RUN | AC_IN_FORWARD));
		TestTrue(Name + TEXT(": RightShift+Space jumps with the gait modifier"),
			(Held & (AC_IN_RUN | AC_IN_JUMP)) == (AC_IN_RUN | AC_IN_JUMP));
		Access::Release(*Input, Jump);
		Access::Release(*Input, Forward);

		// A quick W tap under RightShift keeps the modifier, as one under LeftShift does.
		Access::RecordNativeMovementKey(*Input, EKeys::W, IE_Pressed);
		Access::RecordNativeMovementKey(*Input, EKeys::W, IE_Released);
		bool bRunModifier = false;
		TestEqual(Name + TEXT(": the tap keeps its direction"), Access::TakeNativeMovementTaps(*Input, &bRunModifier),
			uint32{AC_IN_FORWARD});
		TestTrue(Name + TEXT(": and RightShift's gait modifier"), bRunModifier);

		Access::Release(*Input, RightShiftRun);
		Access::RecordNativeMovementKey(*Input, EKeys::RightShift, IE_Released);
		Input->NotifyModifierKeysChanged(FModifierKeysState());
		TestFalse(Name + TEXT(": releasing RightShift runs again"), Input->IsRunKeyHeld());
	}
	return true;
}

#endif
