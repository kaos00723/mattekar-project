#include "AcGameThreadStallWatch.h"

#include "AcBridgeLog.h"
#include "AcNativeOperationHistory.h"
#include "DynamicRHI.h"
#include "HAL/CriticalSection.h"
#include "HAL/Event.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformAtomics.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformStackWalk.h"
#include "HAL/PlatformTLS.h"
#include "HAL/PlatformTime.h"
#include "HAL/Runnable.h"
#include "HAL/RunnableThread.h"
#include "Misc/AutomationTest.h"
#include "Misc/CoreDelegates.h"
#include "Misc/CoreMisc.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"
#include "RenderTimer.h"
#include "UObject/UObjectGlobals.h"

#include <atomic>

#if PLATFORM_WINDOWS
#include "AcWindowsApplication.h"
#include "Framework/Application/SlateApplication.h"
#include "Windows/WindowsApplication.h"
#include "Windows/AllowWindowsPlatformTypes.h"
#include <Windows.h>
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

const TCHAR* AcGameThreadStallWatchdog::CauseName(const EAcStallCause Cause)
{
	switch (Cause)
	{
	case EAcStallCause::None: return TEXT("none");
	case EAcStallCause::ModalMoveSize: return TEXT("modal_move_size");
	case EAcStallCause::ModalMenu: return TEXT("modal_menu");
	case EAcStallCause::RenderThread: return TEXT("render_thread");
	case EAcStallCause::RenderOrGpu: return TEXT("render_or_gpu");
	case EAcStallCause::GameThread: return TEXT("game_thread");
	}
	return TEXT("unknown");
}

const TCHAR* AcGameThreadStallWatchdog::BlockedThreadName(const EAcStallBlockedThread Thread)
{
	switch (Thread)
	{
	case EAcStallBlockedThread::None: return TEXT("none");
	case EAcStallBlockedThread::Game: return TEXT("game");
	case EAcStallBlockedThread::Render: return TEXT("render");
	}
	return TEXT("unknown");
}

FAcStallFrameTimings FAcStallFrameTimings::MaxOf(const FAcStallFrameTimings& First, const FAcStallFrameTimings& Second)
{
	if (!First.bValid)
	{
		return Second;
	}
	if (!Second.bValid)
	{
		return First;
	}
	FAcStallFrameTimings Result;
	Result.GameMs = FMath::Max(First.GameMs, Second.GameMs);
	Result.RenderMs = FMath::Max(First.RenderMs, Second.RenderMs);
	Result.RhiMs = FMath::Max(First.RhiMs, Second.RhiMs);
	Result.GpuMs = FMath::Max(First.GpuMs, Second.GpuMs);
	Result.SwapMs = FMath::Max(First.SwapMs, Second.SwapMs);
	Result.bValid = true;
	return Result;
}

float FAcStallFrameTimings::MaxGpuOrRhiMs() const
{
	return FMath::Max(FMath::Max(GpuMs, SwapMs), RhiMs);
}

FString FAcStallFrameTimings::FormatCompact() const
{
	if (!bValid)
	{
		return TEXT("unavailable");
	}
	return FString::Printf(TEXT("gt=%.1f rt=%.1f rhi=%.1f gpu=%.1f swap=%.1f"),
		GameMs, RenderMs, RhiMs, GpuMs, SwapMs);
}

FAcStallClassification AcGameThreadStallWatchdog::ClassifyStall(const FAcStallClassificationInput& Input)
{
	FAcStallClassification Result;
	if (Input.bInMoveSizeLoop)
	{
		Result.Cause = EAcStallCause::ModalMoveSize;
		Result.BlockedThread = EAcStallBlockedThread::Game;
		return Result;
	}
	if (Input.bInMenuLoop)
	{
		Result.Cause = EAcStallCause::ModalMenu;
		Result.BlockedThread = EAcStallBlockedThread::Game;
		return Result;
	}
	// Check post-stall GPU/swap/RHI and render-thread spikes before render-thread lag: a GPU or driver stall also
	// leaves the render thread lagging behind the game thread, so checking lag first would hide the GPU/RHI signal.
	if (Input.PostStallPeak.bValid)
	{
		const float ShareThresholdMs = static_cast<float>(FMath::Max(0.0, Input.StallSeconds) * 400.0);
		const float GpuOrRhiMs = Input.PostStallPeak.MaxGpuOrRhiMs();
		if (GpuOrRhiMs >= 1000.0f && GpuOrRhiMs >= ShareThresholdMs)
		{
			Result.Cause = EAcStallCause::RenderOrGpu;
			Result.BlockedThread = EAcStallBlockedThread::Render;
			return Result;
		}
		if (Input.PostStallPeak.RenderMs >= 1000.0f && Input.PostStallPeak.RenderMs >= ShareThresholdMs)
		{
			Result.Cause = EAcStallCause::RenderThread;
			Result.BlockedThread = EAcStallBlockedThread::Render;
			return Result;
		}
	}
	if (Input.bHasRenderThreadFrames && Input.RenderThreadLagFrames > 0)
	{
		Result.Cause = EAcStallCause::RenderThread;
		Result.BlockedThread = EAcStallBlockedThread::Render;
		return Result;
	}
	Result.Cause = EAcStallCause::GameThread;
	Result.BlockedThread = EAcStallBlockedThread::Game;
	return Result;
}

FString FAcStallRecord::TopBlockedFrame() const
{
	if (BlockedThread == EAcStallBlockedThread::Render && !RenderThreadStack.IsEmpty())
	{
		return RenderThreadStack[0];
	}
	return GameThreadStack.IsEmpty() ? FString() : GameThreadStack[0];
}

FString FAcStallRecord::TopBlockedModule() const
{
	const FString Top = TopBlockedFrame();
	if (Top.IsEmpty())
	{
		return FString();
	}
	FString Module;
	if (!Top.Split(TEXT("+0x"), &Module, nullptr))
	{
		Top.Split(TEXT(" "), &Module, nullptr);
		if (Module.IsEmpty())
		{
			Module = Top;
		}
	}
	Module.TrimStartAndEndInline();
	return (Module.IsEmpty() || Module == TEXT("?")) ? FString() : Module;
}

static FString FormatUtcTimestamp(const FDateTime& WhenUtc)
{
	return WhenUtc.ToString(TEXT("%Y-%m-%d %H:%M:%S.%s UTC"));
}

void FAcStallWindowTracker::AppendEvent(const FDateTime& UtcNow, const FString& Text)
{
	if (Events.Num() < MaxEvents)
	{
		Events.Add({UtcNow, Text});
		return;
	}
	Events[NextEvent] = {UtcNow, Text};
	NextEvent = (NextEvent + 1) % MaxEvents;
}

