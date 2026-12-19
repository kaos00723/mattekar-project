#include "AcCompassLand.h"

#include "Util/AcTerrainMath.h"

double AcCompassLand::ContourSpacingMeters(double AcrossMeters)
{
	if (AcrossMeters <= 200.0)
	{
		return 5.0;
	}
	return AcrossMeters <= 500.0 ? 10.0 : 25.0;
}

int32 AcCompassLand::TileLevelFor(double PixelsPerMeter)
{
	if (!(PixelsPerMeter > 0.0) || !FMath::IsFinite(PixelsPerMeter))
	{
		return 0;
	}
	// A level-L tile spreads its texels over 2^L landblocks: the coarsest one still at least as fine as the screen.
	const double Room = static_cast<double>(TileTexels) / (LandblockMeters * PixelsPerMeter);
	return Room < 1.0 ? 0 : FMath::Clamp(FMath::FloorToInt32(FMath::Log2(Room)), 0, 8);
}

void AcCompassLand::ContourTriangle(const FVector3f& A, const FVector3f& B, const FVector3f& C, double Spacing,
	TArray<FContourSegment>& Out)
{
	if (!(Spacing > 0.0))
	{
		return;
	}
	const double Low = FMath::Min3(A.Z, B.Z, C.Z);
	const double High = FMath::Max3(A.Z, B.Z, C.Z);
	const FVector3f Corners[3] = { A, B, C };
	for (int64 Line = FMath::CeilToInt64(Low / Spacing); Line * Spacing <= High; ++Line)
	{
		const float Level = static_cast<float>(Line * Spacing);
		FVector2f Crossings[2];
		int32 Found = 0;
		for (int32 Edge = 0; Edge < 3 && Found < 2; ++Edge)
		{
			const FVector3f& From = Corners[Edge];
			const FVector3f& To = Corners[(Edge + 1) % 3];
			// A corner on the line is above it, so each edge crosses a line once and the triangle twice or not at all.
			if ((From.Z >= Level) == (To.Z >= Level))
			{
				continue;
			}
			const float Along = (Level - From.Z) / (To.Z - From.Z);
			Crossings[Found++] = FVector2f(FMath::Lerp(From.X, To.X, Along), FMath::Lerp(From.Y, To.Y, Along));
		}
		if (Found == 2)
		{
			Out.Add({ Crossings[0], Crossings[1], Line % IndexContourEvery == 0 });
		}
	}
}

bool AcCompassLand::BuildBlock(uint32 Landblock, double ContourSpacing, FVertexSource Source, FBlock& Out)
{
	using namespace AcTerrainMath;
	constexpr int32 Vertices = AcBlockVertexSide * AcBlockVertexSide;
	constexpr float CellMeters = static_cast<float>(LandblockMeters) / AcBlockCellSide;
	float Heights[Vertices]{};
	unsigned char Types[Vertices]{};
	for (int32 X = 0; X < AcBlockVertexSide; ++X)
	{
		for (int32 Y = 0; Y < AcBlockVertexSide; ++Y)
		{
			float HeightCm = 0.0f;
			uint8 Type = 0;
			if (!Source(Landblock, X, Y, HeightCm, Type) || !FMath::IsFinite(HeightCm))
			{
				return false;
			}
			Heights[AcVertexIndex(X, Y, AcBlockVertexSide)] = HeightCm / 100.0f;
			Types[AcVertexIndex(X, Y, AcBlockVertexSide)] = Type;
		}
	}
	const int32 BlockX = static_cast<int32>((Landblock >> 8) & 0xFFu);
	const int32 BlockY = static_cast<int32>(Landblock & 0xFFu);
	bool Steep[AcBlockTriangles]{};
	Out = FBlock();
	// The game's walkable limit and its open-sea rule (AcTerrainMath, as the world's terrain highlights use them).
	Out.bWholeWater = AcClassifyBlockHighlights(BlockX, BlockY, Heights, Types, CellMeters, Steep);
	for (int32 X = 0; X < AcBlockCellSide; ++X)
	{
		for (int32 Y = 0; Y < AcBlockCellSide; ++Y)
		{
			const int32 LowerLeft = AcVertexIndex(X, Y, AcBlockVertexSide);
			const int32 LowerRight = AcVertexIndex(X + 1, Y, AcBlockVertexSide);
			int Cell[6]{};
			AcCellTriangles(AcSplitDir(BlockX, BlockY, X, Y), LowerLeft, LowerRight, LowerLeft + 1, LowerRight + 1, Cell);
			for (int32 Triangle = 0; Triangle < 2; ++Triangle)
			{
				FVector3f Corners[3];
				for (int32 Corner = 0; Corner < 3; ++Corner)
				{
					const int32 Index = Cell[Triangle * 3 + Corner];
					Corners[Corner] = FVector3f(static_cast<float>(Index / AcBlockVertexSide) * CellMeters,
						static_cast<float>(Index % AcBlockVertexSide) * CellMeters, Heights[Index]);
				}
				if (!Out.bWholeWater && Steep[(X * AcBlockCellSide + Y) * 2 + Triangle])
				{
					for (const FVector3f& Corner : Corners)
					{
						Out.SteepTriangles.Add(FVector2f(Corner.X, Corner.Y));
					}
				}
				ContourTriangle(Corners[0], Corners[1], Corners[2], ContourSpacing, Out.Contours);
			}
		}
	}
	return true;
}

void AcCompassLand::FTerrainCache::Update(const FVector2D& WorldMeters, double ReachMeters, double ContourSpacing,
	FVertexSource Source, FStampSource Stamp)
{
	if (ContourSpacing != Spacing)
	{
		Blocks.Reset();
		Spacing = ContourSpacing;
	}
	const double Reach = FMath::Max(0.0, ReachMeters);
	const int32 MinX = FMath::Max(0, FMath::FloorToInt32((WorldMeters.X - Reach) / LandblockMeters));
	const int32 MaxX = FMath::Min(WorldLandblocks - 1, FMath::FloorToInt32((WorldMeters.X + Reach) / LandblockMeters));
	const int32 MinY = FMath::Max(0, FMath::FloorToInt32((WorldMeters.Y - Reach) / LandblockMeters));
	const int32 MaxY = FMath::Min(WorldLandblocks - 1, FMath::FloorToInt32((WorldMeters.Y + Reach) / LandblockMeters));
	// Blocks out of reach go; a block whose terrain is not known yet is asked again next time.
	for (auto It = Blocks.CreateIterator(); It; ++It)
	{
		const int32 X = static_cast<int32>(It.Key() >> 8);
		const int32 Y = static_cast<int32>(It.Key() & 0xFFu);
		if (X < MinX - 1 || X > MaxX + 1 || Y < MinY - 1 || Y > MaxY + 1)
		{
			It.RemoveCurrent();
		}
	}
	for (int32 X = MinX; X <= MaxX; ++X)
	{
		for (int32 Y = MinY; Y <= MaxY; ++Y)
		{
			const uint32 Word = (static_cast<uint32>(X) << 8) | static_cast<uint32>(Y);
			const uint64 SourceStamp = Stamp(Word);
			if (const FEntry* Known = Blocks.Find(Word); Known && Known->Stamp == SourceStamp)
			{
				continue;
			}
			FEntry Entry;
			Entry.Stamp = SourceStamp;
			if (BuildBlock(Word, Spacing, Source, Entry.Block))
			{
				Blocks.Add(Word, MoveTemp(Entry));
			}
			else
			{
				Blocks.Remove(Word);
			}
		}
	}
}

void AcCompassLand::FTerrainCache::Reset()
{
	Blocks.Reset();
	Spacing = -1.0;
}
