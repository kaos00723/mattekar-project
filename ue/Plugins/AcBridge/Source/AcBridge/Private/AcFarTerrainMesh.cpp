#include "AcFarTerrainMesh.h"

#include "AcSeasonCover.ush"
#include "AcAutumnMeadow.ush"
#include "MattekarMapRuntimeShared.h"
#include "Util/AcAutumnGround.h"
#include "Util/AcFrameMath.h"
#include "Util/AcWinterShelter.h"

namespace AcFarTerrainMesh
{
	/** One grid step (half a landblock), in UE cm. */
	static constexpr float GridStepCm = AcUtil::AcLandblockMeters * AcUtil::AcToUe / SamplesPerBlock;
	/** Authored vertices between grid points (a landblock is 8 cells). */
	static constexpr int32 VerticesPerStep = 8 / SamplesPerBlock;

	static bool InWorld(int32 X, int32 Y)
	{
		return X >= 0 && X <= 0xFF && Y >= 0 && Y <= 0xFF;
	}

	static int32 FloorDiv(int32 Value, int32 Divisor)
	{
		return Value >= 0 ? Value / Divisor : -((-Value + Divisor - 1) / Divisor);
	}

	/** A global grid point's height and type. A point on a landblock edge belongs to both neighbours (AC stores
	 *  the edge in each), so a missing record falls back to the one before it. */
	static bool SampleGrid(int32 GridX, int32 GridY, FVertexSampler Sample, float& OutHeightCm, uint8& OutType)
	{
		const int32 BlockX = FloorDiv(GridX, SamplesPerBlock);
		const int32 BlockY = FloorDiv(GridY, SamplesPerBlock);
		const int32 VertexX = (GridX - BlockX * SamplesPerBlock) * VerticesPerStep;
		const int32 VertexY = (GridY - BlockY * SamplesPerBlock) * VerticesPerStep;
		for (int32 StepX = 0; StepX <= (VertexX == 0 ? 1 : 0); ++StepX)
		{
			for (int32 StepY = 0; StepY <= (VertexY == 0 ? 1 : 0); ++StepY)
			{
				const int32 X = BlockX - StepX;
				const int32 Y = BlockY - StepY;
				if (InWorld(X, Y) && Sample((static_cast<uint32>(X) << 8) | static_cast<uint32>(Y),
					StepX ? 8 : VertexX, StepY ? 8 : VertexY, OutHeightCm, OutType))
				{
					return true;
				}
			}
		}
		return false;
	}

	uint64 DrawnBlocks(int32 TileX, int32 TileY, const FBlockRect& Window, const FBlockRect& Far)
	{
		uint64 Drawn = 0;
		for (int32 LocalX = 0; LocalX < TileBlocks; ++LocalX)
		{
			for (int32 LocalY = 0; LocalY < TileBlocks; ++LocalY)
			{
				const int32 X = TileX * TileBlocks + LocalX;
				const int32 Y = TileY * TileBlocks + LocalY;
				if (InWorld(X, Y) && Far.Contains(X, Y) && !Window.Contains(X, Y))
				{
					Drawn |= 1ull << (LocalX * TileBlocks + LocalY);
				}
			}
		}
		return Drawn;
	}

	FLinearColor TypeColor(uint8 Type)
	{
		return FLinearColor::FromSRGBColor(MattekarMapRuntimePrivate::TerrainColor(Type));
	}

	FLinearColor SeasonalTypeColor(uint8 Type, float SiteCover, float NormalZ)
	{
		FLinearColor Ground = TypeColor(Type);
		Ground.A = AcSeasonClamp01(SiteCover) * AcSeasonWinterSlopeMean(NormalZ);
		return Ground;
	}

	void BuildTile(int32 TileX, int32 TileY, uint64 Drawn, const FBlockRect& Window, FVertexSampler Sample,
		FCoverAffinity CoverAffinity, FTileMesh& Out)
	{
		const auto None = [](double, double) { return 0.0f; };
		BuildTile(TileX, TileY, Drawn, Window, Sample, CoverAffinity, None, None, Out);
	}

