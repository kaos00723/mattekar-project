#pragma once

#include "Containers/Array.h"
#include "HAL/Platform.h"
#include "Math/Color.h"
#include "Math/UnrealMathUtility.h"
#include "Templates/Function.h"

#include "AcSeasonCover.ush"

// #8111: Spring's aridity field. Each landblock's value is AcSeasonSpringAridity over a Gaussian window of its
// neighbours' ground. The field lives on the landblock-corner lattice: a corner is the mean of the four blocks that
// meet there, and a place reads its block's four corners bilinearly. The near terrain (four corners per block), the
// grass roots and the far tiles therefore agree, with no seam at a landblock edge.
namespace AcSpringAridity
{
	inline constexpr int32 BlocksPerSide = 256;
	inline constexpr int32 Radius = 3;
	inline constexpr float Sigma = 1.5f;
	inline constexpr double BlockMeters = 192.0;
	/**
	 * #8576: SedimentaryRock is the desert's rock around Al-Jalima, Khayyaban and Samsur, but also the conifer highlands
	 * of the Direlands far from any sand. It counts as arid ground by the sand share of this wider window (DesertRock).
	 */
	// Wide enough that the great desert outweighs a beach's sand patches: Khayyaban reads 0.16, the Direlands under 0.04.
	inline constexpr int32 DesertRockRadius = 14;
	inline constexpr float DesertRockSigma = 6.0f;
	/** The furthest block whose ground a block value reads, for forgetting cached values. */
	inline constexpr int32 ReadRadius = DesertRockRadius > Radius ? DesertRockRadius : Radius;

	/** A landblock's ground, as fractions of its own vertices: sand, land (not water) and sedimentary rock. */
	struct FBlockGround
	{
		float Sand = 0.0f;
		float Land = 0.0f;
		float Sedimentary = 0.0f;
	};

	inline bool IsAridType(uint8 Type)
	{
		// 10 sand-yellow, 11 sand-grey, 12 sand-rockStrewn, 13 SedimentaryRock (datpipe's names).
		return Type >= 10 && Type <= 13;
	}

	inline bool IsWaterType(uint8 Type)
	{
		return (Type >= 16 && Type <= 20) || Type == 22;
	}

	/**
	 * Count a landblock's own vertices from its raw terrain words (type = bits 2-6), indexed X * Dimension + Y.
	 * The far row and column belong to the neighbours.
	 */
	inline FBlockGround CountBlock(const TArray<uint16>& Terrain, int32 Dimension)
	{
		FBlockGround Ground;
		const int32 Own = Dimension - 1;
		if (Own <= 0 || Terrain.Num() != Dimension * Dimension)
		{
			return Ground;
		}
		int32 Sand = 0;
		int32 Sedimentary = 0;
		int32 Land = 0;
		for (int32 X = 0; X < Own; ++X)
		{
			for (int32 Y = 0; Y < Own; ++Y)
			{
				const uint8 Type = static_cast<uint8>((Terrain[X * Dimension + Y] >> 2) & 0x1f);
				Sand += Type >= 10 && Type <= 12 ? 1 : 0;
				Sedimentary += Type == 13 ? 1 : 0;
				Land += IsWaterType(Type) ? 0 : 1;
			}
		}
		const float Count = static_cast<float>(Own * Own);
		Ground.Sand = Sand / Count;
		Ground.Sedimentary = Sedimentary / Count;
		Ground.Land = Land / Count;
		return Ground;
	}

	/** A block's ground; a missing or out-of-world block is no land. */
	using FGroundLookup = TFunctionRef<FBlockGround(int32 BlockX, int32 BlockY)>;
	using FBlockLookup = TFunctionRef<float(int32 BlockX, int32 BlockY)>;

