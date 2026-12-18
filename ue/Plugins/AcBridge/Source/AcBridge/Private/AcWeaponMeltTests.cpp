#include "Util/AcWeaponMelt.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

static void AcStandFor(AcWeaponMelt::FState& State, float Heat, const FVector& Feet, double& InOutNow, double Seconds,
	const AcWeaponMelt::FTuning& Tuning, bool bOnSnow = true)
{
	constexpr float Step = 0.1f;
	for (double Elapsed = 0.0; Elapsed < Seconds - 1.0e-6; Elapsed += Step)
	{
		InOutNow += Step;
		AcWeaponMelt::Advance(State, Heat, bOnSnow, Feet, 100.0f, InOutNow, Step, Tuning);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcWeaponMeltRateTest, "Mattekar.Seasons.WeaponMelt.Rate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcWeaponMeltRateTest::RunTest(const FString& Parameters)
{
	const AcWeaponMelt::FTuning Tuning;
	TestEqual(TEXT("no fire, no melt"), AcWeaponMelt::CapFor(0.0f, Tuning), 0.0f);
	TestEqual(TEXT("one weapon reaches its cap"), AcWeaponMelt::CapFor(1.0f, Tuning), Tuning.CapOne);
	TestEqual(TEXT("two weapons reach theirs"), AcWeaponMelt::CapFor(2.0f, Tuning), Tuning.CapTwo);
	TestEqual(TEXT("more than two is still two"), AcWeaponMelt::CapFor(3.0f, Tuning), Tuning.CapTwo);
	TestTrue(TEXT("a minor (glow-only) weapon melts less than a full one"),
		AcWeaponMelt::CapFor(0.5f, Tuning) < AcWeaponMelt::CapFor(1.0f, Tuning));
	// A fire spell's crater is 0.75..1 (AcSpellGround::ComputeCraterMetrics).
	TestTrue(TEXT("dual wield stays well below a fire spell"), AcWeaponMelt::CapFor(2.0f, Tuning) < 0.75f &&
		AcWeaponMelt::RadiusFor(2.0f, Tuning) < 135.0f);
	TestTrue(TEXT("two weapons' melt spreads wider than one's"),
		AcWeaponMelt::RadiusFor(2.0f, Tuning) > AcWeaponMelt::RadiusFor(1.0f, Tuning));

	const FVector Feet(1000.0, 2000.0, 100.0);
	AcWeaponMelt::FState One;
	AcWeaponMelt::FState Two;
	double NowOne = 0.0;
	double NowTwo = 0.0;
	AcStandFor(One, 1.0f, Feet, NowOne, 1.0, Tuning);
	AcStandFor(Two, 2.0f, Feet, NowTwo, 1.0, Tuning);
	TestEqual(TEXT("standing keeps one patch"), One.Patches.Num(), 1);
	TestTrue(TEXT("one weapon melts at its rate"), FMath::IsNearlyEqual(One.Patches[0].Strength,
		Tuning.RisePerSecondOne * 1.0f, 0.002f));
	TestTrue(TEXT("two melt faster"), Two.Patches[0].Strength > One.Patches[0].Strength * 1.5f);
	AcStandFor(One, 1.0f, Feet, NowOne, 60.0, Tuning);
	AcStandFor(Two, 2.0f, Feet, NowTwo, 60.0, Tuning);
	TestEqual(TEXT("one weapon settles at its cap"), One.Patches[0].Strength, Tuning.CapOne);
	TestEqual(TEXT("two settle at theirs"), Two.Patches[0].Strength, Tuning.CapTwo);

	// Sheathing one of two eases the melt back to one weapon's depth, no faster than it deepened.
	AcStandFor(Two, 1.0f, Feet, NowTwo, 0.2, Tuning);
	TestTrue(TEXT("losing a weapon eases back"), Two.Patches[0].Strength < Tuning.CapTwo &&
		Two.Patches[0].Strength > Tuning.CapOne);
	AcStandFor(Two, 1.0f, Feet, NowTwo, 30.0, Tuning);
	TestEqual(TEXT("to one weapon's cap"), Two.Patches[0].Strength, Tuning.CapOne);

	AcWeaponMelt::FState Bare;
	double NowBare = 0.0;
	AcStandFor(Bare, 2.0f, Feet, NowBare, 5.0, Tuning, false);
	TestTrue(TEXT("no snow underfoot, nothing melts"), Bare.Patches.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcWeaponMeltRefillTest, "Mattekar.Seasons.WeaponMelt.Refill",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcWeaponMeltRefillTest::RunTest(const FString& Parameters)
{
	const AcWeaponMelt::FTuning Tuning;
	AcWeaponMelt::FState State;
	double Now = 0.0;
	const FVector Feet(0.0, 0.0, 100.0);
	AcStandFor(State, 1.0f, Feet, Now, 60.0, Tuning);

	// A shuffle within a step carries the melt along with the feet.
	const FVector Shuffled = Feet + FVector(Tuning.StepCm * 0.5f, 0.0, 0.0);
	AcStandFor(State, 1.0f, Shuffled, Now, 0.1, Tuning);
	TestEqual(TEXT("a shuffle keeps one patch"), State.Patches.Num(), 1);
	TestEqual(TEXT("centred on the feet"), State.Patches[0].AbsoluteCm, Shuffled);

	// Stepping away leaves the patch to refill and starts a fresh one at the feet.
	const FVector Moved = Feet + FVector(Tuning.StepCm + 10.0f, 0.0, 0.0);
	AcStandFor(State, 1.0f, Moved, Now, 0.1, Tuning);
	TestEqual(TEXT("a new patch under the feet"), State.Patches.Num(), 2);
	TestFalse(TEXT("the old one is left"), State.Patches[0].IsUnderFeet());
	TestTrue(TEXT("the new one starts shallow"), State.Patches[1].IsUnderFeet() &&
		State.Patches[1].Strength < 0.05f);
	TestTrue(TEXT("the left patch still shows"), AcWeaponMelt::StrengthAt(State.Patches[0], Now, Tuning) > 0.25f);

	// Sheathing leaves the last patch too; every patch refills within RefillSeconds and is dropped.
	AcStandFor(State, 0.0f, Moved, Now, 0.1, Tuning);
	TestFalse(TEXT("sheathing leaves the patch under the feet"), State.Patches.Last().IsUnderFeet());
	AcStandFor(State, 0.0f, Moved, Now, Tuning.RefillSeconds + 0.5, Tuning);
	TestTrue(TEXT("the snow refills"), State.Patches.IsEmpty());

	// Walking on leaves nothing behind: each step's patch never got deep enough to show.
	for (int32 Step = 0; Step < 10; ++Step)
	{
		AcStandFor(State, 1.0f, Feet + FVector(Step * (Tuning.StepCm + 5.0f), 0.0, 0.0), Now, 0.1, Tuning);
	}
	TestEqual(TEXT("a walk keeps only the patch under the feet"), State.Patches.Num(), 1);

	// Stopping at many spots keeps only the newest few, dropping the oldest, the nearest to refilled.
	const auto SpotAt = [&Feet, &Tuning](int32 Spot)
	{
		return Feet + FVector(0.0, Spot * (Tuning.StepCm + 5.0f), 0.0);
	};
	for (int32 Spot = 0; Spot < AcWeaponMelt::MaxPatches + 4; ++Spot)
	{
		AcStandFor(State, 1.0f, SpotAt(Spot), Now, 1.0, Tuning);
	}
	TestEqual(TEXT("patches are capped"), State.Patches.Num(), AcWeaponMelt::MaxPatches);
	TestTrue(TEXT("the newest is under the feet"), State.Patches.Last().IsUnderFeet());

	// With the set full, a spot half melted and stepped off stays (#8687: it vanished at once).
	AcStandFor(State, 1.0f, SpotAt(AcWeaponMelt::MaxPatches + 4), Now, 0.1, Tuning);
	TestTrue(TEXT("the spot just stepped off stays"), State.Patches.ContainsByPredicate(
		[&SpotAt, Now, &Tuning](const AcWeaponMelt::FPatch& Patch)
		{
			return !Patch.IsUnderFeet() && Patch.AbsoluteCm.Equals(SpotAt(AcWeaponMelt::MaxPatches + 3)) &&
				AcWeaponMelt::StrengthAt(Patch, Now, Tuning) > AcWeaponMelt::MinKeptStrength;
		}));

	// Stepping off a deep melt keeps it: the faint patches each step starts go first.
	AcWeaponMelt::FState Backed;
	double NowBacked = 0.0;
	AcStandFor(Backed, 1.0f, Feet, NowBacked, 10.0, Tuning);
	for (int32 Step = 1; Step <= 10; ++Step)
	{
		AcStandFor(Backed, 1.0f, Feet - FVector(Step * (Tuning.StepCm + 5.0f), 0.0, 0.0), NowBacked, 0.1, Tuning);
	}
	TestTrue(TEXT("the deep melt stepped off stays"), Backed.Patches.ContainsByPredicate(
		[NowBacked, &Tuning](const AcWeaponMelt::FPatch& Patch)
		{
			return !Patch.IsUnderFeet() && AcWeaponMelt::StrengthAt(Patch, NowBacked, Tuning) > Tuning.CapOne * 0.9f;
		}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcWeaponMeltCarriedTest, "Mattekar.Seasons.WeaponMelt.Carried",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcWeaponMeltCarriedTest::RunTest(const FString& Parameters)
{
	constexpr float Rate = 0.015f;
	TestEqual(TEXT("no fire keeps carried snow"), AcWeaponMelt::MeltCarriedSnow(0.2f, 0.0f, 10.0f, Rate), 0.2f);
	TestTrue(TEXT("one weapon melts it"), FMath::IsNearlyEqual(AcWeaponMelt::MeltCarriedSnow(0.2f, 1.0f, 4.0f, Rate),
		0.2f - 4.0f * Rate, 1.0e-5f));
	TestTrue(TEXT("two melt it twice as fast"), FMath::IsNearlyEqual(
		AcWeaponMelt::MeltCarriedSnow(0.2f, 2.0f, 4.0f, Rate), 0.2f - 8.0f * Rate, 1.0e-5f));
	TestEqual(TEXT("and never below bare"), AcWeaponMelt::MeltCarriedSnow(0.2f, 1.0f, 60.0f, Rate), 0.0f);
	return true;
}

#endif
