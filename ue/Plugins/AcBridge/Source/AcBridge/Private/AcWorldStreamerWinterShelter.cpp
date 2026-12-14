#include "AcWorldStreamer.h"
#include "AcBridgeLog.h"
#include "AcMusicNamedRegionTable.h"
#include "AcSeasonDomain.h"
#include "Util/AcAutumnGround.h"
#include "Util/AcSpringAridity.h"
#include "Util/AcWinterShelter.h"

// #8155: the Winter shelter field from the render terrain and the shipped named-region table (AcWinterShelter.h),
// joined with tropical palm scenery (#8266) and the desert's Spring aridity (#8138).
// Block values are computed on first use and reset with the Spring aridity's (LoadTerrainWorld, the DAT outdoor cache,
// a changed DAT overlay block).

float UAcWorldStreamer::SampleWinterShelter(double AcXM, double AcYM) const
{
	using namespace AcSpringAridity;
	if (WarmRegionBlocks.Num() != BlocksPerSide * BlocksPerSide)
	{
		WarmRegionBlocks.Init(false, BlocksPerSide * BlocksPerSide);
		FAcMusicNamedRegionTable Regions;
		FString Error;
		if (Regions.LoadShipped(Error))
		{
			for (int32 Index = 0; Index < WarmRegionBlocks.Num(); ++Index)
			{
				const uint32 Word = static_cast<uint32>((Index / BlocksPerSide) << 8 | (Index % BlocksPerSide));
				WarmRegionBlocks[Index] = AcWinterShelter::IsWarmRegion(Regions.Find(Word));
			}
		}
		else
		{
			UE_LOG(LogAcWorldStream, Warning, TEXT("winter shelter: %s; no region is sheltered"), *Error);
		}
	}
	if (WinterShelterBlocks.Num() != BlocksPerSide * BlocksPerSide)
	{
		WinterShelterBlocks.Init(-1.0f, BlocksPerSide * BlocksPerSide);
	}
	const int32 Dimension = WorldVertexDim > 1 ? WorldVertexDim : 9;
	const auto Ground = [this, Dimension](int32 X, int32 Y)
	{
		if (X < 0 || Y < 0 || X >= BlocksPerSide || Y >= BlocksPerSide)
		{
			return AcWinterShelter::FBlockClimate{};
		}
		const FAcLandblockTerrain* Terrain = FindRenderTerrain(static_cast<uint32>(X << 8 | Y));
		return Terrain
			? AcWinterShelter::CountBlock(Terrain->Terrain, Dimension, WarmRegionBlocks[X * BlocksPerSide + Y])
			: AcWinterShelter::FBlockClimate{};
	};
	// #8138: the desert's ground, the same window the Spring aridity reads.
	const auto AridGround = [this, Dimension](int32 X, int32 Y)
	{
		if (X < 0 || Y < 0 || X >= BlocksPerSide || Y >= BlocksPerSide)
		{
			return FBlockGround{};
		}
		const FAcLandblockTerrain* Terrain = FindRenderTerrain(static_cast<uint32>(X << 8 | Y));
		return Terrain ? CountBlock(Terrain->Terrain, Dimension) : FBlockGround{};
	};
	return Sample(AcXM, AcYM, [this, &Ground, &AridGround](int32 X, int32 Y)
	{
		const int32 Clamped = BlocksPerSide - 1;
		const int32 BlockX = FMath::Clamp(X, 0, Clamped);
		const int32 BlockY = FMath::Clamp(Y, 0, Clamped);
		float& Value = WinterShelterBlocks[BlockX * BlocksPerSide + BlockY];
		if (Value < 0.0f)
		{
			Value = AcWinterShelter::Combine(AcWinterShelter::BlockValue(BlockX, BlockY, Ground),
				BlockValue(BlockX, BlockY, AridGround));
		}
		return Value;
	});
}

bool UAcWorldStreamer::IsWinterClimateProtected(uint32 LandblockWord) const
{
	const double BlockM = AcSpringAridity::BlockMeters;
	return UAcSeasonDomain::IsClimateProtectedLandblock(LandblockWord) ||
		SampleWinterShelter(((LandblockWord >> 8) & 0xff) * BlockM + 0.5 * BlockM,
			(LandblockWord & 0xff) * BlockM + 0.5 * BlockM) >= AcWinterShelter::ShelteredAt;
}

AcAutumnGround::FGrassField::FGrassField(uint32 Landblock, const UAcWorldStreamer* Streamer)
{
	if (!Streamer)
	{
		return;
	}
	const int32 X = (Landblock >> 8) & 0xff;
	const int32 Y = Landblock & 0xff;
	Open = OpenCorners(X, Y);
	const double Size = AcSpringAridity::BlockMeters;
	Shelter = FLinearColor(
		Streamer->SampleWinterShelter(X * Size, Y * Size),
		Streamer->SampleWinterShelter((X + 1) * Size, Y * Size),
		Streamer->SampleWinterShelter(X * Size, (Y + 1) * Size),
		Streamer->SampleWinterShelter((X + 1) * Size, (Y + 1) * Size));
}
