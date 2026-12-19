#include "AcWorldStreamer.h"
#include "AcWorldStreamerState.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcWorldStreamerTerrainMeshRep.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcTerrainHeightSampleMatchesMeshTest, "AcBridge.Native.Terrain.HeightSampleMatchesMesh",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// The height of the drawn triangle under a landblock-local point (UE cm, mesh frame: +x east, -y north).
static bool FindMeshHeight(const AcTerrainMeshRep::FTerrainLandblockGeometry& Geometry, double X, double Y,
	double& OutHeight)
{
	for (int32 Index = 0; Index + 2 < Geometry.Triangles.Num(); Index += 3)
	{
		const FVector& A = Geometry.Positions[Geometry.Triangles[Index]];
		const FVector& B = Geometry.Positions[Geometry.Triangles[Index + 1]];
		const FVector& C = Geometry.Positions[Geometry.Triangles[Index + 2]];
		const double Area = (B.X - A.X) * (C.Y - A.Y) - (C.X - A.X) * (B.Y - A.Y);
		if (FMath::Abs(Area) < UE_KINDA_SMALL_NUMBER)
		{
			continue;
		}
		const double WeightB = ((X - A.X) * (C.Y - A.Y) - (C.X - A.X) * (Y - A.Y)) / Area;
		const double WeightC = ((B.X - A.X) * (Y - A.Y) - (X - A.X) * (B.Y - A.Y)) / Area;
		const double WeightA = 1.0 - WeightB - WeightC;
		constexpr double Tolerance = -1.0e-6;
		if (WeightA >= Tolerance && WeightB >= Tolerance && WeightC >= Tolerance)
		{
			OutHeight = A.Z * WeightA + B.Z * WeightB + C.Z * WeightC;
			return true;
		}
	}
	return false;
}

bool FAcTerrainHeightSampleMatchesMeshTest::RunTest(const FString& Parameters)
{
	// A baked (Remastered) block at Holtburg's snowy hillside, 0xA9B4, whose cell (3,3) twists by 8 m (#8214).
	UAcWorldStreamer* Streamer = NewObject<UAcWorldStreamer>();
	constexpr uint32 Word = 0xA9B4;
	constexpr int32 Dimension = 9;
	constexpr double BlockCm = 192.0 * 100.0;
	Streamer->State().WorldVertexDim = Dimension;
	Streamer->State().WorldCellSizeM = 24.0f;
	Streamer->State().WorldHeightTable.SetNum(256);
	for (int32 Index = 0; Index < 256; ++Index)
	{
		Streamer->State().WorldHeightTable[Index] = static_cast<float>(Index);
	}
	FAcLandblockTerrain Terrain;
	Terrain.Terrain.Init(0, Dimension * Dimension);
	Terrain.Height.SetNum(Dimension * Dimension);
	for (int32 Index = 0; Index < Dimension * Dimension; ++Index)
	{
		// Rough relief, so every cell of both split directions has a twist.
		Terrain.Height[Index] = static_cast<uint8>(60 + (Index * 37) % 29);
	}
	Terrain.Height[3 * Dimension + 3] = 82;
	Terrain.Height[4 * Dimension + 3] = 80;
	Terrain.Height[3 * Dimension + 4] = 74;
	Terrain.Height[4 * Dimension + 4] = 80;
	Streamer->State().WorldTerrain.Add(Word, Terrain);

	AcTerrainMeshRep::FTerrainLandblockGeometry Geometry;
	if (!TestTrue(TEXT("the baked block builds its terrain mesh"), Streamer->BuildTerrainLandblockGeometry(Word, Geometry)))
	{
		return false;
	}
	const double OriginX = static_cast<double>(Word >> 8) * BlockCm;
	const double OriginY = static_cast<double>(Word & 0xFFu) * BlockCm;
	const auto Check = [&](double LocalXCm, double LocalYCm)
	{
		float Sample = 0.0f;
		double Drawn = 0.0;
		if (TestTrue(FString::Printf(TEXT("sample at (%.0f, %.0f) cm"), LocalXCm, LocalYCm),
				Streamer->GetTerrainHeightAtAcCm(OriginX + LocalXCm, OriginY + LocalYCm, Sample)) &&
			TestTrue(FString::Printf(TEXT("a drawn triangle under (%.0f, %.0f) cm"), LocalXCm, LocalYCm),
				FindMeshHeight(Geometry, LocalXCm, -LocalYCm, Drawn)))
		{
			TestNearlyEqual(FString::Printf(TEXT("the sample at (%.0f, %.0f) cm is on the drawn terrain"),
				LocalXCm, LocalYCm), static_cast<double>(Sample), Drawn, 1.0);
		}
	};
	// The reported pose: the bilinear blend read 7888 cm there, the mesh 7696 cm.
	Check(8382.6, 8461.3);
	for (int32 CellX = 0; CellX < Dimension - 1; ++CellX)
	{
		for (int32 CellY = 0; CellY < Dimension - 1; ++CellY)
		{
			// Each side of either diagonal, and the cell center where a blend strays most.
			for (const FVector2D& Fraction : {FVector2D(0.5, 0.5), FVector2D(0.2, 0.3), FVector2D(0.8, 0.7),
				FVector2D(0.7, 0.2), FVector2D(0.3, 0.8)})
			{
				Check((CellX + Fraction.X) * 2400.0, (CellY + Fraction.Y) * 2400.0);
			}
		}
	}
	return true;
}

#endif
