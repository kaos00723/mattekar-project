#include "AcEditHudNameBarPlacement.h"

#include "Algo/Sort.h"
#include "Containers/Array.h"
#include "Math/NumericLimits.h"
#include "Math/UnrealMathUtility.h"

bool AcEditHudNameBarPlacement::Overlaps(const FBox2D& A, const FBox2D& B)
{
	return FMath::Min(A.Max.X, B.Max.X) - FMath::Max(A.Min.X, B.Min.X) > 0.5 &&
		FMath::Min(A.Max.Y, B.Max.Y) - FMath::Max(A.Min.Y, B.Min.Y) > 0.5;
}

bool AcEditHudNameBarPlacement::IsClear(const FBox2D& Rect, TConstArrayView<FBox2D> Obstacles)
{
	for (const FBox2D& Obstacle : Obstacles)
	{
		if (Obstacle.bIsValid && Overlaps(Rect, Obstacle))
		{
			return false;
		}
	}
	return true;
}

/**
 * Where a row of Length may start along one axis of a frame side spanning [SideMin, SideMax]: the side's own ends first
 * (Preferred, then the other), then a gap past each obstacle's edge along that axis, nearest Preferred first. Only
 * starts that keep the row on the canvas ([0, CanvasLength]) and beside the frame (along at least half of the row, or of
 * the side where that is shorter) count.
 */
static TArray<double> AcNameBarStarts(double SideMin, double SideMax, double Length, double Preferred, double Gap,
	double CanvasLength, TConstArrayView<FBox2D> Obstacles, bool bAlongX)
{
	TArray<double> Starts;
	// Beside the frame: at least half the row along it, or half the side where the side is shorter than the row (a
	// frame narrower than half its row, the link status dot, could never have half the row along it and would always
	// get its row over itself).
	const double MinShared = FMath::Min(Length, SideMax - SideMin) * 0.5;
	const auto Add = [&](double Start)
	{
		const double Shared = FMath::Min(Start + Length, SideMax) - FMath::Max(Start, SideMin);
		if (Start >= -0.5 && Start + Length <= CanvasLength + 0.5 && Shared >= MinShared - 0.01 &&
			!Starts.ContainsByPredicate([Start](double Known) { return FMath::IsNearlyEqual(Known, Start, 0.01); }))
		{
			Starts.Add(Start);
		}
	};
	const double Other = FMath::IsNearlyEqual(Preferred, SideMin) ? SideMax - Length : SideMin;
	Add(Preferred);
	Add(Other);
	TArray<double> Slid;
	for (const FBox2D& Obstacle : Obstacles)
	{
		if (Obstacle.bIsValid)
		{
			Slid.Add((bAlongX ? Obstacle.Max.X : Obstacle.Max.Y) + Gap);
			Slid.Add((bAlongX ? Obstacle.Min.X : Obstacle.Min.Y) - Gap - Length);
		}
	}
	Algo::Sort(Slid, [Preferred](double A, double B) { return FMath::Abs(A - Preferred) < FMath::Abs(B - Preferred); });
	for (const double Start : Slid)
	{
		Add(Start);
	}
	return Starts;
}

