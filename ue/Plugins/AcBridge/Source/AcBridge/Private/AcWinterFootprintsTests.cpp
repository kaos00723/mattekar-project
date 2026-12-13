#include "AcWinterFootprints.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcWinterStrideTest, "Mattekar.Seasons.WinterFootprints.Stride",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcWinterStrideTest::RunTest(const FString&)
{
	FAcWinterStride Stride;
	TArray<FVector> Steps;
	TArray<FVector2D> Directions;
	TArray<bool> Sides;
	const auto Record = [&](const FVector& Position, const FVector2D& Forward, bool bRight)
	{
		Steps.Add(Position);
		Directions.Add(Forward);
		Sides.Add(bRight);
	};
	Stride.Advance(FVector::ZeroVector, FVector(50, 0, 0), 180, Record);
	Stride.Advance(FVector(50, 0, 0), FVector(50, 0, 0), 0, Record);
	TestTrue(TEXT("No print from standing or a partial pace"), Steps.IsEmpty());
	Stride.Advance(FVector(50, 0, 0), FVector(150, 0, 0), 180, Record);
	Stride.Advance(FVector(150, 0, 0), FVector(150, 305, 0), 1000, Record);
	if (!TestEqual(TEXT("Two walking steps and two longer running steps"), Steps.Num(), 4))
	{
		return false;
	}
	TestEqual(TEXT("Split frames retain distance"), Steps[0].X, 70.0);
	TestEqual(TEXT("Run after corner carries remainder"), FMath::RoundToDouble(Steps[2].Y), 145.0);
	TestTrue(TEXT("Direction follows the path"), Directions[1].Equals(FVector2D(1, 0)) &&
		Directions[2].Equals(FVector2D(0, 1)));
	TestTrue(TEXT("Alternate across speed and heading changes"), !Sides[0] && Sides[1] && !Sides[2] && Sides[3]);
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcWinterPressBudgetTest, "Mattekar.Seasons.WinterFootprints.PressBudget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcWinterPressBudgetTest::RunTest(const FString&)
{
	UAcWinterFootprints* Footprints = NewObject<UAcWinterFootprints>();
	Footprints->Grass.SetNum(3);
	TArray<FAcBiomeRestingPressV1::FStamp> Presses;
	Presses.SetNum(FAcBiomeRestingPressV1::MaxShaderStamps - 1);
	Presses.Last().Priority = FAcBiomeRestingPressV1::EPriority::RemotePlayer;
	Presses.Last().bCharacter = true;
	const int32 LastContact = Presses.Num() - 1;
	Footprints->AddGrassPresses(Presses);
	TestEqual(TEXT("Only the spare slot is used"), Presses.Num(), FAcBiomeRestingPressV1::MaxShaderStamps);
	Footprints->AddGrassPresses(Presses);
	TestEqual(TEXT("A full array stays bounded"), Presses.Num(), FAcBiomeRestingPressV1::MaxShaderStamps);
	TestTrue(TEXT("The last remote contact keeps its slot"), Presses[LastContact].bCharacter);
	return true;
}
#endif
