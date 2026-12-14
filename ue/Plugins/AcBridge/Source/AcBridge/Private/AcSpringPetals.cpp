#include "AcSpringPetals.h"

#include "Containers/Set.h"
#include "Math/UnrealMathUtility.h"

namespace AcSpringPetals
{
	/** A petal fades in over this long after it leaves its shoot. */
	static constexpr float FadeInSeconds = 0.3f;
	/** A petal with no verified ground fades over the last this-long of its fall. */
	static constexpr float FallFadeSeconds = 1.5f;
	/** How far from its shoot a petal leaves, cm. */
	static constexpr float ReleaseJitterCm = 15.0f;
	/** A petal bound for verified ground still goes if it has not landed by now (a crown far above its ground). */
	static constexpr float GroundedFallSeconds = 3.0f * MaxFallSeconds;
	/** The flutter's lateral reach, cm/s. */
	static constexpr float FlutterCmPerSecond = 28.0f;
	/** Within this height of its ground a falling petal checks the ground again where it is now, every tick. */
	static constexpr float LandingRecheckCm = 60.0f;
}

void AcSpringPetals::FSimulation::Tick(double Now, float Dt, TConstArrayView<FCrown> Crowns, const FVector& Wind,
	bool bEnabled, FGroundQuery Ground)
{
	if (!bEnabled)
	{
		Reset();
		return;
	}
	TSet<uint64> Live;
	Live.Reserve(Crowns.Num());
	for (const FCrown& Crown : Crowns)
	{
		if (Crown.Bloom > 0.0f && Crown.Shoots.Num() > 0)
		{
			Live.Add(Crown.Id);
		}
	}
	// A crown that stopped shedding (unloaded, hidden, out of range, faded) takes its petals and traces with it.
	Petals.RemoveAllSwap([&Live](const FPetal& Petal) { return !Live.Contains(Petal.CrownId); }, EAllowShrinking::No);
	for (auto It = CrownStates.CreateIterator(); It; ++It)
	{
		if (!Live.Contains(It.Key()))
		{
			It.RemoveCurrent();
		}
	}
	for (const FCrown& Crown : Crowns)
	{
		if (!Live.Contains(Crown.Id))
		{
			continue;
		}
		if (FCrownState* State = CrownStates.Find(Crown.Id))
		{
			if (Now >= State->NextGust && !Crown.Crest.IsNearlyZero())
			{
				// Wait for the crest. A strong front crosses the ordinary threshold on its way up.
				State->Crest = FVector::ZeroVector;
				State->bSampling = true;
				State->bFlurry = false;
				State->NextGust = Now + (Crown.LeafTurn.IsSet() ? 8.0 : 12.0);
				State->NextPetal = Now + 0.42;
			}
			if (State->bSampling)
			{
				if (Crown.Crest.SizeSquared() > State->Crest.SizeSquared())
				{
					State->Crest = Crown.Crest;
				}
				State->bFlurry |= Crown.bStrongFront;
				if (Now < State->NextPetal)
				{
					continue;
				}
				State->bSampling = false;
				const int32 Count = Crown.LeafTurn.IsSet() ? (State->bFlurry ? Random.RandRange(8, 10) : Random.RandRange(5, 7))
					: State->bFlurry ? Random.RandRange(20, MaxFallingPerCrown) : Random.RandRange(6, 10);
				State->Remaining = FMath::RoundToInt(Count * Crown.Bloom);
			}
			if (Now >= State->NextPetal)
			{
				Emit(Now, Crown, *State, Ground);
			}
		}
		else
		{
			// Newly in view: wait a moment, so crowns coming into range do not all shed together.
			CrownStates.Add(Crown.Id).NextPetal = Now + Random.FRandRange(0.5f, MinQuietGapSeconds);
		}
	}
	Advance(Dt, Wind, Ground);
}