void FAcStallWindowTracker::NoteModalLoopDuration(const EAcStallCause Kind, const double DurationSeconds)
{
	++ModalLoopCount;
	if (DurationSeconds >= MaxModalLoopSeconds)
	{
		MaxModalLoopSeconds = DurationSeconds;
		MaxModalLoopKind = Kind;
	}
}

FString FAcStallWindowTracker::OnEnterSizeMove(const uint64 WindowKey, const double MonoSeconds, const FDateTime& UtcNow)
{
	bInMoveSizeLoop = true;
	MoveSizeEnterSeconds = MonoSeconds;
	MoveSizeWindowKey = WindowKey;
	const FString Text = TEXT("Window entered move/size modal loop");
	AppendEvent(UtcNow, Text);
	return Text;
}

FString FAcStallWindowTracker::OnExitSizeMove(const uint64 WindowKey, const double MonoSeconds, const FDateTime& UtcNow,
	double& OutDurationSeconds)
{
	(void)WindowKey;
	OutDurationSeconds = 0.0;
	if (!bInMoveSizeLoop)
	{
		const FString Text = TEXT("Window left move/size modal loop (enter not observed)");
		AppendEvent(UtcNow, Text);
		return Text;
	}
	OutDurationSeconds = FMath::Max(0.0, MonoSeconds - MoveSizeEnterSeconds);
	bInMoveSizeLoop = false;
	MoveSizeEnterSeconds = 0.0;
	MoveSizeWindowKey = 0;
	NoteModalLoopDuration(EAcStallCause::ModalMoveSize, OutDurationSeconds);
	const FString Text = FString::Printf(TEXT("Window left move/size modal loop after %.2f s"), OutDurationSeconds);
	AppendEvent(UtcNow, Text);
	return Text;
}

FString FAcStallWindowTracker::OnEnterMenuLoop(const uint64 WindowKey, const bool bPopupMenu, const double MonoSeconds,
	const FDateTime& UtcNow)
{
	bInMenuLoop = true;
	bMenuLoopPopup = bPopupMenu;
	MenuLoopEnterSeconds = MonoSeconds;
	MenuLoopWindowKey = WindowKey;
	const FString Text = FString::Printf(TEXT("Window entered menu modal loop (%s)"),
		bPopupMenu ? TEXT("popup") : TEXT("bar/system"));
	AppendEvent(UtcNow, Text);
	return Text;
}

FString FAcStallWindowTracker::OnExitMenuLoop(const uint64 WindowKey, const double MonoSeconds, const FDateTime& UtcNow,
	double& OutDurationSeconds)
{
	(void)WindowKey;
	OutDurationSeconds = 0.0;
	if (!bInMenuLoop)
	{
		const FString Text = TEXT("Window left menu modal loop (enter not observed)");
		AppendEvent(UtcNow, Text);
		return Text;
	}
	OutDurationSeconds = FMath::Max(0.0, MonoSeconds - MenuLoopEnterSeconds);
	const bool bWasPopup = bMenuLoopPopup;
	bInMenuLoop = false;
	bMenuLoopPopup = false;
	MenuLoopEnterSeconds = 0.0;
	MenuLoopWindowKey = 0;
	NoteModalLoopDuration(EAcStallCause::ModalMenu, OutDurationSeconds);
	const FString Text = FString::Printf(TEXT("Window left menu modal loop (%s) after %.2f s"),
		bWasPopup ? TEXT("popup") : TEXT("bar/system"), OutDurationSeconds);
	AppendEvent(UtcNow, Text);
	return Text;
}

FString FAcStallWindowTracker::OnWindowDestroyed(const uint64 WindowKey, const double MonoSeconds, const FDateTime& UtcNow)
{
	TArray<FString> Notes;
	if (bInMoveSizeLoop && WindowKey == MoveSizeWindowKey)
	{
		const double Duration = FMath::Max(0.0, MonoSeconds - MoveSizeEnterSeconds);
		bInMoveSizeLoop = false;
		MoveSizeEnterSeconds = 0.0;
		MoveSizeWindowKey = 0;
		NoteModalLoopDuration(EAcStallCause::ModalMoveSize, Duration);
		const FString Text = FString::Printf(TEXT("Move/size modal loop window destroyed after %.2f s"), Duration);
		AppendEvent(UtcNow, Text);
		Notes.Add(Text);
	}
	if (bInMenuLoop && WindowKey == MenuLoopWindowKey)
	{
		const double Duration = FMath::Max(0.0, MonoSeconds - MenuLoopEnterSeconds);
		bInMenuLoop = false;
		bMenuLoopPopup = false;
		MenuLoopEnterSeconds = 0.0;
		MenuLoopWindowKey = 0;
		NoteModalLoopDuration(EAcStallCause::ModalMenu, Duration);
		const FString Text = FString::Printf(TEXT("Menu modal loop window destroyed after %.2f s"), Duration);
		AppendEvent(UtcNow, Text);
		Notes.Add(Text);
	}
	return Notes.IsEmpty() ? FString() : FString::Join(Notes, TEXT("; "));
}

bool FAcStallWindowTracker::OnActivateApp(const bool bActive, const FDateTime& UtcNow)
{
	if (LastAppActive.IsSet() && LastAppActive.GetValue() == bActive)
	{
		return false;
	}
	LastAppActive = bActive;
	AppendEvent(UtcNow, bActive ? TEXT("App activated") : TEXT("App deactivated"));
	return true;
}

bool FAcStallWindowTracker::OnActivate(const uint64 WindowKey, const int32 ActivateState, const bool bMinimized,
	const FDateTime& UtcNow)
{
	if (bHasLastActivate && LastActivateWindowKey == WindowKey && LastActivateState == ActivateState &&
		bLastActivateMinimized == bMinimized)
	{
		return false;
	}
	bHasLastActivate = true;
	LastActivateWindowKey = WindowKey;
	LastActivateState = ActivateState;
	bLastActivateMinimized = bMinimized;
	const TCHAR* StateLabel = TEXT("deactivated");
	if (ActivateState == 1)
	{
		StateLabel = TEXT("activated");
	}
	else if (ActivateState == 2)
	{
		StateLabel = TEXT("activated (click)");
	}
	AppendEvent(UtcNow, bMinimized
		? FString::Printf(TEXT("Window %s, minimized"), StateLabel)
		: FString::Printf(TEXT("Window %s"), StateLabel));
	return true;
}

bool FAcStallWindowTracker::OnFocusChanged(const uint64 WindowKey, const bool bFocused, const FDateTime& UtcNow)
{
	if (LastWindowFocused.IsSet() && LastWindowFocused.GetValue() == bFocused && LastFocusWindowKey == WindowKey)
	{
		return false;
	}
	LastWindowFocused = bFocused;
	LastFocusWindowKey = WindowKey;
	AppendEvent(UtcNow, bFocused ? TEXT("Window focus gained") : TEXT("Window focus lost"));
	return true;
}

