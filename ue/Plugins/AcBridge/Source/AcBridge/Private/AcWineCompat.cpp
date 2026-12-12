#include "AcWineCompat.h"

#include "AcBridgeLog.h"
#include "AcInstallRelease.h"

#include "CoreGlobals.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformProcess.h"

#if PLATFORM_WINDOWS
#include "Windows/AllowWindowsPlatformTypes.h"
#include <windows.h>
#include "Windows/HideWindowsPlatformTypes.h"
#endif

static TAutoConsoleVariable<int32> CVarWineInstanceOcclusionCull(
	TEXT("ac.Wine.InstanceOcclusionCull"),
	-1,
	TEXT("Proton/Wine only: GPU instance occlusion culling (r.InstanceCulling.OcclusionCull) for grass, trees and ")
	TEXT("scenery. -1 = automatic (off on Wine for the test channel, else the project's), 0 = off, 1 = on. ")
	TEXT("Ignored on Windows (MATTEKAR-W, MATTEKAR-X)."),
	ECVF_Default);

static const TCHAR* const InstanceOcclusionCullName = TEXT("r.InstanceCulling.OcclusionCull");

namespace AcWineCompat
{
	static FString CachedWineVersion;
	static FString CachedChannel;
	static bool bWineOverrideApplied = false;

	FString GetWineVersion()
	{
#if PLATFORM_WINDOWS
		if (const HMODULE Ntdll = ::GetModuleHandleW(L"ntdll.dll"))
		{
			using FWineGetVersion = const char*(__cdecl*)();
			// Through void* so MSVC's C4191 (FARPROC to another function type) stays quiet.
			if (const FWineGetVersion WineGetVersion = reinterpret_cast<FWineGetVersion>(
					reinterpret_cast<void*>(::GetProcAddress(Ntdll, "wine_get_version"))))
			{
				const char* Version = WineGetVersion();
				return Version && *Version ? FString(ANSI_TO_TCHAR(Version)) : FString(TEXT("unknown"));
			}
		}
#endif
		return FString();
	}

	EInstanceOcclusionCull ResolveInstanceOcclusionCull(bool bWine, const FString& Channel, int32 Switch)
	{
		if (!bWine)
		{
			return EInstanceOcclusionCull::Leave;
		}
		if (Switch == 0)
		{
			return EInstanceOcclusionCull::Off;
		}
		if (Switch > 0)
		{
			return EInstanceOcclusionCull::On;
		}
		return Channel.Equals(TEXT("test"), ESearchCase::CaseSensitive)
			? EInstanceOcclusionCull::Off : EInstanceOcclusionCull::Leave;
	}

	bool ApplyInstanceOcclusionCull(IConsoleVariable& Cull, EInstanceOcclusionCull Decision, bool bApplied)
	{
		if (Decision == EInstanceOcclusionCull::Leave)
		{
			if (bApplied)
			{
				// Drop the code-priority value (the engine keeps each priority's value), so the
				// project's ini, a device profile or a hotfix governs it again.
				Cull.Unset(ECVF_SetByCode);
			}
			return false;
		}
		// By code: above the project's and the player's ini, below the console, so a typed
		// r.InstanceCulling.OcclusionCull still wins for a live A/B.
		Cull.Set(Decision == EInstanceOcclusionCull::On ? TEXT("1") : TEXT("0"), ECVF_SetByCode);
		return true;
	}

	static void Apply()
	{
		IConsoleVariable* Cull = IConsoleManager::Get().FindConsoleVariable(InstanceOcclusionCullName);
		if (!Cull)
		{
			return;
		}
		const EInstanceOcclusionCull Decision = ResolveInstanceOcclusionCull(
			!CachedWineVersion.IsEmpty(), CachedChannel, CVarWineInstanceOcclusionCull.GetValueOnGameThread());
		bWineOverrideApplied = ApplyInstanceOcclusionCull(*Cull, Decision, bWineOverrideApplied);
		UE_LOG(LogAcBridge, Log, TEXT("Wine %s (channel '%s'): GPU instance occlusion culling %d (ac.Wine.InstanceOcclusionCull %d)"),
			*CachedWineVersion, *CachedChannel, Cull->GetInt(), CVarWineInstanceOcclusionCull.GetValueOnGameThread());
	}

