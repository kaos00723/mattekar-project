#include "AcUiHudZones.h"
#include "AcUiHudSnap.h"

#include "AcHudPanel.h"
#include "AcJumpBar.h"
#include "AcLayoutProfileStore.h"
#include "AcUiPanelRegistry.h"
#include "AcUiWindowManager.h"
#include "Components/CanvasPanelSlot.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

#include "AcHudLayoutTestViewport.h"

// ADR 0046 P4: the HUD zones, the one owner of each HUD panel's default slot. The zones are pure, so
// most of this checks their arithmetic; the last test paints a zoned panel to show the panel follows
// its zone and that a saved place wins.

namespace AcUiHudZonesTests
{
	/** The layouts the plan names: 1080p at UI Scale 1.0, 1.25 and 1.5, and 2560x1080 at 1.0. */
	const FVector2D GLayouts[] = {
		FVector2D(1920.0, 1080.0), FVector2D(1536.0, 864.0), FVector2D(2580.0, 1080.0), FVector2D(1280.0, 720.0)};

	bool Overlaps(const FBox2D& A, const FBox2D& B)
	{
		const double Tolerance = 0.01;
		return FMath::Min(A.Max.X, B.Max.X) - FMath::Max(A.Min.X, B.Min.X) > Tolerance &&
			FMath::Min(A.Max.Y, B.Max.Y) - FMath::Max(A.Min.Y, B.Min.Y) > Tolerance;
	}

	FBox2D Reserved(FName Id, const FVector2D& View, const FAcUiHudZoneOptions& Options = FAcUiHudZoneOptions())
	{
		FBox2D Rect(ForceInit);
		AcUiHudZones::FindReservedRect(Id, View, Rect, Options);
		return Rect;
	}

