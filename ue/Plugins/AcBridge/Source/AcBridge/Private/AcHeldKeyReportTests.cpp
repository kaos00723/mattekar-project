#include "AcHeldKeyReport.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcHeldKeyReportTest, "Mattekar.Input.HeldKeyReport",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcHeldKeyReportTest::RunTest(const FString&)
{
	// #8410: Shift whose release the engine never saw, beside W held as normal.
	FAcHeldKeyState LostShift;
	LostShift.Key = TEXT("LeftShift");
	LostShift.bEngineDown = true;
	LostShift.SlateModifierDown = false;
	LostShift.OsDown = false;
	FAcHeldKeyState HeldW;
	HeldW.Key = TEXT("W");
	HeldW.bEngineDown = true;
	HeldW.OsDown = true;
	HeldW.bBindingActive = true;
	const TArray<FAcHeldKeyState> Keys = {LostShift, HeldW};

	TestTrue(TEXT("The engine holding a key the OS has let go is a mismatch"), AcHeldKeyReport::IsMismatch(LostShift));
	TestFalse(TEXT("A key both hold is not"), AcHeldKeyReport::IsMismatch(HeldW));
	TestEqual(TEXT("The tag names the lost key only"), AcHeldKeyReport::SummarizeMismatches(Keys),
		FString(TEXT("LeftShift engine=down os=up")));
	TestEqual(TEXT("Each key's layers"), AcHeldKeyReport::DescribeKey(LostShift),
		FString(TEXT("LeftShift: engine=down slate=up os=up gate=no binding=no MISMATCH")));
	TestEqual(TEXT("The log line leads with the hold-run state"), AcHeldKeyReport::DescribeAll(Keys, false),
		FString(TEXT("run_key=up; LeftShift: engine=down slate=up os=up gate=no binding=no MISMATCH; ")
			TEXT("W: engine=down os=down gate=no binding=held")));

	// Slate alone out of step with the OS is named too.
	FAcHeldKeyState SlateShift;
	SlateShift.Key = TEXT("LeftShift");
	SlateShift.SlateModifierDown = true;
	SlateShift.OsDown = false;
	TestEqual(TEXT("A Slate-only mismatch"), AcHeldKeyReport::SummarizeMismatches({SlateShift}),
		FString(TEXT("LeftShift engine=up slate=down os=up")));

	// Where the OS has no state for a key, nothing can be compared.
	FAcHeldKeyState Unknown;
	Unknown.Key = TEXT("Gamepad_FaceButton_Bottom");
	Unknown.bEngineDown = true;
	TestFalse(TEXT("An unknown OS state is no mismatch"), AcHeldKeyReport::IsMismatch(Unknown));
	TestEqual(TEXT("Nothing out of step"), AcHeldKeyReport::SummarizeMismatches({HeldW, Unknown}), FString(TEXT("none")));
	TestEqual(TEXT("An unknown OS state reads as such"), AcHeldKeyReport::DescribeKey(Unknown),
		FString(TEXT("Gamepad_FaceButton_Bottom: engine=down os=unknown gate=no binding=no")));

	// The gate's own hold shows.
	FAcHeldKeyState Gated = HeldW;
	Gated.bAwaitingRelease = true;
	Gated.bBindingActive = false;
	TestEqual(TEXT("The release gate's hold"), AcHeldKeyReport::DescribeKey(Gated),
		FString(TEXT("W: engine=down os=down gate=held binding=no")));
	return true;
}

#endif