	/**
	 * #8576: how much of block (BlockX, BlockY)'s sedimentary rock counts as arid, 0..1: none where the wide window
	 * holds less than a twentieth of its land as sand (the Direlands, a beach), all of it from a tenth (the desert's
	 * rocky rim).
	 */
	inline float DesertRock(int32 BlockX, int32 BlockY, FGroundLookup Ground)
	{
		float Sand = 0.0f;
		float Land = 0.0f;
		for (int32 DX = -DesertRockRadius; DX <= DesertRockRadius; ++DX)
		{
			for (int32 DY = -DesertRockRadius; DY <= DesertRockRadius; ++DY)
			{
				const float W = FMath::Exp(-static_cast<float>(DX * DX + DY * DY) /
					(2.0f * DesertRockSigma * DesertRockSigma));
				const FBlockGround Block = Ground(BlockX + DX, BlockY + DY);
				Sand += W * Block.Sand;
				Land += W * Block.Land;
			}
		}
		return Land > 0.0f ? AcSeasonSmoothStep(0.05f, 0.10f, Sand / Land) : 0.0f;
	}

	inline float BlockValue(int32 BlockX, int32 BlockY, FGroundLookup Ground)
	{
		float Weight = 0.0f;
		float Sand = 0.0f;
		float Sedimentary = 0.0f;
		float Land = 0.0f;
		for (int32 DX = -Radius; DX <= Radius; ++DX)
		{
			for (int32 DY = -Radius; DY <= Radius; ++DY)
			{
				const float W = FMath::Exp(-static_cast<float>(DX * DX + DY * DY) / (2.0f * Sigma * Sigma));
				const FBlockGround Block = Ground(BlockX + DX, BlockY + DY);
				Weight += W;
				Sand += W * Block.Sand;
				Sedimentary += W * Block.Sedimentary;
				Land += W * Block.Land;
			}
		}
		if (Land <= 0.0f)
		{
			return 0.0f;
		}
		const float Arid = Sand + (Sedimentary > 0.0f ? Sedimentary * DesertRock(BlockX, BlockY, Ground) : 0.0f);
		return AcSeasonSpringAridity(Arid / Land, Land / Weight);
	}

	/**
	 * Forget the cached block values (BlocksPerSide squared, negative = not computed) that read block (BlockX, BlockY)'s
	 * ground, because that ground changed: every block within ReadRadius of it.
	 */
	inline void ForgetAround(TArray<float>& Blocks, int32 BlockX, int32 BlockY)
	{
		if (Blocks.Num() != BlocksPerSide * BlocksPerSide)
		{
			return;
		}
		for (int32 X = FMath::Max(0, BlockX - ReadRadius); X <= FMath::Min(BlocksPerSide - 1, BlockX + ReadRadius); ++X)
		{
			for (int32 Y = FMath::Max(0, BlockY - ReadRadius); Y <= FMath::Min(BlocksPerSide - 1, BlockY + ReadRadius); ++Y)
			{
				Blocks[X * BlocksPerSide + Y] = -1.0f;
			}
		}
	}

	/** The corner at the south-west of block (CornerX, CornerY): the mean of the four blocks meeting there. */
	inline float CornerValue(int32 CornerX, int32 CornerY, FBlockLookup Block)
	{
		return 0.25f * (Block(CornerX - 1, CornerY - 1) + Block(CornerX, CornerY - 1) +
			Block(CornerX - 1, CornerY) + Block(CornerX, CornerY));
	}

	/** A block's four corners as south-west, south-east, north-west, north-east (the terrain material's RGBA). */
	inline FLinearColor BlockCorners(int32 BlockX, int32 BlockY, FBlockLookup Block)
	{
		return FLinearColor(CornerValue(BlockX, BlockY, Block), CornerValue(BlockX + 1, BlockY, Block),
			CornerValue(BlockX, BlockY + 1, Block), CornerValue(BlockX + 1, BlockY + 1, Block));
	}

	/** The field at an absolute AC position in metres (x east, y north). */
	inline float Sample(double AcXM, double AcYM, FBlockLookup Block)
	{
		const double GridX = AcXM / BlockMeters;
		const double GridY = AcYM / BlockMeters;
		const int32 BlockX = FMath::FloorToInt32(GridX);
		const int32 BlockY = FMath::FloorToInt32(GridY);
		const float U = static_cast<float>(GridX - BlockX);
		const float V = static_cast<float>(GridY - BlockY);
		const FLinearColor C = BlockCorners(BlockX, BlockY, Block);
		return FMath::Lerp(FMath::Lerp(C.R, C.G, U), FMath::Lerp(C.B, C.A, U), V);
	}
}
