#include "AcSpringPetalDomain.h"

#include "AcWaterDomain.h"
#include "AcWorldStreamer.h"
#include "Engine/World.h"
#include "Math/RandomStream.h"
#include "Util/AcFrameMath.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif

static uint32 ShoreLeafSeed(const FVector2D& Point)
{
	return HashCombine(GetTypeHash(FMath::RoundToInt32(Point.X)), GetTypeHash(FMath::RoundToInt32(Point.Y)));
}

// A tree feeds a few small eddies just past the bank. Seed in absolute space
// so a world rebase, camera turn or later visit cannot reshuffle the leaves.
static void ScatterShoreLeaves(const FVector& Root, TFunctionRef<bool(FVector2D)> IsWet,
	TFunctionRef<void(FVector2D, float, const FRandomStream&)> Add)
{
	const FRandomStream Groups(ShoreLeafSeed(FVector2D(Root)));
	const float Start = Groups.FRand() * UE_TWO_PI;
	for (int32 Index = 0; Index < 46; ++Index)
	{
		const float Angle = Start + Index * 2.399963f;
		const FVector2D Centre = FVector2D(Root) + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) *
			Groups.FRandRange(360.0f, 1350.0f);
		const FRandomStream Cluster(Groups.GetUnsignedInt());
		if (!IsWet(Centre))
		{
			continue;
		}
		const float Phase = Cluster.FRand() * UE_TWO_PI;
		const int32 Count = Cluster.RandRange(3, 9);
		for (int32 Leaf = 0; Leaf < Count; ++Leaf)
		{
			const float East = Cluster.FRandRange(-65.0f, 65.0f);
			const float South = Cluster.FRandRange(-90.0f, 90.0f);
			const FRandomStream Detail(Cluster.GetUnsignedInt());
			Add(Centre + FVector2D(East, South), Phase + Cluster.FRandRange(-0.45f, 0.45f), Detail);
		}
	}
}

namespace
{
	struct FRiverSnag
	{
		FVector2D Centre = FVector2D::ZeroVector;
		FVector2D Downstream = FVector2D::ZeroVector;
		FVector2D Inland = FVector2D::ZeroVector;
	};
}

// Start at an existing wet leaf. A line across the mouth of a pocket must
// meet land in both directions, with water farther inland in between. Require
// water past the upstream point as well, so a closed end cannot stand in for it.
static bool TryFindRiverSnag(const FVector2D& Centre, const FVector2D& Root, const FVector3f& Flow,
	TFunctionRef<bool(FVector2D)> IsWet, TFunctionRef<bool(FVector2D)> IsBank, FRiverSnag& OutSnag)
{
	if (Flow.Z <= 0.0f)
	{
		return false;
	}
	const FVector2D Downstream = FVector2D(Flow.X, Flow.Y).GetSafeNormal();
	FVector2D Inland(Downstream.Y, -Downstream.X);
	if (FVector2D::DotProduct(Inland, Root - Centre) < 0.0)
	{
		Inland *= -1.0;
	}
	const FVector2D Mouth = Centre + Inland * 210.0;
	const FVector2D Reach = Downstream * 1600.0;
	if (!IsBank(Mouth - Reach) || !IsBank(Mouth + Reach) ||
		!IsWet(Centre + Inland * 260.0) || !IsBank(Centre + Inland * 650.0) ||
		!IsWet(Centre - Inland * 500.0) || !IsWet(Centre - Reach - Inland * 500.0))
	{
		return false;
	}
	OutSnag = { Centre, Downstream, Inland };
	return true;
}

static int32 SnagLeafCount(int32 Available)
{
	// Leave sparse eddies alone and at least a quarter of the source tree's
	// leaves free. Only one tree can feed a snag in the whole floating batch.
	return Available < 36 ? 0 : FMath::Min(64, Available * 3 / 4);
}

static FVector2D HookPoint(const FRiverSnag& Snag, int32 Pair, bool bHead, const FRandomStream& Random)
{
	// Fold half the leaves back onto the upstream turn. The other half
	// describe the whole hook, falling away to singles along the tail.
	// Interleave both so losing cards at the view limit just thins the raft.
	const double Sample = FMath::Frac(Pair * 0.618033989);
	const double Along = bHead ? FMath::Lerp(0.60, 0.83, Sample) : Sample;
	const double Angle = 0.16 + Along * 4.12 + Random.FRandRange(-0.055, 0.055);
	const double Width = bHead ? 17.0 : FMath::Lerp(9.0, 21.0, Along);
	const double Radius = FMath::Lerp(128.0, 52.0, Along) + Random.FRandRange(-Width, Width);
	return Snag.Centre + Snag.Downstream * (1.43 * Radius * FMath::Cos(Angle)) +
		Snag.Inland * (0.80 * Radius * FMath::Sin(Angle));
}

