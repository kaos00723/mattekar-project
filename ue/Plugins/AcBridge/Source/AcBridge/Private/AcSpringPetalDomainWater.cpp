#include "AcSpringPetalDomain.h"

#include "AcWaterDomain.h"
#include "Engine/World.h"
#include "Math/RandomStream.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif

// A tree feeds a few small eddies just past the bank. Seed in absolute space
// so a world rebase, camera turn or later visit cannot reshuffle the leaves.
static void ScatterShoreLeaves(const FVector& Root, TFunctionRef<bool(FVector2D)> IsWet,
	TFunctionRef<void(FVector2D, float, const FRandomStream&)> Add)
{
	const uint32 Seed = HashCombine(GetTypeHash(FMath::RoundToInt32(Root.X)), GetTypeHash(FMath::RoundToInt32(Root.Y)));
	const FRandomStream Groups(Seed);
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
	for (int32 Index = 0; Index < FMath::Min(Roots.Num(), AcSpringPetals::MaxCrowns) &&
		FloatingLeaves.Num() < MaxFloatingLeaves; ++Index)
	{
		ScatterShoreLeaves(Roots[Index], IsWet, Add);
	}
}

#if WITH_DEV_AUTOMATION_TESTS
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
