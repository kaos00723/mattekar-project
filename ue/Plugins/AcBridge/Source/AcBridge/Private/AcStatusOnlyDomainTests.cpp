#if WITH_DEV_AUTOMATION_TESTS

#include "AcInputActionCatalog.h"
#include "AcSettingsModel.h"
#include "AcStatusOnlyDomain.h"
#include "MattekarGameUserSettings.h"
#include "MattekarPlayerSettings.h"

#include "Misc/AutomationTest.h"
#include "Misc/ConfigCacheIni.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcStatusOnlyFocusStateMachineTest,
	"Mattekar.StatusOnly.FocusStateMachine",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcStatusOnlyFocusStateMachineTest::RunTest(const FString&)
{
	FAcStatusOnlyStateMachine Machine;
	FAcStatusOnlyInput Input;
	Input.bInWorld = true;
	Input.bNativeBackend = true;
	Input.bRemasteredView = true;
	Input.bWorldExitVisual = false;
	Input.bHasFocus = false;
	Input.DebounceSeconds = 4.0f;
	Input.DeltaSeconds = 0.5f;

	// Off by default (Full) and Reduced never trigger hibernation.
	Input.UnfocusedMode = EAcUnfocusedMode::Full;
	TestFalse(TEXT("Full mode stays active when unfocused"), Machine.Step(Input));
	TestEqual(TEXT("Full mode state is Active"), static_cast<uint8>(Machine.GetState()),
		static_cast<uint8>(EAcStatusOnlyState::Active));

	Input.UnfocusedMode = EAcUnfocusedMode::Reduced;
	TestFalse(TEXT("Reduced mode stays active when unfocused"), Machine.Step(Input));
	TestEqual(TEXT("Reduced mode state is Active"), static_cast<uint8>(Machine.GetState()),
		static_cast<uint8>(EAcStatusOnlyState::Active));

	// StatusOnly debounces focus loss and clamps single-frame hitches.
	Input.UnfocusedMode = EAcUnfocusedMode::StatusOnly;
	Input.DeltaSeconds = 10.0f; // single hitch must clamp to MaxStepDeltaSeconds (0.5s)
	TestFalse(TEXT("single hitch does not skip debounce"), Machine.Step(Input));
	TestEqual(TEXT("enters Debouncing"), static_cast<uint8>(Machine.GetState()),
		static_cast<uint8>(EAcStatusOnlyState::Debouncing));
	TestTrue(TEXT("elapsed clamped to 0.5s"), FMath::IsNearlyEqual(Machine.GetUnfocusedElapsedSeconds(), 0.5f));

	// Brief refocus cancels debounce cleanly.
	Input.bHasFocus = true;
	Input.DeltaSeconds = 0.1f;
	TestFalse(TEXT("refocus cancels debounce"), Machine.Step(Input));
	TestEqual(TEXT("state returns to Active"), static_cast<uint8>(Machine.GetState()),
		static_cast<uint8>(EAcStatusOnlyState::Active));
	TestEqual(TEXT("elapsed resets to zero"), Machine.GetUnfocusedElapsedSeconds(), 0.0f);

	// Sustained unfocus for DebounceSeconds enters Hibernated.
	Input.bHasFocus = false;
	Input.DeltaSeconds = 0.5f;
	for (int32 StepIndex = 0; StepIndex < 7; ++StepIndex)
	{
		TestFalse(TEXT("still debouncing before 4.0s"), Machine.Step(Input));
		TestEqual(TEXT("state is Debouncing"), static_cast<uint8>(Machine.GetState()),
			static_cast<uint8>(EAcStatusOnlyState::Debouncing));
	}
	TestTrue(TEXT("hibernates once debounce reaches 4.0s"), Machine.Step(Input));
	TestEqual(TEXT("state is Hibernated"), static_cast<uint8>(Machine.GetState()),
		static_cast<uint8>(EAcStatusOnlyState::Hibernated));

	// Stays hibernated while still unfocused.
	TestTrue(TEXT("stays hibernated on subsequent unfocused tick"), Machine.Step(Input));

	// Once parked, later focus and graphics setting changes leave the session parked.
	Input.bHasFocus = true;
	TestTrue(TEXT("refocusing the automatic tile stays hibernated"), Machine.Step(Input));
	Input.bHasFocus = false;
	TestTrue(TEXT("losing focus again stays hibernated"), Machine.Step(Input));
	Input.UnfocusedMode = EAcUnfocusedMode::Reduced;
	TestTrue(TEXT("a settings change stays hibernated until Restore"), Machine.Step(Input));
	Input.UnfocusedMode = EAcUnfocusedMode::StatusOnly;

	// Manual resume override wakes an automatically hibernated unfocused session and keeps it active while unfocused.
	TestEqual(TEXT("auto-hibernated before manual resume"), static_cast<uint8>(Machine.GetState()),
		static_cast<uint8>(EAcStatusOnlyState::Hibernated));
	Input.ManualOverride = EAcStatusOnlyManualOverride::ForceResume;
	TestFalse(TEXT("manual resume wakes auto-hibernated unfocused session"), Machine.Step(Input));
	TestEqual(TEXT("state returns to Active on manual resume"), static_cast<uint8>(Machine.GetState()),
		static_cast<uint8>(EAcStatusOnlyState::Active));
	for (int32 StepIndex = 0; StepIndex < 10; ++StepIndex)
	{
		TestFalse(TEXT("manual resume suppresses re-hibernation while still unfocused"), Machine.Step(Input));
	}

	// Clearing manual resume (as TickDomain does on focus return) restores automatic hibernation on later unfocus.
	Input.ManualOverride = EAcStatusOnlyManualOverride::None;
	Input.bHasFocus = true;
	TestFalse(TEXT("focused after clearing override stays Active"), Machine.Step(Input));

	// Manual hibernate override hibernates immediately even while focused, and respects eligibility gates.
	Input.ManualOverride = EAcStatusOnlyManualOverride::ForceHibernate;
	TestTrue(TEXT("manual toggle hibernates while focused"), Machine.Step(Input));
	TestEqual(TEXT("manual toggle enters Hibernated"), static_cast<uint8>(Machine.GetState()),
		static_cast<uint8>(EAcStatusOnlyState::Hibernated));

	// Retail backend, Original View, logout visual, and out-of-world all block hibernation.
	FAcStatusOnlyInput Blocked = Input;
	Blocked.bNativeBackend = false;
	TestFalse(TEXT("non-native backend cannot hibernate"), Machine.Step(Blocked));

	Blocked = Input;
	Blocked.bRemasteredView = false;
	TestFalse(TEXT("Original View cannot hibernate"), Machine.Step(Blocked));

	Blocked = Input;
	Blocked.bWorldExitVisual = true;
	TestFalse(TEXT("world exit visual blocks hibernation"), Machine.Step(Blocked));

	Blocked = Input;
	Blocked.bInWorld = false;
	TestFalse(TEXT("out-of-world blocks hibernation"), Machine.Step(Blocked));

	// Domain classification and toggle behavior: toggling on then off flips ForceHibernate -> ForceResume.
	UAcStatusOnlyDomain* Domain = NewObject<UAcStatusOnlyDomain>();
	TestFalse(TEXT("UAcStatusOnlyDomain is not paused by hibernation"),
		Domain->IsWorldPresentationDomain());
	Domain->ToggleManualHibernate();
	TestTrue(TEXT("first toggle sets ForceHibernate"),
		Domain->GetManualOverride() == EAcStatusOnlyManualOverride::ForceHibernate);
	Domain->ToggleManualHibernate();
	TestTrue(TEXT("second toggle sets ForceResume"),
		Domain->GetManualOverride() == EAcStatusOnlyManualOverride::ForceResume);
	Domain->ToggleManualHibernate();
	TestTrue(TEXT("third toggle sets ForceHibernate again"),
		Domain->GetManualOverride() == EAcStatusOnlyManualOverride::ForceHibernate);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcStatusOnlyManualStateMachineTest,
	"Mattekar.StatusOnly.ManualStateMachine",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcStatusOnlyManualStateMachineTest::RunTest(const FString&)
{
	FAcStatusOnlyStateMachine Machine;
	FAcStatusOnlyInput Input;
	Input.bInWorld = true;
	Input.bNativeBackend = true;
	Input.ManualOverride = EAcStatusOnlyManualOverride::ForceHibernate;

	for (const EAcUnfocusedMode Mode : { EAcUnfocusedMode::Full, EAcUnfocusedMode::Reduced, EAcUnfocusedMode::StatusOnly })
	{
		Machine.Reset();
		Input.UnfocusedMode = Mode;
		TestTrue(TEXT("manual entry hibernates immediately while focused"), Machine.Step(Input));
		Input.bHasFocus = false;
		TestTrue(TEXT("manual hibernation persists on focus loss"), Machine.Step(Input));
		Input.bHasFocus = true;
		TestTrue(TEXT("manual hibernation persists on refocus"), Machine.Step(Input));
	}

	Input.ManualOverride = EAcStatusOnlyManualOverride::ForceResume;
	TestFalse(TEXT("explicit restore wakes manual hibernation"), Machine.Step(Input));
	Input.ManualOverride = EAcStatusOnlyManualOverride::None;
	Input.bHasFocus = false;
	Input.DebounceSeconds = 0.5f;
	Input.DeltaSeconds = 0.5f;
	TestTrue(TEXT("a later focus loss can still hibernate automatically"), Machine.Step(Input));
	Input.bHasFocus = true;
	TestTrue(TEXT("refocus keeps automatic hibernation parked"), Machine.Step(Input));
	Input.ManualOverride = EAcStatusOnlyManualOverride::ForceResume;
	TestFalse(TEXT("explicit restore wakes the focused automatic tile"), Machine.Step(Input));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcStatusOnlyBindingTest,
	"Mattekar.StatusOnly.BindingPresets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcStatusOnlyBindingTest::RunTest(const FString&)
{
	const FName Action(TEXT("ui.enter_status_only"));
	for (const EAcInputPreset Preset : { EAcInputPreset::Modern, EAcInputPreset::Classic })
	{
		FAcInputBindingSet Bindings;
		Bindings.ResetToPreset(Preset);
		for (const FAcInputBindingEntry& Entry : Bindings.Entries)
		{
			if (Entry.ActionId == Action)
			{
				TestFalse(TEXT("Status Only slot starts unbound"), Entry.Chord.IsValid());
			}
		}
		TestTrue(TEXT("the action accepts a player binding"), Bindings.ReplaceConflictAndAssign(Action,
			EAcInputBindingDevice::KeyboardMouse, EAcInputBindingSlot::Primary, FAcInputChord{ EKeys::F10 }));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcUnfocusedModeSettingsTest,
	"Mattekar.Settings.UnfocusedMode.TransactionAndPersistence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcUnfocusedModeSettingsTest::RunTest(const FString&)
{
	UMattekarPlayerSettings* Settings = NewObject<UMattekarPlayerSettings>();
	Settings->ResetPlayerFacingDefaults();
	TestTrue(TEXT("unfocused mode defaults to Full"), Settings->GetUnfocusedMode() == EAcUnfocusedMode::Full);

	UAcSettingsModel* Model = NewObject<UAcSettingsModel>();
	Model->SetCommitted(FMattekarLocalSettingsValues::FromSettings(*Settings));
	Model->EditDraft().UnfocusedMode = EAcUnfocusedMode::StatusOnly;
	Model->RefreshDirty();
	TestTrue(TEXT("changing unfocused mode marks draft dirty"), Model->IsDirty());

	Model->RestoreDraft();
	TestTrue(TEXT("cancel restores committed Full mode"), Model->GetDraft().UnfocusedMode == EAcUnfocusedMode::Full);

	Model->EditDraft().UnfocusedMode = EAcUnfocusedMode::StatusOnly;
	Model->GetDraft().ApplyTo(*Settings);
	TestTrue(TEXT("apply reaches runtime settings"), Settings->GetUnfocusedMode() == EAcUnfocusedMode::StatusOnly);

	Settings->ApplyNamedPresentationProfile(EMattekarPresentationProfile::Classic);
	TestTrue(TEXT("presentation profile leaves unfocused mode untouched"),
		Settings->GetUnfocusedMode() == EAcUnfocusedMode::StatusOnly);

	FMattekarLocalSettingsValues OutOfRange = Model->GetDraft();
	OutOfRange.UnfocusedMode = static_cast<EAcUnfocusedMode>(99);
	OutOfRange.Validate();
	TestTrue(TEXT("invalid unfocused mode validates to Full"), OutOfRange.UnfocusedMode == EAcUnfocusedMode::Full);

	FConfigCacheIni Cache(EConfigCacheType::Temporary);
	const FString Filename(TEXT("UnfocusedModeTest.ini"));
	FConfigFile Empty;
	Cache.SetFile(Filename, &Empty);
	Settings->SaveConfig(CPF_Config, *Filename, &Cache, false);

	UObject::FLoadConfigParams Load;
	Load.ConfigSystem = &Cache;
	Load.Filename = Filename;
	Settings->ResetPlayerFacingDefaults();
	Settings->LoadConfig(Load);
	TestTrue(TEXT("unfocused mode round-trips through config"),
		Settings->GetUnfocusedMode() == EAcUnfocusedMode::StatusOnly);

	Settings->ResetPlayerFacingDefaults();
	Cache.SetFile(Filename, &Empty);
	Settings->LoadConfig(Load);
	TestTrue(TEXT("missing key on older profile defaults to Full"),
		Settings->GetUnfocusedMode() == EAcUnfocusedMode::Full);

	Model->SetDefaultsDraft();
	TestTrue(TEXT("SetDefaultsDraft restores Full"), Model->GetDraft().UnfocusedMode == EAcUnfocusedMode::Full);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcStatusOnlyFrameRateTest,
	"Mattekar.StatusOnly.FrameRateResolution",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcStatusOnlyFrameRateTest::RunTest(const FString&)
{
	// Unset override preserves existing behavior.
	TestEqual(TEXT("focused unlimited stays 0"),
		MattekarFrameRate::ResolveEffective(0.0f, 0.0f, true), 0.0f);
	TestEqual(TEXT("unfocused background cap 30 honored"),
		MattekarFrameRate::ResolveEffective(60.0f, 30.0f, false), 30.0f);

	// Status-only 5 FPS override caps unlimited and higher caps.
	TestEqual(TEXT("status-only caps unlimited to 5 FPS"),
		MattekarFrameRate::ResolveEffective(0.0f, 0.0f, false, {}, 5.0f), 5.0f);
	TestEqual(TEXT("status-only caps 60/30 to 5 FPS"),
		MattekarFrameRate::ResolveEffective(60.0f, 30.0f, false, {}, 5.0f), 5.0f);

	// Reduced 15 FPS caps unlimited/60, while respecting an even lower background cap (10 FPS).
	TestEqual(TEXT("reduced caps unlimited to 15 FPS"),
		MattekarFrameRate::ResolveEffective(0.0f, 0.0f, false, {}, MattekarFrameRate::ReducedUnfocusedLimit), 15.0f);
	TestEqual(TEXT("reduced respects lower background limit of 10 FPS"),
		MattekarFrameRate::ResolveEffective(60.0f, 10.0f, false, {}, MattekarFrameRate::ReducedUnfocusedLimit), 10.0f);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
