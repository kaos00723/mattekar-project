#include "AcExaminePreviewDomain.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

// #8701: what the examine preview shows, and how often it captures.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcExaminePreviewChooseTest, "Mattekar.UI.ExaminePreview.Choose",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcExaminePreviewChooseTest::RunTest(const FString&)
{
	AcExaminePreview::FInputs Inputs;
	Inputs.bOptionOn = true;
	Inputs.bDetailsShown = true;
	Inputs.Iid = 0x80001234;
	Inputs.bLiveActor = true;
	Inputs.bStandIn = true;
	Inputs.bIconKnown = true;
	TestTrue(TEXT("the live actor, as the player sees it (in hand or on the ground too), comes first"),
		AcExaminePreview::Choose(Inputs) == EAcExaminePreviewSource::Live);
	Inputs.bLiveActor = false;
	TestTrue(TEXT("an item in a pack shows as a stand-in"), AcExaminePreview::Choose(Inputs) == EAcExaminePreviewSource::StandIn);
	Inputs.bStandIn = false;
	TestTrue(TEXT("with no model, its icon"), AcExaminePreview::Choose(Inputs) == EAcExaminePreviewSource::Icon);
	Inputs.bIconKnown = false;
	TestTrue(TEXT("with nothing known, nothing"), AcExaminePreview::Choose(Inputs) == EAcExaminePreviewSource::None);

	Inputs.bLiveActor = true;
	Inputs.bOptionOn = false;
	TestTrue(TEXT("the option off shows nothing"), AcExaminePreview::Choose(Inputs) == EAcExaminePreviewSource::None);
	Inputs.bOptionOn = true;
	Inputs.bDetailsShown = false;
	TestTrue(TEXT("folded Details render nothing"), AcExaminePreview::Choose(Inputs) == EAcExaminePreviewSource::None);
	Inputs.bDetailsShown = true;
	Inputs.Iid = 0;
	TestTrue(TEXT("no object shows nothing"), AcExaminePreview::Choose(Inputs) == EAcExaminePreviewSource::None);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcExaminePreviewCaptureStepsTest, "Mattekar.UI.ExaminePreview.CaptureSteps",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcExaminePreviewCaptureStepsTest::RunTest(const FString&)
{
	// A 120 Hz frame rate captures at the throttle's rate, not every frame.
	float Carry = 0.0f;
	int32 Captures = 0;
	for (int32 Frame = 0; Frame < 120; ++Frame)
	{
		Captures += AcExaminePreview::TakeCaptureSteps(1.0f / 120.0f, Carry);
	}
	const int32 Expected = FMath::RoundToInt32(1.0f / AcExaminePreview::CaptureSeconds);
	TestTrue(TEXT("one second at 120 Hz captures at the throttle's rate"), FMath::Abs(Captures - Expected) <= 1);

	// A hitch captures once and turns the figure one step, not by the whole stall.
	Carry = 0.0f;
	TestEqual(TEXT("a two-second hitch is one step"), AcExaminePreview::TakeCaptureSteps(2.0f, Carry), 1);
	TestTrue(TEXT("the carry stays under a step"), Carry < AcExaminePreview::CaptureSeconds);
	return true;
}

#endif
