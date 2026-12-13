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
			if (Now >= State->NextBurst)
			{
				Emit(Now, Crown, *State, Ground);
			}
		}
		else
		{
			// Newly in view: wait a moment, so crowns coming into range do not all shed together.
			CrownStates.Add(Crown.Id).NextBurst = Now + Random.FRandRange(0.5f, MinBurstGapSeconds);
		}
	}
	Advance(Dt, Wind, Ground);
}

void AcSpringPetals::FSimulation::Emit(double Now, const FCrown& Crown, FCrownState& State, FGroundQuery Ground)
{
	const float Strength = FMath::Clamp(Crown.Bloom, 0.0f, 1.0f);
	State.NextBurst = Now + Random.FRandRange(MinBurstGapSeconds, MaxBurstGapSeconds) / FMath::Max(Strength, 0.25f);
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
	// Two to six at full bloom, two when thin.
	int32 Count = 2 + Random.RandHelper(1 + FMath::RoundToInt(Strength * 4.0f));
	Count = FMath::Min3(Count, MaxFallingPerCrown - FallingHere, MaxFalling - Falling);
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const FShoot& Shoot = Crown.Shoots[Random.RandHelper(Crown.Shoots.Num())];
		FPetal& Petal = Petals.AddDefaulted_GetRef();
		Petal.CrownId = Crown.Id;
		Petal.Location = Shoot.Location + FVector(Random.FRandRange(-1.0f, 1.0f), Random.FRandRange(-1.0f, 1.0f),
			Random.FRandRange(-1.0f, 1.0f)) * ReleaseJitterCm;
		Petal.Velocity = FVector(0.0, 0.0, -0.5 * SinkCmPerSecond);
		Petal.Phase = Shoot.Phase * UE_TWO_PI + Random.FRandRange(0.0f, 1.0f);
		Petal.SpinRate = Random.FRandRange(2.0f, 5.0f) * (Random.RandHelper(2) == 0 ? -1.0f : 1.0f);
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
		if (Petal.bResting)
		{
			if (Petal.Age >= RestSeconds)
			{
				Petals.RemoveAtSwap(Index, EAllowShrinking::No);
			}
			continue;
		}
		// A petal sinks unevenly and slips sideways as it turns, carried by a share of the wind.
		const float Flutter = Petal.Phase + Petal.Age;
		const FVector Target = Wind * WindShare + FVector(FMath::Cos(Flutter * 2.3f), FMath::Sin(Flutter * 1.9f), 0.0f) *
			FlutterCmPerSecond + FVector(0.0, 0.0, -SinkCmPerSecond * (1.0f + 0.45f * FMath::Sin(Flutter * 3.1f)));
		Petal.Velocity += (Target - Petal.Velocity) * Catch;
		Petal.Location += Petal.Velocity * Dt;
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
			if (Resting >= MaxResting || RestingHere >= MaxRestingPerCrown)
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
		return FMath::Clamp((RestSeconds - Petal.Age) / FadeSeconds, 0.0f, 1.0f);
	}
	const float In = FMath::Clamp(Petal.Age / FadeInSeconds, 0.0f, 1.0f);
	return Petal.bHasGround ? In : In * FMath::Clamp((MaxFallSeconds - Petal.Age) / FallFadeSeconds, 0.0f, 1.0f);
}