	static void OnSwitchChanged(IConsoleVariable*)
	{
		Apply();
	}

	void Startup()
	{
		CachedWineVersion = GetWineVersion();
		if (CachedWineVersion.IsEmpty())
		{
			return;
		}
		const TOptional<FAcInstallRelease> Release = AcInstallRelease::Find(FPlatformProcess::ExecutablePath(), GIsEditor);
		CachedChannel = Release.IsSet() ? Release->Channel : FString();
		CVarWineInstanceOcclusionCull->SetOnChangedCallback(FConsoleVariableDelegate::CreateStatic(&OnSwitchChanged));
		Apply();
	}

	void Shutdown()
	{
		if (!CachedWineVersion.IsEmpty())
		{
			CVarWineInstanceOcclusionCull->SetOnChangedCallback(FConsoleVariableDelegate());
		}
	}
}

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcWineInstanceOcclusionCullTest,
	"AcBridge.WineCompat.InstanceOcclusionCull",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcWineInstanceOcclusionCullTest::RunTest(const FString&)
{
	using AcWineCompat::EInstanceOcclusionCull;
	using AcWineCompat::ResolveInstanceOcclusionCull;

	// Windows is never touched, whatever the switch says.
	for (const int32 Switch : {-1, 0, 1})
	{
		TestEqual(FString::Printf(TEXT("Windows, switch %d"), Switch),
			ResolveInstanceOcclusionCull(false, TEXT("test"), Switch), EInstanceOcclusionCull::Leave);
	}
	// Automatic: off on Wine for the test channel only.
	TestEqual(TEXT("Wine, test, auto"), ResolveInstanceOcclusionCull(true, TEXT("test"), -1), EInstanceOcclusionCull::Off);
	for (const TCHAR* Channel : {TEXT("beta"), TEXT("stable"), TEXT(""), TEXT("Test")})
	{
		TestEqual(FString::Printf(TEXT("Wine, '%s', auto"), Channel),
			ResolveInstanceOcclusionCull(true, Channel, -1), EInstanceOcclusionCull::Leave);
	}
	// The player's switch wins on any channel.
	TestEqual(TEXT("Wine, beta, forced off"), ResolveInstanceOcclusionCull(true, TEXT("beta"), 0), EInstanceOcclusionCull::Off);
	TestEqual(TEXT("Wine, test, kept on"), ResolveInstanceOcclusionCull(true, TEXT("test"), 1), EInstanceOcclusionCull::On);

	// Off, then back to automatic off the test channel: the project's ini value and priority come back.
	IConsoleManager& Console = IConsoleManager::Get();
	IConsoleVariable* Cull = Console.RegisterConsoleVariable(
		TEXT("Mattekar.Test.WineCompat.OcclusionCull"), 0, TEXT("test only"), ECVF_Default);
	ON_SCOPE_EXIT
	{
		Console.UnregisterConsoleObject(TEXT("Mattekar.Test.WineCompat.OcclusionCull"), false);
	};
	if (!TestNotNull(TEXT("registered"), Cull))
	{
		return false;
	}
	Cull->Set(TEXT("1"), ECVF_SetBySystemSettingsIni);
	const bool bApplied = AcWineCompat::ApplyInstanceOcclusionCull(*Cull, EInstanceOcclusionCull::Off, false);
	TestTrue(TEXT("applied"), bApplied);
	TestEqual(TEXT("off"), Cull->GetInt(), 0);
	TestFalse(TEXT("released"), AcWineCompat::ApplyInstanceOcclusionCull(*Cull, EInstanceOcclusionCull::Leave, bApplied));
	TestEqual(TEXT("the ini's value back"), Cull->GetInt(), 1);
	TestEqual(TEXT("the ini's priority back"),
		static_cast<uint32>(Cull->GetFlags() & ECVF_SetByMask), static_cast<uint32>(ECVF_SetBySystemSettingsIni));
	return true;
}

#endif
