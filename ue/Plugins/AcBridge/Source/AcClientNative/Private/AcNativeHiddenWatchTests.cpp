#include "AcNativeHiddenWatch.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcNativeHiddenWatchTest,
	"Mattekar.NativeCore.Gameplay.StuckHiddenWarning",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcNativeHiddenWatchTest::RunTest(const FString& Parameters)
{
	constexpr uint32 Visible = 0x00400408u;
	constexpr uint32 Hidden = 0x00404410u;
	FAcNativeHiddenWatch Watch;

	// A normal teleport: Hidden while it is pending, then cleared after LoginComplete.
	TestFalse(TEXT("Hidden during a pending teleport is expected"), Watch.Observe(Hidden, true, 0.0));
	TestFalse(TEXT("A long portal-space wait is still expected"), Watch.Observe(Hidden, true, 30.0));
	TestFalse(TEXT("Hidden just after arrival waits for the server's un-hide"), Watch.Observe(Hidden, false, 31.0));
	TestFalse(TEXT("Under the threshold it stays quiet"), Watch.Observe(Hidden, false, 40.0));
	TestFalse(TEXT("The un-hide clears it"), Watch.Observe(Visible, false, 42.0));
	TestFalse(TEXT("A fresh Hidden starts its own clock"), Watch.Observe(Hidden, false, 50.0));
	TestFalse(TEXT("Its clock did not carry the earlier time"), Watch.Observe(Hidden, false, 55.0));

	// #8100: Hidden that outlives its teleport warns once.
	TestTrue(TEXT("Hidden past the threshold with no teleport warns"), Watch.Observe(Hidden, false, 60.5));
	TestEqual(TEXT("It reports how long the player has been hidden"), Watch.GetHiddenSeconds(60.5), 10.5);
	TestFalse(TEXT("It warns only once"), Watch.Observe(Hidden, false, 120.0));

	// A later teleport or un-hide re-arms it.
	TestFalse(TEXT("A new teleport resets it"), Watch.Observe(Hidden, true, 121.0));
	TestFalse(TEXT("Arrival starts the clock again"), Watch.Observe(Hidden, false, 122.0));
	TestTrue(TEXT("A second stuck Hidden warns again"), Watch.Observe(Hidden, false, 132.0));
	return true;
}
#endif
