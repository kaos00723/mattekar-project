#include "AcEditHudNameBarPlacement.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcUiHudZones.h"
#include "AcUiPanelRegistry.h"
#include "Misc/AutomationTest.h"

// #8721: Edit HUD's name bar rows over the default HUD zones. The default zones stack 6-8 units apart, less than a row
// is tall, so a row always placed above its frame covered the element above it (Pinned effects over Effects, Action bar
// over the jump meter, Menu bar over the item shortcuts). This runs the placement the panels use over every zone, as
// the window manager feeds it (other frames, then earlier rows), and checks no row covers another element or row.

namespace AcEditHudNameBarPlacementTests
{
	/** Layout units: 1080p at UI Scale 1.0, 1.25 and 1.5 (1280x720), 2560x1080, 1024x768, and 1024x768 at 1.5. */
	const FVector2D GLayouts[] = {FVector2D(1920.0, 1080.0), FVector2D(1536.0, 864.0), FVector2D(2580.0, 1080.0),
		FVector2D(1280.0, 720.0), FVector2D(1024.0, 768.0), FVector2D(961.0, 721.0)};

	/** The row's height at Text Scale 1.0 and 1.5 (the bar's least height, and its words' line at 1.5 plus padding). */
	const double GRowHeights[] = {22.0, 30.0};

	/**
	 * A generous estimate of the row SyncEditHudNameBar builds for Id: the name at 0.4 of the bar's height per letter
	 * (Body at the HUD's size averages about a third), ACUI's padding (a handle sign as wide as the bar is tall, then 6, and 8 after the words), the settings
	 * button, and the top-right grip of the bars that have one (ActionBar, ItemShortcuts, Experience).
	 */
	FVector2D RowSize(FName Id, double Height)
	{
		const double Letters = AcUiPanels::GetDisplayName(Id).ToString().Len();
		double Width = Height + 6.0 + Letters * Height * 0.4 + 8.0 + 3.0 + Height;
		if (Id == TEXT("ActionBar") || Id == TEXT("ItemShortcuts") || Id == TEXT("Experience"))
		{
			Width += 3.0 + Height;
		}
		return FVector2D(Width, Height);
	}

	/**
	 * The zones that draw a name bar in Edit HUD: every zone but the centre-screen lines and the world tooltip, which take
	 * no HUD layout (UAcHudPanel::TakesHudLayout), so they have no name bar and the window manager skips them.
	 */
	TArray<FName> EditedZoneIds()
	{
		TArray<FName> Ids;
		for (const FName Id : AcUiHudZones::GetZonedIds())
		{
			if (Id != TEXT("Notifications") && Id != TEXT("WorldTooltip"))
			{
				Ids.Add(Id);
			}
		}
		return Ids;
	}

	/**
	 * Where a row may cover another element (never another row): only over its own frame (no place outside it is clear),
	 * and only (a) where the zones themselves overlap (the lifted chat over the fellowship, #2401), or (b) the experience
	 * bar's row at Text Scale 1.5 over an element right beside the bar: the bar lies 12 tall along the screen's bottom
	 * under the chat, the combat cluster and the menu bar, and no gap between them is as wide as its row (a documented
	 * gap; its row covers as little as it can).
	 */
	bool IsKnownCover(FName Id, const FAcEditHudNameBarPlacement& Placed, const FBox2D& Frame, const FBox2D& OtherFrame,
		double Height)
	{
		if (Placed.Side != EAcEditHudNameBarSide::Inside)
		{
			return false;
		}
		if (AcEditHudNameBarPlacement::Overlaps(Frame, OtherFrame))
		{
			return true;
		}
		return Id == TEXT("Experience") && Height > 22.0 &&
			AcEditHudNameBarPlacement::Overlaps(Frame.ExpandBy(FVector2D(0.0, Height + 2.0)), OtherFrame);
	}

	/**
	 * #8836: where one row may touch another. At 1024x768 and UI Scale 1.5 (961 units wide) with Text Scale 1.5 rows, the
	 * Remote Arrow sits between the lifted chat and the radar, 211 units apart, and its row is about 221 wide; the rows of
	 * the vitals, effects and chat on its left fill the band beside it, so nowhere is clear and its row, over its own
	 * element, touches one of them by a few units (a documented gap of that layout's Edit HUD).
	 */
	bool IsKnownRowTouch(FName First, const FAcEditHudNameBarPlacement& FirstPlaced, FName Second,
		const FAcEditHudNameBarPlacement& SecondPlaced, const FVector2D& View, double Height)
	{
		const auto IsSqueezedArrow = [&View, Height](FName Id, const FAcEditHudNameBarPlacement& Placed)
		{
			return Id == TEXT("RemoteArrow") && Placed.Side == EAcEditHudNameBarSide::Inside && View.X < 1000.0 && Height > 22.0;
		};
		return IsSqueezedArrow(First, FirstPlaced) || IsSqueezedArrow(Second, SecondPlaced);
	}

