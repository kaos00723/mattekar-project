#include "AcScreenSleep.h"

#include "AcBridgeLog.h"
#include "CoreGlobals.h"
#include "Engine/Engine.h"
#include "Misc/CoreMisc.h"

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

static bool HoldSystemAwake(bool bHold)
{
#if PLATFORM_WINDOWS
	return ::SetThreadExecutionState(bHold ? (ES_CONTINUOUS | ES_SYSTEM_REQUIRED) : ES_CONTINUOUS) != 0;
#else
	return false;
#endif
}

FAcScreenSleep::FAcScreenSleep(FCalls InCalls)
	: Calls(MoveTemp(InCalls))
{
}

void FAcScreenSleep::Apply(bool bLetScreenTurnOff)
{
	check(IsInGameThread());
	if (bScreenMayTurnOff == bLetScreenTurnOff)
	{
		return;
	}
	if (bLetScreenTurnOff)
	{
		// The PC's request first: without it, stopping the mouse moves would let the PC itself sleep.
		if (!Calls.HoldSystemAwake(true))
		{
			UE_LOG(LogAcUi, Warning, TEXT("Screen sleep: the system would not hold the PC awake; the screen stays on."));
			return;
		}
		Calls.EnableScreenSaver(true);
	}
	else
	{
		Calls.EnableScreenSaver(false);
		Calls.HoldSystemAwake(false);
	}
	bScreenMayTurnOff = bLetScreenTurnOff;
	UE_LOG(LogAcUi, Log, TEXT("Screen sleep: the screen %s while the game runs."),
		bScreenMayTurnOff ? TEXT("may turn off") : TEXT("stays on"));
}

void FAcScreenSleep::ApplyToProcess(bool bLetScreenTurnOff)
{
	// The condition UEngine::Init starts its inhibitor under.
	if (!GIsClient || GIsEditor || IsRunningCommandlet() || !GEngine)
	{
		return;
	}
	static FAcScreenSleep Process(FCalls{
		[](bool bHold) { return HoldSystemAwake(bHold); },
		[](bool bEnable)
		{
			if (GEngine)
			{
				GEngine->EnableScreenSaver(bEnable);
			}
		}});
	Process.Apply(bLetScreenTurnOff);
}