bool UAcSpringPetalDomain::TryGatherRiverSnag(const FVector2D& Root, const FVector2D& View, int32 First)
{
	const int32 Count = SnagLeafCount(FloatingLeaves.Num() - First);
	if (Count == 0)
	{
		return false;
	}

	auto IsWet = [this](FVector2D Point)
	{
		float Height = 0.0f;
		return Water->TryGetShelteredWaterHeight(Point, Height);
	};
	auto IsBank = [this](FVector2D Point) { return Water->IsShoreBank(Point); };
	// Prefer the pocket closest to this tree, independent of camera heading.
	FRiverSnag Snag;
	int32 Best = INDEX_NONE;
	double BestDistance = TNumericLimits<double>::Max();
	for (int32 Probe = First; Probe < FloatingLeaves.Num(); ++Probe)
	{
		const FVector2D Centre(FloatingLeaves[Probe].Centre);
		const double Distance = FVector2D::DistSquared(Centre, Root);
		if (Distance >= BestDistance)
		{
			continue;
		}
		constexpr double Cell = AcUtil::AcLandblockMeters * AcUtil::AcToUe / 8.0;
		const FVector3f Flow = Streamer->GetRiverFlow(FMath::RoundToInt32(Centre.X / Cell),
			FMath::RoundToInt32(-Centre.Y / Cell));
		if (TryFindRiverSnag(Centre, Root, Flow, IsWet, IsBank, Snag))
		{
			Best = Probe;
			BestDistance = Distance;
		}
	}
	if (Best == INDEX_NONE)
	{
		return false;
	}

	// Reuse the eddy orbit and each card's heading. Failed placements stay
	// in their original eddies, including at the edge of the view.
	const FFloatingLeaf Anchor = FloatingLeaves[Best];
	const FRandomStream Random(ShoreLeafSeed(Snag.Centre));
	bool bPlacedLeaf = false;
	for (int32 Slot = 0; Slot < Count; ++Slot)
	{
		const FRandomStream Detail(Random.GetUnsignedInt());
		const bool bHead = Slot % 2 != 0;
		const FVector2D Point = HookPoint(Snag, Slot / 2, bHead, Detail);
		float Sheet = 0.0f;
		if (FVector2D::DistSquared(Point, View) > FMath::Square(3200.0) ||
			!Water->TryGetShelteredWaterHeight(Point, Sheet) ||
			FMath::Abs(Sheet + 1.1 - Anchor.Centre.Z) > 0.5)
		{
			continue;
		}
		FFloatingLeaf& Leaf = FloatingLeaves[First + Slot];
		Leaf.Centre = FVector(Point, Sheet + 1.1f);
		const float Spread = bHead ? 0.16f : 0.42f;
		Leaf.Phase = Anchor.Phase + Detail.FRandRange(-Spread, Spread);
		Leaf.Length = bHead ? Detail.FRandRange(20.0f, 28.0f) : Detail.FRandRange(16.5f, 25.0f);
		const float Turn = Detail.FRand();
		const FLinearColor Copper = Turn < 0.14f ? FLinearColor(0.46f, 0.175f, 0.028f) :
			Turn < 0.57f ? FLinearColor(0.28f, 0.056f, 0.009f) : FLinearColor(0.12f, 0.029f, 0.006f);
		Leaf.Pigment = (Copper * Detail.FRandRange(0.46f, 1.0f)).ToFColor(false);
		bPlacedLeaf = true;
	}
	return bPlacedLeaf;
}

