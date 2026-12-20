#include "AcFoliageCanopy.h"

static int32 CanopyCellOf(double Value, double Low, double CellSize)
{
	return FMath::Clamp(FMath::FloorToInt32((Value - Low) / CellSize), 0, UAcFoliageCanopy::GridSize - 1);
}

void UAcFoliageCanopy::Build(TConstArrayView<FVector3f> Positions, TConstArrayView<uint32> FoliageIndices)
{
	Min = FVector3f::ZeroVector;
	Max = FVector3f::ZeroVector;
	CellBottom.Reset();
	CellTop.Reset();
	FBox3f Bounds(ForceInit);
	const int32 TriangleCount = FoliageIndices.Num() / 3;
	for (int32 Index = 0; Index < TriangleCount * 3; ++Index)
	{
		if (FoliageIndices[Index] < static_cast<uint32>(Positions.Num()))
		{
			Bounds += Positions[FoliageIndices[Index]];
		}
	}
	if (!Bounds.IsValid)
	{
		return;
	}
	Min = Bounds.Min;
	Max = Bounds.Max;
	// Every cell starts with its top below its bottom: no leaves.
	CellBottom.Init(TNumericLimits<float>::Max(), GridSize * GridSize);
	CellTop.Init(TNumericLimits<float>::Lowest(), GridSize * GridSize);
	const double SizeX = FMath::Max(static_cast<double>(Max.X - Min.X) / GridSize, UE_KINDA_SMALL_NUMBER);
	const double SizeY = FMath::Max(static_cast<double>(Max.Y - Min.Y) / GridSize, UE_KINDA_SMALL_NUMBER);
	for (int32 Triangle = 0; Triangle < TriangleCount; ++Triangle)
	{
		FBox3f TriangleBox(ForceInit);
		for (int32 Corner = 0; Corner < 3; ++Corner)
		{
			const uint32 Vertex = FoliageIndices[Triangle * 3 + Corner];
			if (Vertex < static_cast<uint32>(Positions.Num()))
			{
				TriangleBox += Positions[Vertex];
			}
		}
		if (!TriangleBox.IsValid)
		{
			continue;
		}
		// A leaf card is small next to a cell, so its footprint's box is close enough to its coverage.
		const int32 FirstX = CanopyCellOf(TriangleBox.Min.X, Min.X, SizeX);
		const int32 LastX = CanopyCellOf(TriangleBox.Max.X, Min.X, SizeX);
		const int32 FirstY = CanopyCellOf(TriangleBox.Min.Y, Min.Y, SizeY);
		const int32 LastY = CanopyCellOf(TriangleBox.Max.Y, Min.Y, SizeY);
		for (int32 Y = FirstY; Y <= LastY; ++Y)
		{
			for (int32 X = FirstX; X <= LastX; ++X)
			{
				const int32 Cell = CellIndex(X, Y);
				CellBottom[Cell] = FMath::Min(CellBottom[Cell], TriangleBox.Min.Z);
				CellTop[Cell] = FMath::Max(CellTop[Cell], TriangleBox.Max.Z);
			}
		}
	}
}

bool UAcFoliageCanopy::IsEmpty() const
{
	return CellBottom.Num() != GridSize * GridSize || CellTop.Num() != GridSize * GridSize;
}

bool UAcFoliageCanopy::IsSameAs(const UAcFoliageCanopy& Other) const
{
	return Min == Other.Min && Max == Other.Max && CellBottom == Other.CellBottom && CellTop == Other.CellTop;
}

FBox UAcFoliageCanopy::GetBounds() const
{
	return IsEmpty() ? FBox(ForceInit) : FBox(FVector(Min), FVector(Max));
}

bool UAcFoliageCanopy::IntersectSegment(const FVector& Start, const FVector& End, double& OutFraction) const
{
	if (IsEmpty())
	{
		return false;
	}
	const FVector Low(Min);
	const FVector High(Max);
	const FVector Delta = End - Start;
	// Clip the segment to the canopy's box.
	double Enter = 0.0;
	double Exit = 1.0;
	for (int32 Axis = 0; Axis < 3; ++Axis)
	{
		if (FMath::Abs(Delta[Axis]) < UE_DOUBLE_SMALL_NUMBER)
		{
			if (Start[Axis] < Low[Axis] || Start[Axis] > High[Axis])
			{
				return false;
			}
			continue;
		}
		double Near = (Low[Axis] - Start[Axis]) / Delta[Axis];
		double Far = (High[Axis] - Start[Axis]) / Delta[Axis];
		if (Near > Far)
		{
			Swap(Near, Far);
		}
		Enter = FMath::Max(Enter, Near);
		Exit = FMath::Min(Exit, Far);
		if (Enter > Exit)
		{
			return false;
		}
	}
	// Walk the cells the segment's footprint crosses, in order, and stop at the first leaf column it is
	// inside of.
	const double SizeX = FMath::Max((High.X - Low.X) / GridSize, UE_KINDA_SMALL_NUMBER);
	const double SizeY = FMath::Max((High.Y - Low.Y) / GridSize, UE_KINDA_SMALL_NUMBER);
	const FVector EnterPoint = Start + Delta * Enter;
	int32 X = CanopyCellOf(EnterPoint.X, Low.X, SizeX);
	int32 Y = CanopyCellOf(EnterPoint.Y, Low.Y, SizeY);
	const int32 StepX = Delta.X > UE_DOUBLE_SMALL_NUMBER ? 1 : (Delta.X < -UE_DOUBLE_SMALL_NUMBER ? -1 : 0);
	const int32 StepY = Delta.Y > UE_DOUBLE_SMALL_NUMBER ? 1 : (Delta.Y < -UE_DOUBLE_SMALL_NUMBER ? -1 : 0);
	double Time = Enter;
	for (int32 Step = 0; Step < GridSize * 2 + 2; ++Step)
	{
		const double NextX = StepX > 0 ? (Low.X + (X + 1) * SizeX - Start.X) / Delta.X
			: (StepX < 0 ? (Low.X + X * SizeX - Start.X) / Delta.X : TNumericLimits<double>::Max());
		const double NextY = StepY > 0 ? (Low.Y + (Y + 1) * SizeY - Start.Y) / Delta.Y
			: (StepY < 0 ? (Low.Y + Y * SizeY - Start.Y) / Delta.Y : TNumericLimits<double>::Max());
		const double CellEnd = FMath::Max(Time, FMath::Min3(NextX, NextY, Exit));
		const int32 Cell = CellIndex(X, Y);
		const double Bottom = CellBottom[Cell];
		const double Top = CellTop[Cell];
		if (Top >= Bottom)
		{
			const double FromZ = Start.Z + Delta.Z * Time;
			const double ToZ = Start.Z + Delta.Z * CellEnd;
			if (FMath::Max(FromZ, ToZ) >= Bottom && FMath::Min(FromZ, ToZ) <= Top)
			{
				double Hit = Time;
				if (FromZ < Bottom)
				{
					Hit = (Bottom - Start.Z) / Delta.Z;
				}
				else if (FromZ > Top)
				{
					Hit = (Top - Start.Z) / Delta.Z;
				}
				OutFraction = FMath::Clamp(Hit, Time, CellEnd);
				return true;
			}
		}
		if (CellEnd >= Exit)
		{
			return false;
		}
		if (NextX <= NextY)
		{
			X += StepX;
		}
		if (NextY <= NextX)
		{
			Y += StepY;
		}
		if (X < 0 || X >= GridSize || Y < 0 || Y >= GridSize)
		{
			return false;
		}
		Time = CellEnd;
	}
	return false;
}