	void BuildTile(int32 TileX, int32 TileY, uint64 Drawn, const FBlockRect& Window, FVertexSampler Sample,
		FCoverAffinity CoverAffinity, FSpringArid SpringArid, FWinterShelter WinterShelter, FTileMesh& Out)
	{
		Out = FTileMesh{};
		if (Drawn == 0)
		{
			return;
		}
		// The tile's grid with a one-point border, for normals that match across tile edges.
		constexpr int32 Border = TileVerts + 2;
		TArray<float> Heights;
		TArray<uint8> Types;
		TArray<bool> Valid;
		Heights.SetNumZeroed(Border * Border);
		Types.SetNumZeroed(Border * Border);
		Valid.SetNumZeroed(Border * Border);
		const int32 GridOriginX = TileX * TileBlocks * SamplesPerBlock;
		const int32 GridOriginY = TileY * TileBlocks * SamplesPerBlock;
		for (int32 I = 0; I < Border; ++I)
		{
			for (int32 J = 0; J < Border; ++J)
			{
				const int32 Index = I * Border + J;
				Valid[Index] = SampleGrid(GridOriginX + I - 1, GridOriginY + J - 1, Sample, Heights[Index], Types[Index]);
			}
		}
		const auto BorderIndex = [](int32 I, int32 J) { return (I + 1) * Border + (J + 1); };
		const auto HeightAt = [&](int32 I, int32 J, float Fallback)
		{
			const int32 Index = BorderIndex(I, J);
			return Valid[Index] ? Heights[Index] : Fallback;
		};

		Out.Positions.Reserve(TileVerts * TileVerts);
		Out.Normals.Reserve(TileVerts * TileVerts);
		Out.Colors.Reserve(TileVerts * TileVerts);
		Out.SpringMeadow.Reserve(TileVerts * TileVerts);
		Out.AutumnMeadow.Reserve(TileVerts * TileVerts);
		Out.WaterMask.Reserve(TileVerts * TileVerts);
		for (int32 I = 0; I < TileVerts; ++I)
		{
			for (int32 J = 0; J < TileVerts; ++J)
			{
				const int32 Index = BorderIndex(I, J);
				const float Height = Heights[Index];
				// UE y runs against AC y, so the y slope changes sign.
				const float SlopeX = (HeightAt(I + 1, J, Height) - HeightAt(I - 1, J, Height)) / (2.0f * GridStepCm);
				const float SlopeY = -(HeightAt(I, J + 1, Height) - HeightAt(I, J - 1, Height)) / (2.0f * GridStepCm);
				Out.Positions.Add(FVector(I * GridStepCm, -J * GridStepCm, Height));
				const FVector Normal = FVector(-SlopeX, -SlopeY, 1.0).GetSafeNormal();
				Out.Normals.Add(Normal);
				const uint8 Type = Types[Index];
				const float NorthM = (GridOriginY + J) * GridStepCm / AcUtil::AcToUe;
				const double EastM = static_cast<double>(GridOriginX + I) * GridStepCm / AcUtil::AcToUe;
				const float HeightM = Height / AcUtil::AcToUe;
				const float Affinity = CoverAffinity(Type);
				const float Turf = AcSpringMeadowType(Type);
				float Meadow = Turf * AcSpringMeadowSlope(static_cast<float>(Normal.Z));
				const float Shelter = Affinity > 0.0f || Meadow > 0.0f ? WinterShelter(EastM, NorthM) : 0.0f;
				const float Arid = Turf > 0.0f ? SpringArid(EastM, NorthM) : 0.0f;
				const float Open = Turf > 0.0f ? AcAutumnGround::OpenAt(EastM, NorthM) : 0.0f;
				const float Oasis = AcOasisGrass(Arid, Turf) * Open;
				const float SiteCover = AcSeasonSiteCover(Affinity * AcOasisWinter(1.0f - Shelter, Oasis), NorthM, HeightM);
				Out.Colors.Add(SeasonalTypeColor(Type, SiteCover, static_cast<float>(Normal.Z)));
				float Autumn = 0.0f;
				if (Meadow > 0.0f)
				{
					Autumn = Meadow * AcSeasonSmoothStep(0.0f, 0.65f, Turf) * Open *
						AcOasisAutumn(AcAutumnExposure(Arid), Oasis);
					Meadow *= AcSeasonSpringAridMeadow(Arid * (1.0f - Oasis), 0.0f);
				}
				Out.SpringMeadow.Emplace(Meadow, AcSeasonSpringStage(NorthM, HeightM));
				Out.AutumnMeadow.Emplace(Autumn, AcAutumnStage(NorthM, HeightM));
				const bool bIsWater = (Type >= 16 && Type <= 20) || Type == 22;
				const bool bIsSea = Type >= 18 && Type <= 20;
				Out.WaterMask.Emplace(bIsWater ? 1.0 : 0.0, bIsSea ? 1.0 : 0.0);
			}
		}
		const auto Vertex = [](int32 I, int32 J) { return I * TileVerts + J; };
		// UE draws a triangle's front where (B - A) x (C - A), as FVector::CrossProduct computes it, points away
		// from the viewer (its left-handed axes), so ground seen from above winds with that product pointing down.
		const auto AddQuad = [&Out](int32 A, int32 B, int32 C, int32 D)
		{
			Out.Triangles.Append({A, B, C, A, C, D});
		};
		const auto AddSkirt = [&Out](int32 Top0, int32 Top1)
		{
			// Copies: an Add may reallocate the array its argument would otherwise point into.
			const FVector Drop(0.0, 0.0, SkirtDepthCm);
			const FVector Position0 = Out.Positions[Top0];
			const FVector Position1 = Out.Positions[Top1];
			const FVector Normal0 = Out.Normals[Top0];
			const FVector Normal1 = Out.Normals[Top1];
			const FLinearColor Color0 = Out.Colors[Top0];
			const FLinearColor Color1 = Out.Colors[Top1];
			const FVector2D Meadow0 = Out.SpringMeadow[Top0];
			const FVector2D Meadow1 = Out.SpringMeadow[Top1];
			const FVector2D Autumn0 = Out.AutumnMeadow[Top0];
			const FVector2D Autumn1 = Out.AutumnMeadow[Top1];
			const FVector2D Water0 = Out.WaterMask[Top0];
			const FVector2D Water1 = Out.WaterMask[Top1];
			const int32 Bottom0 = Out.Positions.Add(Position0 - Drop);
			Out.Normals.Add(Normal0);
			Out.Colors.Add(Color0);
			Out.SpringMeadow.Add(Meadow0);
			Out.AutumnMeadow.Add(Autumn0);
			Out.WaterMask.Add(Water0);
			const int32 Bottom1 = Out.Positions.Add(Position1 - Drop);
			Out.Normals.Add(Normal1);
			Out.Colors.Add(Color1);
			Out.SpringMeadow.Add(Meadow1);
			Out.AutumnMeadow.Add(Autumn1);
			Out.WaterMask.Add(Water1);
			// Both faces: the skirt is seen from the window on whichever side of the block it hangs.
			Out.Triangles.Append({Top0, Top1, Bottom1, Top0, Bottom1, Bottom0});
			Out.Triangles.Append({Top0, Bottom1, Top1, Top0, Bottom0, Bottom1});
		};
		for (int32 LocalX = 0; LocalX < TileBlocks; ++LocalX)
		{
			for (int32 LocalY = 0; LocalY < TileBlocks; ++LocalY)
			{
				if ((Drawn & (1ull << (LocalX * TileBlocks + LocalY))) == 0)
				{
					continue;
				}
				const int32 I0 = LocalX * SamplesPerBlock;
				const int32 J0 = LocalY * SamplesPerBlock;
				bool bComplete = true;
				for (int32 I = I0; I <= I0 + SamplesPerBlock && bComplete; ++I)
				{
					for (int32 J = J0; J <= J0 + SamplesPerBlock && bComplete; ++J)
					{
						bComplete = Valid[BorderIndex(I, J)];
					}
				}
				if (!bComplete)
				{
					continue;
				}
				for (int32 I = I0; I < I0 + SamplesPerBlock; ++I)
				{
					for (int32 J = J0; J < J0 + SamplesPerBlock; ++J)
					{
						AddQuad(Vertex(I, J), Vertex(I + 1, J), Vertex(I + 1, J + 1), Vertex(I, J + 1));
					}
				}
				const int32 X = TileX * TileBlocks + LocalX;
				const int32 Y = TileY * TileBlocks + LocalY;
				for (int32 Step = 0; Step < SamplesPerBlock; ++Step)
				{
					if (Window.Contains(X - 1, Y)) { AddSkirt(Vertex(I0, J0 + Step), Vertex(I0, J0 + Step + 1)); }
					if (Window.Contains(X + 1, Y))
					{
						AddSkirt(Vertex(I0 + SamplesPerBlock, J0 + Step), Vertex(I0 + SamplesPerBlock, J0 + Step + 1));
					}
					if (Window.Contains(X, Y - 1)) { AddSkirt(Vertex(I0 + Step, J0), Vertex(I0 + Step + 1, J0)); }
					if (Window.Contains(X, Y + 1))
					{
						AddSkirt(Vertex(I0 + Step, J0 + SamplesPerBlock), Vertex(I0 + Step + 1, J0 + SamplesPerBlock));
					}
				}
			}
		}
		if (Out.Triangles.IsEmpty())
		{
			Out = FTileMesh{};
		}
	}
}