	/**
	 * The documented gaps: the lifted chat reaches into the fellowship (#2401), and at 720 units tall the world
	 * tooltip's zone, over the item shortcuts, reaches into the target frame's (the tooltip shows only on a hover).
	 */
	bool IsDocumentedGap(FName First, FName Second, const FVector2D& View)
	{
		const TSet<FName> Pair = {First, Second};
		if (AcUiHudZones::IsChatLifted(View) && Pair.Contains(TEXT("Chat")) && Pair.Contains(TEXT("Fellowship")))
		{
			return true;
		}
		return View.Y <= 720.0 && Pair.Contains(TEXT("WorldTooltip")) && Pair.Contains(TEXT("Target"));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcUiHudZonesDisjointTest,
	"Mattekar.UI.HudZones.DisjointInsideViewport",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcUiHudZonesDisjointTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace AcUiHudZonesTests;
	const TConstArrayView<FName> Ids = AcUiHudZones::GetZonedIds();
	for (const FVector2D& View : GLayouts)
	{
		const FString Case = FString::Printf(TEXT("%.0fx%.0f"), View.X, View.Y);
		for (int32 Index = 0; Index < Ids.Num(); ++Index)
		{
			FBox2D Rect(ForceInit);
			if (!TestTrue(Case + TEXT(" ") + Ids[Index].ToString() + TEXT(" has a zone"),
				AcUiHudZones::FindReservedRect(Ids[Index], View, Rect)))
			{
				continue;
			}
			TestTrue(FString::Printf(TEXT("%s %s is inside the viewport"), *Case, *Ids[Index].ToString()),
				Rect.Min.X >= -0.01 && Rect.Min.Y >= -0.01 && Rect.Max.X <= View.X + 0.01 && Rect.Max.Y <= View.Y + 0.01);
			for (int32 Other = Index + 1; Other < Ids.Num(); ++Other)
			{
				if (AcUiHudZones::GetHostId(Ids[Index]) == Ids[Other] || AcUiHudZones::GetHostId(Ids[Other]) == Ids[Index])
				{
					continue; // nested by design: RadarCorner checks the dot inside the radar
				}
				if (IsDocumentedGap(Ids[Index], Ids[Other], View))
				{
					continue; // checked below
				}
				TestFalse(FString::Printf(TEXT("%s: %s and %s are disjoint"), *Case, *Ids[Index].ToString(),
					*Ids[Other].ToString()), Overlaps(Rect, Reserved(Ids[Other], View)));
			}
		}
		// The window zone is the one GetDefaultWindowZone gives, a real band, and clear of every zone but
		// three: the centre-screen lines float over windows by design (F6b), the Remote Arrow (#8743) sits in it under
		// every window, and a lifted chat sits beside the band's lower part as the bottom-left chat always did at 1280x720.
		const FBox2D Zone = UAcUiWindowManager::GetDefaultWindowZone(View);
		TestTrue(Case + TEXT(": the window zone is the zones' own"),
			Zone.Min.Equals(AcUiHudZones::ComputeWindowZone(View).Min) && Zone.Max.Equals(AcUiHudZones::ComputeWindowZone(View).Max));
		TestTrue(FString::Printf(TEXT("%s: the window zone is a band (%.1f x %.1f)"), *Case, Zone.GetSize().X,
			Zone.GetSize().Y), Zone.GetSize().X > 484.0 && Zone.GetSize().Y > 400.0);
		for (const FName Id : Ids)
		{
			if (Id == FName(TEXT("Notifications")) || Id == FName(TEXT("RemoteArrow")) ||
				(Id == FName(TEXT("Chat")) && AcUiHudZones::IsChatLifted(View)))
			{
				continue;
			}
			TestFalse(FString::Printf(TEXT("%s: the window zone is clear of %s"), *Case, *Id.ToString()),
				Overlaps(Zone, Reserved(Id, View)));
		}
		// Each edge of the band is a margin from what bounds it.
		TestEqual(Case + TEXT(": the band starts a margin right of the vitals"), Zone.Min.X,
			Reserved(TEXT("Vitals"), View).Max.X + 24.0, 0.01);
		TestEqual(Case + TEXT(": and ends a margin left of the target"), Zone.Max.X,
			Reserved(TEXT("Target"), View).Min.X - 24.0, 0.01);
		// It keeps the bottom it had while the item shortcuts were a 72-unit row of the cluster (they moved no window), less
		// the 12 units the action bar's zone grew by (#8836), which moved no window either.
		TestEqual(Case + TEXT(": and a margin above where the cluster's top was"), Zone.Max.Y,
			Reserved(TEXT("JumpBar"), View).Min.Y - 60.0 - 24.0, 0.01);
		// #2190: the pinned effects sit a column gap under the effects indicator, as wide.
		const FBox2D Effects = Reserved(TEXT("Effects"), View);
		const FBox2D Pins = Reserved(TEXT("EffectPins"), View);
		TestTrue(Case + TEXT(": the pinned effects sit under the effects indicator"),
			FMath::IsNearlyEqual(Pins.Min.Y, Effects.Max.Y + 8.0, 0.01) && FMath::IsNearlyEqual(Pins.Min.X, Effects.Min.X, 0.01) &&
			FMath::IsNearlyEqual(Pins.GetSize().X, 260.0, 0.01) && FMath::IsNearlyEqual(Pins.GetSize().Y, 32.0, 0.01));
		// Decision 4b(a)'s gap closed once the item shortcuts left the cluster: the lifted chat sits lower and clears the row.
		TestFalse(Case + TEXT(": the chat is clear of the pinned effects"), Overlaps(Reserved(TEXT("Chat"), View), Pins));
		// #2401: the fellowship sits a column gap under the pinned effects, as wide; the lifted chat reaches into it too.
		const FBox2D Fellowship = Reserved(TEXT("Fellowship"), View);
		TestTrue(Case + TEXT(": the fellowship sits under the pinned effects"),
			FMath::IsNearlyEqual(Fellowship.Min.Y, Pins.Max.Y + 8.0, 0.01) && FMath::IsNearlyEqual(Fellowship.Min.X, Pins.Min.X, 0.01) &&
			FMath::IsNearlyEqual(Fellowship.GetSize().X, 260.0, 0.01));
		TestEqual(Case + TEXT(": the chat overlaps the fellowship only where it is lifted"),
			Overlaps(Reserved(TEXT("Chat"), View), Fellowship), AcUiHudZones::IsChatLifted(View));
		// The other documented gap: only at 720 units tall does the world tooltip's zone reach into the target frame's.
		TestEqual(Case + TEXT(": the world tooltip's zone reaches into the target's only at 720 tall"),
			Overlaps(Reserved(TEXT("WorldTooltip"), View), Reserved(TEXT("Target"), View)), View.Y <= 720.0);
	}
	// 1080p at UI Scale 1.0 (decision 2 of #2202): 1239 x 912 before the cluster stacked, 1139 x 762 while
	// the target frame was the shipped skin's 420, 1239 x 762 with the native frame's 320 (#2211), 1239 x 784
	// once the item shortcuts lost their header line (P4-4, #2217); kept when they moved bottom-right.
	const FBox2D Full = UAcUiWindowManager::GetDefaultWindowZone(FVector2D(1920.0, 1080.0));
	TestTrue(FString::Printf(TEXT("at 1920x1080 the zone is 312.8..1552 x 24..808 (%.1f..%.1f x %.1f..%.1f)"),
		Full.Min.X, Full.Max.X, Full.Min.Y, Full.Max.Y),
		Full.Min.Equals(FVector2D(312.8, 24.0), 0.01) && Full.Max.Equals(FVector2D(1552.0, 808.0), 0.01));
	return true;
}

// #2402: the vitals' Horizontal row. At the four layouts every zone stays inside the viewport and disjoint from the
// others (but the documented chat/pins gap at 1280x720); the row is 96 tall, 426 wide where that fits a column gap left
// of the notifications and as wide as fits where not (312.8 at 1280x720); the effects indicator and the pinned effects
// stack under it as under the stacked vitals; the window zone stays the stacked column's band (a HUD option never
// moves a window), so the row's right end reaches into its top-left corner (at most 142 x 99 units, at 1920 wide);
// and the home zones a drag snaps to follow the row.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcUiHudZonesVitalsRowTest,
	"Mattekar.UI.HudZones.VitalsHorizontalRow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcUiHudZonesVitalsRowTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace AcUiHudZonesTests;
	FAcUiHudZoneOptions Row;
	Row.bVitalsHorizontal = true;
	const TConstArrayView<FName> Ids = AcUiHudZones::GetZonedIds();
	for (const FVector2D& View : GLayouts)
	{
		const FString Case = FString::Printf(TEXT("%.0fx%.0f"), View.X, View.Y);
		for (int32 Index = 0; Index < Ids.Num(); ++Index)
		{
			const FBox2D Rect = Reserved(Ids[Index], View, Row);
			TestTrue(FString::Printf(TEXT("%s %s is inside the viewport"), *Case, *Ids[Index].ToString()),
				Rect.Min.X >= -0.01 && Rect.Min.Y >= -0.01 && Rect.Max.X <= View.X + 0.01 && Rect.Max.Y <= View.Y + 0.01);
			for (int32 Other = Index + 1; Other < Ids.Num(); ++Other)
			{
				if (AcUiHudZones::GetHostId(Ids[Index]) == Ids[Other] || AcUiHudZones::GetHostId(Ids[Other]) == Ids[Index] ||
					IsDocumentedGap(Ids[Index], Ids[Other], View))
				{
					continue;
				}
				TestFalse(FString::Printf(TEXT("%s: %s and %s are disjoint"), *Case, *Ids[Index].ToString(), *Ids[Other].ToString()),
					Overlaps(Rect, Reserved(Ids[Other], View, Row)));
			}
		}
		const FBox2D Vitals = Reserved(TEXT("Vitals"), View, Row);
		const FBox2D Stacked = Reserved(TEXT("Vitals"), View);
		TestTrue(Case + TEXT(": the row starts where the stacked vitals do"), Vitals.Min.Equals(Stacked.Min, 0.01));
		TestEqual(Case + TEXT(": it is 96 tall"), Vitals.GetSize().Y, 96.0, 0.01);
		TestEqual(Case + TEXT(": 426 wide, or as wide as fits"), Vitals.GetSize().X,
			View.X == 1280.0 ? 312.8 : 426.0, 0.01);
		TestTrue(Case + TEXT(": a column gap left of the notifications"),
			Vitals.Max.X <= Reserved(TEXT("Notifications"), View).Min.X - 8.0 + 0.01);
		const FBox2D Effects = Reserved(TEXT("Effects"), View, Row);
		const FBox2D Pins = Reserved(TEXT("EffectPins"), View, Row);
		TestTrue(Case + TEXT(": the effects indicator sits a column gap under the row"),
			FMath::IsNearlyEqual(Effects.Min.Y, Vitals.Max.Y + 8.0, 0.01) && FMath::IsNearlyEqual(Effects.Min.X, Vitals.Min.X, 0.01));
		TestTrue(Case + TEXT(": the column moved up by what the row saves"),
			FMath::IsNearlyEqual(Reserved(TEXT("Effects"), View).Min.Y - Effects.Min.Y, Stacked.GetSize().Y - 96.0, 0.01));
		TestTrue(Case + TEXT(": the pins under it"), FMath::IsNearlyEqual(Pins.Min.Y, Effects.Max.Y + 8.0, 0.01));
		TestTrue(Case + TEXT(": the fellowship under them (#2401)"),
			FMath::IsNearlyEqual(Reserved(TEXT("Fellowship"), View, Row).Min.Y, Pins.Max.Y + 8.0, 0.01));
		TestTrue(Case + TEXT(": no other zone moves"), Reserved(TEXT("Radar"), View, Row) == Reserved(TEXT("Radar"), View) &&
			Reserved(TEXT("Chat"), View, Row) == Reserved(TEXT("Chat"), View));
		// The documented gap: the band is the stacked column's; the row reaches into its top-left corner only.
		const FBox2D Zone = AcUiHudZones::ComputeWindowZone(View);
		TestTrue(Case + TEXT(": the window zone is the stacked column's band"), Zone.Min.X == Stacked.Max.X + 24.0);
		TestTrue(FString::Printf(TEXT("%s: the row reaches into the band's top-left corner only (%.1f x %.1f)"), *Case,
			FMath::Max(0.0, Vitals.Max.X - Zone.Min.X), FMath::Max(0.0, Vitals.Max.Y - Zone.Min.Y)),
			Vitals.Max.X - Zone.Min.X < 150.0 && Vitals.Max.Y - Zone.Min.Y < 100.0);
		// Snapping's home zones follow the row.
		FVector2D Home;
		TestTrue(Case + TEXT(": the indicator's home is under the row"),
			AcUiHudSnap::FindHomeTopLeft(TEXT("Effects"), FVector2D(260.0, 28.0), View, Home, Row) && Home.Equals(Effects.Min, 0.01));
	}
	return true;
}