void AcSpringPetals::FSimulation::Emit(double Now, const FCrown& Crown, FCrownState& State, FGroundQuery Ground)
{
	const float Strength = FMath::Clamp(Crown.Bloom, 0.0f, 1.0f);
	const bool bLeaf = Crown.LeafTurn.IsSet();
	const bool bCarried = State.Remaining > 0;
	if (bCarried)
	{
		--State.Remaining;
	}
	State.NextPetal = Now + (State.Remaining > 0 ?
		(State.bFlurry || bLeaf ? Random.FRandRange(0.045f, 0.076f) : Random.FRandRange(0.10f, 0.21f)) :
		Random.FRandRange(MinQuietGapSeconds, MaxQuietGapSeconds) * (bLeaf ? 0.85f : 1.0f) / FMath::Max(Strength, 0.25f));
	int32 Falling = 0;
	int32 FallingHere = 0;
	for (const FPetal& Petal : Petals)
	{
		if (!Petal.bResting)
		{
			++Falling;
			FallingHere += Petal.CrownId == Crown.Id ? 1 : 0;
		}
	}
	if (FallingHere < (bLeaf ? MaxLeavesPerCrown : MaxFallingPerCrown) && Falling < (bLeaf ? MaxFallingLeaves : MaxFalling))
	{
		// Sample a few open sprays and take the one projecting farthest downwind.
		// Vary the contenders each time so one exposed twig never supplies the whole drift.
		int32 Selected = Random.RandHelper(Crown.Shoots.Num());
		if (bCarried)
		{
			for (int32 Trial = 1; Trial < 5; ++Trial)
			{
				const int32 Other = Random.RandHelper(Crown.Shoots.Num());
				if (FVector::DotProduct(Crown.Shoots[Other].Location - Crown.Shoots[Selected].Location, State.Crest) > 0.0)
				{
					Selected = Other;
				}
			}
		}
		const FShoot& Shoot = Crown.Shoots[Selected];
		FPetal& Petal = Petals.AddDefaulted_GetRef();
		Petal.CrownId = Crown.Id;
		Petal.LeafTurn = Crown.LeafTurn;
		Petal.Location = Shoot.Location;
		if (!bLeaf)
		{
			Petal.Location += FVector(Random.FRandRange(-1.0f, 1.0f), Random.FRandRange(-1.0f, 1.0f),
				Random.FRandRange(-1.0f, 1.0f)) * ReleaseJitterCm;
		}
		Petal.Velocity = FVector(0.0, 0.0, -0.5 * SinkCmPerSecond);
		if (bCarried)
		{
			Petal.Drift = State.Crest * (State.bFlurry ? Random.FRandRange(0.58f, 0.95f) : Random.FRandRange(0.40f, 0.69f));
			if (bLeaf)
			{
				Petal.Drift *= 0.77;
			}
			Petal.Velocity = Petal.Drift * 0.55 + FVector(0.0, 0.0, Random.FRandRange(18.0f, 62.0f));
		}
		Petal.Phase = Shoot.Phase * UE_TWO_PI + Random.FRandRange(0.0f, 1.0f);
		Petal.SpinRate = Random.FRandRange(2.0f, 5.0f) * (Random.RandHelper(2) == 0 ? -1.0f : 1.0f);
		if (bLeaf)
		{
			// Mostly across the gust. Each leaf keeps its own swing plane as the gust dies away.
			Petal.SwingHeading = bCarried ? static_cast<float>(FMath::Atan2(Petal.Drift.Y, Petal.Drift.X)) + UE_HALF_PI +
				Random.FRandRange(-1.05f, 1.05f) : Petal.Phase;
		}
		float GroundZ = 0.0f;
		Petal.bHasGround = Ground(Petal.Location, GroundZ) && GroundZ < Petal.Location.Z;
		Petal.GroundZ = GroundZ;
	}
}