TArray<FString> FAcStallWindowTracker::ReadRecentLines(const int32 MaxLines) const
{
	TArray<FString> Lines;
	const int32 Count = Events.Num();
	if (Count == 0 || MaxLines <= 0)
	{
		return Lines;
	}
	const int32 Keep = FMath::Min(Count, MaxLines);
	const int32 StartOffset = Count - Keep;
	Lines.Reserve(Keep);
	for (int32 Index = StartOffset; Index < Count; ++Index)
	{
		const int32 Slot = Count < MaxEvents ? Index : (NextEvent + Index) % MaxEvents;
		const FEventEntry& Entry = Events[Slot];
		Lines.Add(FormatUtcTimestamp(Entry.WhenUtc) + TEXT(" ") + Entry.Text);
	}
	return Lines;
}

int32 FAcStallDiagnosticsStore::RecordStallBegan(FAcStallRecord Record)
{
	Record.Id = NextStallId++;
	++TotalStalls;
	const int32 AssignedId = Record.Id;
	FAcStallRecord* Stored = nullptr;
	if (Stalls.Num() < MaxStalls)
	{
		Stored = &Stalls.Add_GetRef(MoveTemp(Record));
	}
	else
	{
		Stalls[NextStallSlot] = MoveTemp(Record);
		Stored = &Stalls[NextStallSlot];
		NextStallSlot = (NextStallSlot + 1) % MaxStalls;
	}
	UpdateAllTimeWorst(*Stored);
	return AssignedId;
}

FAcStallRecord* FAcStallDiagnosticsStore::FindStallById(const int32 StallId)
{
	for (FAcStallRecord& Stall : Stalls)
	{
		if (Stall.Id == StallId)
		{
			return &Stall;
		}
	}
	return nullptr;
}

void FAcStallDiagnosticsStore::ReclassifyStall(FAcStallRecord& Record)
{
	FAcStallClassificationInput Input;
	Input.bInMoveSizeLoop = Record.bInMoveSizeLoop;
	Input.bInMenuLoop = Record.bInMenuLoop;
	Input.bHasRenderThreadFrames = Record.bHasRenderThreadFrames;
	Input.RenderThreadLagFrames = Record.RenderThreadLagFrames;
	Input.PostStallPeak = Record.PostStallPeakTimings;
	Input.StallSeconds = Record.EffectiveSeconds();
	const FAcStallClassification Classification = AcGameThreadStallWatchdog::ClassifyStall(Input);
	Record.Cause = Classification.Cause;
	Record.BlockedThread = Classification.BlockedThread;
}

void FAcStallDiagnosticsStore::UpdateAllTimeWorst(const FAcStallRecord& Record)
{
	const double Duration = Record.EffectiveSeconds();
	// Update when this is the first stall, when the current all-time worst stall itself gained end/post-stall data,
	// or when a newer stall matches or exceeds the longest duration seen so far.
	if (WorstStallId == 0 || Record.Id == WorstStallId || Duration >= MaxStallSeconds)
	{
		WorstStallId = Record.Id;
		MaxStallSeconds = Duration;
		WorstCause = Record.Cause;
		WorstBlockedThread = Record.BlockedThread;
		bWorstHadGpuSpike = Record.PostStallPeakTimings.bValid &&
			Record.PostStallPeakTimings.MaxGpuOrRhiMs() >= 1000.0f;
		WorstTopModule = Record.TopBlockedModule();
	}
}

void FAcStallDiagnosticsStore::RecordStallEnded(const int32 StallId, const double FinalSeconds,
	const FAcStallFrameTimings& EndTimings)
{
	if (FAcStallRecord* Stall = FindStallById(StallId))
	{
		Stall->FinalSeconds = FinalSeconds;
		Stall->bEnded = true;
		Stall->PostStallPeakTimings = FAcStallFrameTimings::MaxOf(Stall->PostStallPeakTimings, EndTimings);
		ReclassifyStall(*Stall);
		UpdateAllTimeWorst(*Stall);
	}
}

void FAcStallDiagnosticsStore::RecordPostStallPeak(const int32 StallId, const FAcStallFrameTimings& PeakTimings)
{
	if (!PeakTimings.bValid)
	{
		return;
	}
	if (FAcStallRecord* Stall = FindStallById(StallId))
	{
		Stall->PostStallPeakTimings = FAcStallFrameTimings::MaxOf(Stall->PostStallPeakTimings, PeakTimings);
		ReclassifyStall(*Stall);
		UpdateAllTimeWorst(*Stall);
	}
}

FAcStallReportSummary FAcStallDiagnosticsStore::BuildSummary() const
{
	FAcStallReportSummary Summary;
	Summary.StallCount = TotalStalls;
	Summary.MaxStallSeconds = MaxStallSeconds;
	Summary.WorstCause = WorstCause;
	Summary.WorstBlockedThread = WorstBlockedThread;
	Summary.bWorstHadGpuSpike = bWorstHadGpuSpike;
	Summary.WorstTopModule = WorstTopModule;
	Summary.ModalLoopCount = WindowTracker.GetModalLoopCount();
	Summary.MaxModalLoopSeconds = WindowTracker.GetMaxModalLoopSeconds();
	Summary.MaxModalLoopKind = WindowTracker.GetMaxModalLoopKind();
	return Summary;
}

