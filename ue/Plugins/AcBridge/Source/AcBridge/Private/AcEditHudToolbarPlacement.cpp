#include "AcEditHudToolbarPlacement.h"

#include "Containers/Array.h"
#include "Math/UnrealMathUtility.h"

/**
 * The largest share of any one obstacle (grown by Gap) that Rect covers, 0 when it covers none; a sliver (half a unit)
 * counts as none. The share, not the area: a corner of the chat is better covered than most of the item shortcuts.
 */
static double AcToolbarCoveredShare(const FBox2D& Rect, TConstArrayView<FBox2D> Obstacles, double Gap)
{
	double Share = 0.0;
	for (const FBox2D& Obstacle : Obstacles)
	{
		if (!Obstacle.bIsValid)
		{
			continue;
		}
		const FBox2D Grown = Obstacle.ExpandBy(Gap);
		const double Width = FMath::Min(Rect.Max.X, Grown.Max.X) - FMath::Max(Rect.Min.X, Grown.Min.X);
		const double Height = FMath::Min(Rect.Max.Y, Grown.Max.Y) - FMath::Max(Rect.Min.Y, Grown.Min.Y);
		if (Width > 0.5 && Height > 0.5)
		{
			const double Area = FMath::Max(1.0, Grown.GetArea());
			Share = FMath::Max(Share, FMath::Max(Width * Height / Area, 1.0e-6));
		}
	}
	return Share;
}

/** Value kept in [Low, High], or Low where the room is too small for the plate. */
static double AcToolbarClampAxis(double Value, double Low, double High)
{
	return High < Low ? Low : FMath::Clamp(Value, Low, High);
}

FVector2D AcEditHudToolbarPlacement::Place(const FVector2D& ToolbarSize, const FVector2D& CanvasSize, const FVector2D& Home,
	const FBox2D& CurrentRect, TConstArrayView<FBox2D> Obstacles, double Gap, double Margin)
{
	const double LowX = Margin;
	const double HighX = CanvasSize.X - Margin - ToolbarSize.X;
	const double LowY = Margin;
	const double HighY = CanvasSize.Y - Margin - ToolbarSize.Y;
	const auto Clamp = [&](const FVector2D& TopLeft)
	{
		return FVector2D(AcToolbarClampAxis(TopLeft.X, LowX, HighX), AcToolbarClampAxis(TopLeft.Y, LowY, HighY));
	};
	const auto Covered = [&](const FVector2D& TopLeft)
	{
		return AcToolbarCoveredShare(FBox2D(TopLeft, TopLeft + ToolbarSize), Obstacles, Gap);
	};
	const FVector2D HomeTopLeft = Clamp(Home);
	if (Covered(HomeTopLeft) <= 0.0)
	{
		return HomeTopLeft;
	}
	if (CurrentRect.bIsValid)
	{
		const FVector2D CurrentTopLeft = Clamp(CurrentRect.Min);
		if (CurrentTopLeft.Equals(CurrentRect.Min, 0.5) && Covered(CurrentTopLeft) <= 0.0)
		{
			return CurrentTopLeft;
		}
	}
	TArray<double, TInlineAllocator<48>> Xs = {HomeTopLeft.X, LowX, HighX};
	TArray<double, TInlineAllocator<48>> Ys = {HomeTopLeft.Y, LowY, HighY};
	for (const FBox2D& Obstacle : Obstacles)
	{
		if (Obstacle.bIsValid)
		{
			Xs.Add(Obstacle.Min.X - Gap - ToolbarSize.X);
			Xs.Add(Obstacle.Max.X + Gap);
			Ys.Add(Obstacle.Min.Y - Gap - ToolbarSize.Y);
			Ys.Add(Obstacle.Max.Y + Gap);
		}
	}
	FVector2D Best = HomeTopLeft;
	double BestCovered = TNumericLimits<double>::Max();
	double BestDistance = TNumericLimits<double>::Max();
	for (const double X : Xs)
	{
		for (const double Y : Ys)
		{
			const FVector2D TopLeft = Clamp(FVector2D(X, Y));
			const double Share = Covered(TopLeft);
			const double Distance = FVector2D::DistSquared(TopLeft, HomeTopLeft);
			if (Share < BestCovered - 0.001 || (FMath::Abs(Share - BestCovered) <= 0.001 && Distance < BestDistance))
			{
				Best = TopLeft;
				BestCovered = Share;
				BestDistance = Distance;
			}
		}
	}
	return Best;
}
