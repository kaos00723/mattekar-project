#include "AcGameThreadStallWatch.h"

#if WITH_DEV_AUTOMATION_TESTS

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

#endif