TArray<FString> FAcStallDiagnosticsStore::BuildReportLines(const FAcStallFrameTimings& CurrentTimings) const
{
	TArray<FString> Lines;
	if (TotalStalls == 0 && !WindowTracker.HasEvents())
	{
		return Lines;
	}
	Lines.Add(FString::Printf(
		TEXT("Stalls detected: %d (max %.1f s); modal loops: %d (max %.2f s); current frame timings (ms): %s"),
		TotalStalls, MaxStallSeconds, WindowTracker.GetModalLoopCount(), WindowTracker.GetMaxModalLoopSeconds(),
		*CurrentTimings.FormatCompact()));
	const int32 Count = Stalls.Num();
	for (int32 Offset = 0; Offset < Count; ++Offset)
	{
		const int32 Slot = Count < MaxStalls ? Offset : (NextStallSlot + Offset) % MaxStalls;
		const FAcStallRecord& Stall = Stalls[Slot];
		Lines.Add(FString::Printf(TEXT("=== Stall #%d at %s ==="), Stall.Id, *FormatUtcTimestamp(Stall.BeganUtc)));
		const FString FinalText = Stall.bEnded ? FString::Printf(TEXT("%.1fs"), Stall.FinalSeconds) : TEXT("ongoing");
		Lines.Add(FString::Printf(TEXT("cause=%s blocked_thread=%s triggered_at=%.1fs final=%s modal=%s"),
			AcGameThreadStallWatchdog::CauseName(Stall.Cause),
			AcGameThreadStallWatchdog::BlockedThreadName(Stall.BlockedThread),
			Stall.BeganAfterSeconds, *FinalText, *Stall.ModalLoopDescription));
		const FString RtSinceText = Stall.bHasRenderThreadFrames && Stall.SecondsSinceRenderThreadEnd >= 0.0
			? FString::Printf(TEXT("%.2fs"), Stall.SecondsSinceRenderThreadEnd)
			: TEXT("no_frames_observed");
		Lines.Add(FString::Printf(TEXT("render_thread: lag_frames=%lld since_last_end=%s"),
			static_cast<long long>(Stall.RenderThreadLagFrames), *RtSinceText));
		Lines.Add(FString::Printf(TEXT("pre_stall_ms: %s"), *Stall.PreStallTimings.FormatCompact()));
		if (Stall.PostStallPeakTimings.bValid)
		{
			Lines.Add(FString::Printf(TEXT("post_stall_peak_ms: %s"), *Stall.PostStallPeakTimings.FormatCompact()));
		}
		if (!Stall.RecentWindowEvents.IsEmpty())
		{
			Lines.Add(FString::Printf(TEXT("window_events_before_stall (%d):"), Stall.RecentWindowEvents.Num()));
			for (const FString& EventLine : Stall.RecentWindowEvents)
			{
				Lines.Add(TEXT("  ") + EventLine);
			}
		}
		Lines.Add(FString::Printf(TEXT("game_thread_stack (%d frames):"), Stall.GameThreadStack.Num()));
		for (int32 Index = 0; Index < Stall.GameThreadStack.Num(); ++Index)
		{
			Lines.Add(FString::Printf(TEXT("  #%02d %s"), Index, *Stall.GameThreadStack[Index]));
		}
		if (!Stall.RenderThreadStack.IsEmpty())
		{
			Lines.Add(FString::Printf(TEXT("render_thread_stack (%d frames):"), Stall.RenderThreadStack.Num()));
			for (int32 Index = 0; Index < Stall.RenderThreadStack.Num(); ++Index)
			{
				Lines.Add(FString::Printf(TEXT("  #%02d %s"), Index, *Stall.RenderThreadStack[Index]));
			}
		}
	}
	const TArray<FString> RecentEvents = WindowTracker.ReadRecentLines();
	if (!RecentEvents.IsEmpty())
	{
		Lines.Add(FString::Printf(TEXT("=== Recent window/focus/modal events (%d) ==="), RecentEvents.Num()));
		Lines.Append(RecentEvents);
	}
	return Lines;
}

static const TCHAR* BucketStallCount(const int32 Count)
{
	if (Count <= 1)
	{
		return TEXT("1");
	}
	if (Count <= 3)
	{
		return TEXT("2-3");
	}
	return TEXT("4+");
}

static const TCHAR* BucketDurationSeconds(const double Seconds)
{
	if (Seconds < 5.0)
	{
		return TEXT("<5s");
	}
	if (Seconds < 15.0)
	{
		return TEXT("5-15s");
	}
	if (Seconds < 30.0)
	{
		return TEXT("15-30s");
	}
	return TEXT("30s+");
}

void AcGameThreadStallWatchdog::AddReportTags(const FAcStallReportSummary& Summary,
	TArray<TPair<FString, FString>>& OutTags)
{
	OutTags.Emplace(TEXT("stall.detected"), Summary.StallCount > 0 ? TEXT("yes") : TEXT("no"));
	if (Summary.MaxModalLoopSeconds >= 1.0 && Summary.MaxModalLoopKind != EAcStallCause::None)
	{
		OutTags.Emplace(TEXT("stall.modal_loop"), CauseName(Summary.MaxModalLoopKind));
		OutTags.Emplace(TEXT("stall.modal_duration"), BucketDurationSeconds(Summary.MaxModalLoopSeconds));
	}
	if (Summary.StallCount <= 0)
	{
		return;
	}
	OutTags.Emplace(TEXT("stall.count"), BucketStallCount(Summary.StallCount));
	OutTags.Emplace(TEXT("stall.duration"), BucketDurationSeconds(Summary.MaxStallSeconds));
	OutTags.Emplace(TEXT("stall.cause"), CauseName(Summary.WorstCause));
	OutTags.Emplace(TEXT("stall.blocked_thread"), BlockedThreadName(Summary.WorstBlockedThread));
	OutTags.Emplace(TEXT("stall.gpu_spike"), Summary.bWorstHadGpuSpike ? TEXT("yes") : TEXT("no"));
	if (!Summary.WorstTopModule.IsEmpty())
	{
		OutTags.Emplace(TEXT("stall.top_module"), Summary.WorstTopModule.Left(200));
	}
}

static TAutoConsoleVariable<float> CVarAcStallWatchdogSeconds(
	TEXT("ac.StallWatchdog.Seconds"), 5.0f,
	TEXT("Seconds the game thread may go without finishing a frame before the stall watchdog logs its callstack ")
	TEXT("and records the stall for /bug reports (#8694). 0 turns the watchdog off."));

static std::atomic<double> GAcLastFrameEndSeconds{0.0};
// Both track UE's GFrameCounter / GFrameCounterRenderThread (LaunchEngineLoop increments GFrameCounter right after
// OnEndFrame, then sets GFrameCounterRenderThread to that new value before OnEndFrameRT), so startup phase or an
// extra OnEndFrameRT (e.g. HighResScreenshot) can never introduce permanent lag drift.
static std::atomic<uint64> GAcLastGtEndFrame{0};
static std::atomic<double> GAcLastRtEndSeconds{0.0};
static std::atomic<uint64> GAcLastRtEndFrame{0};
static std::atomic<uint32> GAcRenderThreadId{0};
static std::atomic<bool> GAcLoadingMap{false};
// GIsAutomationTesting is a plain bool the test thread writes; the game thread mirrors it each frame.
static std::atomic<bool> GAcAutomationTesting{false};
static std::atomic<bool> GAcInMoveSizeLoop{false};
static std::atomic<bool> GAcInMenuLoop{false};
static std::atomic<float> GAcLastGameMs{0.0f};
static std::atomic<float> GAcLastRenderMs{0.0f};
static std::atomic<float> GAcLastRhiMs{0.0f};
static std::atomic<float> GAcLastGpuMs{0.0f};
static std::atomic<float> GAcLastSwapMs{0.0f};
static std::atomic<bool> GAcLastTimingsValid{false};
// Set by the watchdog when a stall begins; consumed by the game thread on the first OnEndFrame after the stall.
static std::atomic<int32> GAcActiveStallId{0};

