#include "AcGameThreadStallWatch.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcFeedback.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcGameThreadStallWatchTest,
	"Mattekar.Feedback.GameThreadStallWatch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcGameThreadStallWatchTest::RunTest(const FString&)
{
	using EEvent = FAcGameThreadStallWatch::EEvent;
	constexpr double Threshold = 5.0;
	double Seconds = 0.0;

	// #8694's freeze: the last frame ended at 100 s and the next one 13.3 s later.
	FAcGameThreadStallWatch Watch;
	EEvent Event = EEvent::None;
	int32 Began = 0;
	for (double Now = 100.5; Now < 113.3; Now += 0.5)
	{
		Event = Watch.Check(Now, 100.0, Threshold, false, Seconds);
		if (Event == EEvent::Began)
		{
			++Began;
			TestTrue(TEXT("the stall is caught once it passes the threshold"), Seconds >= Threshold && Seconds < Threshold + 0.6);
		}
	}
	TestEqual(TEXT("one stack per stall, not one per check"), Began, 1);
	TestEqual(TEXT("the frame that ends the stall is reported"), Watch.Check(113.5, 113.3, Threshold, false, Seconds), EEvent::Ended);
	TestEqual(TEXT("with how long the frame took"), Seconds, 13.3, 0.001);
	TestEqual(TEXT("normal frames afterwards say nothing"), Watch.Check(114.0, 113.9, Threshold, false, Seconds), EEvent::None);

	// A map load is a long frame by design; time it covers does not count toward a later stall.
	FAcGameThreadStallWatch Loading;
	for (double Now = 200.5; Now <= 210.0; Now += 0.5)
	{
		TestEqual(TEXT("an exempt frame never begins a stall"), Loading.Check(Now, 200.0, Threshold, true, Seconds), EEvent::None);
	}
	double BeganAt = 0.0;
	for (double Now = 210.5; Now <= 216.0 && !BeganAt; Now += 0.5)
	{
		BeganAt = Loading.Check(Now, 200.0, Threshold, false, Seconds) == EEvent::Began ? Now : 0.0;
	}
	TestEqual(TEXT("it becomes a stall a full threshold after the exemption ended"), BeganAt, 215.0, 0.001);

	// The whole process suspended (the watchdog did not run either): not a game-thread stall.
	FAcGameThreadStallWatch Suspended;
	TestEqual(TEXT("a normal check"), Suspended.Check(300.5, 300.4, Threshold, false, Seconds), EEvent::None);
	TestEqual(TEXT("waking from a 60 s suspend is not a stall"), Suspended.Check(360.5, 300.4, Threshold, false, Seconds), EEvent::None);

	// No frame has ended yet (a commandlet, or before the first frame): nothing to measure.
	FAcGameThreadStallWatch Unstarted;
	TestEqual(TEXT("no beat, no stall"), Unstarted.Check(50.0, 0.0, Threshold, false, Seconds), EEvent::None);
	TestEqual(TEXT("a zero threshold turns the watch off"), Watch.Check(500.0, 114.0, 0.0, false, Seconds), EEvent::None);
	return true;
}

