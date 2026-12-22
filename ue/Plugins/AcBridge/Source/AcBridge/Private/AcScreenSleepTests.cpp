#include "AcScreenSleep.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcSettingsModel.h"
#include "MattekarPlayerSettings.h"
#include "Misc/AutomationTest.h"
#include "Misc/ConfigCacheIni.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcScreenSleepBalancedTest,
	"Mattekar.Settings.ScreenSleep.BalancedCalls",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** The engine's inhibitor counts its calls: repeated applies must leave it where one apply would. */
bool FAcScreenSleepBalancedTest::RunTest(const FString&)
{
	int32 Inhibitors = 1; // UEngine::Init's own EnableScreenSaver(false).
	int32 Calls = 0;
	bool bHeld = false;
	bool bSystemAccepts = true;
	FAcScreenSleep Sleep(FAcScreenSleep::FCalls{
		[&](bool bHold)
		{
			++Calls;
			if (!bSystemAccepts)
			{
				return false;
			}
			bHeld = bHold;
			return true;
		},
		[&](bool bEnable)
		{
			++Calls;
			TestTrue(TEXT("the PC is held awake whenever the mouse moves start or stop"), bHeld);
			Inhibitors += bEnable ? -1 : 1;
		}});

	Sleep.Apply(false);
	TestEqual(TEXT("off from the start calls nothing"), Calls, 0);
	for (int32 Round = 0; Round < 2; ++Round)
	{
		Sleep.Apply(true);
		Sleep.Apply(true);
		Sleep.Apply(true);
		TestEqual(TEXT("on stops the mouse moves once"), Inhibitors, 0);
		TestTrue(TEXT("on holds the PC awake"), bHeld);
		Sleep.Apply(false);
		Sleep.Apply(false);
		TestEqual(TEXT("off starts them once"), Inhibitors, 1);
		TestFalse(TEXT("off drops the PC's request"), bHeld);
	}

	bSystemAccepts = false;
	AddExpectedMessage(TEXT("would not hold the PC awake"), ELogVerbosity::Warning,
		EAutomationExpectedMessageFlags::Contains, 1, false);
	Sleep.Apply(true);
	TestEqual(TEXT("a system that refuses keeps the engine's inhibitor"), Inhibitors, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcScreenSleepSettingTest,
	"Mattekar.Settings.ScreenSleep.DefaultAndPersistence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcScreenSleepSettingTest::RunTest(const FString&)
{
	UMattekarPlayerSettings* Settings = NewObject<UMattekarPlayerSettings>();
	Settings->ResetPlayerFacingDefaults();
	TestFalse(TEXT("off by default"), Settings->GetLetScreenTurnOff());

	UAcSettingsModel* Model = NewObject<UAcSettingsModel>();
	Model->SetCommitted(FMattekarLocalSettingsValues::FromSettings(*Settings));
	Model->EditDraft().bLetScreenTurnOff = true;
	Model->RefreshDirty();
	TestTrue(TEXT("a change marks the draft dirty"), Model->IsDirty());
	Model->GetDraft().ApplyTo(*Settings);
	TestTrue(TEXT("apply reaches the setting"), Settings->GetLetScreenTurnOff());

	FConfigCacheIni Cache(EConfigCacheType::Temporary);
	const FString Filename(TEXT("ScreenSleepTest.ini"));
	FConfigFile Empty;
	Cache.SetFile(Filename, &Empty);
	Settings->SaveConfig(CPF_Config, *Filename, &Cache, false);
	UObject::FLoadConfigParams Load;
	Load.ConfigSystem = &Cache;
	Load.Filename = Filename;
	Settings->ResetPlayerFacingDefaults();
	Settings->LoadConfig(Load);
	TestTrue(TEXT("on round-trips"), FMattekarLocalSettingsValues::FromSettings(*Settings).bLetScreenTurnOff);

	Settings->ResetPlayerFacingDefaults();
	Cache.SetFile(Filename, &Empty);
	Settings->LoadConfig(Load);
	TestFalse(TEXT("a profile without the key reads off"), Settings->GetLetScreenTurnOff());

	Model->SetDefaultsDraft();
	TestFalse(TEXT("Reset to defaults turns it off"), Model->GetDraft().bLetScreenTurnOff);
	return true;
}

#endif