	bool IsNested(FName First, FName Second)
	{
		return AcUiHudZones::GetHostId(First) == Second || AcUiHudZones::GetHostId(Second) == First;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcEditHudNameBarPlacementSidesTest,
	"Mattekar.UI.EditHud.NameBarPlacement.Sides",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcEditHudNameBarPlacementSidesTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	const FVector2D Canvas(1000.0, 800.0);
	const FBox2D Frame(FVector2D(400.0, 400.0), FVector2D(600.0, 440.0));
	const FVector2D Row(120.0, 22.0);
	using namespace AcEditHudNameBarPlacement;
	FAcEditHudNameBarPlacement Placed = Place(Frame, Row, 2.0, Canvas, {});
	TestTrue(TEXT("with room, the row sits above the frame from its left edge"),
		Placed.Side == EAcEditHudNameBarSide::Above && !Placed.bFromRight &&
		Placed.Rect.Min.Equals(FVector2D(400.0, 376.0)) && Placed.Rect.Max.Equals(FVector2D(520.0, 398.0)));

	// A neighbour over the top's left part: the row moves to the top's right end, else slides a gap past the neighbour.
	Placed = Place(Frame, Row, 2.0, Canvas, {FBox2D(FVector2D(300.0, 360.0), FVector2D(450.0, 392.0))});
	TestTrue(TEXT("past a neighbour over the top's left part it sits at the right end"),
		Placed.Side == EAcEditHudNameBarSide::Above && Placed.bFromRight && Placed.Rect.Min.Equals(FVector2D(480.0, 376.0)));
	Placed = Place(Frame, Row, 2.0, Canvas, {FBox2D(FVector2D(300.0, 360.0), FVector2D(450.0, 392.0)),
		FBox2D(FVector2D(580.0, 360.0), FVector2D(700.0, 392.0))});
	TestTrue(TEXT("and with both ends taken, a gap past the nearer neighbour"),
		Placed.Side == EAcEditHudNameBarSide::Above && !Placed.bFromRight && Placed.Rect.Min.Equals(FVector2D(452.0, 376.0)));

	// A neighbour a column gap above all of it (the effects over the pinned effects): right of it, its top on the frame's.
	TArray<FBox2D> Obstacles = {FBox2D(FVector2D(400.0, 360.0), FVector2D(600.0, 392.0))};
	Placed = Place(Frame, Row, 2.0, Canvas, Obstacles);
	TestTrue(TEXT("a neighbour above sends it right of the frame"),
		Placed.Side == EAcEditHudNameBarSide::BesideRight && Placed.Rect.Min.Equals(FVector2D(602.0, 400.0)));
	Obstacles.Add(FBox2D(FVector2D(600.0, 380.0), FVector2D(1000.0, 460.0)));
	Placed = Place(Frame, Row, 2.0, Canvas, Obstacles);
	TestTrue(TEXT("and left of it when the right is taken"), Placed.Side == EAcEditHudNameBarSide::BesideLeft &&
		Placed.Rect.Min.Equals(FVector2D(278.0, 400.0)));
	Obstacles.Add(FBox2D(FVector2D(0.0, 380.0), FVector2D(400.0, 460.0)));
	Placed = Place(Frame, Row, 2.0, Canvas, Obstacles);
	TestTrue(TEXT("and below it when both sides are taken"), Placed.Side == EAcEditHudNameBarSide::Below &&
		Placed.Rect.Min.Equals(FVector2D(400.0, 442.0)));
	Obstacles.Add(FBox2D(FVector2D(0.0, 440.0), FVector2D(1000.0, 800.0)));
	Placed = Place(Frame, Row, 2.0, Canvas, Obstacles);
	TestTrue(TEXT("boxed in, it covers its own frame's top edge"), Placed.Side == EAcEditHudNameBarSide::Inside &&
		Placed.Rect.Min.Equals(FVector2D(400.0, 400.0)));

	// With no room above (the canvas's top), never over its own element while a side is clear: in the top-right corner,
	// left of the frame (a top-right resize grip at the row's end stays off the slots).
	const FBox2D Corner(FVector2D(960.0, 10.0), FVector2D(990.0, 40.0));
	Placed = Place(Corner, Row, 2.0, Canvas, {});
	TestTrue(TEXT("in the top-right corner it sits left of the frame, its top on the frame's"),
		Placed.Side == EAcEditHudNameBarSide::BesideLeft && Placed.Rect.Min.Equals(FVector2D(838.0, 10.0)));
	// Narrower than the row near the right edge, from the frame's right edge (the link status dot).
	const FBox2D Dot(FVector2D(960.0, 100.0), FVector2D(990.0, 130.0));
	Placed = Place(Dot, Row, 2.0, Canvas, {});
	TestTrue(TEXT("a narrow frame by the right edge has its row end at its right edge"),
		Placed.Side == EAcEditHudNameBarSide::Above && Placed.bFromRight && FMath::IsNearlyEqual(Placed.Rect.Max.X, 990.0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcEditHudNameBarPlacementDefaultZonesTest,
	"Mattekar.UI.EditHud.NameBarPlacement.DefaultZones",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcEditHudNameBarPlacementDefaultZonesTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace AcEditHudNameBarPlacementTests;
	const TArray<FName> Ids = EditedZoneIds();
	for (const FVector2D& View : GLayouts)
	{
		TArray<FBox2D> Frames;
		for (const FName Id : Ids)
		{
			FBox2D Frame(ForceInit);
			AcUiHudZones::FindReservedRect(Id, View, Frame);
			Frames.Add(Frame);
		}
		for (const double Height : GRowHeights)
		{
			const FString Case = FString::Printf(TEXT("%.0fx%.0f, rows %.0f tall"), View.X, View.Y, Height);
			TArray<FBox2D> Rows;
			TArray<FAcEditHudNameBarPlacement> Placements;
			for (int32 Index = 0; Index < Ids.Num(); ++Index)
			{
				// As UAcUiWindowManager::GatherEditHudChromeObstacles: every other frame but a nested one, and earlier rows.
				TArray<FBox2D> Obstacles(Rows);
				for (int32 Other = 0; Other < Ids.Num(); ++Other)
				{
					if (Other != Index && !IsNested(Ids[Index], Ids[Other]))
					{
						Obstacles.Add(Frames[Other]);
					}
				}
				const FAcEditHudNameBarPlacement Placed = AcEditHudNameBarPlacement::Place(Frames[Index],
					RowSize(Ids[Index], Height), 2.0, View, Obstacles);
				Placements.Add(Placed);
				Rows.Add(Placed.Rect);
			}
			for (int32 Index = 0; Index < Ids.Num(); ++Index)
			{
				const FBox2D& Row = Rows[Index];
				const FString What = Case + TEXT(": ") + Ids[Index].ToString() + TEXT("'s name bar");
				TestTrue(What + TEXT(" is on the screen"), Row.Min.X >= -0.5 && Row.Min.Y >= -0.5 &&
					Row.Max.X <= View.X + 0.5 && Row.Max.Y <= View.Y + 0.5);
				TestTrue(What + TEXT(" is at its own element"),
					AcEditHudNameBarPlacement::Overlaps(Row.ExpandBy(3.0), Frames[Index]));
				if (Placements[Index].Side == EAcEditHudNameBarSide::Inside)
				{
					AddInfo(What + TEXT(" covers its own element's top edge (nowhere outside it is clear)"));
				}
				for (int32 Other = 0; Other < Ids.Num(); ++Other)
				{
					if (Other == Index)
					{
						continue;
					}
					if (!IsNested(Ids[Index], Ids[Other]) &&
						!IsKnownCover(Ids[Index], Placements[Index], Frames[Index], Frames[Other], Height))
					{
						TestFalse(FString::Printf(TEXT("%s (%s, side %d) clears %s (%s)"), *What, *Row.ToString(),
							static_cast<int32>(Placements[Index].Side), *Ids[Other].ToString(), *Frames[Other].ToString()),
							AcEditHudNameBarPlacement::Overlaps(Row, Frames[Other]));
					}
					if (Other > Index && !IsKnownRowTouch(Ids[Index], Placements[Index], Ids[Other], Placements[Other], View, Height))
					{
						TestFalse(FString::Printf(TEXT("%s (%s, side %d) clears the name bar of %s (%s, side %d)"), *What,
							*Row.ToString(), static_cast<int32>(Placements[Index].Side), *Ids[Other].ToString(),
							*Rows[Other].ToString(), static_cast<int32>(Placements[Other].Side)),
							AcEditHudNameBarPlacement::Overlaps(Row, Rows[Other]));
					}
				}
			}
		}
	}
	return true;
}

#endif