// Game-thread-only post-stall peak accumulator (captures the stall-ending frame plus the next 3 frames, because
// GPU and RT timings from the stalled frame land 1-2 frames asynchronously).
static int32 GAcPostStallId = 0;
static int32 GAcPostStallFramesLeft = 0;
static FAcStallFrameTimings GAcPostStallPeak;

// Guards GAcDiagnosticsStore. Never held while calling CaptureThreadStackBackTrace or resolving symbols.
static FCriticalSection GAcDiagnosticsMutex;
static FAcStallDiagnosticsStore GAcDiagnosticsStore;

static FAcStallFrameTimings ReadLiveFrameTimingsOnGameThread()
{
	FAcStallFrameTimings Timings;
	Timings.GameMs = FPlatformTime::ToMilliseconds(
		static_cast<uint32>(FPlatformAtomics::AtomicRead(reinterpret_cast<volatile int32*>(&GGameThreadTime))));
	Timings.RenderMs = FPlatformTime::ToMilliseconds(
		static_cast<uint32>(FPlatformAtomics::AtomicRead(reinterpret_cast<volatile int32*>(&GRenderThreadTime))));
	Timings.RhiMs = FPlatformTime::ToMilliseconds(
		static_cast<uint32>(FPlatformAtomics::AtomicRead(reinterpret_cast<volatile int32*>(&GRHIThreadTime))));
	Timings.GpuMs = FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles());
	Timings.SwapMs = FPlatformTime::ToMilliseconds(
		static_cast<uint32>(FPlatformAtomics::AtomicRead(reinterpret_cast<volatile int32*>(&GSwapBufferTime))));
	Timings.bValid = true;
	return Timings;
}

static FAcStallFrameTimings LoadAtomicFrameTimings()
{
	FAcStallFrameTimings Timings;
	if (!GAcLastTimingsValid.load(std::memory_order_acquire))
	{
		return Timings;
	}
	Timings.GameMs = GAcLastGameMs.load(std::memory_order_relaxed);
	Timings.RenderMs = GAcLastRenderMs.load(std::memory_order_relaxed);
	Timings.RhiMs = GAcLastRhiMs.load(std::memory_order_relaxed);
	Timings.GpuMs = GAcLastGpuMs.load(std::memory_order_relaxed);
	Timings.SwapMs = GAcLastSwapMs.load(std::memory_order_relaxed);
	Timings.bValid = true;
	return Timings;
}

static void FlushPendingPostStallPeakOnGameThread()
{
	if (!IsInGameThread() || GAcPostStallId <= 0 || !GAcPostStallPeak.bValid)
	{
		return;
	}
	FScopeLock Lock(&GAcDiagnosticsMutex);
	GAcDiagnosticsStore.RecordPostStallPeak(GAcPostStallId, GAcPostStallPeak);
}

#if PLATFORM_WINDOWS
class FAcStallWindowsMessageHandler final : public IWindowsMessageHandler
{
public:
	bool ProcessMessage(HWND Hwnd, uint32 Message, WPARAM WParam, LPARAM LParam, int32& OutResult) override
	{
		(void)LParam;
		(void)OutResult;
		switch (Message)
		{
		case WM_ENTERSIZEMOVE:
		{
			GAcInMoveSizeLoop.store(true, std::memory_order_release);
			FString LogLine;
			{
				FScopeLock Lock(&GAcDiagnosticsMutex);
				LogLine = GAcDiagnosticsStore.GetWindowTracker().OnEnterSizeMove(
					reinterpret_cast<uint64>(Hwnd), FPlatformTime::Seconds(), FDateTime::UtcNow());
			}
			UE_LOG(LogAcBridge, Log, TEXT("%s"), *LogLine);
			return false;
		}
		case WM_EXITSIZEMOVE:
		{
			GAcInMoveSizeLoop.store(false, std::memory_order_release);
			double DurationSeconds = 0.0;
			FString LogLine;
			{
				FScopeLock Lock(&GAcDiagnosticsMutex);
				LogLine = GAcDiagnosticsStore.GetWindowTracker().OnExitSizeMove(
					reinterpret_cast<uint64>(Hwnd), FPlatformTime::Seconds(), FDateTime::UtcNow(), DurationSeconds);
			}
			UE_LOG(LogAcBridge, Log, TEXT("%s"), *LogLine);
			return false;
		}
		case WM_ENTERMENULOOP:
		{
			GAcInMenuLoop.store(true, std::memory_order_release);
			FString LogLine;
			{
				FScopeLock Lock(&GAcDiagnosticsMutex);
				LogLine = GAcDiagnosticsStore.GetWindowTracker().OnEnterMenuLoop(
					reinterpret_cast<uint64>(Hwnd), WParam != 0, FPlatformTime::Seconds(), FDateTime::UtcNow());
			}
			UE_LOG(LogAcBridge, Log, TEXT("%s"), *LogLine);
			return false;
		}
		case WM_EXITMENULOOP:
		{
			GAcInMenuLoop.store(false, std::memory_order_release);
			double DurationSeconds = 0.0;
			FString LogLine;
			{
				FScopeLock Lock(&GAcDiagnosticsMutex);
				LogLine = GAcDiagnosticsStore.GetWindowTracker().OnExitMenuLoop(
					reinterpret_cast<uint64>(Hwnd), FPlatformTime::Seconds(), FDateTime::UtcNow(), DurationSeconds);
			}
			UE_LOG(LogAcBridge, Log, TEXT("%s"), *LogLine);
			return false;
		}
		case WM_ACTIVATEAPP:
		{
			FScopeLock Lock(&GAcDiagnosticsMutex);
			GAcDiagnosticsStore.GetWindowTracker().OnActivateApp(WParam != 0, FDateTime::UtcNow());
			return false;
		}
		case WM_ACTIVATE:
		{
			FScopeLock Lock(&GAcDiagnosticsMutex);
			GAcDiagnosticsStore.GetWindowTracker().OnActivate(reinterpret_cast<uint64>(Hwnd),
				static_cast<int32>(LOWORD(WParam)), HIWORD(WParam) != 0, FDateTime::UtcNow());
			return false;
		}
		case WM_SETFOCUS:
		case WM_KILLFOCUS:
		{
			FScopeLock Lock(&GAcDiagnosticsMutex);
			GAcDiagnosticsStore.GetWindowTracker().OnFocusChanged(
				reinterpret_cast<uint64>(Hwnd), Message == WM_SETFOCUS, FDateTime::UtcNow());
			return false;
		}
		case WM_DESTROY:
		{
			if (!GAcInMoveSizeLoop.load(std::memory_order_relaxed) && !GAcInMenuLoop.load(std::memory_order_relaxed))
			{
				return false;
			}
			FString LogLine;
			{
				FScopeLock Lock(&GAcDiagnosticsMutex);
				LogLine = GAcDiagnosticsStore.GetWindowTracker().OnWindowDestroyed(
					reinterpret_cast<uint64>(Hwnd), FPlatformTime::Seconds(), FDateTime::UtcNow());
				GAcInMoveSizeLoop.store(GAcDiagnosticsStore.GetWindowTracker().IsInMoveSizeLoop(), std::memory_order_release);
				GAcInMenuLoop.store(GAcDiagnosticsStore.GetWindowTracker().IsInMenuLoop(), std::memory_order_release);
			}
			if (!LogLine.IsEmpty())
			{
				UE_LOG(LogAcBridge, Log, TEXT("%s"), *LogLine);
			}
			return false;
		}
		default:
			return false;
		}
	}
};

