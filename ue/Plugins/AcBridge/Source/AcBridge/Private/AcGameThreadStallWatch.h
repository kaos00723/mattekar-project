#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "HAL/Platform.h"
#include "Misc/DateTime.h"
#include "Misc/Optional.h"
#include "Templates/Tuple.h"

/**
 * #8694: a player's game thread sat in one engine frame for 13 s and the log could not say where. The bridge's
 * tick-gap warning only fires after the frame ends, with no stack. A watchdog thread (AcGameThreadStallWatchdog)
 * notices the stall while it is happening, logs the game and render threads' callstacks once, tracks Win32 modal
 * move/size and menu loops plus focus/activation changes and RHI/GPU frame timings, and attaches the diagnostics
 * to /bug reports with searchable Sentry tags.
 *
 * The decision, classification, window-event tracking, and report-store types below are kept pure so they can be
 * tested without a thread, window, or clock.
 */
class FAcGameThreadStallWatch final
{
public:
	enum class EEvent : uint8
	{
		None,
		/** The game thread has not finished a frame for the threshold: capture its stack now, once. */
		Began,
		/** The stalled game thread finished a frame again; OutSeconds is how long that frame took. */
		Ended,
	};

	/** The watchdog itself went this long between checks: the whole process (or the machine) was suspended. */
	static constexpr double SuspendGapSeconds = 3.0;

	/**
	 * One check, at Now on the clock the game thread stamps LastBeatSeconds with at the end of each frame.
	 * bExempt is a legitimate long frame (a map load, a debugger attached): it never begins a stall, and the time
	 * it covers does not count toward one. A stall already reported still ends when the game thread beats again.
	 */
	EEvent Check(double Now, double LastBeatSeconds, double ThresholdSeconds, bool bExempt, double& OutSeconds);

private:
	double LastCheckSeconds = 0.0;
	/** Time before this does not count toward a stall: an exempt frame, or a whole-process suspend. */
	double IgnoreBeforeSeconds = 0.0;
	/** The beat the reported stall started from; negative while none is reported. */
	double StalledBeatSeconds = -1.0;
};

/** Low-cardinality classification of a detected frame stall, also used as the Sentry stall.cause tag. */
enum class EAcStallCause : uint8
{
	None,
	ModalMoveSize,
	ModalMenu,
	RenderThread,
	RenderOrGpu,
	GameThread,
};

/** Which main frame thread appeared blocked during a stall, also used as the Sentry stall.blocked_thread tag. */
enum class EAcStallBlockedThread : uint8
{
	None,
	Game,
	Render,
};

/** Snapshot of per-frame thread and GPU timings in milliseconds. */
struct FAcStallFrameTimings
{
	float GameMs = 0.0f;
	float RenderMs = 0.0f;
	float RhiMs = 0.0f;
	float GpuMs = 0.0f;
	float SwapMs = 0.0f;
	bool bValid = false;

	/** Component-wise maximum of two timing snapshots (preserving validity). */
	static FAcStallFrameTimings MaxOf(const FAcStallFrameTimings& First, const FAcStallFrameTimings& Second);
	/** Largest of GPU frame, swap-buffer, and RHI thread times in ms (excludes render-thread CPU work). */
	float MaxGpuOrRhiMs() const;
	/** Human-readable timing string for logs and stall-diagnostics.txt. */
	FString FormatCompact() const;
};

/** Pure inputs to ClassifyStall so modal loops, render-thread lag, and post-stall GPU spikes can be unit tested. */
struct FAcStallClassificationInput
{
	bool bInMoveSizeLoop = false;
	bool bInMenuLoop = false;
	/** True once OnEndFrameRT has run at least once (false under -nullrhi or non-rendering runs). */
	bool bHasRenderThreadFrames = false;
	/** Game-thread ended frames minus render-thread ended frames at stall detection. */
	int64 RenderThreadLagFrames = 0;
	/** Peak timings measured over the frame ending the stall and the next few frames. */
	FAcStallFrameTimings PostStallPeak;
	/** Stall length in seconds (at Began, or final Ended length once finished). */
	double StallSeconds = 0.0;
};

struct FAcStallClassification
{
	EAcStallCause Cause = EAcStallCause::None;
	EAcStallBlockedThread BlockedThread = EAcStallBlockedThread::None;
};

