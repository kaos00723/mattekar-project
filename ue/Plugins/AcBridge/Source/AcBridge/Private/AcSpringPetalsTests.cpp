#include "AcSpringPetals.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcSpringPetalDomain.h"

#include "Containers/Map.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshSocket.h"
#include "Misc/AutomationTest.h"

static TArray<AcSpringPetals::FCrown> MakePetalCrowns(int32 Count, float Bloom)
{
	TArray<AcSpringPetals::FCrown> Crowns;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		AcSpringPetals::FCrown& Crown = Crowns.AddDefaulted_GetRef();
		Crown.Id = 100 + Index;
		Crown.Bloom = Bloom;
		for (int32 Shoot = 0; Shoot < 8; ++Shoot)
		{
			Crown.Shoots.Add({FVector(Index * 1000.0, Shoot * 40.0, 600.0), Shoot / 8.0f});
		}
	}
	return Crowns;
}

static bool PetalGroundAtZero(const FVector&, float& OutGroundZ)
{
	OutGroundZ = 0.0f;
	return true;
}

static bool PetalNoGround(const FVector&, float&)
{
	return false;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSpringPetalBudgetTest, "Mattekar.Seasons.SpringPetals.Budgets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSpringPetalBudgetTest::RunTest(const FString&)
{
	using namespace AcSpringPetals;
	FSimulation Simulation;
	// Far more crowns than ever reach the simulation, all in full bloom, for two minutes.
	const TArray<FCrown> Crowns = MakePetalCrowns(30, 1.0f);
	int32 PeakFalling = 0;
	int32 PeakResting = 0;
	int32 WorstFallingHere = 0;
	int32 WorstRestingHere = 0;
	constexpr float Dt = 1.0f / 30.0f;
	for (int32 Tick = 0; Tick < 3600; ++Tick)
	{
		Simulation.Tick(Tick * Dt, Dt, Crowns, FVector(120.0, 0.0, 0.0), true, PetalGroundAtZero);
		PeakFalling = FMath::Max(PeakFalling, Simulation.CountFalling());
		PeakResting = FMath::Max(PeakResting, Simulation.CountResting());
		TMap<uint64, int32> Falling;
		TMap<uint64, int32> Resting;
		for (const FPetal& Petal : Simulation.GetPetals())
		{
			++(Petal.bResting ? Resting : Falling).FindOrAdd(Petal.CrownId);
		}
		for (const TPair<uint64, int32>& Pair : Falling)
		{
			WorstFallingHere = FMath::Max(WorstFallingHere, Pair.Value);
		}
		for (const TPair<uint64, int32>& Pair : Resting)
		{
			WorstRestingHere = FMath::Max(WorstRestingHere, Pair.Value);
		}
	}
	TestTrue(TEXT("petals fell"), PeakFalling > 0);
	TestTrue(TEXT("petals came to rest on verified ground"), PeakResting > 0);
	TestTrue(FString::Printf(TEXT("in the air at once: %d <= %d"), PeakFalling, MaxFalling), PeakFalling <= MaxFalling);
	TestTrue(FString::Printf(TEXT("at rest at once: %d <= %d"), PeakResting, MaxResting), PeakResting <= MaxResting);
	TestTrue(TEXT("one crown's petals in the air stay within its cap"), WorstFallingHere <= MaxFallingPerCrown);
	TestTrue(TEXT("one crown's trace stays within its cap"), WorstRestingHere <= MaxRestingPerCrown);

	// A thin bloom sheds far less than a full one over the same time.
	FSimulation Thin;
	const TArray<FCrown> One = MakePetalCrowns(1, 0.1f);
	const TArray<FCrown> Full = MakePetalCrowns(1, 1.0f);
	FSimulation Rich;
	int32 ThinSeen = 0;
	int32 RichSeen = 0;
	for (int32 Tick = 0; Tick < 3600; ++Tick)
	{
		Thin.Tick(Tick * Dt, Dt, One, FVector::ZeroVector, true, PetalNoGround);
		Rich.Tick(Tick * Dt, Dt, Full, FVector::ZeroVector, true, PetalNoGround);
		ThinSeen += Thin.CountFalling();
		RichSeen += Rich.CountFalling();
	}
	TestTrue(FString::Printf(TEXT("thin bloom sheds less (%d vs %d petal-ticks)"), ThinSeen, RichSeen), ThinSeen < RichSeen);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSpringPetalLifetimeTest, "Mattekar.Seasons.SpringPetals.Lifetimes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSpringPetalLifetimeTest::RunTest(const FString&)
{
	using namespace AcSpringPetals;
	constexpr float Dt = 1.0f / 30.0f;
	const TArray<FCrown> Crowns = MakePetalCrowns(2, 1.0f);
	FSimulation Simulation;
	int32 Tick = 0;
	auto RunUntilResting = [&](TConstArrayView<FCrown> Shedding)
	{
		for (const int32 End = Tick + 3600; Tick < End && Simulation.CountResting() == 0; ++Tick)
		{
			Simulation.Tick(Tick * Dt, Dt, Shedding, FVector::ZeroVector, true, PetalGroundAtZero);
		}
	};
	RunUntilResting(Crowns);
	TestTrue(TEXT("a petal rests"), Simulation.CountResting() > 0);
	for (const FPetal& Petal : Simulation.GetPetals())
	{
		if (Petal.bResting)
		{
			TestEqual(TEXT("a resting petal lies on the verified ground"), Petal.Location.Z, 0.0);
		}
	}

	// A crown that unloads or hides takes its petals and its trace with it at once; the other keeps its own.
	const uint64 Gone = Crowns[0].Id;
	TArray<FCrown> Remaining = {Crowns[1]};
	Simulation.Tick(Tick * Dt, Dt, Remaining, FVector::ZeroVector, true, PetalGroundAtZero);
	++Tick;
	bool bLeftBehind = false;
	for (const FPetal& Petal : Simulation.GetPetals())
	{
		bLeftBehind |= Petal.CrownId == Gone;
	}
	TestFalse(TEXT("nothing left behind by an unloaded crown"), bLeftBehind);

	// A crown whose bloom fades to zero is gone too.
	RunUntilResting(Remaining);
	Remaining[0].Bloom = 0.0f;
	Simulation.Tick(Tick * Dt, Dt, Remaining, FVector::ZeroVector, true, PetalGroundAtZero);
	++Tick;
	TestEqual(TEXT("zero bloom leaves nothing"), Simulation.GetPetals().Num(), 0);

	// Disabled (zero weight, indoors, Original View, reduced motion) clears every petal at once.
	RunUntilResting(Crowns);
	TestTrue(TEXT("petals again before the toggle"), Simulation.GetPetals().Num() > 0);
	Simulation.Tick(Tick * Dt, Dt, Crowns, FVector::ZeroVector, false, PetalGroundAtZero);
	TestEqual(TEXT("a toggle off leaves nothing"), Simulation.GetPetals().Num(), 0);

	// A trace fades and goes on its own.
	FSimulation Fading;
	const TArray<FCrown> One = MakePetalCrowns(1, 1.0f);
	int32 Step = 0;
	for (; Step < 3600 && Fading.CountResting() == 0; ++Step)
	{
		Fading.Tick(Step * Dt, Dt, One, FVector::ZeroVector, true, PetalGroundAtZero);
	}
	TestTrue(TEXT("a petal rests to fade"), Fading.CountResting() > 0);
	float LastVisibility = 1.0f;
	bool bFaded = false;
	for (int32 Hold = 0; Hold < static_cast<int32>((RestSeconds + 1.0f) / Dt); ++Hold, ++Step)
	{
		Fading.Tick(Step * Dt, Dt, One, FVector::ZeroVector, true, PetalGroundAtZero);
		for (const FPetal& Petal : Fading.GetPetals())
		{
			if (Petal.bResting && Petal.Age > RestSeconds - FadeSeconds)
			{
				LastVisibility = FMath::Min(LastVisibility, FSimulation::Visibility(Petal));
				bFaded = true;
			}
		}
	}
	TestTrue(TEXT("a resting petal fades before it goes"), bFaded && LastVisibility < 0.5f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSpringPetalGroundTest, "Mattekar.Seasons.SpringPetals.VerifiedGroundOnly",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSpringPetalGroundTest::RunTest(const FString&)
{
	using namespace AcSpringPetals;
	constexpr float Dt = 1.0f / 30.0f;
	const TArray<FCrown> Crowns = MakePetalCrowns(3, 1.0f);
	FSimulation Simulation;
	int32 PeakFalling = 0;
	for (int32 Tick = 0; Tick < 1800; ++Tick)
	{
		Simulation.Tick(Tick * Dt, Dt, Crowns, FVector::ZeroVector, true, PetalNoGround);
		PeakFalling = FMath::Max(PeakFalling, Simulation.CountFalling());
		if (Simulation.CountResting() > 0)
		{
			AddError(TEXT("a petal rested where the ground was not verified"));
			break;
		}
		for (const FPetal& Petal : Simulation.GetPetals())
		{
			if (Petal.Age > MaxFallSeconds)
			{
				AddError(TEXT("a petal with no ground outlived its fall"));
				return false;
			}
		}
	}
	TestTrue(TEXT("petals still fell and faded"), PeakFalling > 0);

	// A world-origin rebase moves every cached petal with it.
	FSimulation Moved;
	for (int32 Tick = 0; Tick < 600 && Moved.GetPetals().Num() == 0; ++Tick)
	{
		Moved.Tick(Tick * Dt, Dt, Crowns, FVector::ZeroVector, true, PetalGroundAtZero);
	}
	if (TestTrue(TEXT("a petal to rebase"), Moved.GetPetals().Num() > 0))
	{
		const FVector Before = Moved.GetPetals()[0].Location;
		Moved.Shift(FVector(-1000.0, 500.0, 0.0));
		TestEqual(TEXT("rebased with the origin"), Moved.GetPetals()[0].Location, Before + FVector(-1000.0, 500.0, 0.0));
	}
	return true;
}

// The terrain steps up from 0 to 100 cm at x = 0; past x = 200 nothing is verified.
static bool PetalSteppedGround(const FVector& From, float& OutGroundZ)
{
	if (From.X > 200.0)
	{
		return false;
	}
	OutGroundZ = From.X > 0.0 ? 100.0f : 0.0f;
	return true;
}

/** The first burst a lone crown sheds at this bloom, from an empty simulation. */
static int32 FirstPetalBurst(float Bloom, int32 Seed)
{
	using namespace AcSpringPetals;
	FSimulation Simulation;
	Simulation.SetSeed(Seed);
	const TArray<FCrown> One = MakePetalCrowns(1, Bloom);
	constexpr float Dt = 1.0f / 30.0f;
	for (int32 Tick = 0; Tick < 600; ++Tick)
	{
		Simulation.Tick(Tick * Dt, Dt, One, FVector::ZeroVector, true, PetalGroundAtZero);
		if (Simulation.GetPetals().Num() > 0)
		{
			return Simulation.GetPetals().Num();
		}
	}
	return 0;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSpringPetalLandingTest, "Mattekar.Seasons.SpringPetals.Landing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSpringPetalLandingTest::RunTest(const FString&)
{
	using namespace AcSpringPetals;
	// A burst is two to six petals at full bloom and two when thin.
	int32 FewestRich = TNumericLimits<int32>::Max();
	int32 MostRich = 0;
	for (int32 Seed = 1; Seed <= 40; ++Seed)
	{
		const int32 Rich = FirstPetalBurst(1.0f, Seed);
		FewestRich = FMath::Min(FewestRich, Rich);
		MostRich = FMath::Max(MostRich, Rich);
		TestEqual(TEXT("a thin bloom's burst is two petals"), FirstPetalBurst(0.1f, Seed), 2);
	}
	TestTrue(FString::Printf(TEXT("a full bloom's bursts stay within two to six (%d..%d)"), FewestRich, MostRich),
		FewestRich >= 2 && MostRich <= 6 && MostRich > FewestRich);

	// Released over the low ground, the wind carries petals onto the step and past it: each settles on the ground
	// checked where it lands, never at the height sampled at its release, and none rests past the verified ground.
	TArray<FCrown> Crowns = MakePetalCrowns(1, 1.0f);
	for (FShoot& Shoot : Crowns[0].Shoots)
	{
		Shoot.Location = FVector(-40.0, Shoot.Location.Y, 300.0);
	}
	constexpr float Dt = 1.0f / 30.0f;
	FSimulation Simulation;
	int32 Settled = 0;
	int32 SettledOnStep = 0;
	for (int32 Tick = 0; Tick < 1800; ++Tick)
	{
		Simulation.Tick(Tick * Dt, Dt, Crowns, FVector(110.0, 0.0, 0.0), true, PetalSteppedGround);
		for (const FPetal& Petal : Simulation.GetPetals())
		{
			if (!Petal.bResting || Petal.Age > Dt * 1.5f)
			{
				continue;
			}
			++Settled;
			SettledOnStep += Petal.Location.X > 0.0 ? 1 : 0;
			float Expected = 0.0f;
			if (!PetalSteppedGround(Petal.Location, Expected))
			{
				AddError(FString::Printf(TEXT("a petal rested on unverified ground at x=%.0f"), Petal.Location.X));
			}
			else if (!FMath::IsNearlyEqual(Petal.Location.Z, static_cast<double>(Expected), 0.01))
			{
				AddError(FString::Printf(TEXT("a petal at x=%.0f rests at z=%.1f, not its ground %.0f"), Petal.Location.X,
					Petal.Location.Z, Expected));
			}
		}
	}
	TestTrue(FString::Printf(TEXT("drifting petals settle on the step (%d of %d)"), SettledOnStep, Settled),
		SettledOnStep > 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSpringPetalShootsTest, "Mattekar.Seasons.SpringPetals.Shoots",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSpringPetalShootsTest::RunTest(const FString&)
{
	// Authored shoots: the crown's Shoot_NN sockets and their phases; other sockets are not shoots.
	UStaticMesh* Crown = NewObject<UStaticMesh>();
	auto AddSocket = [Crown](const TCHAR* Name, const FVector& Location, const TCHAR* Tag)
	{
		UStaticMeshSocket* Socket = NewObject<UStaticMeshSocket>(Crown);
		Socket->SocketName = Name;
		Socket->RelativeLocation = Location;
		Socket->Tag = Tag;
		Crown->Sockets.Add(Socket);
	};
	AddSocket(TEXT("Shoot_00"), FVector(10.0, 20.0, 400.0), TEXT("phase=0.25;weight=0.8;opening=0.625"));
	AddSocket(TEXT("Shoot_01"), FVector(-30.0, 5.0, 450.0), TEXT(""));
	AddSocket(TEXT("Pivot_00"), FVector(0.0, 0.0, 300.0), TEXT(""));
	const TArray<AcSpringPetals::FShoot> Authored = UAcSpringPetalDomain::ReadLocalShoots(*Crown);
	if (TestEqual(TEXT("two shoots from the sockets"), Authored.Num(), 2))
	{
		TestEqual(TEXT("a shoot sits at its socket"), Authored[0].Location, FVector(10.0, 20.0, 400.0));
		TestEqual(TEXT("a shoot's phase from its tag"), Authored[0].Phase, 0.25f);
		TestEqual(TEXT("a shoot's opening from its tag"), Authored[0].Opening, 0.625f);
		TestEqual(TEXT("no tag, phase 0"), Authored[1].Phase, 0.0f);
	}

	// No sockets: points through the upper part of the bounds.
	UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	if (!TestNotNull(TEXT("the engine sphere"), Sphere))
	{
		return false;
	}
	const FBox Bounds = Sphere->GetBoundingBox();
	const TArray<AcSpringPetals::FShoot> Spread = UAcSpringPetalDomain::ReadLocalShoots(*Sphere);
	TestEqual(TEXT("a spread of fallback shoots"), Spread.Num(), 16);
	for (const AcSpringPetals::FShoot& Shoot : Spread)
	{
		if (!Bounds.IsInside(Shoot.Location) || Shoot.Location.Z < Bounds.GetCenter().Z)
		{
			AddError(FString::Printf(TEXT("fallback shoot %s outside the crown"), *Shoot.Location.ToString()));
			break;
		}
	}
	TestEqual(TEXT("the same mesh spreads the same shoots"), UAcSpringPetalDomain::ReadLocalShoots(*Sphere)[3].Location,
		Spread[3].Location);
	return true;
}

#endif