static TUniquePtr<FAcStallWindowsMessageHandler> GAcStallWindowsHandler;
static TWeakPtr<FWindowsApplication> GAcStallWindowsApplication;
static FDelegateHandle GAcStallPostEngineInitHandle;

static void AttachWindowsMessageHandlerNow()
{
	if (GAcStallWindowsHandler.IsValid())
	{
		return;
	}
	if (const TSharedPtr<FWindowsApplication> Windows = AcWindowsApplication::Find())
	{
		GAcStallWindowsHandler = MakeUnique<FAcStallWindowsMessageHandler>();
		Windows->AddMessageHandler(*GAcStallWindowsHandler);
		GAcStallWindowsApplication = Windows;
	}
}

static void DetachWindowsMessageHandler()
{
	if (GAcStallPostEngineInitHandle.IsValid())
	{
		FCoreDelegates::GetOnPostEngineInit().Remove(GAcStallPostEngineInitHandle);
		GAcStallPostEngineInitHandle.Reset();
	}
	if (GAcStallWindowsHandler.IsValid() && FSlateApplication::IsInitialized())
	{
		if (const TSharedPtr<FWindowsApplication> Windows = GAcStallWindowsApplication.Pin())
		{
			Windows->RemoveMessageHandler(*GAcStallWindowsHandler);
		}
	}
	GAcStallWindowsApplication.Reset();
	GAcStallWindowsHandler.Reset();
}
#endif

// Combines our synchronous WM_ENTER* flags with Windows' GetGUIThreadInfo so both native and Wine/edge cases are caught.
static FString InspectModalLoopState(bool& bOutMoveSize, bool& bOutMenu)
{
	const bool bMsgMoveSize = GAcInMoveSizeLoop.load(std::memory_order_acquire);
	const bool bMsgMenu = GAcInMenuLoop.load(std::memory_order_acquire);
	bool bGuiMoveSize = false;
	bool bGuiMenu = false;
#if PLATFORM_WINDOWS
	GUITHREADINFO Info{};
	Info.cbSize = sizeof(Info);
	if (::GetGUIThreadInfo(static_cast<DWORD>(GGameThreadId), &Info))
	{
		bGuiMoveSize = (Info.flags & GUI_INMOVESIZE) != 0;
		bGuiMenu = (Info.flags & (GUI_INMENUMODE | GUI_POPUPMENUMODE | GUI_SYSTEMMENUMODE)) != 0;
	}
#endif
	bOutMoveSize = bMsgMoveSize || bGuiMoveSize;
	bOutMenu = bMsgMenu || bGuiMenu;
	if (bOutMoveSize)
	{
		return FString::Printf(TEXT("in a window move/resize loop (msg=%d gui=%d)"),
			bMsgMoveSize ? 1 : 0, bGuiMoveSize ? 1 : 0);
	}
	if (bOutMenu)
	{
		return FString::Printf(TEXT("in a menu loop (msg=%d gui=%d)"),
			bMsgMenu ? 1 : 0, bGuiMenu ? 1 : 0);
	}
	return TEXT("not in a window move/resize or menu loop");
}

// One frame as "Module+0xOffset Function". File names only, never a path: a module's path can name the player.
static FString DescribeFrame(const uint64 ProgramCounter)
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

static TArray<FString> SymbolizeFrames(const uint64* Frames, const uint32 Depth)
{
	TArray<FString> Out;
	Out.Reserve(static_cast<int32>(Depth));
	for (uint32 Index = 0; Index < Depth; ++Index)
	{
		Out.Add(DescribeFrame(Frames[Index]));
	}
	return Out;
}

static FString FormatTopFrames(const TArray<FString>& Stack, const int32 Limit)
{
	FString Top;
	const int32 Count = FMath::Min(Stack.Num(), Limit);
	for (int32 Index = 0; Index < Count; ++Index)
	{
		Top += (Index > 0 ? TEXT(" < ") : TEXT("")) + Stack[Index];
	}
	return Top.IsEmpty() ? TEXT("unavailable") : Top;
}

