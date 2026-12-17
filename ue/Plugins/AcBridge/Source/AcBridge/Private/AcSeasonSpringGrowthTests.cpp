// #8026: Spring's growth stage (AcSeasonSpringStage) and the per-species windows, run on the CPU from the same
// AcSeasonCover.ush the shaders include.

#include "HAL/Platform.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcSeasonCover.ush"
#include "AcSpringMeadow.ush"
#include "Util/AcAutumnGround.h"
#include "Util/AcSeasonVegetation.h"
#include "Util/AcSpringAridity.h"

#include "Misc/AutomationTest.h"

// The anchor sites, as in the Winter site-cover test: absolute AC north and ground height in metres.
struct FAcSpringAnchor
{
	const TCHAR* Name;
	float NorthM;
	float HeightM;
	float Stage;
};

static const FAcSpringAnchor SpringAnchors[] = {
	{TEXT("Shoushi"), 16419.0f, 20.0f, 1.00f},
	{TEXT("Rithwic"), 27070.0f, 22.0f, 0.85f},
	{TEXT("Holtburg"), 34723.0f, 66.0f, 0.50f},
	{TEXT("Stonehold"), 40946.0f, 78.0f, 0.22f},
	{TEXT("the E234 pass"), 10080.0f, 158.0f, 0.10f},
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSeasonSpringStageTest,
	"Mattekar.Seasons.Spring.GrowthStage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSeasonSpringStageTest::RunTest(const FString&)
{
	for (const FAcSpringAnchor& Anchor : SpringAnchors)
	{
		const float Stage = AcSeasonSpringStage(Anchor.NorthM, Anchor.HeightM);
		TestNearlyEqual(FString::Printf(TEXT("%s's stage"), Anchor.Name), Stage, Anchor.Stage, 0.02f);
		// A root, a ground pixel and a far vertex at the same place read it from the same absolute metres.
		TestEqual(FString::Printf(TEXT("%s from an absolute UE position"), Anchor.Name),
			AcSeasonSpringStageAtUe(-Anchor.NorthM * 100.0f, Anchor.HeightM * 100.0f), Stage);
	}
	TestEqual(TEXT("the far south is full late spring"), AcSeasonSpringStage(0.0f, 0.0f), 1.0f);
	TestEqual(TEXT("the deep-snow ceiling is still winter's end"), AcSeasonSpringStageFromScale(AcSeasonAlpineLoad), 0.0f);
	TestTrue(TEXT("the southern pass is far behind the lowland below it"),
		AcSeasonSpringStage(10080.0f, 158.0f) < 0.2f && AcSeasonSpringStage(10080.0f, 20.0f) == 1.0f);

	// Descending in the site scale: never greener where winter would lie deeper.
	float Previous = AcSeasonSpringStageFromScale(0.40f);
	for (float Scale = 0.40f; Scale <= 1.40f; Scale += 0.001f)
	{
		const float Stage = AcSeasonSpringStageFromScale(Scale);
		if (Stage > Previous + 1.0e-6f)
		{
			AddError(FString::Printf(TEXT("the stage rises at scale %.3f"), Scale));
			break;
		}
		Previous = Stage;
	}

	// Continuous in absolute metres, so landblock (192 m) boundaries never show a seam: a metre north never moves the
	// stage by more than a small slope, at a lowland height and on the climb to the passes.
	for (const float HeightM : {20.0f, 140.0f})
	{
		float Last = AcSeasonSpringStage(0.0f, HeightM);
		float Steepest = 0.0f;
		for (float NorthM = 1.0f; NorthM <= 255.0f * 192.0f; NorthM += 1.0f)
		{
			const float Stage = AcSeasonSpringStage(NorthM, HeightM);
			Steepest = FMath::Max(Steepest, FMath::Abs(Stage - Last));
			Last = Stage;
		}
		TestTrue(FString::Printf(TEXT("no seam north to south at %.0f m (steepest %.5f per metre)"), HeightM, Steepest),
			Steepest < 0.001f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSeasonSpringSpeciesTest,
	"Mattekar.Seasons.Spring.SpeciesWindows",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSeasonSpringSpeciesTest::RunTest(const FString&)
{
	const float Broadleaf = AC_SPRING_SPECIES_BROADLEAF;
	const float Apple = AC_SPRING_SPECIES_APPLE;
	const float Meadow = AC_SPRING_SPECIES_MEADOW;
	const float Flowers = AC_SPRING_SPECIES_FLOWERS;
	const float Shoushi = AcSeasonSpringStage(16419.0f, 20.0f);
	const float Holtburg = AcSeasonSpringStage(34723.0f, 66.0f);
	const float Pass = AcSeasonSpringStage(10080.0f, 158.0f);

	// Shoushi: late apple bloom at its peak while the earlier species are in full leaf.
	TestEqual(TEXT("Shoushi's broadleaves are in full leaf"), AcSeasonSpringLeaf(Broadleaf, Shoushi), 1.0f);
	TestEqual(TEXT("Shoushi's apples are at peak bloom"), AcSeasonSpringBloom(Apple, Shoushi), 1.0f);
	const float AppleLeaf = AcSeasonSpringLeaf(Apple, Shoushi);
	TestTrue(FString::Printf(TEXT("apple pigment is still developing at peak bloom (%.2f)"), AppleLeaf),
		AppleLeaf >= 0.55f && AppleLeaf <= 0.70f);

	// Holtburg: half-open leaf and green pasture, the apples not yet in flower.
	const float HoltburgLeaf = AcSeasonSpringLeaf(Broadleaf, Holtburg);
	TestTrue(TEXT("Holtburg's leaf is half open"), HoltburgLeaf > 0.35f && HoltburgLeaf < 0.65f);
	TestTrue(TEXT("Holtburg's pasture is mostly green"), AcSeasonSpringLeaf(Meadow, Holtburg) > 0.7f);
	TestEqual(TEXT("Holtburg's apples have not flowered"), AcSeasonSpringBloom(Apple, Holtburg), 0.0f);

	// The high pass: young foliage, the meadow barely turning.
	TestTrue(TEXT("the pass's broadleaves have young pigment"), AcSeasonSpringLeaf(Broadleaf, Pass) < 0.05f);
	TestTrue(TEXT("the pass's meadow has little new growth"), AcSeasonSpringLeaf(Meadow, Pass) < 0.15f);
	TestEqual(TEXT("nothing blooms on the pass"), AcSeasonSpringBloom(Flowers, Pass), 0.0f);

	// A species without a blossom never blooms, and an out-of-range species reads the nearest one.
	for (float Stage = 0.0f; Stage <= 1.0f; Stage += 0.05f)
	{
		if (AcSeasonSpringBloom(Broadleaf, Stage) != 0.0f || AcSeasonSpringBloom(Meadow, Stage) != 0.0f)
		{
			AddError(FString::Printf(TEXT("a species without blossom blooms at stage %.2f"), Stage));
		}
	}
	TestEqual(TEXT("a negative species reads the first"), AcSeasonSpringLeaf(-3.0f, Holtburg),
		AcSeasonSpringLeaf(Broadleaf, Holtburg));
	TestEqual(TEXT("a species past the table reads the last"), AcSeasonSpringBloom(99.0f, Shoushi),
		AcSeasonSpringBloom(Flowers, Shoushi));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSeasonSpringAridTest,
	"Mattekar.Seasons.Spring.AridGround",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSeasonSpringAridTest::RunTest(const FString&)
{
	using namespace AcSpringAridity;
	// Counting reads the type bits of the block's own 8 x 8 vertices: sand, then grass, then sea.
	TArray<uint16> Terrain;
	Terrain.Init(1 << 2, 81);
	for (int32 Y = 0; Y < 8; ++Y)
	{
		Terrain[0 * 9 + Y] = 10 << 2;
		Terrain[1 * 9 + Y] = 18 << 2;
	}
	Terrain[8 * 9 + 0] = 10 << 2; // the far column belongs to the neighbour
	const FBlockGround Counted = CountBlock(Terrain, 9);
	TestEqual(TEXT("one column of eight is sand"), Counted.Sand, 0.125f);
	Terrain[2 * 9 + 0] = 13 << 2;
	TestEqual(TEXT("sedimentary rock is counted apart from sand"), CountBlock(Terrain, 9).Sedimentary, 1.0f / 64.0f);
	TestEqual(TEXT("one column of eight is sea"), Counted.Land, 0.875f);

	// A synthetic world: desert west of x = 20 with a grass town block at (10, 10); temperate grass east of it; the
	// sea south of y = 40 in the east, behind a one-block sand beach at y = 40.
	const auto Ground = [](int32 X, int32 Y)
	{
		if (X < 20)
		{
			return X == 10 && Y == 10 ? FBlockGround{0.0f, 1.0f} : FBlockGround{1.0f, 1.0f};
		}
		if (Y < 40)
		{
			return Y < 30 ? FBlockGround{0.0f, 1.0f} : FBlockGround{0.0f, 0.0f};
		}
		return Y == 40 ? FBlockGround{1.0f, 1.0f} : FBlockGround{0.0f, 1.0f};
	};
	const auto Block = [&Ground](int32 X, int32 Y) { return BlockValue(X, Y, Ground); };
	TestEqual(TEXT("a grass town inside the desert is arid"), Block(10, 10), 1.0f);
	// Aphus Lassel has grassy shores with enough sand to look arid.
	// Check the shared near/far/placement mask at the strongest overlap.
	TestEqual(TEXT("Aphus coast stays tropical"), AcAutumnGround::OpenAt(243.5 * BlockMeters, 113.5 * BlockMeters), 0.0f);
	TestEqual(TEXT("Vesayen stays tropical"), AcAutumnGround::OpenAt(246.5 * BlockMeters, 30.5 * BlockMeters), 0.0f);
	TestEqual(TEXT("Yaraq permits oasis grass"), AcAutumnGround::OpenAt(125.5 * BlockMeters, 99.5 * BlockMeters), 1.0f);
	const auto Oasis = [&](double East)
	{
		const float Meadow = AcSeasonVegetation::RootValue(Terrain, 9, 24.0f, East, 48.0, AcSpringMeadowType);
		return AcOasisGrass(Block(10, 10), Meadow);
	};
	TestEqual(TEXT("sand stays dry inside the same block"), Oasis(0), 0.0f);
	TestEqual(TEXT("water keeps the sheltered climate"), Oasis(24), 0.0f);
	TestEqual(TEXT("grass recovers the full spring flush"), Oasis(48), 1.0f);
	TestTrue(TEXT("roots blend across the margin"), Oasis(36) > 0.0f && Oasis(36) < 1.0f);
	TestEqual(TEXT("packed earth stays clear"), AcOasisGrass(1.0f, AcSpringMeadowType(7)), 0.0f);
	TestEqual(TEXT("a tropical meadow without desert is unchanged"), AcOasisGrass(0.0f, 1.0f), 0.0f);
	TestEqual(TEXT("the oasis floor never reduces existing snow"), AcOasisWinter(0.6f, Oasis(48)), 0.6f);
	const float Load = AcOasisWinter(0.0f, Oasis(48));
	TestTrue(TEXT("oasis snow settles in pockets but leaves exposed grass"),
		AcSeasonCoverFromBreakup(Load, 0.0f) > 0.5f && AcSeasonCoverFromBreakup(Load, 0.6f) == 0.0f);
	TestTrue(TEXT("only a partial autumn turn"), AcOasisAutumn(0.0f, Oasis(48)) > 0.0f &&
		AcOasisAutumn(0.0f, Oasis(48)) < 1.0f);
	// #8577: the desert's fringe, past the temperate exposure's falloff but short of the oasis ramp, still yellows.
	for (const float Arid : {0.3f, 0.4f, 0.5f, 1.0f})
	{
		TestTrue(TEXT("arid-fringe grass keeps half the Autumn turn"),
			AcOasisAutumn(AcAutumnExposure(Arid), AcOasisGrass(Arid, 1.0f)) >= 0.5f);
	}
	TestEqual(TEXT("temperate grass is not"), Block(30, 10), 0.0f);
	TestEqual(TEXT("the meadow two blocks behind a beach strip keeps its full green-up"),
		Sample(32.5 * BlockMeters, 42.5 * BlockMeters, Block), 0.0f);

	// #8576: sedimentary rock is desert ground only near the desert's sand. A synthetic world: sand west of x = 20,
	// a rocky rim of sedimentary rock over x = 20..39 (Al-Jalima, Khayyaban), temperate grass, then from x = 100 a
	// sedimentary conifer highland with no sand anywhere near (the Direlands, 0x3074).
	const auto Rocky = [](int32 X, int32)
	{
		if (X < 20)
		{
			return FBlockGround{1.0f, 1.0f, 0.0f};
		}
		return X < 40 || X >= 100 ? FBlockGround{0.0f, 1.0f, 1.0f} : FBlockGround{0.0f, 1.0f, 0.0f};
	};
	const auto RockyBlock = [&Rocky](int32 X, int32 Y) { return BlockValue(X, Y, Rocky); };
	TestEqual(TEXT("the desert's rocky rim beside the sand is arid"), RockyBlock(22, 0), 1.0f);
	TestEqual(TEXT("so is rock a few blocks from the sand"), RockyBlock(25, 0), 1.0f);
	TestEqual(TEXT("rock out of the sand's reach is not"), RockyBlock(30, 0), 0.0f);
	TestEqual(TEXT("a sedimentary highland far from any sand takes the temperate seasons"), RockyBlock(120, 0), 0.0f);
	TestEqual(TEXT("no sand at all: the rock is not desert rock"), DesertRock(120, 0, Rocky), 0.0f);
	TestEqual(TEXT("rock beside the sand is all desert rock"), DesertRock(22, 0, Rocky), 1.0f);
	for (double Y = 0.0; Y < 4.0; Y += 0.37)
	{
		const double EdgeM = 26.0 * BlockMeters;
		const float West = Sample(EdgeM - 1.0e-4, Y * BlockMeters, RockyBlock);
		const float East = Sample(EdgeM + 1.0e-4, Y * BlockMeters, RockyBlock);
		if (FMath::Abs(West - East) > 1.0e-3f)
		{
			AddError(FString::Printf(TEXT("a seam where the rock leaves the sand's reach: %.4f against %.4f"), West, East));
			break;
		}
	}

	// No seam: the field is continuous across a landblock edge, where each side reads its own block's corners.
	for (double Y = 5.0; Y < 15.0; Y += 0.37)
	{
		const double EdgeM = 20.0 * BlockMeters;
		const float West = Sample(EdgeM - 1.0e-4, Y * BlockMeters, Block);
		const float East = Sample(EdgeM + 1.0e-4, Y * BlockMeters, Block);
		if (FMath::Abs(West - East) > 1.0e-3f)
		{
			AddError(FString::Printf(TEXT("a seam at the desert edge, y %.2f: %.4f against %.4f"), Y, West, East));
			break;
		}
	}

	// The meadow keeps all of its green-up off arid ground, exactly, and only a trace or a faint tip flush on it.
	for (float Tip = 0.0f; Tip <= 1.0f; Tip += 0.25f)
	{
		TestEqual(FString::Printf(TEXT("non-arid ground keeps everything at tip %.2f"), Tip),
			AcSeasonSpringAridMeadow(0.0f, Tip), 1.0f);
	}
	TestNearlyEqual(TEXT("arid turf keeps a trace"), AcSeasonSpringAridMeadow(1.0f, 0.0f), 0.10f, 1.0e-6f);
	TestNearlyEqual(TEXT("arid blade tips keep a faint flush"), AcSeasonSpringAridMeadow(1.0f, 1.0f), 0.40f, 1.0e-6f);

	// A DAT overlay that changes a block's ground forgets every cached value whose window read it, and only those.
	TArray<float> Cached;
	Cached.Init(0.5f, AcSpringAridity::BlocksPerSide * AcSpringAridity::BlocksPerSide);
	AcSpringAridity::ForgetAround(Cached, 0, 100);
	const auto CachedAt = [&Cached](int32 X, int32 Y) { return Cached[X * AcSpringAridity::BlocksPerSide + Y]; };
	TestTrue(TEXT("the changed block is forgotten"), CachedAt(0, 100) < 0.0f);
	// #8576: a block's value reads the desert-rock window too, the wider of the two.
	constexpr int32 Reach = AcSpringAridity::DesertRockRadius;
	TestTrue(TEXT("a block at the desert-rock window's edge is forgotten"), CachedAt(Reach, 100 - Reach) < 0.0f);
	TestEqual(TEXT("a block past the window keeps its value"), CachedAt(Reach + 1, 100), 0.5f);
	TestEqual(TEXT("a block past the window keeps its value (north)"), CachedAt(0, 100 + Reach + 1), 0.5f);
	return true;
}

#endif