/** One captured stall with stacks, thread/GPU timings, and the window events immediately preceding it. */
struct FAcStallRecord
{
	int32 Id = 0;
	FDateTime BeganUtc{0};
	double BeganAfterSeconds = 0.0;
	double FinalSeconds = 0.0;
	bool bEnded = false;
	bool bInMoveSizeLoop = false;
	bool bInMenuLoop = false;
	bool bHasRenderThreadFrames = false;
	int64 RenderThreadLagFrames = 0;
	double SecondsSinceRenderThreadEnd = -1.0;
	EAcStallCause Cause = EAcStallCause::None;
	EAcStallBlockedThread BlockedThread = EAcStallBlockedThread::None;
	FString ModalLoopDescription;
	FAcStallFrameTimings PreStallTimings;
	FAcStallFrameTimings PostStallPeakTimings;
	TArray<FString> GameThreadStack;
	TArray<FString> RenderThreadStack;
	TArray<FString> RecentWindowEvents;

	/** Effective duration: final length once ended, otherwise duration when first caught. */
	double EffectiveSeconds() const { return bEnded ? FinalSeconds : BeganAfterSeconds; }
	/** Top stack frame of the blocked thread (falls back to game thread when render stack is empty). */
	FString TopBlockedFrame() const;
	/** Clean module filename of TopBlockedFrame() (empty when unknown), kept low-cardinality for Sentry tags. */
	FString TopBlockedModule() const;
};

/** Session-level stall summary turned into low-cardinality Sentry tags on /bug reports. */
struct FAcStallReportSummary
{
	int32 StallCount = 0;
	double MaxStallSeconds = 0.0;
	EAcStallCause WorstCause = EAcStallCause::None;
	EAcStallBlockedThread WorstBlockedThread = EAcStallBlockedThread::None;
	bool bWorstHadGpuSpike = false;
	FString WorstTopModule;
	int32 ModalLoopCount = 0;
	double MaxModalLoopSeconds = 0.0;
	EAcStallCause MaxModalLoopKind = EAcStallCause::None;
};

/**
 * Pure state machine tracking Win32 modal move/size loops, menu loops, and focus/activation changes in a bounded
 * UTC-timestamped ring buffer. Uses opaque window keys only for pairing and deduplication; never records titles or
 * raw pointers.
 */
class FAcStallWindowTracker final
{
public:
	static constexpr int32 MaxEvents = 64;

	/** Records WM_ENTERSIZEMOVE and returns the log line to write. */
	FString OnEnterSizeMove(uint64 WindowKey, double MonoSeconds, const FDateTime& UtcNow);
	/** Records WM_EXITSIZEMOVE, writes the elapsed duration to OutDurationSeconds, and returns the log line. */
	FString OnExitSizeMove(uint64 WindowKey, double MonoSeconds, const FDateTime& UtcNow, double& OutDurationSeconds);
	/** Records WM_ENTERMENULOOP and returns the log line to write. */
	FString OnEnterMenuLoop(uint64 WindowKey, bool bPopupMenu, double MonoSeconds, const FDateTime& UtcNow);
	/** Records WM_EXITMENULOOP, writes the elapsed duration to OutDurationSeconds, and returns the log line. */
	FString OnExitMenuLoop(uint64 WindowKey, double MonoSeconds, const FDateTime& UtcNow, double& OutDurationSeconds);
	/** Clears an active modal loop if its owning window is destroyed mid-loop; returns non-empty log line if cleared. */
	FString OnWindowDestroyed(uint64 WindowKey, double MonoSeconds, const FDateTime& UtcNow);

	/** Records deduplicated WM_ACTIVATEAPP transitions in the ring buffer (no log spam). */
	bool OnActivateApp(bool bActive, const FDateTime& UtcNow);
	/** Records deduplicated WM_ACTIVATE transitions (0=inactive, 1=active, 2=click_active). */
	bool OnActivate(uint64 WindowKey, int32 ActivateState, bool bMinimized, const FDateTime& UtcNow);
	/** Records deduplicated WM_SETFOCUS / WM_KILLFOCUS transitions. */
	bool OnFocusChanged(uint64 WindowKey, bool bFocused, const FDateTime& UtcNow);

	bool IsInMoveSizeLoop() const { return bInMoveSizeLoop; }
	bool IsInMenuLoop() const { return bInMenuLoop; }
	int32 GetModalLoopCount() const { return ModalLoopCount; }
	double GetMaxModalLoopSeconds() const { return MaxModalLoopSeconds; }
	EAcStallCause GetMaxModalLoopKind() const { return MaxModalLoopKind; }
	bool HasEvents() const { return !Events.IsEmpty(); }

