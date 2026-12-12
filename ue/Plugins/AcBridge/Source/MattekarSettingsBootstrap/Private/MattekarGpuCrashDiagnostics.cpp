#include "MattekarGpuCrashDiagnostics.h"

#include "AcInstallRelease.h"

#include "CoreGlobals.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformProcess.h"

DEFINE_LOG_CATEGORY_STATIC(LogMattekarGpuCrashDiagnostics, Log, All);

namespace MattekarGpuCrashDiagnostics
{
	bool ApplyTestChannelDefault(IConsoleVariable& Variable, const FString& Channel)
	{
		if (!Channel.Equals(TEXT("test"), ESearchCase::CaseSensitive)
			|| (Variable.GetFlags() & ECVF_SetByMask) != ECVF_SetByConstructor)
		{
			return false;
		}
		// Below every ini and the command line, so a player's own setting wins whichever is read first.
		Variable.Set(TEXT("1"), ECVF_SetByProjectSetting);
		return Variable.GetInt() == 1;
	}

	void ApplyAtStartup()
	{
		IConsoleVariable* Tracking =
			IConsoleManager::Get().FindConsoleVariable(TEXT("r.GPUCrashDebugging.Aftermath.ResourceTracking"));
		if (!Tracking)
		{
			return;
		}
		const TOptional<FAcInstallRelease> Release =
			AcInstallRelease::Find(FPlatformProcess::ExecutablePath(), GIsEditor);
		if (Release.IsSet() && ApplyTestChannelDefault(*Tracking, Release->Channel))
		{
			UE_LOG(LogMattekarGpuCrashDiagnostics, Log,
				TEXT("Aftermath resource tracking is on for the test channel (#7685)"));
		}
	}
}

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMattekarGpuCrashTrackingDefaultTest,
	"Mattekar.Settings.GpuCrashDiagnostics.TrackingOnForTestOnly",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMattekarGpuCrashTrackingDefaultTest::RunTest(const FString&)
{
	IConsoleManager& Console = IConsoleManager::Get();
	IConsoleVariable* Fresh = Console.RegisterConsoleVariable(
		TEXT("Mattekar.Test.GpuCrashTracking.Fresh"), 0, TEXT("test only"), ECVF_Default);
	IConsoleVariable* PlayerSet = Console.RegisterConsoleVariable(
		TEXT("Mattekar.Test.GpuCrashTracking.PlayerSet"), 0, TEXT("test only"), ECVF_Default);
	ON_SCOPE_EXIT
	{
		Console.UnregisterConsoleObject(TEXT("Mattekar.Test.GpuCrashTracking.Fresh"), false);
		Console.UnregisterConsoleObject(TEXT("Mattekar.Test.GpuCrashTracking.PlayerSet"), false);
	};
	if (!TestNotNull(TEXT("registered"), Fresh) || !TestNotNull(TEXT("registered"), PlayerSet))
	{
		return false;
	}

	for (const TCHAR* Channel : {TEXT("beta"), TEXT("stable"), TEXT(""), TEXT("Test")})
	{
		TestFalse(FString::Printf(TEXT("not applied on '%s'"), Channel),
			MattekarGpuCrashDiagnostics::ApplyTestChannelDefault(*Fresh, Channel));
	}
	TestEqual(TEXT("left off off the test channel"), Fresh->GetInt(), 0);
	TestTrue(TEXT("applied on test"), MattekarGpuCrashDiagnostics::ApplyTestChannelDefault(*Fresh, TEXT("test")));
	TestEqual(TEXT("on for test"), Fresh->GetInt(), 1);

	// The player's Engine.ini [SystemSettings] turned it off: theirs wins, read before the default or after it.
	PlayerSet->Set(TEXT("0"), ECVF_SetBySystemSettingsIni);
	TestFalse(TEXT("not applied over the player's ini"),
		MattekarGpuCrashDiagnostics::ApplyTestChannelDefault(*PlayerSet, TEXT("test")));
	TestEqual(TEXT("the player's value kept"), PlayerSet->GetInt(), 0);
	Fresh->Set(TEXT("0"), ECVF_SetBySystemSettingsIni);
	TestEqual(TEXT("an ini read after the default still wins"), Fresh->GetInt(), 0);
	return true;
}

#endif
