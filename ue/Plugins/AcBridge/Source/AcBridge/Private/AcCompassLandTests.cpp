#include "AcCompassLand.h"
#include "AcRadarAcui.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcCompassLandScaleTest,
	"Mattekar.UI.Radar.Compass.Land.Scale",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcCompassLandScaleTest::RunTest(const FString& Parameters)
{
	// compass.md: 5 m between lines up to 200 m across, 10 m up to 500 m, 25 m up to 1,000 m.
	TestEqual(TEXT("first zoom"), AcCompassLand::ContourSpacingMeters(195.0), 5.0);
	TestEqual(TEXT("200 m is still 5"), AcCompassLand::ContourSpacingMeters(200.0), 5.0);
	TestEqual(TEXT("past 200 m"), AcCompassLand::ContourSpacingMeters(250.0), 10.0);
	TestEqual(TEXT("500 m is still 10"), AcCompassLand::ContourSpacingMeters(500.0), 10.0);
	TestEqual(TEXT("past 500 m"), AcCompassLand::ContourSpacingMeters(1000.0), 25.0);

	// A level-L tile is 128 texels over 192 * 2^L m: the coarsest still as fine as the screen.
	TestEqual(TEXT("closer than a landblock tile's texels: the finest"), AcCompassLand::TileLevelFor(2.0), 0);
	TestEqual(TEXT("exactly a landblock tile's"), AcCompassLand::TileLevelFor(128.0 / 192.0), 0);
	TestEqual(TEXT("half that: two landblocks a tile"), AcCompassLand::TileLevelFor(64.0 / 192.0), 1);
	TestEqual(TEXT("just under half: still one level up"), AcCompassLand::TileLevelFor(60.0 / 192.0), 1);
	TestEqual(TEXT("far out: the world tile"), AcCompassLand::TileLevelFor(0.0001), 8);
	TestEqual(TEXT("nonsense scale"), AcCompassLand::TileLevelFor(0.0), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcCompassLandContourTest,
	"Mattekar.UI.Radar.Compass.Land.Contours",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcCompassLandContourTest::RunTest(const FString& Parameters)
{
	using AcCompassLand::FContourSegment;
	// A face rising from 1 m to 29 m along x crosses the lines at 5, 10, 15, 20 and 25 m; 25 (the fifth) is heavier.
	TArray<FContourSegment> Lines;
	AcCompassLand::ContourTriangle(FVector3f(0.0f, 0.0f, 1.0f), FVector3f(28.0f, 0.0f, 29.0f),
		FVector3f(0.0f, 24.0f, 1.0f), 5.0, Lines);
	TestEqual(TEXT("five lines"), Lines.Num(), 5);
	int32 Index = 0;
	for (const FContourSegment& Line : Lines)
	{
		Index += Line.bIndex ? 1 : 0;
		// The height runs with x alone: each line is straight up the face, at x = height - 1.
		TestTrue(TEXT("a line runs north-south"), FMath::IsNearlyEqual(Line.A.X, Line.B.X, 0.001f));
	}
	TestEqual(TEXT("one index line"), Index, 1);
	TestTrue(TEXT("the 25 m line is the index one"), Lines.ContainsByPredicate([](const FContourSegment& Line)
		{
			return Line.bIndex && FMath::IsNearlyEqual(Line.A.X, 24.0f, 0.001f);
		}));

	// Two faces sharing an edge meet on it, so a line runs on unbroken.
	TArray<FContourSegment> Left;
	TArray<FContourSegment> Right;
	// The 5 m line crosses their shared diagonal, (0, 0) at 0 m to (24, 24) at 9 m, at five ninths along it.
	AcCompassLand::ContourTriangle(FVector3f(0.0f, 0.0f, 0.0f), FVector3f(24.0f, 0.0f, 2.0f),
		FVector3f(24.0f, 24.0f, 9.0f), 5.0, Left);
	AcCompassLand::ContourTriangle(FVector3f(0.0f, 0.0f, 0.0f), FVector3f(24.0f, 24.0f, 9.0f),
		FVector3f(0.0f, 24.0f, 3.0f), 5.0, Right);
	if (TestEqual(TEXT("one line through each face"), Left.Num(), 1) && TestEqual(TEXT("and the other"), Right.Num(), 1))
	{
		const FVector2f Shared[] = { Left[0].A, Left[0].B };
		const bool bMeets = Shared[0].Equals(Right[0].A, 0.001f) || Shared[0].Equals(Right[0].B, 0.001f) ||
			Shared[1].Equals(Right[0].A, 0.001f) || Shared[1].Equals(Right[0].B, 0.001f);
		TestTrue(TEXT("the line crosses the shared edge at one point"), bMeets);
	}

	TArray<FContourSegment> Flat;
	AcCompassLand::ContourTriangle(FVector3f(0.0f, 0.0f, 10.0f), FVector3f(24.0f, 0.0f, 10.0f),
		FVector3f(0.0f, 24.0f, 10.0f), 5.0, Flat);
	TestEqual(TEXT("flat ground on a line draws none"), Flat.Num(), 0);
	AcCompassLand::ContourTriangle(FVector3f(0.0f, 0.0f, 0.0f), FVector3f(24.0f, 0.0f, 30.0f),
		FVector3f(0.0f, 24.0f, 0.0f), 0.0, Flat);
	TestEqual(TEXT("no spacing draws none"), Flat.Num(), 0);
	return true;
}

/** A test world: a landblock's vertices from a height function, with a type for each and some blocks unknown. */
struct FAcCompassTestTerrain
{
	TFunction<float(uint32, int32, int32)> HeightMeters = [](uint32, int32, int32) { return 50.0f; };
	TFunction<uint8(uint32, int32, int32)> Type = [](uint32, int32, int32) { return static_cast<uint8>(2); };
	TSet<uint32> Missing;
	int32 Calls = 0;

	bool operator()(uint32 Landblock, int32 X, int32 Y, float& OutHeightCm, uint8& OutType)
	{
		++Calls;
		if (Missing.Contains(Landblock))
		{
			return false;
		}
		OutHeightCm = HeightMeters(Landblock, X, Y) * 100.0f;
		OutType = Type(Landblock, X, Y);
		return true;
	}
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcCompassLandBlockTest,
	"Mattekar.UI.Radar.Compass.Land.Block",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcCompassLandBlockTest::RunTest(const FString& Parameters)
{
	FAcCompassTestTerrain Terrain;
	AcCompassLand::FBlock Block;
	TestTrue(TEXT("flat grass builds"), AcCompassLand::BuildBlock(0x7F7F, 5.0, Terrain, Block));
	TestFalse(TEXT("flat grass is not sea"), Block.bWholeWater);
	TestEqual(TEXT("nothing steep"), Block.SteepTriangles.Num(), 0);

	// compass.md: steeper than the game's walkable limit (up component under 0.6641741, about 48.4 degrees) is red.
	// 30 m up each 24 m cell east is 51 degrees; 20 m is 40.
	Terrain.HeightMeters = [](uint32, int32 X, int32) { return 30.0f * X; };
	TestTrue(TEXT("a cliff builds"), AcCompassLand::BuildBlock(0x7F7F, 5.0, Terrain, Block));
	TestEqual(TEXT("every face of the cliff is steep"), Block.SteepTriangles.Num(), 8 * 8 * 2 * 3);
	TestTrue(TEXT("the cliff has height lines"), Block.Contours.Num() > 0);
	Terrain.HeightMeters = [](uint32, int32 X, int32) { return 20.0f * X; };
	TestTrue(TEXT("a slope builds"), AcCompassLand::BuildBlock(0x7F7F, 5.0, Terrain, Block));
	TestEqual(TEXT("a walkable slope is not"), Block.SteepTriangles.Num(), 0);

	// Open sea: a landblock whose 81 corners are all water types 16 to 20.
	Terrain.HeightMeters = [](uint32, int32, int32) { return 0.0f; };
	Terrain.Type = [](uint32, int32 X, int32 Y) { return static_cast<uint8>(16 + (X + Y) % 5); };
	TestTrue(TEXT("sea builds"), AcCompassLand::BuildBlock(0x7F7F, 5.0, Terrain, Block));
	TestTrue(TEXT("open sea is impassable"), Block.bWholeWater);
	Terrain.Type = [](uint32, int32 X, int32 Y) { return static_cast<uint8>(X == 4 && Y == 4 ? 2 : 17); };
	TestTrue(TEXT("an islet builds"), AcCompassLand::BuildBlock(0x7F7F, 5.0, Terrain, Block));
	TestFalse(TEXT("one dry corner is not open sea"), Block.bWholeWater);

	Terrain.Missing.Add(0x7F7F);
	TestFalse(TEXT("an unknown landblock builds nothing"), AcCompassLand::BuildBlock(0x7F7F, 5.0, Terrain, Block));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcCompassLandCacheTest,
	"Mattekar.UI.Radar.Compass.Land.Cache",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcCompassLandCacheTest::RunTest(const FString& Parameters)
{
	using AcCompassLand::LandblockMeters;
	FAcCompassTestTerrain Terrain;
	Terrain.Missing.Add(0x8080);
	AcCompassLand::FTerrainCache Cache;
	TMap<uint32, uint64> Stamps;
	auto Stamp = [&Stamps](uint32 Landblock) { return Stamps.FindRef(Landblock); };
	// The middle of landblock 0x7F7F with 100 m round it: that block and its eight neighbours.
	const FVector2D Middle(127.5 * LandblockMeters, 127.5 * LandblockMeters);
	Cache.Update(Middle, 100.0, 5.0, Terrain, Stamp);
	TestEqual(TEXT("the blocks the disc reaches, but the unknown one"), Cache.GetBlockCount(), 8);
	TestNotNull(TEXT("the character's"), Cache.FindBlock(0x7F7F));
	TestNull(TEXT("the unknown one"), Cache.FindBlock(0x8080));

	const int32 Before = Terrain.Calls;
	Terrain.Missing.Reset();
	Cache.Update(Middle, 100.0, 5.0, Terrain, Stamp);
	TestEqual(TEXT("known blocks are kept"), Cache.GetBlockCount(), 9);
	TestEqual(TEXT("only the block not known before is read"), Terrain.Calls - Before, 81);

	Cache.Update(Middle, 100.0, 10.0, Terrain, Stamp);
	TestEqual(TEXT("a new spacing rebuilds every block"), Terrain.Calls - Before, 81 + 9 * 81);
	Terrain.Missing.Add(0x7F7F);
	Cache.Update(Middle, 100.0, 10.0, Terrain, Stamp);
	TestEqual(TEXT("a built block is not read again"), Terrain.Calls - Before, 81 + 9 * 81);
	TestNotNull(TEXT("and stays while the source no longer has it"), Cache.FindBlock(0x7F7F));
	Terrain.Missing.Reset();
	Stamps.Add(0x7F7F, 7);
	Cache.Update(Middle, 100.0, 10.0, Terrain, Stamp);
	TestEqual(TEXT("new terrain under one block rebuilds that block alone"), Terrain.Calls - Before, 81 + 10 * 81);

	// Walking two landblocks east: what fell behind goes, the blocks ahead come.
	Cache.Update(Middle + FVector2D(2.0 * LandblockMeters, 0.0), 100.0, 10.0, Terrain, Stamp);
	TestNull(TEXT("a block well behind goes"), Cache.FindBlock(0x7E7F));
	TestNotNull(TEXT("the new one comes"), Cache.FindBlock(0x827F));
	// The world's last landblock row and column (0xFF) are terrain too.
	Cache.Update(FVector2D(255.5 * LandblockMeters, 255.5 * LandblockMeters), 50.0, 10.0, Terrain, Stamp);
	TestNotNull(TEXT("the north-east corner block"), Cache.FindBlock(0xFFFF));
	Cache.Reset();
	TestEqual(TEXT("reset empties it"), Cache.GetBlockCount(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcCompassRingGemsTest,
	"Mattekar.UI.Radar.Compass.RingGems",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcCompassRingGemsTest::RunTest(const FString& Parameters)
{
	// compass.md: on the band's middle, 38 apart along it; Remote Arrow at NW, Lock Interface toward W, Find Target
	// toward N. A 273 ring: outer radius 135.5, the band's middle 128 from the centre.
	const float Diameter = 273.0f;
	const FVector2f Centre(136.5f, 136.5f);
	const FVector2f RemoteArrow = AcRadarAcui::RingGemCentre(Diameter, 0);
	const FVector2f Lock = AcRadarAcui::RingGemCentre(Diameter, -1);
	const FVector2f FindTarget = AcRadarAcui::RingGemCentre(Diameter, 1);
	const float Diagonal = 128.0f / FMath::Sqrt(2.0f);
	TestTrue(TEXT("Remote Arrow at NW"), RemoteArrow.Equals(Centre + FVector2f(-Diagonal, -Diagonal), 0.01f));
	for (const FVector2f& Gem : { RemoteArrow, Lock, FindTarget })
	{
		TestTrue(TEXT("on the band's middle"), FMath::IsNearlyEqual(FVector2f::Distance(Gem, Centre), 128.0f, 0.01f));
	}
	TestTrue(TEXT("Lock Interface toward W (lower and further left)"), Lock.X < RemoteArrow.X && Lock.Y > RemoteArrow.Y);
	TestTrue(TEXT("Find Target toward N (higher and to the right)"),
		FindTarget.X > RemoteArrow.X && FindTarget.Y < RemoteArrow.Y);
	// 38 along the arc is a chord a hair shorter.
	const float Chord = 2.0f * 128.0f * FMath::Sin(0.5f * 38.0f / 128.0f);
	TestTrue(TEXT("38 apart along the band"), FMath::IsNearlyEqual(FVector2f::Distance(Lock, RemoteArrow), Chord, 0.01f) &&
		FMath::IsNearlyEqual(FVector2f::Distance(FindTarget, RemoteArrow), Chord, 0.01f));
	// A bigger ring keeps the spacing: the gems are a fixed size, only the map grows.
	const FVector2f Wide = AcRadarAcui::RingGemCentre(400.0f, 1) - AcRadarAcui::RingGemCentre(400.0f, 0);
	TestTrue(TEXT("still 38 apart on a 400 ring"), FMath::IsNearlyEqual(Wide.Size(),
		2.0f * 191.5f * FMath::Sin(0.5f * 38.0f / 191.5f), 0.01f));
	return true;
}

#endif
