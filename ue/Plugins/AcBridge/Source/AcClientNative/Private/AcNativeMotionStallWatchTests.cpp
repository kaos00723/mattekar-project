#include "AcNativeMotionStallWatch.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcNativeMotionStallWatchTest,
	"Mattekar.NativeCore.Gameplay.MotionStallWarning",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

static AcCore::FMotionCursor MakeStallCursor(uint32 AnimationId, double Frame, float FrameRate)
{
	AcCore::FMotionCursor Cursor;
	Cursor.Clip.AnimationId = AnimationId;
	Cursor.Clip.LowFrame = 0;
	Cursor.Clip.HighFrame = 43;
	Cursor.Clip.FrameRate = FrameRate;
	Cursor.Frame = Frame;
	return Cursor;
}

bool FAcNativeMotionStallWatchTest::RunTest(const FString& Parameters)
{
	using AcCore::EMotionStepGate;
	constexpr uint32 Link = 0x030004A0u;
	constexpr EMotionStepGate Skip = EMotionStepGate::Hidden;
	constexpr EMotionStepGate Step = EMotionStepGate::Stepped;
	FAcNativeMotionStallWatch Watch;

	// A playing clip moves its frame every step: never a stall.
	for (int32 Sample = 0; Sample < 400; ++Sample)
	{
		TestFalse(TEXT("An advancing cursor is quiet"),
			Watch.Observe(MakeStallCursor(Link, Sample * 0.5, 63.0f), 47, Step, false, Sample * 0.05));
	}

	// #8100: the link held at frame 0 with the same generation warns once, after the threshold.
	const AcCore::FMotionCursor Held = MakeStallCursor(Link, 0.0, 63.0f);
	TestFalse(TEXT("The first still sample starts the clock"), Watch.Observe(Held, 47, Skip, false, 100.0));
	TestFalse(TEXT("Under the threshold it stays quiet"), Watch.Observe(Held, 47, Skip, false, 109.0));
	TestTrue(TEXT("A cursor held still past the threshold warns"), Watch.Observe(Held, 47, Skip, false, 110.5));
	TestEqual(TEXT("It reports how long the cursor has been still"), Watch.GetStalledSeconds(110.5), 10.5);
	TestFalse(TEXT("It warns only once per stall"), Watch.Observe(Held, 47, Skip, false, 200.0));

	// Moving again re-arms it; a later stall warns again.
	TestFalse(TEXT("A moved frame ends the stall"), Watch.Observe(MakeStallCursor(Link, 1.2, 63.0f), 47, Skip, false, 201.0));
	TestFalse(TEXT("A new stall starts its own clock"), Watch.Observe(MakeStallCursor(Link, 1.2, 63.0f), 47, Skip, false, 205.0));
	TestTrue(TEXT("A second stall warns again"), Watch.Observe(MakeStallCursor(Link, 1.2, 63.0f), 47, Skip, false, 211.5));

	// A stepped cycle is never a stall: a short loop that wraps to its initial frame in step with the pump samples
	// the same frame every time while it plays.
	AcCore::FMotionCursor Cycle = Held;
	Cycle.bCyclic = true;
	FAcNativeMotionStallWatch Looping;
	for (int32 Sample = 0; Sample < 400; ++Sample)
	{
		TestFalse(TEXT("A stepped loop that aliases to one frame is quiet"),
			Looping.Observe(Cycle, 47, Step, false, Sample * 0.05));
	}

	// A link plays once: stepped updates that keep it on one frame are putting it back there, which is a stall.
	FAcNativeMotionStallWatch Replayed;
	TestFalse(TEXT("A stepped link held still starts the clock"), Replayed.Observe(Held, 47, Step, false, 0.0));
	TestTrue(TEXT("A stepped link held still past the threshold warns"), Replayed.Observe(Held, 47, Step, false, 10.5));

	// What is not a stall: portal space, a clip with no frame rate, and no cursor.
	FAcNativeMotionStallWatch Portal;
	TestFalse(TEXT("Portal space starts nothing"), Portal.Observe(Held, 1, Skip, true, 0.0));
	TestFalse(TEXT("Portal space never warns"), Portal.Observe(Held, 1, Skip, true, 30.0));
	FAcNativeMotionStallWatch Posed;
	const AcCore::FMotionCursor Still = MakeStallCursor(Link, 5.0, 0.0f);
	TestFalse(TEXT("A held pose starts nothing"), Posed.Observe(Still, 1, Skip, false, 0.0));
	TestFalse(TEXT("A held pose never warns"), Posed.Observe(Still, 1, Skip, false, 30.0));
	FAcNativeMotionStallWatch Empty;
	TestFalse(TEXT("No cursor never warns"), Empty.Observe(std::nullopt, 0, Skip, false, 30.0));

	TestEqual(TEXT("The gate names the Hidden state"),
		FString(FAcNativeMotionStallWatch::GetGateName(AcCore::EMotionStepGate::Hidden)), FString(TEXT("hidden")));
	return true;
}
#endif