	/** Recent window/focus/modal events, oldest first, each prefixed with its UTC timestamp. */
	TArray<FString> ReadRecentLines(int32 MaxLines = MaxEvents) const;

private:
	struct FEventEntry
	{
		FDateTime WhenUtc{0};
		FString Text;
	};

	void AppendEvent(const FDateTime& UtcNow, const FString& Text);
	void NoteModalLoopDuration(EAcStallCause Kind, double DurationSeconds);

	bool bInMoveSizeLoop = false;
	double MoveSizeEnterSeconds = 0.0;
	uint64 MoveSizeWindowKey = 0;

	bool bInMenuLoop = false;
	bool bMenuLoopPopup = false;
	double MenuLoopEnterSeconds = 0.0;
	uint64 MenuLoopWindowKey = 0;

	TOptional<bool> LastAppActive;
	bool bHasLastActivate = false;
	uint64 LastActivateWindowKey = 0;
	int32 LastActivateState = 0;
	bool bLastActivateMinimized = false;
	TOptional<bool> LastWindowFocused;
	uint64 LastFocusWindowKey = 0;

	int32 ModalLoopCount = 0;
	double MaxModalLoopSeconds = 0.0;
	EAcStallCause MaxModalLoopKind = EAcStallCause::None;

	TArray<FEventEntry> Events;
	int32 NextEvent = 0;
};

/** Bounded in-memory store of recent stalls and window events, powering both /bug attachments and Sentry tags. */
class FAcStallDiagnosticsStore final
{
public:
	static constexpr int32 MaxStalls = 8;

	FAcStallWindowTracker& GetWindowTracker() { return WindowTracker; }
	const FAcStallWindowTracker& GetWindowTracker() const { return WindowTracker; }

	/** Stores a newly detected stall, assigns its sequential Id, and returns that Id. */
	int32 RecordStallBegan(FAcStallRecord Record);
	/** Updates the matching stall with its final duration and end-frame timings, re-classifying if needed. */
	void RecordStallEnded(int32 StallId, double FinalSeconds, const FAcStallFrameTimings& EndTimings);
	/** Merges post-stall peak timings into the matching stall and re-classifies if a render/GPU spike appeared. */
	void RecordPostStallPeak(int32 StallId, const FAcStallFrameTimings& PeakTimings);

	/** Summary of the worst stall and modal loops this session for Sentry tags. */
	FAcStallReportSummary BuildSummary() const;
	/** Formatted lines for stall-diagnostics.txt; empty when neither stalls nor window events were recorded. */
	TArray<FString> BuildReportLines(const FAcStallFrameTimings& CurrentTimings) const;

private:
	FAcStallRecord* FindStallById(int32 StallId);
	void ReclassifyStall(FAcStallRecord& Record);
	void UpdateAllTimeWorst(const FAcStallRecord& Record);

	FAcStallWindowTracker WindowTracker;
	TArray<FAcStallRecord> Stalls;
	int32 NextStallSlot = 0;
	int32 NextStallId = 1;
	int32 TotalStalls = 0;
	int32 WorstStallId = 0;
	double MaxStallSeconds = 0.0;
	EAcStallCause WorstCause = EAcStallCause::None;
	EAcStallBlockedThread WorstBlockedThread = EAcStallBlockedThread::None;
	bool bWorstHadGpuSpike = false;
	FString WorstTopModule;
};

namespace AcGameThreadStallWatchdog
{
	/** Module startup: begins stamping frames, installs the Win32 observer, and starts the watchdog thread. */
	void Startup();
	void Shutdown();

	const TCHAR* CauseName(EAcStallCause Cause);
	const TCHAR* BlockedThreadName(EAcStallBlockedThread Thread);
	FAcStallClassification ClassifyStall(const FAcStallClassificationInput& Input);

	/** Session stall summary for Sentry tags (flushes any in-progress post-stall timing window on the game thread). */
	FAcStallReportSummary BuildReportSummary();
	/** Full stall and window/focus/modal diagnostics for /bug's stall-diagnostics.txt attachment. */
	TArray<FString> BuildReportLines();
	/** Appends searchable Sentry tags (stall.detected and, when applicable, stall.*) to OutTags. */
	void AddReportTags(const FAcStallReportSummary& Summary, TArray<TPair<FString, FString>>& OutTags);
}
