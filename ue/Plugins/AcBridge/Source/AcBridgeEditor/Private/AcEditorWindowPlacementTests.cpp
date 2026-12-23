#include "AcEditorWindowPlacement.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcEditorWindowPlacementTest, "Mattekar.Editor.WindowPlacement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcEditorWindowPlacementTest::RunTest(const FString& Parameters)
{
	using namespace AcEditorWindowPlacement;
	const FIntRect Primary(0, 0, 3840, 2112);
	const FIntRect Left(-2560, 0, 0, 1392);
	const TArray<FIntRect> Both{Primary, Left};
	const TArray<FIntRect> One{Primary};

	const FIntRect OnLeft(-2400, 100, -800, 1100);
	TestEqual(TEXT("A window on the second monitor stays"), KeepVisible(OnLeft, Both), OnLeft);
	const FIntRect Spanning(-900, 100, 1100, 1300);
	TestEqual(TEXT("A window across two monitors stays"), KeepVisible(Spanning, Both), Spanning);
	TestEqual(TEXT("With that monitor unplugged it moves to the one left, same size"),
		KeepVisible(OnLeft, One), FIntRect(0, 100, 1600, 1100));
	TestEqual(TEXT("A title bar above the screen is brought back"),
		KeepVisible(FIntRect(100, -300, 1700, 900), One), FIntRect(100, 0, 1700, 1200));
	const FIntRect Laptop(0, 0, 1280, 680);
	TestEqual(TEXT("A window too large for the monitor left is shrunk to it"),
		KeepVisible(FIntRect(475, 214, 3488, 1898), MakeArrayView(&Laptop, 1)), Laptop);

	const FIntRect Saved(475, 214, 3488, 1898);
	TestEqual(TEXT("Nothing in the way: no step"), StepClear(Saved, {Spanning}, One, 40), Saved);
	TestEqual(TEXT("The third editor clears both others"),
		StepClear(Saved, {Saved, Saved + FIntPoint(40, 40)}, One, 40), Saved + FIntPoint(80, 80));
	const FIntRect Filled = StepClear(Primary, {Primary}, One, 40);
	TestEqual(TEXT("A window as large as the screen steps and shrinks"), Filled, FIntRect(40, 40, 3840, 2112));

	TestEqual(TEXT("Checkout name"), CheckoutName(TEXT("D:/checkouts/mattekar-2/ue/")), FString(TEXT("mattekar-2")));
	return true;
}

#endif
