#include "AcEditHudToolbarPlacement.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcEditHudWidget.h"
#include "AcUiHudZones.h"
#include "Misc/AutomationTest.h"

// #8836: the Edit HUD toolbar sat top centre at a fixed height, so on a small layout (1024x768 at UI Scale 1.5, 961 x 721
// units) it covered the lifted item shortcuts and menu bar, which could not then be grabbed. It now takes the clear spot
// nearest that home.

namespace AcEditHudToolbarPlacementTests
{
	/** About the toolbar's plate at Text Scale 1.0 and 1.5 (its title, two hints, the Grid row and the buttons). */
	const FVector2D GToolbarSizes[] = {FVector2D(330.0, 150.0), FVector2D(420.0, 200.0)};
	constexpr double GGap = 8.0;
	constexpr double GMargin = 24.0;

	bool Overlaps(const FBox2D& A, const FBox2D& B)
	{
		return FMath::Min(A.Max.X, B.Max.X) - FMath::Max(A.Min.X, B.Min.X) > 0.5 &&
			FMath::Min(A.Max.Y, B.Max.Y) - FMath::Max(A.Min.Y, B.Min.Y) > 0.5;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcEditHudToolbarPlacementRulesTest,
	"Mattekar.UI.EditHud.ToolbarPlacement.Rules",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcEditHudToolbarPlacementRulesTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace AcEditHudToolbarPlacementTests;
	const FVector2D Canvas(1280.0, 720.0);
	const FVector2D Size(300.0, 150.0);
	const FVector2D Home(490.0, 352.0);
	const FBox2D None(ForceInit);
	TestTrue(TEXT("nothing in the way: home"), AcEditHudToolbarPlacement::Place(Size, Canvas, Home, None, {}, GGap, GMargin).Equals(Home, 0.01));

	// An element under home's lower right: the toolbar steps clear of it, a gap away, and stays as near home as it can.
	const FBox2D Element(FVector2D(700.0, 450.0), FVector2D(900.0, 520.0));
	const FVector2D Moved = AcEditHudToolbarPlacement::Place(Size, Canvas, Home, None, {Element}, GGap, GMargin);
	const FBox2D MovedRect(Moved, Moved + Size);
	TestFalse(TEXT("blocked: it steps clear"), Overlaps(MovedRect.ExpandBy(GGap - 0.5), Element));
	TestTrue(FString::Printf(TEXT("by the shortest step (moved to %.1f, %.1f)"), Moved.X, Moved.Y),
		FVector2D::Distance(Moved, Home) <= 100.0 + 0.5);

	// Clear where it stands, it does not hop back toward a nearer spot; home itself clear again wins.
	const FBox2D Current(FVector2D(100.0, 100.0), FVector2D(100.0, 100.0) + Size);
	TestTrue(TEXT("a clear current place is kept while home is blocked"),
		AcEditHudToolbarPlacement::Place(Size, Canvas, Home, Current, {Element}, GGap, GMargin).Equals(Current.Min, 0.01));
	TestTrue(TEXT("home clear again: home"),
		AcEditHudToolbarPlacement::Place(Size, Canvas, Home, Current, {}, GGap, GMargin).Equals(Home, 0.01));

	// Always on the canvas, inside its margin.
	const FVector2D Small(400.0, 300.0);
	const FVector2D Kept = AcEditHudToolbarPlacement::Place(Size, Small, FVector2D(-50.0, 500.0), None, {}, GGap, GMargin);
	TestTrue(TEXT("inside the margin"), Kept.X >= GMargin - 0.01 && Kept.Y >= GMargin - 0.01 &&
		Kept.X + Size.X <= Small.X - GMargin + 0.01 && Kept.Y + Size.Y <= Small.Y - GMargin + 0.01);

	// Nowhere clear: the place covering least.
	const FBox2D Everywhere(FVector2D(0.0, 0.0), FVector2D(1280.0, 400.0));
	// The strip left at the bottom right is 248 wide, short of the plate's 300.
	const FVector2D Least = AcEditHudToolbarPlacement::Place(Size, Canvas, Home, None, {Everywhere,
		FBox2D(FVector2D(0.0, 400.0), FVector2D(1000.0, 720.0))}, GGap, GMargin);
	TestTrue(FString::Printf(TEXT("nothing clear: the bottom right corner, which covers least (%.1f, %.1f)"), Least.X, Least.Y),
		Least.X >= 900.0 && Least.Y >= 400.0 + GGap - 0.5);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcEditHudToolbarPlacementDefaultZonesTest,
	"Mattekar.UI.EditHud.ToolbarPlacement.ClearOfDefaultZones",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcEditHudToolbarPlacementDefaultZonesTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace AcEditHudToolbarPlacementTests;
	// Layout units: 1080p at UI Scale 1.0, 1.25 and 1.5 (1280x720), 1024x768, 1024x768 at 1.5, and the issue's PIE view
	// (1373x991 pixels at UI Scale 1.5 and the editor's 0.8 DPI scale, just under the 1146-unit compact rule).
	const FVector2D Layouts[] = {FVector2D(1920.0, 1080.0), FVector2D(1536.0, 864.0), FVector2D(1280.0, 720.0),
		FVector2D(1024.0, 768.0), FVector2D(961.0, 721.0), FVector2D(1144.0, 826.0)};
	for (const FVector2D& Canvas : Layouts)
	{
		TArray<FBox2D> Zones;
		FBox2D Shortcuts(ForceInit);
		FBox2D MenuBar(ForceInit);
		for (const FName Id : AcUiHudZones::GetZonedIds())
		{
			// What a default Edit HUD shows: the centre-screen lines and the world tooltip are no Edit HUD elements (no
			// frame to grab), the Remote Arrow shows only while a destination is tracked, and an empty fellowship is a
			// one-row placeholder at the top of its zone.
			FBox2D Zone(ForceInit);
			if (Id != TEXT("Notifications") && Id != TEXT("WorldTooltip") && Id != TEXT("RemoteArrow") &&
				AcUiHudZones::FindReservedRect(Id, Canvas, Zone))
			{
				if (Id == TEXT("Fellowship"))
				{
					Zone.Max.Y = Zone.Min.Y + 40.0;
				}
				Zones.Add(Zone);
				Shortcuts = Id == TEXT("ItemShortcuts") ? Zone : Shortcuts;
				MenuBar = Id == TEXT("MenuBar") ? Zone : MenuBar;
			}
		}
		for (const FVector2D& Size : GToolbarSizes)
		{
			const FString Case = FString::Printf(TEXT("%.0fx%.0f, a %.0fx%.0f toolbar"), Canvas.X, Canvas.Y, Size.X, Size.Y);
			const FVector2D Home((Canvas.X - Size.X) * 0.5, UAcEditHudWidget::TopOffset);
			const FVector2D TopLeft = AcEditHudToolbarPlacement::Place(Size, Canvas, Home, FBox2D(ForceInit), Zones, GGap,
				GMargin);
			const FBox2D Rect(TopLeft, TopLeft + Size);
			TestFalse(Case + TEXT(": clear of the item shortcuts"), Overlaps(Rect, Shortcuts));
			TestFalse(Case + TEXT(": clear of the menu bar"), Overlaps(Rect, MenuBar));
			TestTrue(Case + TEXT(": on the screen"), Rect.Min.X >= 0.0 && Rect.Min.Y >= 0.0 && Rect.Max.X <= Canvas.X &&
				Rect.Max.Y <= Canvas.Y);
		}
	}
	return true;
}

#endif
