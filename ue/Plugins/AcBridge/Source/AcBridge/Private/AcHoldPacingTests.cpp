#include "AcHoldPacing.h"
#include "AcHoldAssetPacer.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "HAL/IConsoleManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcHoldPacingBudgetScaleTest,
	"Mattekar.Streaming.Portal.HoldPacing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcHoldPacingBudgetScaleTest::RunTest(const FString&)
{
	IConsoleVariable* const Enabled = IConsoleManager::Get().FindConsoleVariable(TEXT("ac.hold.FrameTimeBudgets"));
	if (!TestNotNull(TEXT("ac.hold.FrameTimeBudgets exists"), Enabled))
	{
		return false;
	}
	const int32 OriginalEnabled = Enabled->GetInt();
	ON_SCOPE_EXIT
	{
		Enabled->Set(OriginalEnabled, ECVF_SetByCode);
	};
	Enabled->Set(1, ECVF_SetByCode);

	using AcHoldPacing::GetBudgetScaleForFrameRateLimit;
	TestEqual(TEXT("no limit keeps the per-frame budgets"), GetBudgetScaleForFrameRateLimit(0.0f), 1.0);
	TestEqual(TEXT("a limit above the reference rate keeps them"), GetBudgetScaleForFrameRateLimit(144.0f), 1.0);
	TestEqual(TEXT("the reference rate keeps them"), GetBudgetScaleForFrameRateLimit(60.0f), 1.0);
	TestEqual(TEXT("30 fps does two reference frames of work a frame"), GetBudgetScaleForFrameRateLimit(30.0f), 2.0);
	// The developer setup that showed #4480.
	TestEqual(TEXT("10 fps does six"), GetBudgetScaleForFrameRateLimit(10.0f), 6.0);
	TestEqual(TEXT("a very low limit is bounded"), GetBudgetScaleForFrameRateLimit(3.0f),
		AcHoldPacing::MaximumBudgetScale);

	TestEqual(TEXT("a 2 ms slice at 10 fps is 12 ms"), AcHoldPacing::ScaleSeconds(0.002, 6.0), 0.012, 1e-12);
	TestEqual(TEXT("an unbounded (0) budget stays unbounded"), AcHoldPacing::ScaleSeconds(0.0, 6.0), 0.0);
	TestEqual(TEXT("two builds a frame at 10 fps is twelve"), AcHoldPacing::ScaleCount(2, 6.0), 12);
	TestEqual(TEXT("a fractional scale rounds down"), AcHoldPacing::ScaleCount(1, 1.9), 1);
	TestEqual(TEXT("a scale below 1 never shrinks a cap"), AcHoldPacing::ScaleCount(4, 0.25), 4);

	Enabled->Set(0, ECVF_SetByCode);
	TestEqual(TEXT("switched off, a limit keeps the per-frame budgets"), GetBudgetScaleForFrameRateLimit(10.0f), 1.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcHoldAssetPacerTest,
	"Mattekar.Streaming.Portal.HoldAssetPacer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcHoldAssetPacerTest::RunTest(const FString&)
{
	// #9364: a dungeon's meshes arrived over two frames and froze the tunnel for 350 ms.
	TestEqual(TEXT("uploads fill the frame's budget and no more"), FAcHoldAssetPacer::GetMegabytesPerFrame(0.001, 1.0), 25.0, 1e-9);
	TestEqual(TEXT("very dear uploads still make progress"), FAcHoldAssetPacer::GetMegabytesPerFrame(1.0, 1.0), 8.0);
	TestEqual(TEXT("free uploads are still bounded"), FAcHoldAssetPacer::GetMegabytesPerFrame(0.0, 1.0), 48.0);
	TestEqual(TEXT("a 10 fps limit leaves room for more"), FAcHoldAssetPacer::GetMegabytesPerFrame(0.001, 6.0), 75.0, 1e-9);

	IConsoleVariable* const Slice = IConsoleManager::Get().FindConsoleVariable(TEXT("s.AsyncLoadingTimeLimit"));
	if (!TestNotNull(TEXT("the engine's loading slice exists"), Slice))
	{
		return false;
	}
	const float Original = Slice->GetFloat();
	{
		FAcHoldAssetPacer Unpaced(false);
		Unpaced.BeginHold();
		Unpaced.Tick(true, 1.0);
		TestEqual(TEXT("the engine keeps its slice where uploads are not paced"), Slice->GetFloat(), Original);
	}
	{
		FAcHoldAssetPacer Pacer(true);
		Pacer.Tick(false, 1.0);
		TestEqual(TEXT("the engine keeps its slice outside a hold"), Slice->GetFloat(), Original);
		Pacer.BeginHold();
		TestTrue(TEXT("a hold takes the slice over as it begins"), Slice->GetFloat() < Original);
		Pacer.Tick(true, 1.0);
		Pacer.Tick(false, 1.0);
		TestEqual(TEXT("the end of the hold returns it"), Slice->GetFloat(), Original);
		Pacer.Tick(true, 1.0);
	}
	TestEqual(TEXT("so does tearing down in a hold"), Slice->GetFloat(), Original);
	return true;
}

#endif
