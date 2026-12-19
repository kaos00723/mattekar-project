#include "AcCompassView.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcCompassZoomTest,
	"Mattekar.UI.Radar.Compass.Zoom",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcCompassZoomTest::RunTest(const FString& Parameters)
{
	// compass.md: 100 to 1,000 m across, 1.25 a notch; up zooms in.
	TestEqual(TEXT("up from the game's 150 m"), AcCompassView::StepZoom(150.0, 1), 120.0);
	TestEqual(TEXT("down from 150 m"), AcCompassView::StepZoom(150.0, -1), 187.5);
	TestEqual(TEXT("three notches out from 100 m is the spec's first zoom"),
		AcCompassView::StepZoom(100.0, -3), 100.0 * 1.25 * 1.25 * 1.25);
	TestEqual(TEXT("never closer than 100 m"), AcCompassView::StepZoom(110.0, 2), 100.0);
	TestEqual(TEXT("never past 1,000 m"), AcCompassView::StepZoom(900.0, -1), 1000.0);
	TestEqual(TEXT("at the bound a notch does nothing"), AcCompassView::StepZoom(1000.0, -1), 1000.0);
	TestEqual(TEXT("zooming in from a dungeon's 50 m does not jump out"), AcCompassView::StepZoom(50.0, 1), 50.0);
	TestEqual(TEXT("zooming out from 50 m takes the least zoom"), AcCompassView::StepZoom(50.0, -1), 100.0);

	TestEqual(TEXT("no zoom saves nothing"), AcCompassView::EncodeZoom(0.0), FString());
	TestEqual(TEXT("whole meters"), AcCompassView::EncodeZoom(195.3125), FString(TEXT("195")));
	TestEqual(TEXT("read back"), AcCompassView::DecodeZoom(TEXT("195")), 195.0);
	TestEqual(TEXT("an edited value is clamped"), AcCompassView::DecodeZoom(TEXT("5000")), 1000.0);
	TestEqual(TEXT("unreadable is none"), AcCompassView::DecodeZoom(TEXT("far")), 0.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcCompassRingTest,
	"Mattekar.UI.Radar.Compass.Ring",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcCompassRingTest::RunTest(const FString& Parameters)
{
	// compass.md: the band runs from the map's edge to 2 past the ring; the size is 248 to 500 across.
	TestFalse(TEXT("inside the map is not the band"), AcCompassView::IsOnRingBand(120.0f, 121.5f, 136.5f));
	TestTrue(TEXT("the map's edge is"), AcCompassView::IsOnRingBand(121.5f, 121.5f, 136.5f));
	TestTrue(TEXT("2 past the ring is"), AcCompassView::IsOnRingBand(138.5f, 121.5f, 136.5f));
	TestFalse(TEXT("further out is not"), AcCompassView::IsOnRingBand(139.0f, 121.5f, 136.5f));

	// Pressed 6.5 inside the edge of a 273 ring (130 from its middle): the edge keeps that offset under the pointer.
	const float Grab = 130.0f - 273.0f * 0.5f;
	const auto Still = [](float Distance) { return [Distance](float) { return Distance; }; };
	TestEqual(TEXT("the radius follows the pointer"), AcCompassView::FitRing(Still(150.0f), Grab, 273.0f), 313.0f);
	TestEqual(TEXT("in whole units"), AcCompassView::FitRing(Still(120.4f), Grab, 273.0f), 254.0f);
	TestEqual(TEXT("never under 248"), AcCompassView::FitRing(Still(20.0f), Grab, 273.0f), 248.0f);
	TestEqual(TEXT("never over 500"), AcCompassView::FitRing(Still(900.0f), Grab, 273.0f), 500.0f);
	TestEqual(TEXT("no move, no change"), AcCompassView::FitRing(Still(130.0f), Grab, 273.0f), 273.0f);
	// Grown from its top-right corner, the middle moves half the growth left and down: a pointer pulled out to the
	// lower left meets the edge sooner than with the middle held.
	const FVector2D Pointer(-130.0, 30.0);
	const auto FromCorner = [&Pointer](float Diameter)
	{
		const double Half = (Diameter - 273.0) * 0.5;
		return static_cast<float>(FVector2D::Distance(Pointer, FVector2D(-Half, Half)));
	};
	const float Fitted = AcCompassView::FitRing(FromCorner, Grab, 273.0f);
	TestTrue(TEXT("the edge lands under the pointer"),
		FMath::IsNearlyEqual(FromCorner(Fitted), Fitted * 0.5f + Grab, 1.0f));
	TestTrue(TEXT("smaller than with the middle held"),
		Fitted < AcCompassView::FitRing(Still(static_cast<float>(Pointer.Size())), Grab, 273.0f));

	TestEqual(TEXT("no ring saves nothing"), AcCompassView::EncodeRing(0.0f), FString());
	TestEqual(TEXT("whole units"), AcCompassView::EncodeRing(313.0f), FString(TEXT("313")));
	TestEqual(TEXT("read back"), AcCompassView::DecodeRing(TEXT("313")), 313.0f);
	TestEqual(TEXT("an edited value is clamped"), AcCompassView::DecodeRing(TEXT("900")), 500.0f);
	TestEqual(TEXT("unreadable is none"), AcCompassView::DecodeRing(TEXT("big")), 0.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcCompassViewTest,
	"Mattekar.UI.Radar.Compass.View",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcCompassViewTest::RunTest(const FString& Parameters)
{
	FAcUiRadarState Source;
	Source.bValid = true;
	Source.Range = 75.0f;
	Source.HeadingDegrees = 90.0f; // facing east
	FAcUiRadarContact Ahead;
	Ahead.ObjectIid = 1;
	Ahead.Relative = FVector(0.0, 10.0, 0.0);
	FAcUiRadarContact Right;
	Right.ObjectIid = 2;
	Right.Relative = FVector(20.0, 0.0, 0.0);
	FAcUiRadarContact Far;
	Far.ObjectIid = 3;
	Far.Relative = FVector(0.0, 150.0, 0.0);
	Source.Contacts = {Ahead, Right};
	Source.CompassContacts = {Far};

	AcCompassView::FView View;
	AcCompassView::Make(Source, 0.0, true, View);
	TestEqual(TEXT("no zoom keeps the game's range"), View.Radar.Range, 75.0f);
	TestEqual(TEXT("and its contacts"), View.Radar.Contacts.Num(), 2);
	TestEqual(TEXT("heading-up turns the letters"), View.Radar.HeadingDegrees, 90.0f);
	TestEqual(TEXT("heading-up keeps the arrow up"), View.PlayerArrowDegrees, 0.0f);

	AcCompassView::Make(Source, 400.0, true, View);
	TestEqual(TEXT("the zoom is the width across"), View.Radar.Range, 200.0f);
	TestEqual(TEXT("a zoomed-out disc takes the far contacts too"), View.Radar.Contacts.Num(), 3);
	AcCompassView::Make(Source, 100.0, true, View);
	TestEqual(TEXT("a zoomed-in disc drops what is past its edge"), View.Radar.Contacts.Num(), 2);

	AcCompassView::Make(Source, 0.0, false, View);
	TestEqual(TEXT("north-up keeps the letters still"), View.Radar.HeadingDegrees, 0.0f);
	TestEqual(TEXT("north-up turns the arrow to the facing"), View.PlayerArrowDegrees, 90.0f);
	if (TestEqual(TEXT("both contacts"), View.Radar.Contacts.Num(), 2))
	{
		TestTrue(TEXT("ahead of an east-facing character is east"),
			View.Radar.Contacts[0].Relative.Equals(FVector(10.0, 0.0, 0.0), 1.0e-6));
		TestTrue(TEXT("to its right is south"),
			View.Radar.Contacts[1].Relative.Equals(FVector(0.0, -20.0, 0.0), 1.0e-6));
	}
	return true;
}

#endif
