#include "AcFarTerrainMesh.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Util/AcFrameMath.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcFarTerrainMeshTest,
	"Mattekar.Streaming.FarTerrain.TileMesh",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcFarTerrainMeshTest::RunTest(const FString&)
{
	using namespace AcFarTerrainMesh;
	// A height field over absolute AC metres, so any tile's vertex can be checked against it; type by block.
	const auto HeightCm = [](double AcX, double AcY) { return static_cast<float>(1000.0 + AcX * 2.0 + AcY * 0.5); };
	TSet<uint32> Missing;
	const auto Sample = [&](uint32 Word, int32 VertexX, int32 VertexY, float& OutHeightCm, uint8& OutType)
	{
		if (Missing.Contains(Word))
		{
			return false;
		}
		const double AcX = ((Word >> 8) & 0xFF) * AcUtil::AcLandblockMeters + VertexX * 24.0;
		const double AcY = (Word & 0xFF) * AcUtil::AcLandblockMeters + VertexY * 24.0;
		OutHeightCm = HeightCm(AcX, AcY);
		OutType = static_cast<uint8>(Word & 0x0F);
		return true;
	};
	const auto NoCover = [](uint8) { return 0.0f; };

	// The player at block (100, 100): window radius 2, far radius 12. Tile (12, 12) holds blocks 96..103.
	const FBlockRect Window = FBlockRect::Around(100, 100, 2);
	const FBlockRect Far = FBlockRect::Around(100, 100, 12);
	const uint64 Drawn = DrawnBlocks(12, 12, Window, Far);
	TestFalse(TEXT("a window block is not drawn"), (Drawn & (1ull << (4 * TileBlocks + 4))) != 0);
	TestTrue(TEXT("a block outside the window is"), (Drawn & (1ull << (0 * TileBlocks + 0))) != 0);
	TestEqual(TEXT("the tile draws all but the window's 5x5 inside it"), FMath::CountBits(Drawn), 64 - 25);
	TestEqual(TEXT("a tile past the far square draws nothing"), DrawnBlocks(20, 12, Window, Far), 0ull);
	TestEqual(TEXT("off the world's grid nothing is drawn"),
		DrawnBlocks(-1, 0, FBlockRect::Around(0, 0, 2), FBlockRect::Around(0, 0, 12)), 0ull);

	FTileMesh Mesh;
	BuildTile(12, 12, Drawn, Window, Sample, NoCover, Mesh);
	// Eight triangles a drawn block. The window (98..102 square) lies inside the tile, so each of its four sides
	// hangs 5 blocks x 2 segments of skirt from the blocks beside it, 4 triangles a segment (both faces).
	const int32 GroundTriangles = (64 - 25) * 8;
	const int32 SkirtTriangles = 4 * 5 * SamplesPerBlock * 4;
	TestEqual(TEXT("ground and skirt triangles"), Mesh.Triangles.Num() / 3, GroundTriangles + SkirtTriangles);
	if (!TestEqual(TEXT("spring data reaches every skirt vertex"), Mesh.SpringMeadow.Num(), Mesh.Positions.Num()) ||
		!TestEqual(TEXT("autumn data reaches every skirt vertex"), Mesh.AutumnMeadow.Num(), Mesh.Positions.Num()) ||
		!TestEqual(TEXT("water mask reaches every skirt vertex"), Mesh.WaterMask.Num(), Mesh.Positions.Num()))
	{
		return false;
	}
	TestEqual(TEXT("land vertices stay out of the water mask"), Mesh.WaterMask[0].X, 0.0);
	{
		const auto DeepSea = [](uint32, int32, int32, float& OutHeightCm, uint8& OutType)
		{
			OutHeightCm = 0.0f;
			OutType = 20; // WaterDeepSea
			return true;
		};
		FTileMesh SeaMesh;
		BuildTile(12, 12, Drawn, Window, DeepSea, NoCover, SeaMesh);
		TestEqual(TEXT("deep sea vertices set water mask"), SeaMesh.WaterMask[0].X, 1.0);
		TestEqual(TEXT("deep sea vertices set sea mask"), SeaMesh.WaterMask[0].Y, 1.0);
		const auto FreshWater = [](uint32, int32, int32, float& OutHeightCm, uint8& OutType)
		{
			OutHeightCm = 0.0f;
			OutType = 16; // WaterRunning
			return true;
		};
		FTileMesh RiverMesh;
		BuildTile(12, 12, Drawn, Window, FreshWater, NoCover, RiverMesh);
		TestEqual(TEXT("freshwater vertices set water mask"), RiverMesh.WaterMask[0].X, 1.0);
		TestEqual(TEXT("freshwater vertices clear sea mask"), RiverMesh.WaterMask[0].Y, 0.0);
	}
	TestEqual(TEXT("grassland grows even with no winter cover"), Mesh.SpringMeadow[SamplesPerBlock].X, 1.0);
	TestEqual(TEXT("the marsh stays out of the meadow"), Mesh.SpringMeadow[4 * SamplesPerBlock].X, 0.0);
	TestEqual(TEXT("autumn leaves the marsh alone"), Mesh.AutumnMeadow[4 * SamplesPerBlock].X, 0.0);
	// Ground triangles use grid vertices only; a skirt adds its own lower ones.
	int32 Ground = 0;
	bool bAllUp = true;
	for (int32 Triangle = 0; Triangle < Mesh.Triangles.Num() / 3; ++Triangle)
	{
		const int32 IA = Mesh.Triangles[Triangle * 3];
		const int32 IB = Mesh.Triangles[Triangle * 3 + 1];
		const int32 IC = Mesh.Triangles[Triangle * 3 + 2];
		if (FMath::Max3(IA, IB, IC) >= TileVerts * TileVerts)
		{
			continue;
		}
		++Ground;
		// UE's front face: the product points away from a viewer above (its left-handed axes).
		bAllUp &= FVector::CrossProduct(Mesh.Positions[IB] - Mesh.Positions[IA], Mesh.Positions[IC] - Mesh.Positions[IA]).Z < 0.0;
	}
	TestEqual(TEXT("eight ground triangles a drawn block"), Ground, GroundTriangles);
	TestTrue(TEXT("ground triangles face a viewer above them"), bAllUp);
	// Grid vertex (I, J) of tile (12, 12) is AC (96*192 + I*96 m, 96*192 + J*96 m), at UE (x, -y) in the tile.
	const FVector Corner = Mesh.Positions[3 * TileVerts + 5];
	TestEqual(TEXT("a vertex lies on its AC position"), Corner.X, 3 * 9600.0);
	TestEqual(TEXT("UE y runs against AC y"), Corner.Y, -5 * 9600.0);
	TestEqual(TEXT("at the authored height"), static_cast<float>(Corner.Z),
		HeightCm(96 * 192.0 + 3 * 96.0, 96 * 192.0 + 5 * 96.0), 0.01f);

	// The next tile east starts where this one ends, at the same height.
	FTileMesh East;
	BuildTile(13, 12, DrawnBlocks(13, 12, Window, Far), Window, Sample, NoCover, East);
	const FVector EdgeHere = Mesh.Positions[(TileVerts - 1) * TileVerts + 2] +
		FVector(12 * TileBlocks * 19200.0, 0.0, 0.0);
	const FVector EdgeThere = East.Positions[0 * TileVerts + 2] + FVector(13 * TileBlocks * 19200.0, 0.0, 0.0);
	TestTrue(TEXT("neighbouring tiles share their edge"), EdgeHere.Equals(EdgeThere, 0.01));
	TestTrue(TEXT("spring growth matches at the tile boundary"),
		Mesh.SpringMeadow[(TileVerts - 1) * TileVerts + 2].Equals(East.SpringMeadow[2]));

	const auto Lowland = [](uint32, int32, int32, float& OutHeightCm, uint8& OutType)
	{
		OutHeightCm = 2000.0f;
		OutType = 1;
		return true;
	};
	FTileMesh Valley;
	BuildTile(12, 12, Drawn, Window, Lowland, NoCover, Valley);
	TestTrue(TEXT("growth on the high slope trails the valley at the same latitude"),
		Mesh.SpringMeadow[SamplesPerBlock].Y < Valley.SpringMeadow[SamplesPerBlock].Y);
	TestTrue(TEXT("the high slope turns ahead of the valley"),
		Mesh.AutumnMeadow[SamplesPerBlock].Y > Valley.AutumnMeadow[SamplesPerBlock].Y);
	TestEqual(TEXT("the southern valley turns without snow affinity"), Valley.AutumnMeadow[0].X, 1.0);

	// Force grass across the protected desert basin, including its shared east edge.
	FTileMesh Study;
	BuildTile(4, 3, ~0ull, FBlockRect{}, Lowland, NoCover, Study);
	const int32 EastEdge = 3 * SamplesPerBlock * TileVerts + 5 * SamplesPerBlock;
	TestEqual(TEXT("the last desert vertex keeps its colour"), Study.AutumnMeadow[EastEdge].X, 0.0);
	TestEqual(TEXT("colour eases back outside the basin"), Study.AutumnMeadow[EastEdge + TileVerts].X, 0.5);

	// A landblock without terrain draws nothing; a tile with none draws nothing at all.
	Missing.Add((97u << 8) | 96u);
	BuildTile(12, 12, Drawn, Window, Sample, NoCover, Mesh);
	TestEqual(TEXT("a missing landblock drops its triangles"), Mesh.Triangles.Num() / 3,
		GroundTriangles + SkirtTriangles - 8);
	Missing.Reset();
	for (int32 X = 0; X < 0x100; ++X)
	{
		for (int32 Y = 152; Y < 168; ++Y)
		{
			Missing.Add((static_cast<uint32>(X) << 8) | static_cast<uint32>(Y));
		}
	}
	BuildTile(12, 20, DrawnBlocks(12, 20, FBlockRect::Around(100, 160, 2), FBlockRect::Around(100, 160, 12)),
		FBlockRect::Around(100, 160, 2), Sample, NoCover, Mesh);
	TestTrue(TEXT("no terrain, no mesh"), Mesh.Triangles.IsEmpty() && Mesh.Positions.IsEmpty());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
