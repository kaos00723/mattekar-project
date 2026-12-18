#include "AcGameThreadStallWatch.h"

#include "AcBridgeLog.h"
#include "AcNativeOperationHistory.h"
#include "HAL/Event.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformStackWalk.h"
#include "HAL/PlatformTime.h"
#include "HAL/Runnable.h"
#include "HAL/RunnableThread.h"
#include "Misc/AutomationTest.h"
#include "Misc/CoreDelegates.h"
#include "Misc/CoreMisc.h"
#include "Misc/Paths.h"
#include "UObject/UObjectGlobals.h"

#include <atomic>

#if PLATFORM_WINDOWS
#include "Windows/AllowWindowsPlatformTypes.h"
#include <windows.h>
#include "Windows/HideWindowsPlatformTypes.h"
#endif

FAcGameThreadStallWatch::EEvent FAcGameThreadStallWatch::Check(double Now, double LastBeatSeconds,
	double ThresholdSeconds, bool bExempt, double& OutSeconds)
{
	OutSeconds = 0.0;
	if (LastCheckSeconds > 0.0 && Now - LastCheckSeconds > SuspendGapSeconds)
	{
		// The watchdog did not run either: the time the process was suspended is nobody's stall.
		IgnoreBeforeSeconds = Now;
	}
	LastCheckSeconds = Now;
	if (StalledBeatSeconds >= 0.0)
	{
		if (LastBeatSeconds > StalledBeatSeconds)
		{
			OutSeconds = LastBeatSeconds - StalledBeatSeconds;
			StalledBeatSeconds = -1.0;
			return EEvent::Ended;
		}
		return EEvent::None;
	}
	if (LastBeatSeconds <= 0.0 || ThresholdSeconds <= 0.0)
	{
		return EEvent::None;
	}
	if (bExempt)
	{
		IgnoreBeforeSeconds = Now;
		return EEvent::None;
	}
	const double Since = FMath::Max(LastBeatSeconds, IgnoreBeforeSeconds);
	if (Now - Since < ThresholdSeconds)
	{
		return EEvent::None;
	}
	StalledBeatSeconds = LastBeatSeconds;
	OutSeconds = Now - Since;
	return EEvent::Began;
}

static TAutoConsoleVariable<float> CVarAcStallWatchdogSeconds(
	TEXT("ac.StallWatchdog.Seconds"), 5.0f,
	TEXT("Seconds the game thread may go without finishing a frame before the stall watchdog logs its callstack ")
	TEXT("and records the stall for /bug reports (#8694). 0 turns the watchdog off."));

static std::atomic<double> GAcLastFrameEndSeconds{0.0};
static std::atomic<bool> GAcLoadingMap{false};
// GIsAutomationTesting is a plain bool the test thread writes; the game thread mirrors it each frame.
static std::atomic<bool> GAcAutomationTesting{false};

// What the stalled game thread is doing as Windows sees it: a modal move/size or menu loop runs inside a window
// message, so the engine loop cannot finish a frame until the player lets go of the title bar or the menu.
static const TCHAR* DescribeGameThreadModalLoop()
{
#if PLATFORM_WINDOWS
	GUITHREADINFO Info{};
	Info.cbSize = sizeof(Info);
	if (::GetGUIThreadInfo(static_cast<DWORD>(GGameThreadId), &Info))
	{
		if (Info.flags & GUI_INMOVESIZE)
		{
			return TEXT("in a window move/resize loop (title bar or border held)");
		}
		if (Info.flags & (GUI_INMENUMODE | GUI_POPUPMENUMODE | GUI_SYSTEMMENUMODE))
		{
			return TEXT("in a menu loop");
		}
	}
#endif
	return TEXT("not in a window move/resize or menu loop");
}

// One frame as "Module+0xOffset Function". File names only, never a path: a module's path can name the player.
static FString DescribeFrame(uint64 ProgramCounter)
{
	TUniquePtr<FProgramCounterSymbolInfo> Symbol = MakeUnique<FProgramCounterSymbolInfo>();
	FPlatformStackWalk::ProgramCounterToSymbolInfo(ProgramCounter, *Symbol);
	const FString Module = FPaths::GetCleanFilename(ANSI_TO_TCHAR(Symbol->ModuleName));
	uint64 Offset = Symbol->OffsetInModule;
#if PLATFORM_WINDOWS
	// Without the module's symbols (a player's install ships none) the engine leaves the offset at 0; the offset
	// from the module's base is what a later lookup against the release's PDBs needs.
	HMODULE Base = nullptr;
	if (::GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
		reinterpret_cast<LPCWSTR>(ProgramCounter), &Base) && Base)
	{
		Offset = ProgramCounter - reinterpret_cast<uint64>(Base);
	}
#endif
	FString Text = FString::Printf(TEXT("%s+0x%llx"), Module.IsEmpty() ? TEXT("?") : *Module,
		static_cast<unsigned long long>(Offset));
	if (Symbol->FunctionName[0])
	{
		Text += TEXT(" ");
		Text += ANSI_TO_TCHAR(Symbol->FunctionName);
	}
	return Text;
}