// #2454: the vitals' Compact style, stacked and in the row. At the four layouts every zone stays inside the viewport and
// disjoint from the others (but the documented gaps of the lifted chat at 1280x720); the vitals' zone is as wide as the
// Standard one for its layout and shorter; the player column under it moves up by what Compact saves; the window zone
// stays the stacked column's band; and at 1280x720 the narrow rule still lifts the chat, which Compact never moves.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcUiHudZonesVitalsCompactTest,
	"Mattekar.UI.HudZones.VitalsCompact",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcUiHudZonesVitalsCompactTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace AcUiHudZonesTests;
	const TConstArrayView<FName> Ids = AcUiHudZones::GetZonedIds();
	for (const bool bHorizontal : {false, true})
	{
		FAcUiHudZoneOptions Standard;
		Standard.bVitalsHorizontal = bHorizontal;
		FAcUiHudZoneOptions Compact = Standard;
		Compact.bVitalsCompact = true;
		for (const FVector2D& View : GLayouts)
		{
			const FString Case = FString::Printf(TEXT("%s %.0fx%.0f"), bHorizontal ? TEXT("Compact row") : TEXT("Compact column"),
				View.X, View.Y);
			for (int32 Index = 0; Index < Ids.Num(); ++Index)
			{
				const FBox2D Rect = Reserved(Ids[Index], View, Compact);
				TestTrue(FString::Printf(TEXT("%s %s is inside the viewport"), *Case, *Ids[Index].ToString()),
					Rect.Min.X >= -0.01 && Rect.Min.Y >= -0.01 && Rect.Max.X <= View.X + 0.01 && Rect.Max.Y <= View.Y + 0.01);
				for (int32 Other = Index + 1; Other < Ids.Num(); ++Other)
				{
					if (AcUiHudZones::GetHostId(Ids[Index]) == Ids[Other] || AcUiHudZones::GetHostId(Ids[Other]) == Ids[Index] ||
						IsDocumentedGap(Ids[Index], Ids[Other], View))
					{
						continue;
					}
					TestFalse(FString::Printf(TEXT("%s: %s and %s are disjoint"), *Case, *Ids[Index].ToString(),
						*Ids[Other].ToString()), Overlaps(Rect, Reserved(Ids[Other], View, Compact)));
				}
			}
			const FBox2D Vitals = Reserved(TEXT("Vitals"), View, Compact);
			const FBox2D StandardVitals = Reserved(TEXT("Vitals"), View, Standard);
			TestTrue(Case + TEXT(": the vitals start where the Standard ones do, as wide"),
				Vitals.Min.Equals(StandardVitals.Min, 0.01) && FMath::IsNearlyEqual(Vitals.GetSize().X, StandardVitals.GetSize().X, 0.01));
			TestTrue(FString::Printf(TEXT("%s: and shorter (%.1f, Standard %.1f)"), *Case, Vitals.GetSize().Y,
				StandardVitals.GetSize().Y), Vitals.GetSize().Y < StandardVitals.GetSize().Y);
			const FBox2D Effects = Reserved(TEXT("Effects"), View, Compact);
			TestTrue(Case + TEXT(": the effects indicator sits a column gap under them"),
				FMath::IsNearlyEqual(Effects.Min.Y, Vitals.Max.Y + 8.0, 0.01) && FMath::IsNearlyEqual(Effects.Min.X, Vitals.Min.X, 0.01));
			const double Saved = StandardVitals.GetSize().Y - Vitals.GetSize().Y;
			for (const TCHAR* Below : {TEXT("Effects"), TEXT("EffectPins"), TEXT("Fellowship")})
			{
				TestEqual(FString::Printf(TEXT("%s: %s moved up by what Compact saves"), *Case, Below),
					Reserved(Below, View, Standard).Min.Y - Reserved(Below, View, Compact).Min.Y, Saved, 0.01);
			}
			for (const TCHAR* Kept : {TEXT("Radar"), TEXT("Target"), TEXT("Chat"), TEXT("Notifications"), TEXT("ActionBar")})
			{
				TestTrue(FString::Printf(TEXT("%s: %s does not move"), *Case, Kept),
					Reserved(Kept, View, Compact) == Reserved(Kept, View));
			}
			TestTrue(Case + TEXT(": the window zone is the stacked column's band"),
				AcUiHudZones::ComputeWindowZone(View).Min.X == Reserved(TEXT("Vitals"), View).Max.X + 24.0);
			FVector2D Home;
			TestTrue(Case + TEXT(": the indicator's snap home follows"),
				AcUiHudSnap::FindHomeTopLeft(TEXT("Effects"), FVector2D(260.0, 28.0), View, Home, Compact) &&
				Home.Equals(Effects.Min, 0.01));
		}
		// The narrow rule at 1280x720: the chat is lifted above the combat cluster as with the Standard vitals, and the
		// lifted chat still reaches into the fellowship (the documented gap) wherever Compact puts it.
		const FVector2D Narrow(1280.0, 720.0);
		TestTrue(TEXT("1280x720: the chat is lifted"), AcUiHudZones::IsChatLifted(Narrow));
		TestTrue(TEXT("1280x720: the lifted chat is where the Standard vitals have it"),
			Reserved(TEXT("Chat"), Narrow, Compact) == Reserved(TEXT("Chat"), Narrow));
		TestTrue(TEXT("1280x720: the lifted chat reaches into the fellowship (documented)"),
			Overlaps(Reserved(TEXT("Chat"), Narrow, Compact), Reserved(TEXT("Fellowship"), Narrow, Compact)));
	}
	return true;
}