static int32 ReportStallBegan(const double NowSeconds, const double Seconds)
{
	constexpr uint32 MaxFrames = 64;
	constexpr int32 HistoryFrames = 4;
	constexpr int32 WindowEventSnapshotLimit = 16;
	constexpr int32 LogWindowEventLimit = 8;

	const FDateTime BeganUtc = FDateTime::UtcNow();
	const uint64 GtEndFrame = GAcLastGtEndFrame.load(std::memory_order_acquire);
	const uint64 RtEndFrame = GAcLastRtEndFrame.load(std::memory_order_acquire);
	const double LastRtEnd = GAcLastRtEndSeconds.load(std::memory_order_acquire);
	const uint32 RenderThreadId = GAcRenderThreadId.load(std::memory_order_acquire);
	const FAcStallFrameTimings PreTimings = LoadAtomicFrameTimings();

	uint64 GameFrames[MaxFrames] = {};
	uint64 RenderFrames[MaxFrames] = {};
	// Only program counters while a thread is suspended (never holding any lock); symbols are looked up after it
	// resumes, so symbol allocations cannot wait on a lock the suspended thread holds.
	const uint32 GameDepth = FPlatformStackWalk::CaptureThreadStackBackTrace(GGameThreadId, GameFrames, MaxFrames);
	uint32 RenderDepth = 0;
	if (RenderThreadId != 0 && RenderThreadId != GGameThreadId)
	{
		RenderDepth = FPlatformStackWalk::CaptureThreadStackBackTrace(RenderThreadId, RenderFrames, MaxFrames);
	}

	bool bInMoveSize = false;
	bool bInMenu = false;
	const FString ModalLoop = InspectModalLoopState(bInMoveSize, bInMenu);

	FAcStallRecord Record;
	Record.BeganUtc = BeganUtc;
	Record.BeganAfterSeconds = Seconds;
	Record.bInMoveSizeLoop = bInMoveSize;
	Record.bInMenuLoop = bInMenu;
	Record.bHasRenderThreadFrames = RtEndFrame > 0;
	Record.RenderThreadLagFrames = (RtEndFrame > 0 && GtEndFrame >= RtEndFrame)
		? static_cast<int64>(GtEndFrame - RtEndFrame) : 0;
	Record.SecondsSinceRenderThreadEnd = (RtEndFrame > 0 && LastRtEnd > 0.0) ? FMath::Max(0.0, NowSeconds - LastRtEnd) : -1.0;
	Record.ModalLoopDescription = ModalLoop;
	Record.PreStallTimings = PreTimings;
	Record.GameThreadStack = SymbolizeFrames(GameFrames, GameDepth);
	Record.RenderThreadStack = SymbolizeFrames(RenderFrames, RenderDepth);

	FAcStallClassificationInput ClassifyInput;
	ClassifyInput.bInMoveSizeLoop = Record.bInMoveSizeLoop;
	ClassifyInput.bInMenuLoop = Record.bInMenuLoop;
	ClassifyInput.bHasRenderThreadFrames = Record.bHasRenderThreadFrames;
	ClassifyInput.RenderThreadLagFrames = Record.RenderThreadLagFrames;
	ClassifyInput.StallSeconds = Seconds;
	const FAcStallClassification Classification = AcGameThreadStallWatchdog::ClassifyStall(ClassifyInput);
	Record.Cause = Classification.Cause;
	Record.BlockedThread = Classification.BlockedThread;

	TArray<FString> RecentWindowEvents;
	int32 StallId = 0;
	{
		FScopeLock Lock(&GAcDiagnosticsMutex);
		RecentWindowEvents = GAcDiagnosticsStore.GetWindowTracker().ReadRecentLines(WindowEventSnapshotLimit);
		Record.RecentWindowEvents = RecentWindowEvents;
		StallId = GAcDiagnosticsStore.RecordStallBegan(Record);
	}
	GAcActiveStallId.store(StallId, std::memory_order_release);

	const FString RtSinceText = Record.SecondsSinceRenderThreadEnd >= 0.0
		? FString::Printf(TEXT("%.2f s"), Record.SecondsSinceRenderThreadEnd)
		: TEXT("n/a");
	UE_LOG(LogAcBridge, Display,
		TEXT("Game thread has not finished a frame for %.1f s (cause=%s, blocked=%s, %s, rt_lag=%lld, since_rt_end=%s, pre_ms: %s); game callstack (%u frames):"),
		Seconds, AcGameThreadStallWatchdog::CauseName(Record.Cause),
		AcGameThreadStallWatchdog::BlockedThreadName(Record.BlockedThread), *ModalLoop,
		static_cast<long long>(Record.RenderThreadLagFrames), *RtSinceText, *PreTimings.FormatCompact(), GameDepth);
	for (int32 Index = 0; Index < Record.GameThreadStack.Num(); ++Index)
	{
		UE_LOG(LogAcBridge, Display, TEXT("  #%02d %s"), Index, *Record.GameThreadStack[Index]);
	}
	if (!Record.RenderThreadStack.IsEmpty())
	{
		UE_LOG(LogAcBridge, Display, TEXT("Render thread callstack at stall (%d frames):"), Record.RenderThreadStack.Num());
		for (int32 Index = 0; Index < Record.RenderThreadStack.Num(); ++Index)
		{
			UE_LOG(LogAcBridge, Display, TEXT("  #%02d %s"), Index, *Record.RenderThreadStack[Index]);
		}
	}
	if (!RecentWindowEvents.IsEmpty())
	{
		const int32 StartIndex = FMath::Max(0, RecentWindowEvents.Num() - LogWindowEventLimit);
		UE_LOG(LogAcBridge, Display, TEXT("Recent window/focus/modal events before stall (%d shown):"),
			RecentWindowEvents.Num() - StartIndex);
		for (int32 Index = StartIndex; Index < RecentWindowEvents.Num(); ++Index)
		{
			UE_LOG(LogAcBridge, Display, TEXT("  %s"), *RecentWindowEvents[Index]);
		}
	}

	const TArray<FString>& PrimaryStack =
		(Record.BlockedThread == EAcStallBlockedThread::Render && !Record.RenderThreadStack.IsEmpty())
		? Record.RenderThreadStack : Record.GameThreadStack;
	FAcOperationHistory::Add(FString::Printf(
		TEXT("Frame stall #%d %.1f s so far (cause=%s blocked=%s %s rt_lag=%lld pre_ms: %s); top of %s stack: %s"),
		StallId, Seconds, AcGameThreadStallWatchdog::CauseName(Record.Cause),
		AcGameThreadStallWatchdog::BlockedThreadName(Record.BlockedThread), *ModalLoop,
		static_cast<long long>(Record.RenderThreadLagFrames), *PreTimings.FormatCompact(),
		AcGameThreadStallWatchdog::BlockedThreadName(Record.BlockedThread),
		*FormatTopFrames(PrimaryStack, HistoryFrames)));
	return StallId;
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
			const double Now = FPlatformTime::Seconds();
			double Seconds = 0.0;
			const FAcGameThreadStallWatch::EEvent Event = Watch.Check(Now,
				GAcLastFrameEndSeconds.load(std::memory_order_acquire),
				CVarAcStallWatchdogSeconds.GetValueOnAnyThread(), bExempt, Seconds);
			if (Event == FAcGameThreadStallWatch::EEvent::Began)
			{
				CurrentStallId = ReportStallBegan(Now, Seconds);
			}
			else if (Event == FAcGameThreadStallWatch::EEvent::Ended)
			{
				const FAcStallFrameTimings EndTimings = LoadAtomicFrameTimings();
				{
					FScopeLock Lock(&GAcDiagnosticsMutex);
					GAcDiagnosticsStore.RecordStallEnded(CurrentStallId, Seconds, EndTimings);
				}
				UE_LOG(LogAcBridge, Display,
					TEXT("Game thread finished its stalled frame (#%d) after %.1f s (end_ms: %s)"),
					CurrentStallId, Seconds, *EndTimings.FormatCompact());
				FAcOperationHistory::Add(FString::Printf(
					TEXT("Frame stall #%d ended after %.1f s (end_ms: %s)"),
					CurrentStallId, Seconds, *EndTimings.FormatCompact()));
				CurrentStallId = 0;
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
	int32 CurrentStallId = 0;
};

static FAcGameThreadStallWatchdogRunnable* GAcStallWatchdog = nullptr;
static FRunnableThread* GAcStallWatchdogThread = nullptr;
static FDelegateHandle GAcStallEndFrameHandle;
static FDelegateHandle GAcStallBeginFrameRtHandle;
static FDelegateHandle GAcStallEndFrameRtHandle;
static FDelegateHandle GAcStallPreLoadMapHandle;
static FDelegateHandle GAcStallPostLoadMapHandle;
static FDelegateHandle GAcStallTestStartHandle;
static FDelegateHandle GAcStallPreExitHandle;

void AcGameThreadStallWatchdog::Startup()
{
	if (GAcStallWatchdogThread || IsRunningCommandlet() || !FPlatformProcess::SupportsMultithreading())
	{
		return;
	}
	GAcStallEndFrameHandle = FCoreDelegates::OnEndFrame.AddLambda([]()
	{
		GAcAutomationTesting.store(GIsAutomationTesting, std::memory_order_relaxed);
		const FAcStallFrameTimings Timings = ReadLiveFrameTimingsOnGameThread();
		GAcLastGameMs.store(Timings.GameMs, std::memory_order_relaxed);
		GAcLastRenderMs.store(Timings.RenderMs, std::memory_order_relaxed);
		GAcLastRhiMs.store(Timings.RhiMs, std::memory_order_relaxed);
		GAcLastGpuMs.store(Timings.GpuMs, std::memory_order_relaxed);
		GAcLastSwapMs.store(Timings.SwapMs, std::memory_order_relaxed);
		GAcLastTimingsValid.store(true, std::memory_order_release);
		GAcLastGtEndFrame.store(GFrameCounter + 1, std::memory_order_release);
		GAcLastFrameEndSeconds.store(FPlatformTime::Seconds(), std::memory_order_release);

		// Capture peak RT/RHI/GPU/swap timings across the frame ending a stall and the next 3 frames, because GPU
		// timing readback lands 1-2 frames asynchronously.
		const int32 NewlyEndedStallId = GAcActiveStallId.exchange(0, std::memory_order_acq_rel);
		if (NewlyEndedStallId > 0)
		{
			if (GAcPostStallFramesLeft > 0)
			{
				FlushPendingPostStallPeakOnGameThread();
			}
			GAcPostStallId = NewlyEndedStallId;
			GAcPostStallFramesLeft = 4;
			GAcPostStallPeak = FAcStallFrameTimings{};
		}
		if (GAcPostStallFramesLeft > 0)
		{
			GAcPostStallPeak = FAcStallFrameTimings::MaxOf(GAcPostStallPeak, Timings);
			--GAcPostStallFramesLeft;
			if (GAcPostStallFramesLeft == 0)
			{
				const int32 FinishedStallId = GAcPostStallId;
				const FAcStallFrameTimings Peak = GAcPostStallPeak;
				{
					FScopeLock Lock(&GAcDiagnosticsMutex);
					GAcDiagnosticsStore.RecordPostStallPeak(FinishedStallId, Peak);
				}
				UE_LOG(LogAcBridge, Display,
					TEXT("Game thread post-stall peak timings (#%d, next 4 frames, ms): %s"),
					FinishedStallId, *Peak.FormatCompact());
				GAcPostStallId = 0;
				GAcPostStallPeak = FAcStallFrameTimings{};
			}
		}
	});
	GAcStallBeginFrameRtHandle = FCoreDelegates::OnBeginFrameRT.AddLambda([]()
	{
		GAcRenderThreadId.store(FPlatformTLS::GetCurrentThreadId(), std::memory_order_release);
	});
	GAcStallEndFrameRtHandle = FCoreDelegates::OnEndFrameRT.AddLambda([]()
	{
		GAcRenderThreadId.store(FPlatformTLS::GetCurrentThreadId(), std::memory_order_release);
		GAcLastRtEndSeconds.store(FPlatformTime::Seconds(), std::memory_order_release);
		GAcLastRtEndFrame.store(GFrameCounterRenderThread, std::memory_order_release);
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
	// Stop the watchdog before engine exit tears down the render thread or Slate.
	GAcStallPreExitHandle = FCoreDelegates::OnEnginePreExit.AddStatic(&AcGameThreadStallWatchdog::Shutdown);
#if PLATFORM_WINDOWS
	AttachWindowsMessageHandlerNow();
	if (!GAcStallWindowsHandler.IsValid())
	{
		GAcStallPostEngineInitHandle = FCoreDelegates::GetOnPostEngineInit().AddStatic(&AttachWindowsMessageHandlerNow);
	}
#endif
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
#if PLATFORM_WINDOWS
	DetachWindowsMessageHandler();
#endif
	if (GAcStallPreExitHandle.IsValid())
	{
		FCoreDelegates::OnEnginePreExit.Remove(GAcStallPreExitHandle);
		GAcStallPreExitHandle.Reset();
	}
	if (GAcStallEndFrameHandle.IsValid())
	{
		FCoreDelegates::OnEndFrame.Remove(GAcStallEndFrameHandle);
		GAcStallEndFrameHandle.Reset();
	}
	if (GAcStallBeginFrameRtHandle.IsValid())
	{
		FCoreDelegates::OnBeginFrameRT.Remove(GAcStallBeginFrameRtHandle);
		GAcStallBeginFrameRtHandle.Reset();
	}
	if (GAcStallEndFrameRtHandle.IsValid())
	{
		FCoreDelegates::OnEndFrameRT.Remove(GAcStallEndFrameRtHandle);
		GAcStallEndFrameRtHandle.Reset();
	}
	if (GAcStallPreLoadMapHandle.IsValid())
	{
		FCoreUObjectDelegates::PreLoadMap.Remove(GAcStallPreLoadMapHandle);
		GAcStallPreLoadMapHandle.Reset();
	}
	if (GAcStallPostLoadMapHandle.IsValid())
	{
		FCoreUObjectDelegates::PostLoadMapWithWorld.Remove(GAcStallPostLoadMapHandle);
		GAcStallPostLoadMapHandle.Reset();
	}
	if (GAcStallTestStartHandle.IsValid())
	{
		FAutomationTestFramework::Get().OnTestStartEvent.Remove(GAcStallTestStartHandle);
		GAcStallTestStartHandle.Reset();
	}
	if (GAcStallWatchdogThread)
	{
		GAcStallWatchdogThread->Kill(true);
		delete GAcStallWatchdogThread;
		GAcStallWatchdogThread = nullptr;
	}
	delete GAcStallWatchdog;
	GAcStallWatchdog = nullptr;
	GAcRenderThreadId.store(0, std::memory_order_release);
}

FAcStallReportSummary AcGameThreadStallWatchdog::BuildReportSummary()
{
	FlushPendingPostStallPeakOnGameThread();
	FScopeLock Lock(&GAcDiagnosticsMutex);
	return GAcDiagnosticsStore.BuildSummary();
}

TArray<FString> AcGameThreadStallWatchdog::BuildReportLines()
{
	FlushPendingPostStallPeakOnGameThread();
	const FAcStallFrameTimings CurrentTimings = LoadAtomicFrameTimings();
	FScopeLock Lock(&GAcDiagnosticsMutex);
	return GAcDiagnosticsStore.BuildReportLines(CurrentTimings);
}
