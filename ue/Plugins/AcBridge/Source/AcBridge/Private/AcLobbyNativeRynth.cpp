#include "AcLobbyDomain.h"

#include "HAL/IConsoleManager.h"
#include "HAL/PlatformProcess.h"
#include "Logging/LogMacros.h"
#include "Misc/Paths.h"
#include "Templates/Function.h"

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

#if WITH_DEV_AUTOMATION_TESTS
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/ScopeExit.h"
#endif

DEFINE_LOG_CATEGORY_STATIC(LogAcRynthHost, Log, All);

static FString ReadRynthHostRegistration(const TCHAR* Subkey, const TCHAR* ValueName)
{
#if PLATFORM_WINDOWS
	constexpr DWORD Flags = RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ;
	DWORD Size = 0;
	if (::RegGetValueW(HKEY_CURRENT_USER, Subkey, ValueName, Flags, nullptr, nullptr, &Size) == ERROR_SUCCESS)
	{
		TArray<TCHAR> Value;
		Value.SetNumUninitialized(static_cast<int32>(Size / sizeof(TCHAR) + 1));
		Size = static_cast<DWORD>(Value.Num() * sizeof(TCHAR));
		if (::RegGetValueW(HKEY_CURRENT_USER, Subkey, ValueName, Flags, nullptr, Value.GetData(), &Size) == ERROR_SUCCESS)
		{
			return FString(Value.GetData());
		}
	}
#endif
	return {};
}

static FString FindRynthHost(TFunctionRef<FString(const TCHAR*, const TCHAR*)> ReadRegistration)
{
	FString Executable = ReadRegistration(TEXT("Software\\RynthCore\\RynthHost"), TEXT("Path"));
	return !Executable.IsEmpty() && FPaths::FileExists(Executable) ? MoveTemp(Executable) : FString();
}

static uint32 LaunchRynthHost(const FString& Executable, const TCHAR* Arguments)
{
#if PLATFORM_WINDOWS
	uint32 ProcessId = 0;
	// Detached and really hidden suppress the console. RynthHost owns its lifetime.
	FProcHandle Process = FPlatformProcess::CreateProc(*Executable, Arguments, true, false, true, &ProcessId, 0,
		*FPaths::GetPath(Executable), nullptr);
	if (Process.IsValid())
	{
		FPlatformProcess::CloseProc(Process);
		return ProcessId;
	}
#endif
	return 0;
}

// Returns whether to enable the link for this login, even if the launch fails.
static bool ApplyRynthHostChoice(bool bLoad, TFunctionRef<FString(const TCHAR*, const TCHAR*)> ReadRegistration,
	TFunctionRef<uint32(const FString&, const TCHAR*)> Launch)
{
	if (!bLoad)
	{
		return false;
	}
	const FString Executable = FindRynthHost(ReadRegistration);
	if (Executable.IsEmpty())
	{
		return false;
	}

	const TCHAR* Arguments = TEXT("--ensure");
	const uint32 ProcessId = Launch(Executable, Arguments);
	if (ProcessId)
	{
		UE_LOG(LogAcRynthHost, Log, TEXT("Started RynthHost (pid %u): \"%s\" %s."), ProcessId, *Executable, Arguments);
	}
	else
	{
		UE_LOG(LogAcRynthHost, Warning, TEXT("Could not start RynthHost: \"%s\" %s. Continuing login."),
			*Executable, Arguments);
	}
	// The link keeps trying if the player starts the host by hand after a failure.
	return true;
}

bool UAcLobbyDomain::IsLoadRynthCoreOffered()
{
	return !FindRynthHost(ReadRynthHostRegistration).IsEmpty();
}