// #2248: the link status dot sits in the empty top-right corner of the radar's square (its surface, the frame's top
// 280 x 280 with the HUD locked): inside it, clear of the round plate (radius 140, its centre the square's) and of
// the compass letters riding inside the rim, on every layout. The zones carry no Text Scale: the radar's square is
// its fixed-size surface (LinkStatus.PanelInZone paints both at Text Scale 1.0 and 1.5).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcUiHudZonesRadarCornerTest,
	"Mattekar.UI.HudZones.LinkStatusInRadarCorner",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcUiHudZonesRadarCornerTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace AcUiHudZonesTests;
	TestEqual(TEXT("the dot's host is the radar"), AcUiHudZones::GetHostId(TEXT("LinkStatus")), FName(TEXT("Radar")));
	TestTrue(TEXT("no other zone has one"), AcUiHudZones::GetHostId(TEXT("Radar")).IsNone() &&
		AcUiHudZones::GetHostId(TEXT("Target")).IsNone());
	for (const FVector2D& View : GLayouts)
	{
		const FString Case = FString::Printf(TEXT("%.0fx%.0f"), View.X, View.Y);
		const FBox2D Radar = Reserved(TEXT("Radar"), View);
		const FBox2D Dot = Reserved(TEXT("LinkStatus"), View);
		const double Side = Radar.GetSize().X;
		const FBox2D Square(Radar.Min, Radar.Min + FVector2D(Side, Side));
		TestTrue(FString::Printf(TEXT("%s: the dot (%.1f,%.1f) is inside the radar's square (%.1f,%.1f %.0f)"), *Case,
			Dot.Min.X, Dot.Min.Y, Square.Min.X, Square.Min.Y, Side), Square.IsInsideOrOn(Dot.Min) && Square.IsInsideOrOn(Dot.Max));
		TestTrue(Case + TEXT(": in its top-right corner"), Square.Max.X - Dot.Max.X <= 4.0 && Dot.Min.Y - Square.Min.Y <= 4.0);
		const FVector2D Centre = Square.GetCenter();
		const FVector2D Nearest(FMath::Clamp(Centre.X, Dot.Min.X, Dot.Max.X), FMath::Clamp(Centre.Y, Dot.Min.Y, Dot.Max.Y));
		const double Clearance = FVector2D::Distance(Centre, Nearest) - Side * 0.5;
		TestTrue(FString::Printf(TEXT("%s: clear of the round plate's rim by %.1f"), *Case, Clearance), Clearance >= 12.0);
		TestTrue(Case + TEXT(": the grip, unlocked, ends short of it"),
			Radar.Max.X - AcUiHudZones::GetRadarCornerReserve() <= Dot.Min.X - 2.0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcUiHudZonesNarrowRuleTest,
	"Mattekar.UI.HudZones.NarrowRule",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcUiHudZonesNarrowRuleTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace AcUiHudZonesTests;
	const auto Centre = [](double Width) { return AcUiHudZones::GetClusterCentre(FVector2D(Width, 864.0)); };
	TestEqual(TEXT("at 1920 the cluster is centred"), Centre(1920.0), 960.0, 0.01);
	TestEqual(TEXT("at 2580 too"), Centre(2580.0), 1290.0, 0.01);
	TestEqual(TEXT("at 1600 it slides right, clear of the chat"), Centre(1600.0), 822.0, 0.01);
	// 1584 is the narrowest the chat and the bottom-right stack (the 362-wide item shortcuts over the menu bar, the
	// user's call of 2026-11-16) both fit beside the cluster; it was 1531 while the shortcuts were in the cluster and
	// only the menu bar (309 wide then) bounded it. 1080p at UI Scale 1.25 (1536) now lifts the chat (accepted).
	const FVector2D Fits(1584.0, 864.0);
	const FVector2D Lifts(1583.0, 864.0);
	TestFalse(TEXT("at 1584 the chat stays in its corner"), AcUiHudZones::IsChatLifted(Fits));
	TestEqual(TEXT("with the cluster between it and the stack"), Centre(1584.0), 822.0, 0.01);
	TestTrue(TEXT("at 1583 the chat lifts"), AcUiHudZones::IsChatLifted(Lifts));
	TestEqual(TEXT("and the cluster centres again"), Centre(1583.0), 791.5, 0.01);
	TestTrue(TEXT("at 1536 (1080p at UI Scale 1.25) the chat lifts"), AcUiHudZones::IsChatLifted(FVector2D(1536.0, 864.0)));
	TestEqual(TEXT("and the cluster is centred"), Centre(1536.0), 768.0, 0.01);
	for (const FVector2D& View : {Fits, Lifts, FVector2D(1536.0, 864.0), FVector2D(1280.0, 720.0)})
	{
		const FString Case = FString::Printf(TEXT("%.0f"), View.X);
		const FBox2D Chat = Reserved(TEXT("Chat"), View);
		for (const FName Id : {FName(TEXT("ActionBar")), FName(TEXT("JumpBar"))})
		{
			TestFalse(Case + TEXT(": the chat is clear of ") + Id.ToString(), Overlaps(Chat, Reserved(Id, View)));
			for (const FName Corner : {FName(TEXT("MenuBar")), FName(TEXT("ItemShortcuts"))})
			{
				TestFalse(Case + TEXT(": ") + Corner.ToString() + TEXT(" is clear of ") + Id.ToString(),
					Overlaps(Reserved(Corner, View), Reserved(Id, View)));
			}
		}
	}
	TestTrue(TEXT("lifted, the chat sits above the jump meter"),
		Reserved(TEXT("Chat"), Lifts).Max.Y <= Reserved(TEXT("JumpBar"), Lifts).Min.Y - 8.0 + 0.01);
	TestTrue(TEXT("and clear of the player column above it at 1280x720"),
		!Overlaps(Reserved(TEXT("Chat"), FVector2D(1280.0, 720.0)), Reserved(TEXT("Effects"), FVector2D(1280.0, 720.0))));
	// #8764: at 1146 the cluster is as far right as the stack allows at the margin; under it the stack lifts above the
	// cluster (it used to stay, and the cluster ran over the item shortcuts under 1130 and the menu bar under 1116).
	const auto Hits = [](const TCHAR* Corner, double Width)
	{
		const FVector2D View(Width, 720.0);
		return AcUiHudZonesTests::Overlaps(AcUiHudZonesTests::Reserved(TEXT("ActionBar"), View),
			AcUiHudZonesTests::Reserved(Corner, View));
	};
	TestEqual(TEXT("at 1146 the cluster is as far right as the stack allows"), AcUiHudZones::GetClusterCentre(
		FVector2D(1146.0, 720.0)), 384.0, 0.01);
	TestFalse(TEXT("at 1146 the stack stays in its corner"), AcUiHudZones::IsCornerLifted(FVector2D(1146.0, 720.0)));
	TestTrue(TEXT("at 1145 it lifts"), AcUiHudZones::IsCornerLifted(FVector2D(1145.0, 720.0)));
	TestEqual(TEXT("and the cluster centres under it"), AcUiHudZones::GetClusterCentre(FVector2D(1145.0, 720.0)), 572.5, 0.01);
	for (const double Width : {1145.0, 1129.0, 1115.0, 1024.0, 961.0})
	{
		TestFalse(FString::Printf(TEXT("at %.0f the cluster clears the item shortcuts"), Width), Hits(TEXT("ItemShortcuts"), Width));
		TestFalse(FString::Printf(TEXT("at %.0f and the menu bar"), Width), Hits(TEXT("MenuBar"), Width));
		const FVector2D Narrow(Width, 720.0);
		TestTrue(FString::Printf(TEXT("at %.0f the menu bar sits a column gap over the jump meter"), Width),
			FMath::IsNearlyEqual(Reserved(TEXT("JumpBar"), Narrow).Min.Y - Reserved(TEXT("MenuBar"), Narrow).Max.Y, 8.0, 0.01));
	}
	// #8836: an action bar drawn past its zone (Text Scale 1.5) lifts the jump meter, and the lifted chat and stack with it.
	FAcUiHudZoneOptions Tall;
	Tall.ActionBarExtentAbove = 40.0;
	for (const FVector2D& Narrow : {FVector2D(1536.0, 864.0), FVector2D(1145.0, 720.0), FVector2D(961.0, 721.0)})
	{
		const FString Case = FString::Printf(TEXT("%.0fx%.0f, bar 40 past its zone"), Narrow.X, Narrow.Y);
		const FBox2D Jump = Reserved(TEXT("JumpBar"), Narrow, Tall);
		TestEqual(Case + TEXT(": the jump meter rises with the bar"), Reserved(TEXT("JumpBar"), Narrow).Min.Y - Jump.Min.Y,
			40.0, 0.01);
		TestTrue(Case + TEXT(": the lifted chat stays a column gap over the jump meter"),
			Reserved(TEXT("Chat"), Narrow, Tall).Max.Y <= Jump.Min.Y - 8.0 + 0.01);
		if (AcUiHudZones::IsCornerLifted(Narrow))
		{
			TestTrue(Case + TEXT(": the lifted menu bar too"),
				FMath::IsNearlyEqual(Jump.Min.Y - Reserved(TEXT("MenuBar"), Narrow, Tall).Max.Y, 8.0, 0.01));
			TestFalse(Case + TEXT(": the item shortcuts are clear of it"),
				Overlaps(Reserved(TEXT("ItemShortcuts"), Narrow, Tall), Jump));
		}
	}
	// The cluster stacks: the jump meter over the action bar, centred together. The bottom-right stack: the item
	// shortcuts a column gap over the menu bar, the world tooltip's zone a column gap over them, right-aligned.
	const FVector2D View(1920.0, 1080.0);
	TestEqual(TEXT("the jump meter sits a cluster gap over the action bar"),
		Reserved(TEXT("ActionBar"), View).Min.Y - Reserved(TEXT("JumpBar"), View).Max.Y, 6.0, 0.01);
	TestEqual(TEXT("the jump meter is as wide as the action bar"), Reserved(TEXT("JumpBar"), View).GetSize().X,
		Reserved(TEXT("ActionBar"), View).GetSize().X, 0.01);
	const FBox2D MenuBar = Reserved(TEXT("MenuBar"), View);
	const FBox2D Shortcuts = Reserved(TEXT("ItemShortcuts"), View);
	const FBox2D Tooltip = Reserved(TEXT("WorldTooltip"), View);
	TestEqual(TEXT("the item shortcuts sit a column gap over the menu bar"), MenuBar.Min.Y - Shortcuts.Max.Y, 8.0, 0.01);
	TestEqual(TEXT("right-aligned with it"), Shortcuts.Max.X, MenuBar.Max.X, 0.01);
	TestEqual(TEXT("the world tooltip's zone a column gap over them"), Shortcuts.Min.Y - Tooltip.Max.Y, 8.0, 0.01);
	TestEqual(TEXT("right-aligned too"), Tooltip.Max.X, MenuBar.Max.X, 0.01);
	return true;
}

// #8764: the small envelopes players reach with a raised UI Scale (1024x768 and 1280x720 at 1.25 and 1.5): every zone
// inside the viewport and disjoint from the others but for what only shows for a moment over them (the world tooltip
// on a hover, the frameless centre-screen lines) and the lifted chat's documented reach into the fellowship.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcUiHudZonesSmallEnvelopeTest,
	"Mattekar.UI.HudZones.SmallEnvelope",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcUiHudZonesSmallEnvelopeTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace AcUiHudZonesTests;
	const FName Momentary[] = {TEXT("WorldTooltip"), TEXT("Notifications")};
	const auto IsAllowed = [&Momentary](FName First, FName Second, const FVector2D& View)
	{
		if (AcUiHudZones::GetHostId(First) == Second || AcUiHudZones::GetHostId(Second) == First)
		{
			return true;
		}
		if (AcUiHudZones::IsChatLifted(View) && TSet<FName>({First, Second}).Includes(TSet<FName>({TEXT("Chat"),
			TEXT("Fellowship")})))
		{
			return true;
		}
		for (const FName Id : Momentary)
		{
			if (First == Id || Second == Id)
			{
				return true;
			}
		}
		return false;
	};
	const TConstArrayView<FName> Ids = AcUiHudZones::GetZonedIds();
	// 1024x768 and 1280x720 at UI Scale 1.25 and 1.5, in layout units.
	for (const FVector2D& View : {FVector2D(960.8, 720.6), FVector2D(1152.9, 864.7), FVector2D(1281.3, 720.7),
		FVector2D(1537.5, 864.9)})
	{
		const FString Case = FString::Printf(TEXT("%.1fx%.1f"), View.X, View.Y);
		for (int32 Index = 0; Index < Ids.Num(); ++Index)
		{
			const FBox2D Rect = Reserved(Ids[Index], View);
			TestTrue(FString::Printf(TEXT("%s %s is inside the viewport"), *Case, *Ids[Index].ToString()),
				Rect.Min.X >= -0.01 && Rect.Min.Y >= -0.01 && Rect.Max.X <= View.X + 0.01 && Rect.Max.Y <= View.Y + 0.01);
			for (int32 Other = Index + 1; Other < Ids.Num(); ++Other)
			{
				if (!IsAllowed(Ids[Index], Ids[Other], View))
				{
					TestFalse(FString::Printf(TEXT("%s: %s and %s are disjoint"), *Case, *Ids[Index].ToString(),
						*Ids[Other].ToString()), Overlaps(Rect, Reserved(Ids[Other], View)));
				}
			}
		}
		// The momentary ones never cover the always-shown bands at the bottom.
		for (const FName Id : Momentary)
		{
			for (const FName Band : {FName(TEXT("Chat")), FName(TEXT("ActionBar")), FName(TEXT("JumpBar")),
				FName(TEXT("ItemShortcuts")), FName(TEXT("MenuBar")), FName(TEXT("Experience"))})
			{
				TestFalse(FString::Printf(TEXT("%s: %s is clear of %s"), *Case, *Id.ToString(), *Band.ToString()),
					Overlaps(Reserved(Id, View), Reserved(Band, View)));
			}
		}
	}
	// 1024x768 at UI Scale 1.5: the stack lifts above the cluster, beside the lifted chat, and the target sits left of
	// the radar at the top; at 1024x768 at 1.25 neither moves.
	const FVector2D Small(960.8, 720.6);
	TestTrue(TEXT("961x721: the chat lifts"), AcUiHudZones::IsChatLifted(Small));
	TestTrue(TEXT("the bottom-right stack lifts"), AcUiHudZones::IsCornerLifted(Small));
	TestTrue(TEXT("the target sits beside the radar"), AcUiHudZones::IsTargetBesideRadar(Small));
	const FBox2D Radar = Reserved(TEXT("Radar"), Small);
	const FBox2D Target = Reserved(TEXT("Target"), Small);
	TestTrue(TEXT("a column gap left of it, its top on the radar's"),
		FMath::IsNearlyEqual(Radar.Min.X - Target.Max.X, 8.0, 0.01) && FMath::IsNearlyEqual(Target.Min.Y, Radar.Min.Y, 0.01));
	TestTrue(TEXT("the chat and the lifted stack sit side by side over the cluster"),
		Reserved(TEXT("Chat"), Small).Max.X < Reserved(TEXT("ItemShortcuts"), Small).Min.X &&
		FMath::IsNearlyEqual(Reserved(TEXT("Chat"), Small).Max.Y, Reserved(TEXT("MenuBar"), Small).Max.Y, 0.01));
	TestEqual(TEXT("the cluster is centred"), Reserved(TEXT("ActionBar"), Small).GetCenter().X, Small.X * 0.5, 0.01);
	// #8743: the Remote Arrow sits under the top row (the target beside the radar there too), centred where the chat
	// leaves it room; at 1024x768 it moves right of the lifted chat, still clear of the radar.
	for (const FVector2D& View : {Small, FVector2D(1281.3, 720.7), FVector2D(1024.0, 768.0), FVector2D(1920.0, 1080.0)})
	{
		const FBox2D Arrow = Reserved(TEXT("RemoteArrow"), View);
		TestTrue(FString::Printf(TEXT("%.0f wide: under the centre-screen lines and the target"), View.X),
			Arrow.Min.Y >= Reserved(TEXT("Notifications"), View).Max.Y + 8.0 - 0.01 &&
			!Overlaps(Arrow, Reserved(TEXT("Target"), View)));
		TestTrue(FString::Printf(TEXT("%.0f wide: clear of the chat and the radar"), View.X),
			!Overlaps(Arrow, Reserved(TEXT("Chat"), View)) && !Overlaps(Arrow, Reserved(TEXT("Radar"), View)));
		if (View.X >= 1280.0)
		{
			TestEqual(FString::Printf(TEXT("%.0f wide: centred"), View.X), Arrow.GetCenter().X, View.X * 0.5, 0.01);
		}
	}
	// A radar grown 220 units left of its zone (a wide compass ring) leaves no room beside the lifted chat at 961 wide:
	// the arrow keeps a column gap clear of the radar and reaches into the chat instead (the cross-review's f2).
	FAcUiHudZoneOptions WideRing;
	WideRing.RadarExtentLeft = 220.0;
	const FBox2D Squeezed = Reserved(TEXT("RemoteArrow"), Small, WideRing);
	TestTrue(FString::Printf(TEXT("961 wide, wide ring: the arrow ends a column gap left of the radar (%.1f)"), Squeezed.Max.X),
		Squeezed.Max.X <= Small.X - 24.0 - 280.0 - 220.0 - 8.0 + 0.01);
	TestTrue(TEXT("961 wide, wide ring: and stays on the screen"), Squeezed.Min.X >= 0.0);
	// The element's Size scales the whole radar about its zone's corner: a 280-wide panel at 150% reaches 140 left
	// and 158 below its zone, and the arrow stays a column gap clear of it (the cross-review's f2, turn 3).
	TestEqual(TEXT("a radar the zone's size at 100% reaches nowhere past it"),
		AcUiHudZones::GetRadarExtents(280.0, 0.0, 1.0), FVector2D(0.0, 0.0));
	FAcUiHudZoneOptions Scaled;
	const FVector2D ScaledReach = AcUiHudZones::GetRadarExtents(280.0, 0.0, 1.5);
	TestEqual(TEXT("at 150% it reaches 140 left and 158 below"), ScaledReach, FVector2D(140.0, 158.0));
	Scaled.RadarExtentLeft = ScaledReach.X;
	Scaled.RadarExtentBelow = ScaledReach.Y;
	const FBox2D BesideScaled = Reserved(TEXT("RemoteArrow"), Small, Scaled);
	TestTrue(FString::Printf(TEXT("961 wide, radar at 150%%: the arrow ends a column gap left of it (%.1f)"), BesideScaled.Max.X),
		BesideScaled.Max.X <= Small.X - 24.0 - 280.0 * 1.5 - 8.0 + 0.01);
	// The largest ring (500) at 150% leaves no room left of the radar at 961 wide: the arrow and the target keep to
	// the screen and overlap it, defaults the player moves in Edit HUD (the cross-review's f3).
	FAcUiHudZoneOptions Largest;
	const FVector2D LargestReach = AcUiHudZones::GetRadarExtents(500.0, 220.0, 1.5);
	Largest.RadarExtentLeft = LargestReach.X;
	Largest.RadarExtentBelow = LargestReach.Y;
	for (const FName Id : {FName(TEXT("RemoteArrow")), FName(TEXT("Target"))})
	{
		const FBox2D Kept = Reserved(Id, Small, Largest);
		TestTrue(FString::Printf(TEXT("961 wide, largest radar at 150%%: %s stays on the screen (%.1f..%.1f)"),
			*Id.ToString(), Kept.Min.X, Kept.Max.X), Kept.Min.X >= 24.0 - 0.01 && Kept.Max.X <= Small.X - 24.0 + 0.01);
	}
	for (const FVector2D& View : {FVector2D(1152.9, 864.7), FVector2D(1281.3, 720.7)})
	{
		TestFalse(FString::Printf(TEXT("%.0f wide: the stack keeps its corner"), View.X), AcUiHudZones::IsCornerLifted(View));
		TestFalse(FString::Printf(TEXT("%.0f wide: the target stays under the radar"), View.X),
			AcUiHudZones::IsTargetBesideRadar(View));
	}
	// Narrow but tall enough, the target stays under the radar over the lifted stack.
	const FVector2D NarrowTall(1100.0, 900.0);
	TestTrue(TEXT("1100x900: the stack lifts"), AcUiHudZones::IsCornerLifted(NarrowTall));
	TestFalse(TEXT("and the target stays under the radar"), AcUiHudZones::IsTargetBesideRadar(NarrowTall));
	TestTrue(TEXT("clear of the lifted item shortcuts"), !Overlaps(Reserved(TEXT("Target"), NarrowTall),
		Reserved(TEXT("ItemShortcuts"), NarrowTall)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcUiHudZonesReservedIdsTest,
	"Mattekar.UI.HudZones.ReservedIds",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcUiHudZonesReservedIdsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	int32 Reserved = 0;
	for (const FName Id : AcUiHudZones::GetZonedIds())
	{
		const bool bReserved = AcUiHudZones::IsReservedId(Id);
		Reserved += bReserved ? 1 : 0;
		// A reserved id gets its registry row with its widget; every other zoned id is a shipped HUD panel.
		TestEqual(FString::Printf(TEXT("%s has a registry row only once its widget exists"), *Id.ToString()),
			AcUiPanels::FindDescriptor(Id) != nullptr, !bReserved);
	}
	TestEqual(TEXT("no id is reserved (the world tooltip, the link status, the effects and the menu bar landed, #2209, #2219, #2220, #2225)"), Reserved, 0);
	FAcUiHudZoneSlot Slot;
	TestFalse(TEXT("a window has no HUD zone"), AcUiHudZones::FindSlot(TEXT("Inventory"), FVector2D(1920.0, 1080.0), Slot));
	// Notifications takes no HUD layout, so nothing re-places it: its slot must not depend on the viewport.
	FAcUiHudZoneSlot Small;
	AcUiHudZones::FindSlot(TEXT("Notifications"), FVector2D(1280.0, 720.0), Small);
	AcUiHudZones::FindSlot(TEXT("Notifications"), AcUiHudZones::GReferenceViewport, Slot);
	TestTrue(TEXT("the centre-screen lines' slot is the same on every viewport"),
		Small.Anchor == Slot.Anchor && Small.Offset == Slot.Offset && Small.Alignment == Slot.Alignment);
	// A point-anchored slot takes its zone and keeps its size; a skin that stretches its frame keeps its slot.
	UCanvasPanelSlot* PointSlot = NewObject<UCanvasPanelSlot>();
	PointSlot->SetSize(FVector2D(720.0, 34.0));
	TestTrue(TEXT("a point-anchored slot takes the zone"),
		AcUiHudZones::ApplySlot(*PointSlot, TEXT("JumpBar"), FVector2D(1536.0, 864.0)));
	TestTrue(TEXT("its anchor, offset and alignment are the zone's, its size its own"),
		PointSlot->GetAnchors().Minimum == FVector2D(0.5, 1.0) && PointSlot->GetPosition().Equals(FVector2D(0.0, -154.0), 0.01) &&
		PointSlot->GetAlignment().Equals(FVector2D(0.5, 1.0)) && PointSlot->GetSize().Equals(FVector2D(720.0, 34.0)));
	UCanvasPanelSlot* StretchedSlot = NewObject<UCanvasPanelSlot>();
	const FAnchors Stretch(0.0f, 0.0f, 1.0f, 0.0f);
	StretchedSlot->SetAnchors(Stretch);
	StretchedSlot->SetOffsets(FMargin(100.0f, 50.0f, 100.0f, 60.0f));
	TestFalse(TEXT("a stretched slot is left alone"),
		AcUiHudZones::ApplySlot(*StretchedSlot, TEXT("JumpBar"), FVector2D(1536.0, 864.0)));
	TestTrue(TEXT("its anchors and margins as authored"), StretchedSlot->GetAnchors() == Stretch &&
		StretchedSlot->GetOffsets().Left == 100.0f && StretchedSlot->GetOffsets().Right == 100.0f);
	return true;
}

// A zoned panel at its authored place follows its zone as the viewport changes; a saved place wins
// across a resize; a reset returns it to its zone. The jump meter is painted on the owned overlay.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcUiHudZonesPanelFollowsZoneTest,
	"Mattekar.UI.HudZones.PanelFollowsZone",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcUiHudZonesPanelFollowsZoneTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	if (!FApp::CanEverRender())
	{
		AddWarning(TEXT("No renderer: the painted jump meter is not measured"));
		return true;
	}
	FHudLayoutTestViewport Viewport;
	UAcUiWindowManager* WindowManager = NewObject<UAcUiWindowManager>();
	UAcJumpBarWidget* JumpBar = CreateWidget<UAcJumpBarWidget>(Viewport.World, UAcJumpBarWidget::StaticClass());
	if (!TestNotNull(TEXT("the jump meter is created"), JumpBar))
	{
		return false;
	}
	ON_SCOPE_EXIT
	{
		JumpBar->RemoveFromParent();
	};
	WindowManager->Present(JumpBar);
	JumpBar->SetChargeState(true, 0.5f);
	const auto Measure = [this, &Viewport, JumpBar](const FIntPoint& Size, FBox2D& OutRect)
	{
		PaintHudLayoutTestViewport(Viewport, Size);
		PaintHudLayoutTestViewport(Viewport, Size);
		const FAcHudPanelLayoutFacts Facts = JumpBar->MeasureLayoutFacts();
		OutRect = Facts.LiveRectLocal;
		return TestTrue(FString::Printf(TEXT("%dx%d: the jump meter is laid out"), Size.X, Size.Y),
			Facts.bHasLiveRect && Facts.LiveParentSize.Equals(FVector2D(Size), 0.5));
	};
	const auto ExpectZone = [this](const FString& Label, const FBox2D& Rect, const FIntPoint& Size)
	{
		const FBox2D Zone = AcUiHudZonesTests::Reserved(TEXT("JumpBar"), FVector2D(Size));
		TestTrue(FString::Printf(TEXT("%s: at its zone (%.1f,%.1f %.1fx%.1f; zone %.1f,%.1f)"), *Label, Rect.Min.X, Rect.Min.Y,
			Rect.GetSize().X, Rect.GetSize().Y, Zone.Min.X, Zone.Min.Y),
			Rect.Min.Equals(Zone.Min, 0.5) && Rect.Max.Equals(Zone.Max, 0.5));
	};
	const FIntPoint Full(1920, 1080);
	const FIntPoint Narrow(1600, 900);
	FBox2D Rect(ForceInit);
	if (!Measure(Full, Rect))
	{
		return false;
	}
	ExpectZone(TEXT("1920x1080"), Rect, Full);
	TestEqual(TEXT("1920x1080: centred"), Rect.GetCenter().X, 960.0, 0.5);
	if (!Measure(Narrow, Rect))
	{
		return false;
	}
	ExpectZone(TEXT("1600x900"), Rect, Narrow);
	TestEqual(TEXT("1600x900: slid right, clear of the chat"), Rect.GetCenter().X, 822.0, 0.5);

	// A saved place wins, on every viewport.
	FAcLayoutEntry Saved;
	Saved.bHasAnchor = true;
	Saved.Anchor = FVector2D(0.25, 0.5);
	JumpBar->ApplyLayoutEntry(&Saved);
	for (const FIntPoint& Size : {Full, Narrow})
	{
		if (!Measure(Size, Rect))
		{
			return false;
		}
		TestTrue(FString::Printf(TEXT("%dx%d: the saved place wins (centre %.1f,%.1f)"), Size.X, Size.Y, Rect.GetCenter().X,
			Rect.GetCenter().Y), Rect.GetCenter().Equals(Saved.Anchor * FVector2D(Size), 0.5));
	}
	// A reset (no entry) returns it to its zone.
	JumpBar->ApplyLayoutEntry(nullptr);
	if (!Measure(Narrow, Rect))
	{
		return false;
	}
	ExpectZone(TEXT("reset at 1600x900"), Rect, Narrow);
	return true;
}

#endif
