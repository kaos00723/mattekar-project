#include "AcMarkerText.h"

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcMarkerTextSizeTest, "Mattekar.NativeCore.DecalMarkers.TextOverlaySize",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcMarkerTextSizeTest::RunTest(const FString& Parameters)
{
	using namespace AcMarkerText;

	// A 1 m nametag 10 m away under a 90 deg FOV on a 1920-wide viewport projects about 96 px tall.
	const FVector2D Anchor(960.0, 400.0);
	const float Line = ProjectedLineHeight(Anchor, FVector2D(960.0, 304.0), 1.0f);
	TestEqual(TEXT("the projected line is the pixel distance"), Line, 96.0f);
	TestEqual(TEXT("a DPI-scaled viewport measures in local units"),
		ProjectedLineHeight(Anchor, FVector2D(960.0, 304.0), 0.5f), 48.0f);

	// The font size whose line matches: 96 local units / (4/3 * 1.17) is about 61.5 pt.
	TestTrue(TEXT("the label keeps its projected world size"),
		FMath::IsNearlyEqual(FontSizeForLineHeight(Line), 96.0f / (LocalUnitsPerPoint * LineHeightPerEm), 0.01f));
	TestTrue(TEXT("twice as far is half the size"),
		FMath::IsNearlyEqual(FontSizeForLineHeight(Line * 0.5f), FontSizeForLineHeight(Line) * 0.5f, 0.01f));

	// The boundaries: a distant label holds a legible minimum; one at the camera's nose is capped.
	TestEqual(TEXT("a distant label stays legible"), FontSizeForLineHeight(3.0f), MinimumFontSize);
	TestEqual(TEXT("a degenerate projection still paints legibly"), FontSizeForLineHeight(0.0f), MinimumFontSize);
	TestEqual(TEXT("a label at the camera is capped"), FontSizeForLineHeight(5000.0f), MaximumFontSize);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcMarkerTextLinesTest, "Mattekar.NativeCore.DecalMarkers.TextOverlayLines",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcMarkerTextLinesTest::RunTest(const FString& Parameters)
{
	using namespace AcMarkerText;

	TestEqual(TEXT("one line"), SplitLines(TEXT("Rand, Game Hunter")).Num(), 1);
	const TArray<FString> Portal = SplitLines(TEXT("Holtburg Meeting Hall Portal<br>Holtburg"));
	TestEqual(TEXT("TextRender's <br> breaks the line"), Portal.Num(), 2);
	TestEqual(TEXT("the second line"), Portal.Num() == 2 ? Portal[1] : FString(), FString(TEXT("Holtburg")));
	TestEqual(TEXT("a newline breaks it too"), SplitLines(TEXT("A\nB")).Num(), 2);
	TestEqual(TEXT("empty text paints nothing"), SplitLines(FString()).Num(), 0);
	return true;
}

#endif
