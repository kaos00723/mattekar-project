#include "Util/AcWinterCap.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

// ADR 0062 / #7914: the winter cap affinity a static exterior's placement samples at stream-in.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcWinterCapTerrainAffinityTest,
	"Mattekar.Seasons.WinterCaps.TerrainAffinity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcWinterCapTerrainAffinityTest::RunTest(const FString&)
{
	constexpr uint8 Grassland = 1;
	constexpr uint8 PackedDirt = 7;
	constexpr uint8 SandYellow = 10;
	TestEqual(TEXT("grass under a grass overlay is full"), AcWinterCap::TerrainAffinity(Grassland, Grassland, 0.4f), 1.0f);
	TestEqual(TEXT("sand stays bare"), AcWinterCap::TerrainAffinity(SandYellow, SandYellow, 0.0f), 0.0f);
	TestEqual(TEXT("dirt takes a broken cap"), AcWinterCap::TerrainAffinity(PackedDirt, PackedDirt, 0.0f), 0.5f);
	TestEqual(TEXT("the overlay weight blends the two types"),
		AcWinterCap::TerrainAffinity(Grassland, SandYellow, 0.25f), 0.75f);
	TestEqual(TEXT("an out-of-range overlay weight clamps"), AcWinterCap::TerrainAffinity(Grassland, SandYellow, 2.0f), 0.0f);
	TestEqual(TEXT("a type outside the Region's 32 is bare"), AcWinterCap::TerrainAffinity(200, 200, 0.0f), 0.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcWinterCapCoverageExposureTest,
	"Mattekar.Seasons.WinterCaps.CoverageExposure",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcWinterCapCoverageExposureTest::RunTest(const FString&)
{
	// Heights quantize RoofBaseM + byte/255 * RoofRangeM: base 100 m, range 25.5 m -> 0.1 m per step.
	constexpr float BaseM = 100.0f;
	constexpr float RangeM = 25.5f;
	const uint8 LowerRoofAt105[4] = {255, 50, 0, 0};
	TestEqual(TEXT("a point under a roof is sheltered"),
		AcWinterCap::CoverageExposure(LowerRoofAt105, BaseM, RangeM, true, 103.0f), 0.0f);
	TestEqual(TEXT("an object topping its own roof proxy is open"),
		AcWinterCap::CoverageExposure(LowerRoofAt105, BaseM, RangeM, true, 105.0f), 1.0f);
	TestEqual(TEXT("within 5 cm of the roof is open"),
		AcWinterCap::CoverageExposure(LowerRoofAt105, BaseM, RangeM, true, 104.97f), 1.0f);
	const uint8 UpperRoofAt110[4] = {255, 50, 255, 100};
	TestEqual(TEXT("an upper roof shelters a point above the lower one"),
		AcWinterCap::CoverageExposure(UpperRoofAt110, BaseM, RangeM, true, 107.0f), 0.0f);
	const uint8 OutsideFootprint[4] = {0, 50, 0, 100};
	TestEqual(TEXT("outside every roof footprint is open"),
		AcWinterCap::CoverageExposure(OutsideFootprint, BaseM, RangeM, true, 101.0f), 1.0f);
	const uint8 Edge[4] = {128, 50, 0, 0};
	const float EdgeExposure = AcWinterCap::CoverageExposure(Edge, BaseM, RangeM, true, 101.0f);
	TestTrue(TEXT("a roof edge shelters partly"), EdgeExposure > 0.0f && EdgeExposure < 1.0f);
	TestEqual(TEXT("without baked heights the texel cannot shelter"),
		AcWinterCap::CoverageExposure(LowerRoofAt105, BaseM, RangeM, false, 103.0f), 1.0f);
	return true;
}

#endif