void AcSpringPetals::FSimulation::Advance(float Dt, const FVector& Wind, FGroundQuery Ground)
{
	const float Catch = 1.0f - FMath::Exp(-3.0f * Dt);
	for (int32 Index = Petals.Num() - 1; Index >= 0; --Index)
	{
		FPetal& Petal = Petals[Index];
		Petal.Age += Dt;
		const bool bLeaf = Petal.LeafTurn.IsSet();
		if (Petal.bResting)
		{
			if (Petal.Age >= (bLeaf ? FadeSeconds : RestSeconds))
			{
				Petals.RemoveAtSwap(Index, EAllowShrinking::No);
			}
			continue;
		}
		// A petal sinks unevenly and slips sideways as it turns, carried by a share of the wind.
		const float Flutter = Petal.Phase + Petal.Age;
		const float Lift = Petal.Drift.IsNearlyZero() ? 0.0f : 1.0f - FMath::SmoothStep(0.5f, 5.0f, Petal.Age);
		const float Sink = bLeaf ? 142.0f : SinkCmPerSecond;
		const FVector Target = Wind * WindShare + Petal.Drift * Lift +
			FVector(FMath::Cos(Flutter * 2.3f), FMath::Sin(Flutter * 1.9f), 0.0f) * FlutterCmPerSecond +
			FVector(0.0, 0.0, -Sink * (1.0f - 0.67f * Lift + 0.45f * FMath::Sin(Flutter * 3.1f)));
		Petal.Velocity += (Target - Petal.Velocity) * Catch;
		Petal.Location += Petal.Velocity * Dt;
		if (bLeaf)
		{
			// Add the change in the pendulum arc before checking the landing. Each pass dips
			// through the middle and briefly lifts at the turn, independent of frame rate.
			const float Before = Petal.Swing(Petal.Age - Dt);
			const float After = Petal.Swing(Petal.Age);
			const FVector Across(FMath::Cos(Petal.SwingHeading), FMath::Sin(Petal.SwingHeading), 0.0);
			Petal.Location += Across * (39.0f * (After - Before));
			Petal.Location.Z += 11.0f * (After * After - Before * Before);
		}
		Petal.SpinRadians += Petal.SpinRate * Dt;
		if (Petal.bHasGround && Petal.Location.Z <= Petal.GroundZ + LandingRecheckCm)
		{
			// The wind has carried it since its release: verify the ground where it is about to land, from just above
			// it, so it settles only on ground checked at this spot. Ground it loses fades it out in the air.
			const FVector From = Petal.Location + FVector(0.0, 0.0, LandingRecheckCm);
			float GroundZ = 0.0f;
			Petal.bHasGround = Ground(From, GroundZ) && GroundZ < From.Z;
			if (Petal.bHasGround)
			{
				Petal.GroundZ = GroundZ;
			}
			else
			{
				Petal.Age = FMath::Max(Petal.Age, MaxFallSeconds - FallFadeSeconds);
			}
		}
		if (Petal.bHasGround && Petal.Location.Z <= Petal.GroundZ)
		{
			int32 Resting = 0;
			int32 RestingHere = 0;
			for (const FPetal& Other : Petals)
			{
				if (Other.bResting)
				{
					++Resting;
					RestingHere += Other.CrownId == Petal.CrownId ? 1 : 0;
				}
			}
			if (Resting >= (bLeaf ? MaxRestingLeaves : MaxResting) || RestingHere >= MaxRestingPerCrown)
			{
				Petals.RemoveAtSwap(Index, EAllowShrinking::No);
				continue;
			}
			Petal.Location.Z = Petal.GroundZ;
			Petal.Velocity = FVector::ZeroVector;
			Petal.Age = 0.0f;
			Petal.bResting = true;
		}
		else if (Petal.Age >= (Petal.bHasGround ? GroundedFallSeconds : MaxFallSeconds))
		{
			Petals.RemoveAtSwap(Index, EAllowShrinking::No);
		}
	}
}

void AcSpringPetals::FSimulation::Shift(const FVector& Offset)
{
	for (FPetal& Petal : Petals)
	{
		Petal.Location += Offset;
		Petal.GroundZ += static_cast<float>(Offset.Z);
	}
}

void AcSpringPetals::FSimulation::Reset()
{
	Petals.Reset();
	CrownStates.Reset();
}

int32 AcSpringPetals::FSimulation::CountFalling() const
{
	int32 Count = 0;
	for (const FPetal& Petal : Petals)
	{
		Count += Petal.bResting ? 0 : 1;
	}
	return Count;
}

int32 AcSpringPetals::FSimulation::CountResting() const
{
	return Petals.Num() - CountFalling();
}

float AcSpringPetals::FSimulation::Visibility(const FPetal& Petal)
{
	if (Petal.bResting)
	{
		const float Lifetime = Petal.LeafTurn.IsSet() ? FadeSeconds : RestSeconds;
		return FMath::Clamp((Lifetime - Petal.Age) / FadeSeconds, 0.0f, 1.0f);
	}
	const float In = FMath::Clamp(Petal.Age / (Petal.LeafTurn.IsSet() ? 0.14f : FadeInSeconds), 0.0f, 1.0f);
	return Petal.bHasGround ? In : In * FMath::Clamp((MaxFallSeconds - Petal.Age) / FallFadeSeconds, 0.0f, 1.0f);
}
