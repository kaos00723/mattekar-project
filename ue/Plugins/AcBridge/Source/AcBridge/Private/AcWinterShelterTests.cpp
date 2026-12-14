// #8155: Winter's climate shelter (AcWinterShelter.h): warm regions take no Winter snow, with a smooth edge.

#include "HAL/Platform.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcFarTerrainMesh.h"
#include "AcMusicNamedRegionTable.h"
#include "AcSeasonCover.ush"
#include "Util/AcWinterShelter.h"

#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcWinterShelterFieldTest,
	"Mattekar.Seasons.WinterShelter.Field",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcWinterShelterFieldTest::RunTest(const FString&)
{
	using namespace AcWinterShelter;
	// A synthetic world: a warm island over x, y 100..110 in open sea; a temperate islet two blocks off its east coast
	// at x = 113; the temperate mainland from x = 130.
	const auto Ground = [](int32 X, int32 Y)
	{
		if (X >= 100 && X <= 110 && Y >= 100 && Y <= 110)
		{
			return FBlockClimate{1.0f, 1.0f};
		}
		if ((X == 113 && Y == 105) || X >= 130)
		{
			return FBlockClimate{0.0f, 1.0f};
		}
		return FBlockClimate{};
	};
	const auto Block = [&Ground](int32 X, int32 Y) { return BlockValue(X, Y, Ground); };
	TestEqual(TEXT("the warm island's interior is sheltered"), Block(105, 105), 1.0f);
	TestEqual(TEXT("so is its coast: the sea is neutral"), Block(110, 100), 1.0f);
	TestEqual(TEXT("the mainland is not"), Block(135, 105), 0.0f);
	TestEqual(TEXT("open sea far from land reads 0"), Block(120, 50), 0.0f);
	const float Islet = Block(113, 105);
	TestTrue(TEXT("the islet beside the warm island blends between the two"), Islet > 0.0f && Islet < 1.0f);

	// Where a warm region meets temperate land on one landmass (warm west of x = 50), the shelter ramps over several
	// landblocks instead of cutting at the region's edge.
	const auto Shore = [](int32 X, int32) { return FBlockClimate{X < 50 ? 1.0f : 0.0f, 1.0f}; };
	const auto Edge = [&Shore](int32 X) { return BlockValue(X, 0, Shore); };
	TestEqual(TEXT("well inside the warm region it is full"), Edge(46), 1.0f);
	TestEqual(TEXT("well outside it is none"), Edge(53), 0.0f);
	float Steepest = 0.0f;
	for (int32 X = 44; X < 56; ++X)
	{
		Steepest = FMath::Max(Steepest, FMath::Abs(Edge(X + 1) - Edge(X)));
	}
	// A region-edge cut would step the whole way (1) in one landblock; the corner lattice then blends each step bilinearly.
	TestTrue(TEXT("no landblock step takes most of the shelter"), Steepest < 0.6f);
	TestTrue(TEXT("the edge itself is a blend"), Edge(49) > 0.5f && Edge(49) < 1.0f && Edge(50) < 0.5f && Edge(50) > 0.0f);

	TestEqual(TEXT("full shelter takes all of Winter's cover"), Apply(0.8f, 1.0f), 0.0f);
	TestEqual(TEXT("no shelter keeps it"), Apply(0.8f, 0.0f), 0.8f);
	TestEqual(TEXT("half shelter halves it"), Apply(0.8f, 0.5f), 0.4f);

	// #8138: the desert shelters a place as a warm region does, and the larger term wins, so a desert's edge eases in.
	TestEqual(TEXT("a temperate place keeps its Winter"), Combine(0.0f, 0.0f), 0.0f);
	TestEqual(TEXT("a desert town keeps no Winter snow"), Combine(0.0f, 1.0f), 1.0f);
	TestEqual(TEXT("a warm island with no sand keeps none either"), Combine(1.0f, 0.0f), 1.0f);
	TestEqual(TEXT("a desert's edge shelters part way"), Combine(0.2f, 0.6f), 0.6f);

	// The far tiles take the same shelter: grassland there carries Winter cover only where it is not sheltered.
	using namespace AcFarTerrainMesh;
	const auto Grass = [](uint32, int32, int32, float& OutHeightCm, uint8& OutType)
	{
		OutHeightCm = 2000.0f;
		OutType = 1;
		return true;
	};
	const auto Cover = [](uint8 Type) { return AcSeasonWinterCover(Type); };
	const auto None = [](double, double) { return 0.0f; };
	const auto Full = [](double, double) { return 1.0f; };
	FTileMesh Open;
	FTileMesh Sheltered;
	BuildTile(10, 22, 1ull, FBlockRect{}, Grass, Cover, None, None, Open);
	BuildTile(10, 22, 1ull, FBlockRect{}, Grass, Cover, None, Full, Sheltered);
	if (TestTrue(TEXT("both tiles build"), !Open.Colors.IsEmpty() && Open.Colors.Num() == Sheltered.Colors.Num()))
	{
		TestTrue(TEXT("open grassland carries Winter cover"), Open.Colors[0].A > 0.0f);
		TestEqual(TEXT("sheltered grassland carries none"), Sheltered.Colors[0].A, 0.0f);
		TestEqual(TEXT("sheltered grassland skips the Autumn tint"), Sheltered.AutumnMeadow[0].X, 0.0);
		TestEqual(TEXT("the Autumn shelter leaves Spring growth intact"),
			Sheltered.SpringMeadow[0].X, Open.SpringMeadow[0].X);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcWinterShelterRegionsTest,
	"Mattekar.Seasons.WinterShelter.Regions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcWinterShelterRegionsTest::RunTest(const FString&)
{
	FAcMusicNamedRegionTable Table;
	FString Error;
	if (!TestTrue(TEXT("the shipped named-region table loads"), Table.LoadShipped(Error)))
	{
		AddError(Error);
		return false;
	}
	const auto IsWarm = [&Table](uint32 Landblock) { return AcWinterShelter::IsWarmRegion(Table.Find(Landblock)); };
	// The two places from the Winter review (#8155), and Freebooter Isle in the Vesayen chain.
	TestTrue(TEXT("Aphus Lassel, 0xEA77, is warm"), IsWarm(0xEA77));
	TestTrue(TEXT("the Vesayen Isles, 0xF61E, are warm"), IsWarm(0xF61E));
	TestTrue(TEXT("Freebooter Isle, 0xF732, is warm"), IsWarm(0xF732));
	TestFalse(TEXT("Holtburg, 0xA9B4, keeps its Winter"), IsWarm(0xA9B4));
	TestFalse(TEXT("the Halaetan Isles keep their snow"),
		AcWinterShelter::IsWarmRegion(EAcMusicNamedRegion::HalaetanIsles));
	return true;
}

#endif
