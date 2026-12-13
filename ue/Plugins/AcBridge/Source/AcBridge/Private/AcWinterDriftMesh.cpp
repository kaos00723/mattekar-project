#include "AcWinterDriftMesh.h"

#include "AcFarTerrainMesh.h"
#include "ProceduralMeshComponent.h"
#include "Util/AcSeasonTerrainCover.h"
#include "Util/AcTerrainMath.h"

namespace AcWinterDriftMesh
{
	static constexpr int32 Stride = Side + 1;
	static constexpr float Step = CellCm / Side;

	float FPatch::Ground(float U, float V) const
	{
		return AcTerrainMath::AcTriangleInterpolate(bSplit, U, V, Heights[0], Heights[1], Heights[2], Heights[3]);
	}

	void FPatch::SetShelter(TConstArrayView<uint8> Coverage, int32 Resolution, int32 CellX, int32 CellY)
	{
		// ACCV's lowest layer covers the union of overhead surfaces. Include the upper
		// layer too where the winter pass has released a bare crown below a roof.
		auto Texel = [Resolution](int32 Cell, int32 Index)
		{
			const float Coordinate = (Cell * ControlSide + Index - 0.5f) / (8 * ControlSide);
			return FMath::Clamp(FMath::FloorToInt(Coordinate * Resolution), 0, Resolution - 1);
		};
		for (int32 X = 0; X < ControlSide + 2; ++X)
		{
			for (int32 Y = 0; Y < ControlSide + 2; ++Y)
			{
				const int32 Index = (Texel(CellY, Y) * Resolution + Texel(CellX, X)) * 4;
				RoofSdf[X][Y] = FMath::Max(Coverage[Index], Coverage[Index + 2]) / 255.0f;
			}
		}
	}

	template <int32 Size>
	static float Sample(const float (&Grid)[Size][Size], float U, float V)
	{
		const int32 X = FMath::Min(FMath::FloorToInt(U), Size - 2);
		const int32 Y = FMath::Min(FMath::FloorToInt(V), Size - 2);
		return FMath::BiLerp(Grid[X][Y], Grid[X+1][Y], Grid[X][Y+1], Grid[X+1][Y+1], U-X, V-Y);
	}

	// Deposit a tapered ridge along a wall or a wind-stretched pillow at a point.
	// Accumulate by maximum so adjacent posts cannot raise a spike where they meet.
	static void Deposit(const FBank& Bank, TArray<float>& Field, TArray<float>& Crest)
	{
		const FVector2f Along = Bank.End - Bank.Start;
		const float LengthSquared = FMath::Max(Along.SizeSquared(), 1.0f);
		FVector2f Lee = FVector2f(Along.Y, -Along.X).GetSafeNormal();
		if (Lee.X < Lee.Y)
		{
			Lee *= -1.0f;
		}
		const FVector2f Margin(Bank.Radius * 1.5f);
		const FVector2f Lower = (Bank.Start.ComponentMin(Bank.End) - Margin) / Step;
		const FVector2f Upper = (Bank.Start.ComponentMax(Bank.End) + Margin) / Step;
		for (int32 Y = FMath::Max(0, FMath::FloorToInt(Lower.Y)); Y <= FMath::Min(Side, FMath::CeilToInt(Upper.Y)); ++Y)
		{
			for (int32 X = FMath::Max(0, FMath::FloorToInt(Lower.X)); X <= FMath::Min(Side, FMath::CeilToInt(Upper.X)); ++X)
			{
				const FVector2f Relative = FVector2f(X * Step, Y * Step) - Bank.Start;
				const float T = FMath::Clamp((Relative | Along) / LengthSquared, 0.0f, 1.0f);
				const FVector2f Delta = Relative - Along * T;
				float Profile = 0.0f;
				if (Bank.bRail)
				{
					// Wind scours the upwind side. The high point sits just
					// past the rail, then falls in a long feathered wedge.
					// Gaps by the posts interrupt the crest between spans.
					const float Across = (Delta | Lee) - 13.0f;
					const float Beyond = (Delta | Along) * FMath::InvSqrt(LengthSquared);
					const float Span = 4.0f * T * (1.0f - T);
					const float Width = Across < 0 ? 72.0f : Bank.Radius * (0.77f + 0.23f * Span);
					const float Distance = FMath::Sqrt(FMath::Square(Across / Width) + FMath::Square(Beyond / 49.0f));
					Profile = (0.47f + 0.53f * Span) * FMath::Square(1.0f - FMath::SmoothStep(0.0f, 1.0f, Distance));
				}
				else
				{
					const float Reach = Bank.Radius + 0.14f * (Delta.X - Delta.Y);
					const float Distance = Delta.Size() / FMath::Max(Reach, 1.0f);
					Profile = 1.0f - FMath::SmoothStep(0.02f, 1.0f, Distance);
				}
				float& Height = Field[X + Y * Stride];
				Height = FMath::Max(Height, Profile * Bank.Depth);
				// Native Holtburg stops were 48-54 cm from wall faces and 42-59 cm from
				// rails/posts. Keep the extra crest inside one 40 cm step. On the longest
				// triangle diagonal (57 cm), interpolation adds at most 3.5 cm at those stops.
				if (Bank.ProtectedCrest > 0.0f)
				{
					const float Band = FMath::Max(0.0f, 1.0f - Delta.Size() / 40.0f);
					float& Peak = Crest[X + Y * Stride];
					Peak = FMath::Max(Peak, Bank.ProtectedCrest * Profile * Band);
				}
			}
		}
	}

