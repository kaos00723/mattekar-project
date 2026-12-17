#include "AcWorldStreamerHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcWorldStreamerPortalBudgetTest,
	"Mattekar.Streaming.Portal.SpawnBudget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcWorldStreamerPortalBudgetTest::RunTest(const FString&)
{
	using AcWorldStreamerPrivate::PortalSpawnBudgetMs;
	TestEqual(TEXT("a fresh hold keeps the smooth slice"), PortalSpawnBudgetMs(0.5f, 1.0), 0.5f);
	TestEqual(TEXT("short of the catch-up it stays smooth"), PortalSpawnBudgetMs(0.5f, 11.9), 0.5f);
	TestEqual(TEXT("a long hold catches up"), PortalSpawnBudgetMs(0.5f, 12.0), 2.0f);
	TestEqual(TEXT("a larger tuned slice is never lowered"), PortalSpawnBudgetMs(3.0f, 20.0), 3.0f);
	TestEqual(TEXT("an unbounded slice stays unbounded"), PortalSpawnBudgetMs(0.0f, 20.0), 0.0f);
	return true;
}

#endif