FAcEditHudNameBarPlacement AcEditHudNameBarPlacement::Place(const FBox2D& Frame, const FVector2D& RowSize, double Gap,
	const FVector2D& CanvasSize, TConstArrayView<FBox2D> Obstacles)
{
	const double Width = RowSize.X;
	const double Height = RowSize.Y;
	const auto Row = [Width, Height](double Left, double Top)
	{
		return FBox2D(FVector2D(Left, Top), FVector2D(Left + Width, Top + Height));
	};
	// From the frame's left edge, or its right one where the left would run off the canvas (the link status dot).
	const bool bPreferRight = Frame.Min.X + Width > CanvasSize.X && Frame.Max.X - Width >= 0.0;
	const double PreferredLeft = bPreferRight ? Frame.Max.X - Width : Frame.Min.X;
	const TArray<double> Lefts = AcNameBarStarts(Frame.Min.X, Frame.Max.X, Width, PreferredLeft, Gap, CanvasSize.X,
		Obstacles, true);
	const auto Make = [&Frame, Width](EAcEditHudNameBarSide Side, const FBox2D& Rect)
	{
		// Measured from the frame's right edge when the row ends there and does not start at its left one.
		const bool bFromRight = FMath::IsNearlyEqual(Rect.Max.X, Frame.Max.X, 0.01) &&
			!FMath::IsNearlyEqual(Rect.Min.X, Frame.Min.X, 0.01);
		return FAcEditHudNameBarPlacement{Side, bFromRight, Rect};
	};

	// Above, where the canvas has room for the whole row over the frame (else an element at the top edge goes beside).
	const double AboveTop = Frame.Min.Y - Height - Gap;
	if (AboveTop >= -0.5)
	{
		for (const double Left : Lefts)
		{
			if (IsClear(Row(Left, AboveTop), Obstacles))
			{
				return Make(EAcEditHudNameBarSide::Above, Row(Left, AboveTop));
			}
		}
	}
	// Beside it, right then left, its top on the frame's where it can be.
	const double PreferredTop = FMath::Clamp(Frame.Min.Y, 0.0, FMath::Max(0.0, CanvasSize.Y - Height));
	const TArray<double> Tops = AcNameBarStarts(Frame.Min.Y, Frame.Max.Y, Height, PreferredTop, Gap, CanvasSize.Y,
		Obstacles, false);
	for (const bool bRightSide : {true, false})
	{
		const double Left = bRightSide ? Frame.Max.X + Gap : Frame.Min.X - Gap - Width;
		if (Left < -0.5 || Left + Width > CanvasSize.X + 0.5)
		{
			continue;
		}
		for (const double Top : Tops)
		{
			if (IsClear(Row(Left, Top), Obstacles))
			{
				return FAcEditHudNameBarPlacement{bRightSide ? EAcEditHudNameBarSide::BesideRight
					: EAcEditHudNameBarSide::BesideLeft, false, Row(Left, Top)};
			}
		}
	}
	// Below, where the canvas has room for the whole row under the frame.
	const double BelowTop = Frame.Max.Y + Gap;
	if (BelowTop + Height <= CanvasSize.Y + 0.5)
	{
		for (const double Left : Lefts)
		{
			if (IsClear(Row(Left, BelowTop), Obstacles))
			{
				return Make(EAcEditHudNameBarSide::Below, Row(Left, BelowTop));
			}
		}
	}
	// Nowhere outside it: over its own element, at the place inside the frame that covers the least of anything else
	// (nothing, where some place is clear), its top edge first.
	const double InsideBottom = FMath::Max(Frame.Max.Y, PreferredTop + Height) + 0.5;
	double LeastCovered = TNumericLimits<double>::Max();
	FBox2D Least = Row(PreferredLeft, PreferredTop);
	for (const double Top : Tops)
	{
		if (Top < Frame.Min.Y - 0.5 && Top != PreferredTop)
		{
			continue;
		}
		if (Top + Height > InsideBottom)
		{
			continue;
		}
		for (const double Left : Lefts)
		{
			const FBox2D Candidate = Row(Left, Top);
			double Covered = 0.0;
			for (const FBox2D& Obstacle : Obstacles)
			{
				if (Obstacle.bIsValid && Overlaps(Candidate, Obstacle))
				{
					const FVector2D Shared = FVector2D::Min(Candidate.Max, Obstacle.Max) -
						FVector2D::Max(Candidate.Min, Obstacle.Min);
					Covered += Shared.X * Shared.Y;
				}
			}
			if (Covered < LeastCovered - 0.01)
			{
				LeastCovered = Covered;
				Least = Candidate;
			}
		}
	}
	return Make(EAcEditHudNameBarSide::Inside, Least);
}