static void ReportStallBegan(double Seconds)
{
	constexpr uint32 MaxFrames = 64;
	constexpr int32 HistoryFrames = 4;
	uint64 Frames[MaxFrames] = {};
	// Only program counters while the game thread is suspended; symbols are looked up after it resumes, so the
	// lookup's own allocations cannot wait on a lock the suspended thread holds.
	const uint32 Depth = FPlatformStackWalk::CaptureThreadStackBackTrace(GGameThreadId, Frames, MaxFrames);
	const TCHAR* const ModalLoop = DescribeGameThreadModalLoop();
	UE_LOG(LogAcBridge, Display,
		TEXT("Game thread has not finished a frame for %.1f s, %s; its callstack (%u frames):"), Seconds, ModalLoop,
		Depth);
	FString Top;
	for (uint32 Index = 0; Index < Depth; ++Index)
	{
		const FString Frame = DescribeFrame(Frames[Index]);
		UE_LOG(LogAcBridge, Display, TEXT("  #%02u %s"), Index, *Frame);
		if (static_cast<int32>(Index) < HistoryFrames)
		{
			Top += (Index ? TEXT(" < ") : TEXT("")) + Frame;
		}
	}
	FAcOperationHistory::Add(FString::Printf(TEXT("Game thread stalled for %.1f s so far, %s; top of stack: %s"),
		Seconds, ModalLoop, Top.IsEmpty() ? TEXT("unavailable") : *Top));
}

class FAcGameThreadStallWatchdogRunnable final : public FRunnable
{
public:
	FAcGameThreadStallWatchdogRunnable()
		: Wake(FPlatformProcess::GetSynchEventFromPool(false))
	{
	}

	~FAcGameThreadStallWatchdogRunnable()
	{
		FPlatformProcess::ReturnSynchEventToPool(Wake);
	}

	uint32 Run() override
	{
		while (!bStopping.load())
		{
			Wake->Wait(500);
			if (bStopping.load())
			{
				break;
			}
			const bool bExempt = GAcLoadingMap.load() || GAcAutomationTesting.load() || FPlatformMisc::IsDebuggerPresent();
			double Seconds = 0.0;
			const FAcGameThreadStallWatch::EEvent Event = Watch.Check(FPlatformTime::Seconds(),
				GAcLastFrameEndSeconds.load(), CVarAcStallWatchdogSeconds.GetValueOnAnyThread(), bExempt, Seconds);
			if (Event == FAcGameThreadStallWatch::EEvent::Began)
			{
				ReportStallBegan(Seconds);
			}
			else if (Event == FAcGameThreadStallWatch::EEvent::Ended)
			{
				UE_LOG(LogAcBridge, Display, TEXT("Game thread finished its stalled frame after %.1f s"), Seconds);
				FAcOperationHistory::Add(FString::Printf(TEXT("Game thread stall ended after %.1f s"), Seconds));
			}
		}
		return 0;
	}

	void Stop() override
	{
		bStopping.store(true);
		Wake->Trigger();
	}

private:
	FEvent* Wake = nullptr;
	std::atomic<bool> bStopping{false};
	FAcGameThreadStallWatch Watch;
};

static FAcGameThreadStallWatchdogRunnable* GAcStallWatchdog = nullptr;
static FRunnableThread* GAcStallWatchdogThread = nullptr;
static FDelegateHandle GAcStallEndFrameHandle;
static FDelegateHandle GAcStallPreLoadMapHandle;
static FDelegateHandle GAcStallPostLoadMapHandle;
static FDelegateHandle GAcStallTestStartHandle;

void AcGameThreadStallWatchdog::Startup()
{
	if (GAcStallWatchdogThread || IsRunningCommandlet() || !FPlatformProcess::SupportsMultithreading())
	{
		return;
	}
	GAcStallEndFrameHandle = FCoreDelegates::OnEndFrame.AddLambda([]()
	{
		GAcAutomationTesting.store(GIsAutomationTesting);
		GAcLastFrameEndSeconds.store(FPlatformTime::Seconds());
	});
	// A map load is one long frame by design.
	GAcStallPreLoadMapHandle = FCoreUObjectDelegates::PreLoadMap.AddLambda([](const FString&)
	{
		GAcLoadingMap.store(true);
	});
	GAcStallPostLoadMapHandle = FCoreUObjectDelegates::PostLoadMapWithWorld.AddLambda([](UWorld*)
	{
		GAcLoadingMap.store(false);
	});
	// A test runs synchronously after this and may hold the game thread past the threshold before any frame ends;
	// the frame-end mirror clears the flag once the run is over.
	GAcStallTestStartHandle = FAutomationTestFramework::Get().OnTestStartEvent.AddLambda([](FAutomationTestBase*)
	{
		GAcAutomationTesting.store(true);
	});
	GAcStallWatchdog = new FAcGameThreadStallWatchdogRunnable();
	GAcStallWatchdogThread = FRunnableThread::Create(GAcStallWatchdog, TEXT("AcGameThreadStallWatchdog"), 0,
		TPri_BelowNormal);
	if (!GAcStallWatchdogThread)
	{
		delete GAcStallWatchdog;
		GAcStallWatchdog = nullptr;
	}
}

void AcGameThreadStallWatchdog::Shutdown()
{
	FCoreDelegates::OnEndFrame.Remove(GAcStallEndFrameHandle);
	FCoreUObjectDelegates::PreLoadMap.Remove(GAcStallPreLoadMapHandle);
	FCoreUObjectDelegates::PostLoadMapWithWorld.Remove(GAcStallPostLoadMapHandle);
	FAutomationTestFramework::Get().OnTestStartEvent.Remove(GAcStallTestStartHandle);
	GAcStallTestStartHandle.Reset();
	GAcStallEndFrameHandle.Reset();
	GAcStallPreLoadMapHandle.Reset();
	GAcStallPostLoadMapHandle.Reset();
	if (GAcStallWatchdogThread)
	{
		GAcStallWatchdogThread->Kill(true);
		delete GAcStallWatchdogThread;
		GAcStallWatchdogThread = nullptr;
	}
	delete GAcStallWatchdog;
	GAcStallWatchdog = nullptr;
}
