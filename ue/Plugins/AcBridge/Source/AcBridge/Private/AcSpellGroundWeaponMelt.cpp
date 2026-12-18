// A wielded fire weapon melts the snow at the player's feet (#8687): the player's heat from
// UAcWeaponElementDomain drives AcWeaponMelt patches, published as scour slots behind the spells' own.

#include "AcSpellGroundDomain.h"

#include "AcEnvironmentSpatialService.h"
#include "AcWeaponElementDomain.h"
#include "HAL/IConsoleManager.h"

static TAutoConsoleVariable<int32> CVarWeaponMelt(TEXT("ac.Seasons.WeaponMelt"), 1,
	TEXT("A wielded fire weapon melts the Winter snow at the player's feet (#8687; 0 = off)."));
static TAutoConsoleVariable<float> CVarWeaponMeltRiseOne(TEXT("ac.Seasons.WeaponMelt.RiseOne"), 0.2f,
	TEXT("Melt strength gained per second while standing with one fire weapon."));
static TAutoConsoleVariable<float> CVarWeaponMeltRiseTwo(TEXT("ac.Seasons.WeaponMelt.RiseTwo"), 0.35f,
	TEXT("Melt strength gained per second while standing with two fire weapons (dual wield)."));
static TAutoConsoleVariable<float> CVarWeaponMeltCapOne(TEXT("ac.Seasons.WeaponMelt.CapOne"), 0.65f,
	TEXT("Deepest melt under one fire weapon, 0..1 (a fire spell's crater is 0.75..1)."));
static TAutoConsoleVariable<float> CVarWeaponMeltCapTwo(TEXT("ac.Seasons.WeaponMelt.CapTwo"), 0.72f,
	TEXT("Deepest melt under two fire weapons, 0..1 (a fire spell's crater is 0.75..1)."));
static TAutoConsoleVariable<float> CVarWeaponMeltRadiusOne(TEXT("ac.Seasons.WeaponMelt.RadiusOne"), 90.0f,
	TEXT("How wide one fire weapon's melt spreads at full strength, cm (a fire spell's crater is 135..360)."));
static TAutoConsoleVariable<float> CVarWeaponMeltRadiusTwo(TEXT("ac.Seasons.WeaponMelt.RadiusTwo"), 125.0f,
	TEXT("How wide two fire weapons' melt spreads at full strength, cm (a fire spell's crater is 135..360)."));
static TAutoConsoleVariable<float> CVarWeaponMeltStep(TEXT("ac.Seasons.WeaponMelt.StepCm"), 45.0f,
	TEXT("Moving farther than this from a melt patch leaves it to refill and starts a new one at the feet, cm."));
static TAutoConsoleVariable<float> CVarWeaponMeltRefill(TEXT("ac.Seasons.WeaponMelt.RefillSeconds"), 30.0f,
	TEXT("How long a melt patch left behind takes to refill, s."));

static AcWeaponMelt::FTuning AcWeaponMeltTuning()
{
	AcWeaponMelt::FTuning Tuning;
	Tuning.RisePerSecondOne = FMath::Max(CVarWeaponMeltRiseOne.GetValueOnGameThread(), 0.0f);
	Tuning.RisePerSecondTwo = FMath::Max(CVarWeaponMeltRiseTwo.GetValueOnGameThread(), 0.0f);
	Tuning.CapOne = FMath::Clamp(CVarWeaponMeltCapOne.GetValueOnGameThread(), 0.0f, 1.0f);
	Tuning.CapTwo = FMath::Clamp(CVarWeaponMeltCapTwo.GetValueOnGameThread(), 0.0f, 1.0f);
	Tuning.RadiusCmOne = FMath::Max(CVarWeaponMeltRadiusOne.GetValueOnGameThread(), 1.0f);
	Tuning.RadiusCmTwo = FMath::Max(CVarWeaponMeltRadiusTwo.GetValueOnGameThread(), 1.0f);
	Tuning.StepCm = FMath::Max(CVarWeaponMeltStep.GetValueOnGameThread(), 1.0f);
	Tuning.RefillSeconds = FMath::Max(CVarWeaponMeltRefill.GetValueOnGameThread(), 0.1f);
	return Tuning;
}

void UAcSpellGroundDomain::AdvanceWeaponMelt(const UWorld& World, const FVector& Origin, uint64 EnvironmentGeneration,
	uint32 PlayerId, const FVector& PlayerFeetAbsCm, bool bWinter, bool bHavePlayer, double Now, float Dt)
{
	// The melt is the Remastered weapon effects' (Original View and Effects Classic draw none): switching them off
	// drops it at once rather than letting it refill on screen.
	if (!bWinter || CVarWeaponMelt.GetValueOnGameThread() == 0 || !WeaponElements || !WeaponElements->IsActive())
	{
		WeaponMelt = AcWeaponMelt::FState{};
		return;
	}
	const float Heat = bHavePlayer ? WeaponElements->GetHeldFireHeat(PlayerId) : 0.0f;
	bool bOnSnow = false;
	float GroundZ = 0.0f;
	if (Heat > 0.0f)
	{
		FAcEnvironmentSpatialSampleV1 Spatial;
		double SampledZ = 0.0;
		AcSpellGround::FMark Mark;
		bOnSnow = QueryTracedSpatial(World, Origin, EnvironmentGeneration, PlayerFeetAbsCm,
				AcSpellGround::MaxStrikeHeightCm, Spatial, SampledZ) &&
			AcSpellGround::FindMark(Spatial, PlayerFeetAbsCm.Z, Mark);
		GroundZ = Mark.GroundZ;
	}
	AcWeaponMelt::Advance(WeaponMelt, Heat, bOnSnow, PlayerFeetAbsCm, GroundZ, Now, Dt, AcWeaponMeltTuning());
}

void UAcSpellGroundDomain::AppendWeaponMeltSlots(const FVector& Origin, double Now, float SeasonWeight, int32 Limit)
{
	if (WeaponMelt.Patches.IsEmpty())
	{
		return;
	}
	const AcWeaponMelt::FTuning Tuning = AcWeaponMeltTuning();
	const float SeasonScale = FMath::Clamp(SeasonWeight, 0.0f, 1.0f);
	// Newest first: the patch under the feet matters most when the spells leave little room.
	for (int32 Index = WeaponMelt.Patches.Num() - 1; Index >= 0 && PublishedScour.Slots.Num() < Limit; --Index)
	{
		const AcWeaponMelt::FPatch& Patch = WeaponMelt.Patches[Index];
		const float Strength = AcWeaponMelt::StrengthAt(Patch, Now, Tuning) * SeasonScale;
		if (Strength <= 0.002f)
		{
			continue;
		}
		AcSpellScour::FSlot& Slot = PublishedScour.Slots.AddDefaulted_GetRef();
		Slot.Start = FVector2D(Patch.AbsoluteCm.X - Origin.X, Patch.AbsoluteCm.Y - Origin.Y);
		Slot.End = Slot.Start;
		Slot.GroundZ = static_cast<float>(Patch.GroundZ - Origin.Z);
		// Melting, not blasting: the clearing widens as it deepens and pushes up no rim.
		Slot.RadiusCm = AcSpellScourEffectiveRadius(Patch.RadiusCm, Strength);
		Slot.Strength = Strength;
		Slot.RimStrength = 0.0f;
	}
}
