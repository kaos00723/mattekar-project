#include "Util/AcWeaponMelt.h"

#include "Math/UnrealMathUtility.h"
#include "Util/AcSpellScour.h"

static float AcWeaponMeltByHeat(float Heat, float AtOne, float AtTwo)
{
	if (!(Heat > 0.0f))
	{
		return 0.0f;
	}
	return Heat <= 1.0f ? AtOne * Heat : FMath::Lerp(AtOne, AtTwo, FMath::Min(Heat - 1.0f, 1.0f));
}

float AcWeaponMelt::CapFor(float Heat, const FTuning& Tuning)
{
	return FMath::Clamp(AcWeaponMeltByHeat(Heat, Tuning.CapOne, Tuning.CapTwo), 0.0f, 1.0f);
}

float AcWeaponMelt::RiseFor(float Heat, const FTuning& Tuning)
{
	return FMath::Max(AcWeaponMeltByHeat(Heat, Tuning.RisePerSecondOne, Tuning.RisePerSecondTwo), 0.0f);
}

float AcWeaponMelt::RadiusFor(float Heat, const FTuning& Tuning)
{
	if (!(Heat > 0.0f))
	{
		return 0.0f;
	}
	return FMath::Max(Heat <= 1.0f ? Tuning.RadiusCmOne
		: FMath::Lerp(Tuning.RadiusCmOne, Tuning.RadiusCmTwo, FMath::Min(Heat - 1.0f, 1.0f)), 0.0f);
}

float AcWeaponMelt::StrengthAt(const FPatch& Patch, double Now, const FTuning& Tuning)
{
	if (Patch.IsUnderFeet())
	{
		return Patch.Strength;
	}
	return Patch.Strength * AcSpellScour::RefillEnvelope(Now - Patch.LeftSeconds, Tuning.RefillSeconds);
}

void AcWeaponMelt::Advance(FState& State, float Heat, bool bOnSnow, const FVector& FeetAbsoluteCm, float GroundZ,
	double Now, float Dt, const FTuning& Tuning)
{
	State.Patches.RemoveAll([Now, &Tuning](const FPatch& Patch)
	{
		return !Patch.IsUnderFeet() && StrengthAt(Patch, Now, Tuning) <= 0.0f;
	});
	FPatch* UnderFeet = !State.Patches.IsEmpty() && State.Patches.Last().IsUnderFeet() ? &State.Patches.Last() : nullptr;
	const bool bHeating = Heat > 0.0f && bOnSnow;
	if (UnderFeet && (!bHeating ||
		FVector::DistSquared2D(UnderFeet->StartAbsoluteCm, FeetAbsoluteCm) > FMath::Square(Tuning.StepCm)))
	{
		// Walking starts a patch every step that never gets to show: drop it rather than let it hold a place, or a
		// few steps would push out the melts the player stood in.
		if (UnderFeet->Strength < MinKeptStrength)
		{
			State.Patches.Pop();
		}
		else
		{
			UnderFeet->LeftSeconds = Now;
		}
		UnderFeet = nullptr;
	}
	if (!bHeating)
	{
		return;
	}
	if (!UnderFeet)
	{
		// The oldest left is the nearest to refilled.
		if (State.Patches.Num() >= MaxPatches)
		{
			State.Patches.RemoveAt(0);
		}
		FPatch& Started = State.Patches.AddDefaulted_GetRef();
		Started.StartAbsoluteCm = FeetAbsoluteCm;
		UnderFeet = &Started;
	}
	UnderFeet->AbsoluteCm = FeetAbsoluteCm;
	UnderFeet->GroundZ = GroundZ;
	// Losing a weapon (two to one) lets the melt ease back toward the lower cap at the same pace it deepened.
	UnderFeet->RadiusCm = RadiusFor(Heat, Tuning);
	UnderFeet->Strength = FMath::FInterpConstantTo(UnderFeet->Strength, CapFor(Heat, Tuning), FMath::Max(Dt, 0.0f),
		RiseFor(Heat, Tuning));
}

float AcWeaponMelt::MeltCarriedSnow(float DepthM, float Heat, float Seconds, float MeltPerSecondPerHeat)
{
	if (!(Heat > 0.0f))
	{
		return DepthM;
	}
	return FMath::Max(DepthM - FMath::Max(MeltPerSecondPerHeat, 0.0f) * Heat * FMath::Max(Seconds, 0.0f), 0.0f);
}
