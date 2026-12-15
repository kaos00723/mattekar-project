#include "AcTerrainHighlights.h"

#include "AcWorldStreamer.h"
#include "Util/AcFrameMath.h"
#include "Util/AcTerrainMath.h"

bool AcTerrainHighlights::BuildBlock(const UAcWorldStreamer& Streamer, uint32 Block, const FBuildOptions& Options,
	FBlockTriangles& Out)
{
	using namespace AcTerrainMath;
	constexpr int32 Vertices = AcBlockVertexSide * AcBlockVertexSide;
	constexpr float CellCentimeters = AcUtil::AcLandblockMeters / AcBlockCellSide * AcUtil::AcToUe;
	float Heights[Vertices]{};
	unsigned char Types[Vertices]{};
	for (int32 X = 0; X < AcBlockVertexSide; ++X)
	{
		for (int32 Y = 0; Y < AcBlockVertexSide; ++Y)
		{
			uint8 Type = 0;
			if (!Streamer.GetTerrainVertex(Block, X, Y, Heights[X * AcBlockVertexSide + Y], Type))
			{
				return false;
			}
			Types[X * AcBlockVertexSide + Y] = Type;
		}
	}
	const int32 BlockX = static_cast<int32>((Block >> 8) & 0xFFu);
	const int32 BlockY = static_cast<int32>(Block & 0xFFu);
	bool Steep[AcBlockTriangles]{};
	const bool bWholeWater = AcClassifyBlockHighlights(BlockX, BlockY, Heights, Types, CellCentimeters, Steep);
	for (int32 X = 0; X < AcBlockCellSide; ++X)
	{
		for (int32 Y = 0; Y < AcBlockCellSide; ++Y)
		{
			const int32 LL = AcVertexIndex(X, Y, AcBlockVertexSide);
			const int32 LR = AcVertexIndex(X + 1, Y, AcBlockVertexSide);
			int32 Cell[6]{};
			AcCellTriangles(AcSplitDir(BlockX, BlockY, X, Y), LL, LR, LL + 1, LR + 1, Cell);
			for (int32 Triangle = 0; Triangle < 2; ++Triangle)
			{
				// An impassable block is tinted whole; its steep faces (rare under the sea) need no second tint.
				const bool bWaterTriangle = Options.bWater && bWholeWater;
				TArray<FVector3f>* Target = bWaterTriangle ? &Out.Water
					: Options.bSlopes && Steep[(X * AcBlockCellSide + Y) * 2 + Triangle] ? &Out.Slope : nullptr;
				if (!Target)
				{
					continue;
				}
				const float Lift = bWaterTriangle ? Options.WaterLiftCentimeters : Options.SlopeLiftCentimeters;
				for (int32 Corner = 0; Corner < 3; ++Corner)
				{
					const int32 Index = Cell[Triangle * 3 + Corner];
					Target->Emplace(static_cast<float>(Index / AcBlockVertexSide) * CellCentimeters,
						-static_cast<float>(Index % AcBlockVertexSide) * CellCentimeters, Heights[Index] + Lift);
				}
			}
		}
	}
	return true;
}
