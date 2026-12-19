#include "AcWorldStreamer.h"
#include "AcWorldStreamerState.h"
#include "Util/AcAutumnGround.h"
#include "Util/AcSeasonVegetation.h"
#include "Util/AcSpringAridity.h"

// #8111: the Spring aridity field from the render terrain (AcSpringAridity.h). Block values are computed on first use
// and kept until LoadTerrainWorld or the DAT outdoor cache resets them, or a DAT overlay block changes the ground they read.
// #8576: each block's counted ground is kept too (SpringGroundBlocks), so the wide desert-rock window reads every block's
// vertices once rather than once per window that covers it. A block without terrain yet is not kept.

float UAcWorldStreamer::SpringAridityBlock(int32 BlockX, int32 BlockY) const
{
	using namespace AcSpringAridity;
	if (State().SpringAridityBlocks.Num() != BlocksPerSide * BlocksPerSide)
	{
		State().SpringAridityBlocks.Init(-1.0f, BlocksPerSide * BlocksPerSide);
	}
	if (State().SpringGroundBlocks.Num() != BlocksPerSide * BlocksPerSide)
	{
		State().SpringGroundBlocks.Init(FVector3f(-1.0f), BlocksPerSide * BlocksPerSide);
	}
	const int32 Clamped = BlocksPerSide - 1;
	const int32 X = FMath::Clamp(BlockX, 0, Clamped);
	const int32 Y = FMath::Clamp(BlockY, 0, Clamped);
	float& Value = State().SpringAridityBlocks[X * BlocksPerSide + Y];
	if (Value < 0.0f)
	{
		const int32 Dimension = State().WorldVertexDim > 1 ? State().WorldVertexDim : 9;
		Value = BlockValue(X, Y, [this, Dimension](int32 GroundX, int32 GroundY)
		{
			if (GroundX < 0 || GroundY < 0 || GroundX >= BlocksPerSide || GroundY >= BlocksPerSide)
			{
				return FBlockGround{};
			}
			FVector3f& Counted = State().SpringGroundBlocks[GroundX * BlocksPerSide + GroundY];
			if (Counted.X < 0.0f)
			{
				const FAcLandblockTerrain* Terrain = FindRenderTerrain(static_cast<uint32>(GroundX << 8 | GroundY));
				if (!Terrain)
				{
					return FBlockGround{};
				}
				const FBlockGround Ground = CountBlock(Terrain->Terrain, Dimension);
				Counted = FVector3f(Ground.Sand, Ground.Land, Ground.Sedimentary);
			}
			return FBlockGround{Counted.X, Counted.Y, Counted.Z};
		});
	}
	return Value;
}

float UAcWorldStreamer::SampleSpringAridity(double AcXM, double AcYM) const
{
	return AcSpringAridity::Sample(AcXM, AcYM, [this](int32 X, int32 Y) { return SpringAridityBlock(X, Y); });
}

AcAutumnGround::FGrassField::FGrassField(uint32 Landblock, const UAcWorldStreamer* Streamer)
{
	if (!Streamer)
	{
		return;
	}
	const int32 X = (Landblock >> 8) & 0xff;
	const int32 Y = Landblock & 0xff;
	const double Size = AcSpringAridity::BlockMeters;
	Open = OpenCorners(X, Y);
	Arid = FLinearColor(Streamer->SampleSpringAridity(X * Size, Y * Size),
		Streamer->SampleSpringAridity((X + 1) * Size, Y * Size), Streamer->SampleSpringAridity(X * Size, (Y + 1) * Size),
		Streamer->SampleSpringAridity((X + 1) * Size, (Y + 1) * Size));
}

float UAcWorldStreamer::SampleOasisGrass(uint32 LandblockWord, const FVector& AcLocalOrigin, float Aridity) const
{
	if (Aridity <= 0.0f)
	{
		return 0.0f;
	}
	const FAcLandblockTerrain* Terrain = FindRenderTerrain(LandblockWord);
	if (!Terrain)
	{
		return 0.0f;
	}
	const float Meadow = AcSeasonVegetation::RootValue(Terrain->Terrain, State().WorldVertexDim > 1 ? State().WorldVertexDim : 9,
		State().WorldCellSizeM > 0.0f ? State().WorldCellSizeM : 24.0f, AcLocalOrigin.X, AcLocalOrigin.Y, AcSpringMeadowType);
	return AcOasisGrass(Aridity, Meadow) * AcAutumnGround::OpenAt(
		(LandblockWord >> 8) * AcSpringAridity::BlockMeters + AcLocalOrigin.X,
		(LandblockWord & 255) * AcSpringAridity::BlockMeters + AcLocalOrigin.Y);
}

bool UAcWorldStreamer::IsOasisRoot(uint32 LandblockWord, const FVector& AcLocalOrigin) const
{
	const float Arid = SampleSpringAridity((LandblockWord >> 8) * AcSpringAridity::BlockMeters + AcLocalOrigin.X,
		(LandblockWord & 255) * AcSpringAridity::BlockMeters + AcLocalOrigin.Y);
	return SampleOasisGrass(LandblockWord, AcLocalOrigin, Arid) > 0.5f;
}
