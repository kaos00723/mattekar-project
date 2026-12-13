#include "Util/AcSeasonVegetation.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcBiomeDressingMaterial.h"
#include "AcSandstoneVariation.h"

#include "Misc/AutomationTest.h"

// ADR 0062 / #7915: winter vegetation eligibility -- the terrain cover at a plant's root and which plants respond.

static uint16 TerrainWordOfType(uint8 Type)
{
	return static_cast<uint16>(Type << 2);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSeasonVegetationRootCoverTest,
	"Mattekar.Seasons.Vegetation.RootCover",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSeasonVegetationRootCoverTest::RunTest(const FString&)
{
	constexpr int32 Dimension = 9;
	constexpr float CellSize = 24.0f;
	// Grassland (full cover) everywhere except column X = 1, which is yellow sand (none).
	TArray<uint16> Words;
	Words.Init(TerrainWordOfType(1), Dimension * Dimension);
	for (int32 Y = 0; Y < Dimension; ++Y)
	{
		Words[1 * Dimension + Y] = TerrainWordOfType(10);
	}
	// A road bit and scene bits do not change the type.
	Words[5 * Dimension + 5] |= 0x3u | (0x1Fu << 11);

	TestEqual(TEXT("on a grassland vertex"), AcSeasonVegetation::RootCover(Words, Dimension, CellSize, 0.0, 0.0),
		1.0f);
	TestEqual(TEXT("on a sand vertex"), AcSeasonVegetation::RootCover(Words, Dimension, CellSize, 24.0, 48.0),
		0.0f);
	TestTrue(TEXT("a quarter of the way from grass to sand"), FMath::IsNearlyEqual(
		AcSeasonVegetation::RootCover(Words, Dimension, CellSize, 6.0, 30.0), 0.75f, 1.0e-4f));
	TestTrue(TEXT("halfway from sand back to grass"), FMath::IsNearlyEqual(
		AcSeasonVegetation::RootCover(Words, Dimension, CellSize, 36.0, 10.0), 0.5f, 1.0e-4f));
	TestEqual(TEXT("road and scene bits keep the type"),
		AcSeasonVegetation::RootCover(Words, Dimension, CellSize, 120.0, 120.0), 1.0f);
	TestEqual(TEXT("the far block edge clamps to its last vertex"),
		AcSeasonVegetation::RootCover(Words, Dimension, CellSize, 192.0, 192.0), 1.0f);
	TestEqual(TEXT("past the block clamps too"),
		AcSeasonVegetation::RootCover(Words, Dimension, CellSize, 400.0, -5.0), 1.0f);

	Words[8 * Dimension + 8] = TerrainWordOfType(15); // existing snow: today's systems own it
	TestEqual(TEXT("existing snow terrain takes no seasonal cover"),
		AcSeasonVegetation::RootCover(Words, Dimension, CellSize, 192.0, 192.0), 0.0f);
	Words[0] = TerrainWordOfType(7); // packed dirt: partial cover
	TestEqual(TEXT("dirt takes partial cover"), AcSeasonVegetation::RootCover(Words, Dimension, CellSize, 0.0, 0.0),
		0.5f);

	TestEqual(TEXT("a malformed grid fails dry"),
		AcSeasonVegetation::RootCover(TArray<uint16>{1, 2, 3}, Dimension, CellSize, 0.0, 0.0), 0.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSeasonVegetationResponseTest,
	"Mattekar.Seasons.Vegetation.Response",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSeasonVegetationResponseTest::RunTest(const FString&)
{
	// A conifer, the wind broadleaf, a leaf-atlas broadleaf, the small twin's alias, a wetland tree, a bush, the
	// large green wetland tree and the Sho apple tree (#7943), the world fern.
	for (const uint32 Model : {0x020002DAu, 0x02000246u, 0x02000240u, 0x020002DCu, 0x020012FDu, 0x020007A3u,
		0x020003EEu, 0x02000322u, 0x02001064u})
	{
		TestTrue(FString::Printf(TEXT("%08X responds to winter"), Model),
			AcSeasonVegetation::IsWinterResponsiveScenery(Model));
		// Scenery float 2 carries either the sandstone seed or the winter cover, never both.
		TestFalse(FString::Printf(TEXT("%08X is not a sandstone model"), Model),
			AcSandstoneVariation::IsSupported(Model));
	}
	TestFalse(TEXT("a snow-laden fir keeps its authored snow"),
		AcSeasonVegetation::IsWinterResponsiveScenery(0x020003A4));
	TestFalse(TEXT("a giant mushroom has no winter look"),
		AcSeasonVegetation::IsWinterResponsiveScenery(0x02000B38));
	TestFalse(TEXT("the fern beside the boulder keeps float 2 for its stone"),
		AcSeasonVegetation::IsWinterResponsiveScenery(0x02001065));

	TestTrue(TEXT("short grass straws"),
		ResolveBiomeWinterRole(TEXT("species/short-grass-dense")) == EAcBiomeWinterRole::Grass);
	TestTrue(TEXT("Holtburg fine grass straws"),
		ResolveBiomeWinterRole(TEXT("species/holtburg-fine-grass")) == EAcBiomeWinterRole::Grass);
	TestTrue(TEXT("white flowers are culled"),
		ResolveBiomeWinterRole(TEXT("species/holtburg-white-flowers")) == EAcBiomeWinterRole::Flower);
	TestTrue(TEXT("ferns die back"),
		ResolveBiomeWinterRole(TEXT("species/forest-tall-fern")) == EAcBiomeWinterRole::Herb);
	TestTrue(TEXT("woody scrub stays dormant"),
		ResolveBiomeWinterRole(TEXT("species/desert-scrub")) == EAcBiomeWinterRole::DormantLeaf);
	TestTrue(TEXT("stones keep their look"),
		ResolveBiomeWinterRole(TEXT("species/forest-moss-rock")) == EAcBiomeWinterRole::None);
	return true;
}

#endif
