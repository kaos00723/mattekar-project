#include "AcWorldStreamer.h"
#include "AcWorldStreamerState.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcWorldStreamerTerrainMeshRep.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcDatOutdoorTerrainTest, "AcBridge.Native.DatOutdoors.SharedTerrain",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcDatOutdoorTerrainTest::RunTest(const FString& Parameters)
{
	UAcWorldStreamer* Streamer = NewObject<UAcWorldStreamer>();
	constexpr uint32 West = 0x1234;
	constexpr uint32 East = 0x1334;
	constexpr int32 Dimension = 9;
	Streamer->State().WorldHeightTable.Init(0.0f, 256);
	Streamer->State().DatOutdoorHeightTable.Init(0.0f, 256);
	Streamer->State().DatOutdoorHeightTable[1] = 23.0f;
	Streamer->State().WorldVertexDim = Dimension;
	Streamer->State().WorldCellSizeM = 24.0f;
	FAcLandblockTerrain Installed;
	Installed.Height.Init(0, Dimension * Dimension);
	Installed.Terrain.Init(0, Dimension * Dimension);
	Streamer->State().WorldTerrain.Add(West, Installed);
	Streamer->State().WorldHeightTable[2] = 12.0f;
	Installed.Height.Init(2, Dimension * Dimension);
	Streamer->State().WorldTerrain.Add(East, Installed);
	FAcDatOutdoorBlock& Block = Streamer->State().DatOutdoorBlocks.Add(East);
	Block.Placements.AddDefaulted_GetRef().ModelId = 0x01000001;
	float Height = 0.0f;
	uint8 Type = 0;
	TestTrue(TEXT("LandBlockInfo installs placements before the height record arrives"), Streamer->BlockHasSceneObjects(East));
	TestFalse(TEXT("placements alone do not select the DAT terrain material"), Streamer->UsesDatOutdoorTerrain(East));
	TestTrue(TEXT("the installed terrain remains available while the grid is pending"),
		Streamer->GetTerrainVertex(East, 0, 5, Height, Type));
	TestEqual(TEXT("the installed terrain keeps its elevation until a usable grid arrives"), Height, 1200.0f);
	FAcLandblockTerrain& Downloaded = Block.Terrain.Emplace();
	Downloaded.Height.Init(1, Dimension * Dimension);
	Downloaded.Terrain.Init(5u << 2, Dimension * Dimension);

	TestTrue(TEXT("Original View can read the patched terrain"), Streamer->GetTerrainVertex(East, 0, 5, Height, Type));
	TestEqual(TEXT("the native Region height replaces the baked height"), Height, 2300.0f);
	TestEqual(TEXT("the patched surface type is used"), Type, static_cast<uint8>(5));
	TestTrue(TEXT("the adjacent baked block can read the shared vertex"), Streamer->GetTerrainVertex(West, 8, 5, Height, Type));
	TestEqual(TEXT("both sides of the seam use the patched height"), Height, 2300.0f);
	TestTrue(TEXT("the untouched interior is still baked"), Streamer->GetTerrainVertex(West, 7, 5, Height, Type));
	TestEqual(TEXT("the baked interior keeps its height"), Height, 0.0f);
	TArray<FVector> PavingGrid;
	if (TestTrue(TEXT("road paving reads the baked block's grid"), Streamer->GetTerrainGridPositions(West, PavingGrid)))
	{
		TestEqual(TEXT("road paving sits on the patched seam height"), PavingGrid[8 * Dimension + 5].Z, 2300.0);
		TestEqual(TEXT("road paving keeps the baked interior"), PavingGrid[7 * Dimension + 5].Z, 0.0);
	}

	AcTerrainMeshRep::FTerrainLandblockGeometry Geometry;
	if (!TestTrue(TEXT("build the plain runtime block"), Streamer->BuildTerrainLandblockGeometry(East, Geometry)))
	{
		return false;
	}
	TestEqual(TEXT("grid uses the native elevation"), Geometry.GridPositions[0].Z, 2300.0);
	TestEqual(TEXT("full grid renders two triangles per cell"), Geometry.Triangles.Num(), 8 * 8 * 6);
	TestFalse(TEXT("baked cuts are suppressed"), Geometry.bClipped);
	// A present block with an unreadable grid drops its paving and says so, once; an absent block is silent.
	constexpr uint32 Truncated = 0x1434;
	FAcLandblockTerrain Short;
	Short.Height.Init(0, 3);
	Short.Terrain.Init(0, 3);
	Streamer->State().WorldTerrain.Add(Truncated, Short);
	AddExpectedMessage(TEXT("landblock 0x1434 has terrain"), ELogVerbosity::Warning,
		EAutomationExpectedMessageFlags::Contains, 1, false);
	TestFalse(TEXT("an unreadable grid gives no paving grid"), Streamer->GetTerrainGridPositions(Truncated, PavingGrid));
	TestFalse(TEXT("it stays unreadable"), Streamer->GetTerrainGridPositions(Truncated, PavingGrid));
	TestFalse(TEXT("an absent block gives no paving grid"), Streamer->GetTerrainGridPositions(0x1534, PavingGrid));
	Streamer->OnBridgeLost();
	TestFalse(TEXT("bridge loss clears the cached placements"), Streamer->BlockHasSceneObjects(East));
	TestTrue(TEXT("the installed terrain is available after bridge loss"), Streamer->GetTerrainVertex(East, 0, 5, Height, Type));
	TestEqual(TEXT("a later world cannot inherit the previous overlay height"), Height, 1200.0f);
	return true;
}

#endif
