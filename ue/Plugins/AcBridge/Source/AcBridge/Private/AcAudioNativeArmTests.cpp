#include "AcAudioDomain.h"
#include "AcAudioDropWarning.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcAudioNativeArmTest,
	"Mattekar.Audio.NativeArmsOnIncompleteRegistry", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcAudioNativeArmTest::RunTest(const FString& Parameters)
{
	// #8949: a player's archive lacking registry waves left the native owner unarmed: no game sound, only music.
	// A settled prewarm arms whatever it left resident: complete, failed on missing waves, a missing archive, a
	// cooked pass whose Classic misses never latch a failure, or no registry at all.
	TestTrue(TEXT("a settled prewarm arms"), UAcAudioDomain::IsNativeArmable(true, 0, false));
	TestFalse(TEXT("a running cookless sweep waits"), UAcAudioDomain::IsNativeArmable(true, 0, true));
	TestFalse(TEXT("in-flight loads wait"), UAcAudioDomain::IsNativeArmable(true, 3, false));
	TestFalse(TEXT("no bus graph has nowhere to play"), UAcAudioDomain::IsNativeArmable(false, 0, false));

	// Which prewarm states are still to settle. Only the cookless sweep settles later; it always ends.
	TestTrue(TEXT("a cookless sweep part way is running"),
		UAcAudioDomain::IsCooklessPrewarmRunning(true, true, true, false, 400, 786));
	TestFalse(TEXT("a complete cookless sweep has settled"),
		UAcAudioDomain::IsCooklessPrewarmRunning(true, true, true, false, 786, 786));
	TestFalse(TEXT("a cookless sweep that failed on missing waves has settled"),
		UAcAudioDomain::IsCooklessPrewarmRunning(true, true, true, true, 780, 786));
	TestFalse(TEXT("a cooked prewarm with unresolved Classic waves has settled"),
		UAcAudioDomain::IsCooklessPrewarmRunning(false, true, true, false, 0, 786));
	TestFalse(TEXT("a missing registry has nothing to wait for"),
		UAcAudioDomain::IsCooklessPrewarmRunning(true, false, false, true, 0, 0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcAudioDropWarningTest,
	"Mattekar.Audio.DropWarningRateLimit", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcAudioDropWarningTest::RunTest(const FString& Parameters)
{
	FAcAudioDropWarning Warning;
	uint64 Count = 0;
	TestTrue(TEXT("the first drop warns"), Warning.Admit(100.0, Count));
	TestEqual(TEXT("it covers one drop"), Count, uint64{1});
	TestFalse(TEXT("a drop inside the interval is held"), Warning.Admit(101.0, Count));
	TestFalse(TEXT("another is held"), Warning.Admit(150.0, Count));
	TestTrue(TEXT("the interval elapsed warns again"), Warning.Admit(100.0 + FAcAudioDropWarning::IntervalSeconds, Count));
	TestEqual(TEXT("it counts the held drops"), Count, uint64{3});
	return true;
}

#endif