static FString FindTagValue(const TArray<TPair<FString, FString>>& Tags, const TCHAR* Key)
{
	for (const TPair<FString, FString>& Tag : Tags)
	{
		if (Tag.Key == Key)
		{
			return Tag.Value;
		}
	}
	return FString();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcGameThreadStallDiagnosticsTest,
	"Mattekar.Feedback.GameThreadStallDiagnostics",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcGameThreadStallDiagnosticsTest::RunTest(const FString&)
{
	// Classification separates Win32 modal loops, lagging render thread, post-stall GPU/driver spikes, and GT blocks.
	{
		FAcStallClassificationInput MoveSize;
		MoveSize.bInMoveSizeLoop = true;
		MoveSize.bHasRenderThreadFrames = true;
		MoveSize.RenderThreadLagFrames = 1;
		MoveSize.StallSeconds = 13.3;
		const FAcStallClassification Result = AcGameThreadStallWatchdog::ClassifyStall(MoveSize);
		TestEqual(TEXT("move/size modal loop takes precedence"), Result.Cause, EAcStallCause::ModalMoveSize);
		TestEqual(TEXT("modal loop blocks the game thread"), Result.BlockedThread, EAcStallBlockedThread::Game);
	}
	{
		FAcStallClassificationInput Menu;
		Menu.bInMenuLoop = true;
		Menu.StallSeconds = 6.0;
		const FAcStallClassification Result = AcGameThreadStallWatchdog::ClassifyStall(Menu);
		TestEqual(TEXT("menu modal loop"), Result.Cause, EAcStallCause::ModalMenu);
		TestEqual(TEXT("menu loop blocks the game thread"), Result.BlockedThread, EAcStallBlockedThread::Game);
	}
	{
		FAcStallClassificationInput RtLag;
		RtLag.bHasRenderThreadFrames = true;
		RtLag.RenderThreadLagFrames = 1;
		RtLag.StallSeconds = 5.3;
		const FAcStallClassification Result = AcGameThreadStallWatchdog::ClassifyStall(RtLag);
		TestEqual(TEXT("lagging render thread classifies as render_thread"), Result.Cause, EAcStallCause::RenderThread);
		TestEqual(TEXT("render thread is the blocked thread"), Result.BlockedThread, EAcStallBlockedThread::Render);
	}
	{
		FAcStallClassificationInput NullRhi;
		NullRhi.bHasRenderThreadFrames = false;
		NullRhi.RenderThreadLagFrames = 5;
		NullRhi.StallSeconds = 5.3;
		const FAcStallClassification Result = AcGameThreadStallWatchdog::ClassifyStall(NullRhi);
		TestEqual(TEXT("no RT frames observed does not blame the render thread"), Result.Cause, EAcStallCause::GameThread);
		TestEqual(TEXT("falls back to game thread"), Result.BlockedThread, EAcStallBlockedThread::Game);
	}
	{
		FAcStallClassificationInput GpuSpikeWithLag;
		GpuSpikeWithLag.bHasRenderThreadFrames = true;
		GpuSpikeWithLag.RenderThreadLagFrames = 1;
		GpuSpikeWithLag.StallSeconds = 13.3;
		GpuSpikeWithLag.PostStallPeak = {12.0f, 8.0f, 3.0f, 12900.0f, 1.0f, true};
		const FAcStallClassification Result = AcGameThreadStallWatchdog::ClassifyStall(GpuSpikeWithLag);
		TestEqual(TEXT("post-stall GPU spike beats render-thread lag"), Result.Cause, EAcStallCause::RenderOrGpu);
		TestEqual(TEXT("render pipeline is the blocked side"), Result.BlockedThread, EAcStallBlockedThread::Render);
	}
	{
		FAcStallClassificationInput RtCpuSpike;
		RtCpuSpike.bHasRenderThreadFrames = true;
		RtCpuSpike.RenderThreadLagFrames = 0;
		RtCpuSpike.StallSeconds = 8.0;
		RtCpuSpike.PostStallPeak = {10.0f, 7500.0f, 2.0f, 10.0f, 0.5f, true};
		const FAcStallClassification Result = AcGameThreadStallWatchdog::ClassifyStall(RtCpuSpike);
		TestEqual(TEXT("post-stall RT CPU spike without GPU spike classifies as render_thread"),
			Result.Cause, EAcStallCause::RenderThread);
		TestEqual(TEXT("render thread is blocked"), Result.BlockedThread, EAcStallBlockedThread::Render);
	}
	{
		FAcStallClassificationInput PlainGt;
		PlainGt.bHasRenderThreadFrames = true;
		PlainGt.RenderThreadLagFrames = 0;
		PlainGt.StallSeconds = 13.3;
		PlainGt.PostStallPeak = {13300.0f, 4.0f, 1.0f, 10.0f, 0.5f, true};
		const FAcStallClassification Result = AcGameThreadStallWatchdog::ClassifyStall(PlainGt);
		TestEqual(TEXT("normal GPU/RT timings leave it as game_thread"), Result.Cause, EAcStallCause::GameThread);
		TestEqual(TEXT("game thread is blocked"), Result.BlockedThread, EAcStallBlockedThread::Game);
	}

	// Window tracker: modal loop durations, window destroy mid-loop, focus/activation dedup, and ring cap.
	FAcStallDiagnosticsStore Store;
	const FDateTime T0(2026, 12, 21, 10, 0, 0, 0);
	TestTrue(TEXT("empty store produces no report lines"), Store.BuildReportLines(FAcStallFrameTimings{}).IsEmpty());
	{
		TArray<TPair<FString, FString>> EmptyTags;
		AcGameThreadStallWatchdog::AddReportTags(Store.BuildSummary(), EmptyTags);
		TestEqual(TEXT("empty store tags stall.detected=no"), FindTagValue(EmptyTags, TEXT("stall.detected")), FString(TEXT("no")));
		TestTrue(TEXT("no stall.cause without stalls"), FindTagValue(EmptyTags, TEXT("stall.cause")).IsEmpty());
	}

	FAcStallWindowTracker& Window = Store.GetWindowTracker();
	TestTrue(TEXT("first deactivate recorded"), Window.OnActivateApp(false, T0));
	TestFalse(TEXT("duplicate deactivate deduped"), Window.OnActivateApp(false, T0 + FTimespan::FromSeconds(1)));
	TestTrue(TEXT("click activate recorded"), Window.OnActivate(0x100, 2, false, T0 + FTimespan::FromSeconds(2)));
	TestFalse(TEXT("duplicate activate deduped"), Window.OnActivate(0x100, 2, false, T0 + FTimespan::FromSeconds(2)));
	TestTrue(TEXT("focus lost recorded"), Window.OnFocusChanged(0x100, false, T0 + FTimespan::FromSeconds(3)));
	TestFalse(TEXT("duplicate focus lost deduped"), Window.OnFocusChanged(0x100, false, T0 + FTimespan::FromSeconds(3)));

	const FString EnterLine = Window.OnEnterSizeMove(0x100, 100.0, T0 + FTimespan::FromSeconds(4));
	TestTrue(TEXT("move/size active after enter"), Window.IsInMoveSizeLoop());
	TestTrue(TEXT("enter log line names move/size"), EnterLine.Contains(TEXT("move/size")));
	double ModalDuration = 0.0;
	const FString ExitLine = Window.OnExitSizeMove(0x100, 113.26, T0 + FTimespan::FromSeconds(17), ModalDuration);
	TestFalse(TEXT("move/size inactive after exit"), Window.IsInMoveSizeLoop());
	TestEqual(TEXT("exit duration measured"), ModalDuration, 13.26, 0.001);
	TestTrue(TEXT("exit log line includes duration"), ExitLine.Contains(TEXT("13.26 s")));

	// Window destroyed mid-menu-loop clears the active flag cleanly.
	Window.OnEnterMenuLoop(0x200, true, 120.0, T0 + FTimespan::FromSeconds(20));
	TestTrue(TEXT("menu loop active"), Window.IsInMenuLoop());
	const FString DestroyLine = Window.OnWindowDestroyed(0x200, 122.5, T0 + FTimespan::FromSeconds(22));
	TestFalse(TEXT("menu loop cleared on destroy"), Window.IsInMenuLoop());
	TestTrue(TEXT("destroy note names duration"), DestroyLine.Contains(TEXT("2.50 s")));
	TestEqual(TEXT("two modal loops counted"), Window.GetModalLoopCount(), 2);
	TestEqual(TEXT("longest modal loop was move/size"), Window.GetMaxModalLoopKind(), EAcStallCause::ModalMoveSize);

	// Stall record starts with render-thread lag (classified as render_thread), then re-classifies to
	// render_or_gpu once the post-stall GPU/swap peak lands.
	FAcStallRecord Stall;
	Stall.BeganUtc = T0 + FTimespan::FromSeconds(30);
	Stall.BeganAfterSeconds = 5.2;
	Stall.bHasRenderThreadFrames = true;
	Stall.RenderThreadLagFrames = 1;
	Stall.SecondsSinceRenderThreadEnd = 5.21;
	Stall.Cause = EAcStallCause::RenderThread;
	Stall.BlockedThread = EAcStallBlockedThread::Render;
	Stall.ModalLoopDescription = TEXT("not in a window move/resize or menu loop");
	Stall.PreStallTimings = {5.0f, 3.2f, 1.1f, 9.4f, 0.4f, true};
	Stall.GameThreadStack = {TEXT("ntdll.dll+0x1000 NtWaitForSingleObject"), TEXT("Mattekar.exe+0x2000 FlushRenderingCommands")};
	Stall.RenderThreadStack = {TEXT("d3d12core.dll+0x3456"), TEXT("dxgi.dll+0x7890")};
	Stall.RecentWindowEvents = Window.ReadRecentLines(8);

	const int32 StallId = Store.RecordStallBegan(Stall);
	Store.RecordStallEnded(StallId, 13.3, {13300.0f, 6.0f, 2.0f, 11.0f, 0.5f, true});
	Store.RecordPostStallPeak(StallId, {12.0f, 15.0f, 4.0f, 13120.0f, 12950.0f, true});

	const FAcStallReportSummary Summary = Store.BuildSummary();
	TestEqual(TEXT("one stall recorded"), Summary.StallCount, 1);
	TestEqual(TEXT("max stall length updated on end"), Summary.MaxStallSeconds, 13.3, 0.001);
	TestEqual(TEXT("post-stall GPU spike reclassified lagging RT stall to render_or_gpu"),
		Summary.WorstCause, EAcStallCause::RenderOrGpu);
	TestEqual(TEXT("blocked thread stays render"), Summary.WorstBlockedThread, EAcStallBlockedThread::Render);
	TestTrue(TEXT("gpu spike recorded in summary"), Summary.bWorstHadGpuSpike);
	TestEqual(TEXT("top module strips offset"), Summary.WorstTopModule, FString(TEXT("d3d12core.dll")));

	// Low-cardinality tags and stall-diagnostics.txt attachment serialize cleanly into a Sentry envelope.
	AcFeedback::FReport Report;
	Report.Kind = EAcFeedbackKind::Bug;
	Report.Message = TEXT("Client froze for 13 seconds.");
	AcGameThreadStallWatchdog::AddReportTags(Summary, Report.Tags);
	TestEqual(TEXT("stall.detected=yes"), FindTagValue(Report.Tags, TEXT("stall.detected")), FString(TEXT("yes")));
	TestEqual(TEXT("stall.count=1"), FindTagValue(Report.Tags, TEXT("stall.count")), FString(TEXT("1")));
	TestEqual(TEXT("stall.duration=5-15s"), FindTagValue(Report.Tags, TEXT("stall.duration")), FString(TEXT("5-15s")));
	TestEqual(TEXT("stall.cause=render_or_gpu"), FindTagValue(Report.Tags, TEXT("stall.cause")), FString(TEXT("render_or_gpu")));
	TestEqual(TEXT("stall.blocked_thread=render"), FindTagValue(Report.Tags, TEXT("stall.blocked_thread")), FString(TEXT("render")));
	TestEqual(TEXT("stall.gpu_spike=yes"), FindTagValue(Report.Tags, TEXT("stall.gpu_spike")), FString(TEXT("yes")));
	TestEqual(TEXT("stall.modal_loop=modal_move_size"), FindTagValue(Report.Tags, TEXT("stall.modal_loop")), FString(TEXT("modal_move_size")));
	TestEqual(TEXT("stall.modal_duration=5-15s"), FindTagValue(Report.Tags, TEXT("stall.modal_duration")), FString(TEXT("5-15s")));
	TestEqual(TEXT("stall.top_module=d3d12core.dll"), FindTagValue(Report.Tags, TEXT("stall.top_module")), FString(TEXT("d3d12core.dll")));

	const TArray<FString> ReportLines = Store.BuildReportLines({4.0f, 3.0f, 1.0f, 8.0f, 0.3f, true});
	const FString Joined = FString::Join(ReportLines, TEXT("\n"));
	TestTrue(TEXT("report carries full game thread stack"), Joined.Contains(TEXT("Mattekar.exe+0x2000 FlushRenderingCommands")));
	TestTrue(TEXT("report carries full render thread stack"), Joined.Contains(TEXT("dxgi.dll+0x7890")));
	TestTrue(TEXT("report carries post-stall peak timings"), Joined.Contains(TEXT("post_stall_peak_ms:")));
	TestTrue(TEXT("report carries focus/activation events with UTC timestamps"), Joined.Contains(TEXT("UTC Window activated (click)")));
	TestTrue(TEXT("report carries modal loop duration"), Joined.Contains(TEXT("Window left move/size modal loop after 13.26 s")));

	const AcFeedback::FRedactor Redactor;
	Report.Attachments.Add({TEXT("stall-diagnostics.txt"), TEXT("text/plain"),
		AcFeedback::BuildLineExcerpt(Redactor, ReportLines)});
	const TArray<uint8> Envelope = AcFeedback::BuildEnvelope(Report, AcFeedback::NewEventId(), 1796558400);
	const FUTF8ToTCHAR EnvelopeText(reinterpret_cast<const ANSICHAR*>(Envelope.GetData()), Envelope.Num());
	const FString EnvelopeString(EnvelopeText.Length(), EnvelopeText.Get());
	TestTrue(TEXT("envelope carries stall-diagnostics.txt"), EnvelopeString.Contains(TEXT("stall-diagnostics.txt")));
	TestTrue(TEXT("envelope carries stall.cause tag"), EnvelopeString.Contains(TEXT("\"stall.cause\":\"render_or_gpu\"")));

	// Ring caps bound memory for both window events (64) and stall records (8).
	for (int32 Index = 0; Index < FAcStallWindowTracker::MaxEvents + 10; ++Index)
	{
		Window.OnActivateApp((Index % 2) == 0, T0 + FTimespan::FromSeconds(100 + Index));
	}
	TestEqual(TEXT("window event ring stays capped at MaxEvents"), Window.ReadRecentLines().Num(),
		FAcStallWindowTracker::MaxEvents);
	for (int32 Index = 0; Index < FAcStallDiagnosticsStore::MaxStalls + 3; ++Index)
	{
		FAcStallRecord Extra;
		Extra.BeganUtc = T0 + FTimespan::FromSeconds(200 + Index * 10);
		Extra.BeganAfterSeconds = 5.1;
		Extra.Cause = EAcStallCause::GameThread;
		Extra.BlockedThread = EAcStallBlockedThread::Game;
		Extra.ModalLoopDescription = TEXT("not in a window move/resize or menu loop");
		Store.RecordStallBegan(Extra);
	}
	const FAcStallReportSummary CappedSummary = Store.BuildSummary();
	TestEqual(TEXT("total stall count tracks all stalls even past ring cap"), CappedSummary.StallCount,
		1 + FAcStallDiagnosticsStore::MaxStalls + 3);
	TestEqual(TEXT("max stall length survives ring eviction"), CappedSummary.MaxStallSeconds, 13.3, 0.001);
	TestEqual(TEXT("all-time worst cause stays paired with max stall length after eviction"),
		CappedSummary.WorstCause, EAcStallCause::RenderOrGpu);
	TestEqual(TEXT("all-time worst blocked thread stays paired after eviction"),
		CappedSummary.WorstBlockedThread, EAcStallBlockedThread::Render);
	TestTrue(TEXT("all-time worst gpu spike flag stays paired after eviction"), CappedSummary.bWorstHadGpuSpike);
	TestEqual(TEXT("all-time worst top module stays paired after eviction"),
		CappedSummary.WorstTopModule, FString(TEXT("d3d12core.dll")));
	TArray<TPair<FString, FString>> CappedTags;
	AcGameThreadStallWatchdog::AddReportTags(CappedSummary, CappedTags);
	TestEqual(TEXT("many stalls bucket to 4+"), FindTagValue(CappedTags, TEXT("stall.count")), FString(TEXT("4+")));
	return true;
}

#endif