bool UAcLobbyDomain::ApplyNativeRynthCoreChoice() const
{
	bool bConnect = ApplyRynthHostChoice(State.bLoadRynthCore, ReadRynthHostRegistration, LaunchRynthHost);
	// Clear a previous login's choice if the host has been removed. Explicit development overrides take priority.
	if (IConsoleVariable* RynthLink = IConsoleManager::Get().FindConsoleVariable(TEXT("ac.Native.RynthLink")))
	{
		RynthLink->Set(bConnect ? 1 : 0, ECVF_SetByGameSetting);
		bConnect = RynthLink->GetBool();
	}
	return bConnect;
}

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcLobbyRynthHostRegistrationTest, "Mattekar.UI.Lobby.RynthHostRegistration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcLobbyRynthHostRegistrationTest::RunTest(const FString& Parameters)
{
	FString RegisteredPath;
	const auto ReadRegistration = [this, &RegisteredPath](const TCHAR* Subkey, const TCHAR* ValueName)
	{
		TestEqual(TEXT("RynthHost subkey"), FString(Subkey), FString(TEXT("Software\\RynthCore\\RynthHost")));
		TestEqual(TEXT("Executable value name"), FString(ValueName), FString(TEXT("Path")));
		return RegisteredPath;
	};
	TestTrue(TEXT("Missing registration hides the choice"), FindRynthHost(ReadRegistration).IsEmpty());
	RegisteredPath = FPaths::ProjectSavedDir();
	TestTrue(TEXT("A directory hides the choice"), FindRynthHost(ReadRegistration).IsEmpty());

	RegisteredPath = FPaths::CreateTempFilename(*FPaths::ProjectSavedDir(), TEXT("Rynth Host "), TEXT(".exe"));
	TestTrue(TEXT("A missing file hides the choice"), FindRynthHost(ReadRegistration).IsEmpty());
	if (!TestTrue(TEXT("Create a stand-in file"), FFileHelper::SaveStringToFile(TEXT("test"), *RegisteredPath)))
	{
		return false;
	}
	ON_SCOPE_EXIT { IFileManager::Get().Delete(*RegisteredPath); };
	TestEqual(TEXT("An existing file offers the choice and preserves the path with spaces"),
		FindRynthHost(ReadRegistration), RegisteredPath);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcLobbyRynthHostLaunchTest, "Mattekar.UI.Lobby.RynthHostLaunch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcLobbyRynthHostLaunchTest::RunTest(const FString& Parameters)
{
	const FString Executable = FPaths::CreateTempFilename(*FPaths::ProjectSavedDir(), TEXT("Rynth Host "), TEXT(".exe"));
	if (!TestTrue(TEXT("Create a stand-in file"), FFileHelper::SaveStringToFile(TEXT("test"), *Executable)))
	{
		return false;
	}
	ON_SCOPE_EXIT { IFileManager::Get().Delete(*Executable); };
	FString RegisteredPath = Executable;
	const auto ReadRegistration = [&RegisteredPath](const TCHAR*, const TCHAR*) { return RegisteredPath; };
	int32 LaunchCount = 0;
	uint32 ProcessId = 123;
	const auto Launch = [this, &Executable, &LaunchCount, &ProcessId](const FString& Path, const TCHAR* Arguments)
	{
		++LaunchCount;
		TestEqual(TEXT("Launch the registered executable"), Path, Executable);
		TestEqual(TEXT("Launch with --ensure"), FString(Arguments), FString(TEXT("--ensure")));
		return ProcessId;
	};

	TestFalse(TEXT("An off choice leaves the link off"), ApplyRynthHostChoice(false, ReadRegistration, Launch));
	RegisteredPath.Reset();
	TestFalse(TEXT("A saved on choice with no host leaves the link off"), ApplyRynthHostChoice(true, ReadRegistration, Launch));
	TestEqual(TEXT("Neither case launches a host"), LaunchCount, 0);

	RegisteredPath = Executable;
	TestTrue(TEXT("An on choice with a host enables the link"), ApplyRynthHostChoice(true, ReadRegistration, Launch));
	TestEqual(TEXT("One launch per login"), LaunchCount, 1);

	ProcessId = 0;
	AddExpectedMessagePlain(TEXT("Could not start RynthHost"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("A launch failure still enables the link retry"), ApplyRynthHostChoice(true, ReadRegistration, Launch));
	TestEqual(TEXT("The next login attempts exactly one launch again"), LaunchCount, 2);
	return true;
}
#endif
