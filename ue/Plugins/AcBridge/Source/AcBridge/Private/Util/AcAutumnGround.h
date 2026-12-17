#pragma once

#include "AcSeasonDomain.h"
#include "AcAutumnMeadow.ush"
#include "Containers/ArrayView.h"
#include "Util/AcSpringAridity.h"

class UAcWorldStreamer;

namespace AcAutumnGround
{
	// The volcanic study, desert basin and tropical islands are hard boundaries, independent
	// of aridity. Keep every shared corner clear if any owner is protected.
	// The neighbouring turf then fades out toward that edge at both distances.
	inline FLinearColor OpenCorners(int32 BlockX, int32 BlockY)
	{
		const auto Protected = [](int32 X, int32 Y)
		{
			return X >= 0 && X <= 255 && Y >= 0 && Y <= 255 &&
				UAcSeasonDomain::IsClimateProtectedLandblock(static_cast<uint32>(X << 8 | Y)) ? 1.0f : 0.0f;
		};
		const FLinearColor Share = AcSpringAridity::BlockCorners(BlockX, BlockY, Protected);
		return FLinearColor(Share.R > 0.0f ? 0.0f : 1.0f, Share.G > 0.0f ? 0.0f : 1.0f,
			Share.B > 0.0f ? 0.0f : 1.0f, Share.A > 0.0f ? 0.0f : 1.0f);
	}

	inline float Interpolate(const FLinearColor& Corners, float U, float V)
	{
		return FMath::Lerp(FMath::Lerp(Corners.R, Corners.G, U), FMath::Lerp(Corners.B, Corners.A, U), V);
	}

	// The same patchy grassland can be a treeless meadow or a grove. Use
	// the terrain type and its Region scenery slot (SceneryGen.PickScene),
	// independent of the current scenery draw distance or streaming order.
	inline uint32 WoodlandVertex(uint16 Word)
	{
		const int32 Type = (Word >> 2) & 31;
		const int32 Slot = Word >> 11;
		if (Type == 21 || Type == 4 || Type == 16 || Type == 17)
		{
			return 3; // Forest floor, marsh and fresh water margins.
		}
		if (Type == 1 || Type == 3 || Type == 9)
		{
			if ((Slot >= 1 && Slot <= 7) || (Type == 9 && Slot == 8) ||
				(Type != 9 && Slot == 28) || (Type == 3 && Slot == 30))
			{
				return 3; // Broadleaf stands.
			}
			if (Slot >= 9 && Slot <= (Type == 9 ? 13 : 12))
			{
				return Slot == 9 ? 2 : 3; // Mixed woods through dense fir.
			}
		}
		// #8577: lush grass without trees is still an open meadow. It takes a little of the
		// woodland's darker russet among the straw rather than holding its summer colour.
		return Type == 3 ? 1 : 0;
	}

	// Pack three columns per vector for the splat. Nine two-bit samples
	// fit exactly in each float. No texture or extra vertex interpolator
	// (the Direlands lightmap shader already uses all available slots).
	inline FLinearColor WoodlandColumns(TConstArrayView<uint16> Terrain, int32 FirstColumn)
	{
		FLinearColor Columns = FLinearColor::Transparent;
		if (Terrain.Num() == 81)
		{
			for (int32 Column = 0; Column < 3; ++Column)
			{
				uint32 Packed = 0;
				for (int32 Y = 0; Y < 9; ++Y)
				{
					Packed |= WoodlandVertex(Terrain[(FirstColumn + Column) * 9 + Y]) << (2 * Y);
				}
				Columns.Component(Column) = static_cast<float>(Packed);
			}
		}
		return Columns;
	}

	// X-major 9x9 DAT lattice. Grass roots and AcAutumnWoodland on the
	// splat sample in landblock UV, with matching values on shared edges.
	inline float WoodlandAt(TConstArrayView<uint16> Terrain, const FVector2D& UV)
	{
		if (Terrain.Num() != 81)
		{
			return 0.0f;
		}
		const float X = AcSeasonClamp01(static_cast<float>(UV.X)) * 8.0f;
		const float Y = AcSeasonClamp01(static_cast<float>(UV.Y)) * 8.0f;
		const int32 I = FMath::Min(FMath::FloorToInt(X), 7);
		const int32 J = FMath::Min(FMath::FloorToInt(Y), 7);
		const int32 Index = I * 9 + J;
		return Interpolate(FLinearColor(WoodlandVertex(Terrain[Index]), WoodlandVertex(Terrain[Index + 9]),
			WoodlandVertex(Terrain[Index + 1]), WoodlandVertex(Terrain[Index + 10])), X - I, Y - J) / 3.0f;
	}

	inline float OpenAt(double EastM, double NorthM)
	{
		const double X = EastM / AcSpringAridity::BlockMeters;
		const double Y = NorthM / AcSpringAridity::BlockMeters;
		const int32 BlockX = FMath::FloorToInt32(X);
		const int32 BlockY = FMath::FloorToInt32(Y);
		const FLinearColor Corners = OpenCorners(BlockX, BlockY);
		const float U = static_cast<float>(X - BlockX);
		const float V = static_cast<float>(Y - BlockY);
		return Interpolate(Corners, U, V);
	}

	// A broken stand of fronds and coarse blades. Stretch the field along
	// the hillside and nibble its edges at clump scale. Sample once at the
	// absolute root so the patch crosses block borders and survives wind.
	inline float RustStand(uint32 Landblock, const FVector& RootMeters, float Exposure, float Woodland)
	{
		const float Open = Exposure * (1.0f - AcSeasonSmoothStep(0.24f, 0.86f, Woodland));
		if (Open <= 0.0f)
		{
			return 0.0f;
		}
		const double East = (Landblock >> 8) * AcSpringAridity::BlockMeters + RootMeters.X;
		const double North = (Landblock & 255) * AcSpringAridity::BlockMeters + RootMeters.Y;
		const FVector2D Field((East * 0.82 - North * 0.57) / 5.8, (North * 0.82 + East * 0.57) / 2.4);
		const float Stand = FMath::PerlinNoise2D(Field);
		const float Edge = FMath::PerlinNoise2D(FVector2D(East, North) / 1.3);
		const float Stage = AcAutumnStage(static_cast<float>(North), static_cast<float>(RootMeters.Z));
		return Open * AcSeasonSmoothStep(0.10f, 0.30f, Stand + 0.32f * Edge + 0.10f * Stage);
	}

	// Cache both sets of terrain corners once per grass batch. Apply the
	// exposure curve after interpolation, as the splat does at each pixel.
	// #8576: Autumn reads Spring's aridity, not the Winter shelter, so a warm palm coast that greens in
	// Spring also turns in Autumn; only the desert and the protected landblocks keep their colour.
	class FGrassField final
	{
	public:
		FGrassField(uint32 Landblock, const UAcWorldStreamer* Streamer);

		float Exposure(double LocalEastM, double LocalNorthM) const
		{
			const float U = AcSeasonClamp01(static_cast<float>(LocalEastM / AcSpringAridity::BlockMeters));
			const float V = AcSeasonClamp01(static_cast<float>(LocalNorthM / AcSpringAridity::BlockMeters));
			return Interpolate(Open, U, V) * AcAutumnExposure(Interpolate(Arid, U, V));
		}

	private:
		FLinearColor Open = FLinearColor::Transparent;
		FLinearColor Arid = FLinearColor::Transparent;
	};
}
