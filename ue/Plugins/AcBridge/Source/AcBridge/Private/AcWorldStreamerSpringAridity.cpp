#include "AcWorldStreamer.h"
#include "Util/AcAutumnGround.h"
#include "Util/AcSeasonVegetation.h"
#include "Util/AcSpringAridity.h"

// #8111: the Spring aridity field from the render terrain (AcSpringAridity.h). Block values are computed on first use
// and kept until LoadTerrainWorld or the DAT outdoor cache resets them, or a DAT overlay block changes the ground they read.

float UAcWorldStreamer::SampleSpringAridity(double AcXM, double AcYM) const
{
	using namespace AcSpringAridity;
	if (SpringAridityBlocks.Num() != BlocksPerSide * BlocksPerSide)
	{
		SpringAridityBlocks.Init(-1.0f, BlocksPerSide * BlocksPerSide);
	}
	const int32 Dimension = WorldVertexDim > 1 ? WorldVertexDim : 9;
	const auto Ground = [this, Dimension](int32 X, int32 Y)
	{
		if (X < 0 || Y < 0 || X >= BlocksPerSide || Y >= BlocksPerSide)
		{
			return FBlockGround{};
		}
		const FAcLandblockTerrain* Terrain = FindRenderTerrain(static_cast<uint32>(X << 8 | Y));
		return Terrain ? CountBlock(Terrain->Terrain, Dimension) : FBlockGround{};
	};
	return Sample(AcXM, AcYM, [this, &Ground](int32 X, int32 Y)
	{
		const int32 Clamped = BlocksPerSide - 1;
		float& Value = SpringAridityBlocks[FMath::Clamp(X, 0, Clamped) * BlocksPerSide + FMath::Clamp(Y, 0, Clamped)];
		if (Value < 0.0f)
		{
			Value = BlockValue(FMath::Clamp(X, 0, Clamped), FMath::Clamp(Y, 0, Clamped), Ground);
		}
		return Value;
	});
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
	const float Meadow = AcSeasonVegetation::RootValue(Terrain->Terrain, WorldVertexDim > 1 ? WorldVertexDim : 9,
		WorldCellSizeM > 0.0f ? WorldCellSizeM : 24.0f, AcLocalOrigin.X, AcLocalOrigin.Y, AcSpringMeadowType);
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