	void Build(const FPatch& Patch, FProcMeshSection& OutMesh)
	{
		OutMesh.Reset();
		TArray<float> Field;
		Field.SetNumZeroed(Stride * Stride);
		TArray<float> Crest;
		Crest.SetNumZeroed(Field.Num());
		for (const FBank& Bank : Patch.Banks)
		{
			Deposit(Bank, Field, Crest);
		}
		TArray<float> Surface;
		Surface.SetNumUninitialized(Field.Num());
		for (int32 Y = 0; Y <= Side; ++Y)
		{
			for (int32 X = 0; X <= Side; ++X)
			{
				const int32 Index = X + Y * Stride;
				const float U = static_cast<float>(X) / Side;
				const float V = static_cast<float>(Y) / Side;
				const FVector2D Point(Patch.Origin.X + X * Step, Patch.Origin.Y + Y * Step);
				const float Broad = FMath::PerlinNoise2D(Point / 370.0);
				const float Fine = FMath::PerlinNoise2D(Point / 117.0);
				// Filter the distance before applying the terrain's soft edge. Close the
				// bank faster than the settled cover so only a dusting reaches under the eave.
				const float Sdf = Sample(Patch.RoofSdf, U * ControlSide + 0.5f, V * ControlSide + 0.5f);
				const float Exposure = 1.0f - FMath::SmoothStep(0.35f, 0.65f, Sdf);
				const float Load = Sample(Patch.Load, U * ControlSide, V * ControlSide);
				const float Relief = Patch.bRelief ? 11.5f * FMath::SmoothStep(0.0f, 0.65f, Broad + 0.18f * Fine) : 0.0f;
				const float Depth = FMath::Max(Exposure * Relief,
					Field[Index] * FMath::Square(Exposure) * FMath::Clamp(0.93f + 0.79f * Broad + 0.24f * Fine, 0.0f, 1.35f));
				const bool bCut = Patch.Cuts.IsValidIndex(Index) && Patch.Cuts[Index];
				// Ease towards ankle depth. Open snow, well and lamp aprons and
				// bounding-box fallbacks get no extra height.
				// Extra northern and alpine load fills the bank without raising
				// the walking limit or extending the protected crest.
				// Taper the loose shell below the packed terrain before the path core.
				const float Wear = Patch.TownWear.IsValidIndex(Index) ? Patch.TownWear[Index] : 0.0f;
				const float Height = Load * Depth * (1.0f - FMath::SmoothStep(0.0f, 0.16f, Wear)) - 2.0f;
				const float Rise = 1.0f - FMath::Exp(-FMath::Max(Height, 0.0f) / 11.5f);
				const float Limit = 11.5f + AcSeasonClamp01(Load) * Crest[Index];
				Field[Index] = bCut ? -6.0f : Height <= 0.0f ? Height : Limit * Rise;
				Surface[Index] = Patch.Ground(U, V) + Field[Index];
			}
		}

		TArray<int32> Vertices;
		Vertices.Init(INDEX_NONE, Field.Num());
		auto Vertex = [&](int32 Index) -> uint32
		{
			if (Vertices[Index] == INDEX_NONE)
			{
				const int32 X = Index % Stride;
				const int32 Y = Index / Stride;
				const int32 Left = Index - (X > 0);
				const int32 Right = Index + (X < Side);
				const int32 Down = Index - (Y > 0 ? Stride : 0);
				const int32 Up = Index + (Y < Side ? Stride : 0);
				// Blend the central differences into the terrain slope where
				// the skirt disappears into the settled cover.
				const float Edge = 1.0f - FMath::SmoothStep(0.0f, 7.0f, Field[Index]);
				const float Dx = (Surface[Right] - Surface[Left] - Edge * (Field[Right] - Field[Left])) / (Step * (Right - Left));
				const float Dy = (Surface[Up] - Surface[Down] - Edge * (Field[Up] - Field[Down])) / (Step * ((Up - Down) / Stride));
				Vertices[Index] = OutMesh.ProcVertexBuffer.Num();
				FProcMeshVertex& V = OutMesh.ProcVertexBuffer.AddDefaulted_GetRef();
				V.Position = FVector(X * Step, -Y * Step, Surface[Index]);
				V.Normal = FVector(-Dx, Dy, 1.0).GetSafeNormal();
				V.Tangent = FProcMeshTangent(FVector(1.0, 0.0, Dx).GetSafeNormal(), true);
				V.UV0 = FVector2D(X * Step, Y * Step) * 0.01;
				// The loose shell has no terrain splat. Carry the terrain type's
				// ground tint and affinity for the settled snow shading.
				const uint8 Type = Patch.GroundType[FMath::RoundToInt(X * Step * ControlSide / CellCm)]
					[FMath::RoundToInt(Y * Step * ControlSide / CellCm)];
				V.Color = AcFarTerrainMesh::TypeColor(Type).ToFColor(true);
				V.UV1 = FVector2D(FMath::Max(Field[Index], 0.0f), AcSeasonTerrainCover::Winter(Type));
				// Thaw follows the terrain elevation, independent of snow depth and WPO.
				V.UV2.X = (Surface[Index] - Field[Index]) * 0.01f;
				OutMesh.SectionLocalBox += V.Position;
			}
			return static_cast<uint32>(Vertices[Index]);
		};
		auto Triangle = [&](int32 A, int32 B, int32 C)
		{
			if (FMath::Max3(Field[A], Field[B], Field[C]) > 0.0f)
			{
				OutMesh.ProcIndexBuffer.Add(Vertex(A));
				OutMesh.ProcIndexBuffer.Add(Vertex(B));
				OutMesh.ProcIndexBuffer.Add(Vertex(C));
			}
		};
		for (int32 Y = 0; Y < Side; ++Y)
		{
			for (int32 X = 0; X < Side; ++X)
			{
				const int32 A = X + Y * Stride;
				const int32 B = A + 1;
				const int32 C = A + Stride;
				const int32 D = C + 1;
				// Match the land cell's diagonal so a twisted hillside stays grounded.
				if (Patch.bSplit)
				{
					Triangle(A, B, C);
					Triangle(B, D, C);
				}
				else
				{
					Triangle(A, B, D);
					Triangle(A, D, C);
				}
			}
		}
	}
}
