#pragma once

#include "AcDomain.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Math/Vector.h"
#include "UObject/NameTypes.h"
#include "AcSpellWakeDomain.generated.h"

class FAcSpellWakeFlights;
class FAcSpellWakeProjectileTracker;
class FAcSpellWindupBursts;
class UAcAssetLibrary;
class UAcEffectsDomain;
class UAcObjectMirror;
class UAcSpellEffectDomain;

/** Where a spell projectile that flew ended this frame (#8207, #8503): its strike, as the seasonal ground answers it. */
struct FAcSpellImpact
{
	/** Absolute world cm (world plus the origin rebase). */
	FVector AbsoluteCm{FVector::ZeroVector};
	/** The way it was flying, unit; zero when unknown. */
	FVector Direction{FVector::ZeroVector};
	/** The wake table's element (fire, frost, ...). */
	FName Element = NAME_None;
	/** Wake table strength, reach (cm) and outward spread (0..1) so ground craters and puffs scale with the spell. */
	float Strength = 1.6f;
	float ReachCm = 220.0f;
	float Spread = 0.4f;
};

/** A casting windup stage burst observed this frame (#5002, #8503). */
struct FAcSpellCastBurst
{
	/** Caster incarnation key so stages of the same windup coalesce into one growing cast ring. */
	uint64 CasterKey = 0;
	/** Orb position in absolute world cm. */
	FVector AbsoluteCm{FVector::ZeroVector};
	/** Charge stage in 0..1. */
	float Stage = 0.0f;
	/** Burst wake strength and reach (cm). */
	float Strength = 0.0f;
	float ReachCm = 0.0f;
};

/** One straight flight step a spell projectile moved this frame (#8503). */
struct FAcSpellFlightStep
{
	uint32 ObjectId = 0;
	FVector StartAbsoluteCm{FVector::ZeroVector};
	FVector EndAbsoluteCm{FVector::ZeroVector};
	FVector Direction{FVector::ZeroVector};
	FName Element = NAME_None;
	float Strength = 1.6f;
	float ReachCm = 220.0f;
	float Spread = 0.4f;
};

/** A non-projectile spell aura / buff / heal / debuff script landing on an actor this frame (#8503). */
struct FAcSpellAuraBurst
{
	uint32 ObjectId = 0;
	FVector AbsoluteCm{FVector::ZeroVector};
	float Level = 0.5f;
	bool bHarmful = false;
};

/**
 * Spell wakes (#4951; docs/remastered-temperate-wind-and-storm.md "Wind"): a spell projectile flying past stirs the air
 * along its path, a short gust laid over the weather's wind that everything the wind moves answers in its own way. Each
 * frame this follows every missile whose weenie the spell wake table names (FAcSpellWakeTable: by element, Shock Wave
 * and Whirling Blade the strongest), whether or not a Remastered look draws it, lays its flight down as straight
 * stretches (FAcSpellWakeFlights) and writes the newest into MPC_AcWeather (AcWindWake.h), where the plants, fire and
 * water read them and the CPU readers of the wind sample them. A casting windup blows outward from its orb too: each
 * stage it charges (FAcSpellWindupBursts, from the particle census) sends a burst of air out as a ring, stronger and
 * wider the further the windup has charged. Owns MPC_AcWeather's WindWake parameters. Registered after the object mirror,
 * whose actors place the projectiles and casters, and the Effects domain, whose census carries the windups.
 * ac.SpellWakes 0 turns it off, ac.SpellWakeScale scales every wake. The flights it follows also name where each
 * ended this frame (GetImpacts), which the seasonal ground answers (UAcSpellGroundDomain, #8207). Presentation only.
 */
UCLASS()
class ACBRIDGE_API UAcSpellWakeDomain final : public UAcDomain
{
	GENERATED_BODY()

public:
	void Initialize(UAcBridgeSubsystem& Owner) override;
	void TickDomain(const FAcFrameContextV2& Ctx, float Dt) override;
	void OnBridgeLost() override;
	bool IsWorldPresentationDomain() const override { return true; }

	/** The flights that ended this frame, oldest first; empty while spell wakes are off. */
	TConstArrayView<FAcSpellImpact> GetImpacts() const { return Impacts; }
	/** Casting windup bursts observed this frame; empty while spell wakes are off. */
	TConstArrayView<FAcSpellCastBurst> GetCastBursts() const { return CastBursts; }
	/** Active projectile flight steps observed this frame; empty while spell wakes are off. */
	TConstArrayView<FAcSpellFlightStep> GetFlightSteps() const { return FlightSteps; }
	/** Non-projectile spell aura / buff / heal / debuff bursts observed this frame; empty while spell wakes are off. */
	TConstArrayView<FAcSpellAuraBurst> GetAuraBursts() const { return AuraBursts; }

	/** Whether a retail PScriptType is a non-projectile spell aura (buff, heal, debuff, dispel, portal, breath). */
	static bool IsSpellAuraScriptType(uint32 ScriptType, bool& bOutHarmful);

private:
	/** Clear MPC_AcWeather's wakes, once, when it carries any. */
	void Clear(UWorld* World);
	/** Read new script-type events to tag spell-launched projectiles, queue fallback explode IDs and emit aura bursts. */
	void ReadScriptEvents(const FAcFrameContextV2& Ctx, double Now, const FVector& Origin,
		TArray<uint32, TInlineAllocator<8>>& OutFallbackExplodes);
	/** Send a burst out from each casting windup's orb that charged a stage this frame. */
	void ObserveWindups(const FAcFrameContextV2& Ctx, double Now);

	UPROPERTY(Transient)
	TObjectPtr<UAcAssetLibrary> Assets = nullptr;
	UPROPERTY(Transient)
	TObjectPtr<UAcObjectMirror> Mirror = nullptr;
	UPROPERTY(Transient)
	TObjectPtr<UAcEffectsDomain> Effects = nullptr;
	UPROPERTY(Transient)
	TObjectPtr<UAcSpellEffectDomain> SpellEffects = nullptr;
	TSharedPtr<FAcSpellWakeFlights> Flights;
	TSharedPtr<FAcSpellWindupBursts> WindupBursts;
	TSharedPtr<FAcSpellWakeProjectileTracker> ProjectileTracker;
	/** The census epoch WindupBursts tracks; a new one resets it. */
	uint32 WindupCensusBridgeEpoch = 0;
	uint32 WindupCensusParticleEpoch = 0;
	/** Cursor into the bridge's script-type event ring (~0u baselines on the first read without replaying retained events). */
	uint32 ScriptTypeLastSeq = ~0u;
	TArray<FAcSpellImpact> Impacts;
	TArray<FAcSpellCastBurst> CastBursts;
	TArray<FAcSpellFlightStep> FlightSteps;
	TArray<FAcSpellAuraBurst> AuraBursts;
	/** MPC_AcWeather carries a wake: the next frame without one clears it. */
	bool bPublished = false;
};