void UAcSpringPetalDomain::GatherFloatingLeaves(const UWorld& World, const FVector& Camera)
{
	const FVector Origin(World.OriginLocation);
	const FVector View = Camera + Origin;
	const double Now = World.GetTimeSeconds();
	if (Now < NextWaterSearch && FVector::DistSquared(View, LastWaterSearch) < FMath::Square(300.0))
	{
		return;
	}
	NextWaterSearch = Now + 0.5;
	LastWaterSearch = View;
	FloatingLeaves.Reset();
	TArray<FVector> Roots;
	VisitLeafHosts(World, Camera, [&Roots, &Origin](const UStaticMeshComponent&, const FTransform& Transform, int32)
	{
		Roots.Add(Transform.GetLocation() + Origin);
	});
	Roots.Sort([&View](const FVector& A, const FVector& B)
	{
		return FVector::DistSquared(A, View) < FVector::DistSquared(B, View);
	});
	auto IsWet = [this](FVector2D Point)
	{
		float Height = 0.0f;
		return Water->TryGetShelteredWaterHeight(Point, Height);
	};
	auto Add = [&](FVector2D Point, float Phase, const FRandomStream& Random)
	{
		float Sheet = 0.0f;
		if (FloatingLeaves.Num() >= MaxFloatingLeaves ||
			FVector2D::DistSquared(Point, FVector2D(View)) > FMath::Square(3200.0) ||
			!Water->TryGetShelteredWaterHeight(Point, Sheet))
		{
			return;
		}
		FFloatingLeaf& Leaf = FloatingLeaves.AddDefaulted_GetRef();
		Leaf.Centre = FVector(Point, Sheet + 1.1f);
		Leaf.Phase = Phase;
		Leaf.Heading = Random.FRand() * UE_TWO_PI;
		Leaf.Length = Random.FRandRange(11.5f, 18.5f);
		const float Turn = Random.FRand();
		const FLinearColor Tint = Turn < 0.16f ? FLinearColor(0.73f, 0.35f, 0.065f) :
			Turn < 0.50f ? FLinearColor(0.60f, 0.165f, 0.028f) : FLinearColor(0.32f, 0.093f, 0.026f);
		Leaf.Pigment = (Tint * Random.FRandRange(0.39f, 0.86f)).ToFColor(false);
	};
	bool bSnagged = false;
	for (int32 Index = 0; Index < FMath::Min(Roots.Num(), AcSpringPetals::MaxCrowns) &&
		FloatingLeaves.Num() < MaxFloatingLeaves; ++Index)
	{
		const int32 First = FloatingLeaves.Num();
		ScatterShoreLeaves(Roots[Index], IsWet, Add);
		if (!bSnagged)
		{
			bSnagged = TryGatherRiverSnag(FVector2D(Roots[Index]), FVector2D(View), First);
		}
	}
}

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcAutumnRiverSnagTest, "Mattekar.Seasons.Autumn.RiverSnag",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcAutumnRiverSnagTest::RunTest(const FString&)
{
	const FVector2D Root(0.0, 800.0);
	const FVector3f Current(1.0f, 0.0f, 0.5f);
	FRiverSnag Snag;
	auto Wet = [](FVector2D Point)
	{
		return Point.Y < (FMath::Abs(Point.X) < 900.0 ? 400.0 : -100.0);
	};
	auto Bank = [&Wet](FVector2D Point) { return !Wet(Point); };
	auto Straight = [](FVector2D Point) { return Point.Y < 400.0; };
	TestFalse(TEXT("A straight bank leaves the eddies alone"),
		TryFindRiverSnag(FVector2D::ZeroVector, Root, Current, Straight,
			[&Straight](FVector2D Point) { return !Straight(Point); }, Snag));
	TestFalse(TEXT("Still water has no lee"),
		TryFindRiverSnag(FVector2D::ZeroVector, Root, FVector3f::ZeroVector, Wet, Bank, Snag));
	TestFalse(TEXT("Missing upstream coverage is not a point"),
		TryFindRiverSnag(FVector2D::ZeroVector, Root, Current, Wet,
			[&Bank](FVector2D Point) { return Point.X >= 0.0 && Bank(Point); }, Snag));
	TestTrue(TEXT("An open river bend catches leaves"),
		TryFindRiverSnag(FVector2D::ZeroVector, Root, Current, Wet, Bank, Snag));
	TestTrue(TEXT("A sparse group stays loose"), SnagLeafCount(12) == 0);
	TestTrue(TEXT("The hook borrows a capped share of the tree's leaves"),
		SnagLeafCount(60) == 45 && SnagLeafCount(96) == 64);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcAutumnShoreTest, "Mattekar.Seasons.Autumn.Shore",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcAutumnShoreTest::RunTest(const FString&)
{
	const FVector Root(3265335.0, -3502395.0, 2800.0);
	auto Gather = [&Root](double Shore)
	{
		TArray<FVector2D> Points;
		ScatterShoreLeaves(Root, [Shore](FVector2D Point) { return Point.X < Shore; },
			[&Points](FVector2D Point, float, const FRandomStream&) { Points.Add(Point); });
		return Points;
	};
	const TArray<FVector2D> Bend = Gather(Root.X - 400.0);
	TestTrue(TEXT("A nearby bank receives several groups"), Bend.Num() > 9);
	TestTrue(TEXT("The same tree keeps its eddies across visits"), Bend == Gather(Root.X - 400.0));
	TestTrue(TEXT("An inland tree cannot seed distant water"), Gather(Root.X - 1600.0).IsEmpty());
	return true;
}
#endif
