#pragma once

#include "AcBiomeRestingPress.h"
#include "AcDomain.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Math/Vector.h"
#include "UObject/NameTypes.h"
#include "UObject/ObjectPtr.h"
#include "AcSpellGroundDomain.generated.h"

class AActor;
class UAcSeasonDomain;
class UAcSpellWakeDomain;
class UAcSpringPetalDomain;
class UAcSurfaceResponseDomain;
class UAcWorldStreamer;
class UDecalComponent;
class UMaterialInstanceDynamic;
class UNiagaraComponent;
struct FAcEnvironmentSpatialSampleV1;

namespace AcSpellGround
{
	/** A strike higher than this over the ground (a bolt bursting on a creature's chest is about a metre) still
	 *  reaches the ground below it, cm. */
	inline constexpr float MaxStrikeHeightCm = 250.0f;
	/** In Spring, a bolt striking a blooming apple tree's canopy still shakes petals loose, cm. */
	inline constexpr float MaxSpringStrikeHeightCm = 600.0f;
	/** Below the ground by more than this is a cellar or a dungeon, cm. A bolt can end a little inside a slope. */
	inline constexpr float MaxStrikeDepthCm = 60.0f;
	/** Under a roof or a porch the ground is not open to the season. */
	inline constexpr float MinSkyExposure = 0.5f;
	/** Less visible snow than this has no powder to throw, melt or frost. */
	inline constexpr float MinSnowCover = 0.35f;
	/** Total lifetime of an impact's tuft-flattening press, s. */
	inline constexpr double PressLifeSeconds = 3.8;

	/** Where a strike meets the snow: the ground under it and how much snow lies there. */
	struct FMark
	{
		float GroundZ = 0.0f;
		float Cover = 0.0f;
	};

	/** The snowy open ground a strike at ImpactZ (absolute cm) over Spatial reaches; false when it reaches none. The
	 *  sample's terrain height is the drawn ground under the strike (UAcSpellGroundDomain::TraceGround). */
	bool FindMark(const FAcEnvironmentSpatialSampleV1& Spatial, double ImpactZ, FMark& OutMark);

	/** Open, non-protected ground under a Spring or Autumn strike (using the traced ground height in Spatial). */
	bool FindOpenGround(const FAcEnvironmentSpatialSampleV1& Spatial, double ImpactZ, float MaxHeightCm,
		bool bClimateProtected, float& OutGroundZ);

	/** Whether Element is a force or wind spell (Shock Wave, Whirling Blade, or lookdev force/wind). */
	bool IsForceOrWindElement(FName Element);

	/** Strength envelope (0..1) of a brief impact tuft press at AgeSeconds: snappy crush, short hold, smooth rise. */
	float PressEnvelope(double AgeSeconds);
}

/**
 * Spells disturb seasonal ground (#8207):
 * - Winter: a spell strike on open snow throws a puff of fine powder (NS_AcSpindrift), briefly flattens nearby tufts
 *   through the shared resting-press slots (FAcBiomeRestingPressV1), leaves a refreezing melt ring on fire strikes
 *   (M_WinterMeltRing), and leaves a brief crystalline frost bloom on frost strikes (M_WinterFrostBloom).
 * - Spring: a strike near a blooming crown shakes a few petals loose through UAcSpringPetalDomain (#8197) and
 *   briefly flattens nearby tufts.
 * - Autumn: impacts and force or wind spells scatter folded leaf litter through UAcSpringPetalDomain's falling-leaf
 *   simulation (sampling UAcWorldStreamer::LeafLitterLevel) and briefly flatten nearby tufts.
 *
 * All marks are capped and pooled for crowded fights, respect season protections (desert, tropical, volcanic), draw
 * nothing in Original View (whose season is Default), and yield motion-heavy effects (powder puffs, tuft presses,
 * petal shakes, leaf scatter) to Reduce Environmental Motion. Presentation only. Registered after the spell wakes,
 * season, streamer, spring petals and surface response, and before BiomeDressing (which writes the grass press slots).
 * ac.Seasons.SpellGround 0 turns it off.
 */
UCLASS()
class UAcSpellGroundDomain final : public UAcDomain
{
	GENERATED_BODY()

public:
	//~ UAcDomain
	void Initialize(UAcBridgeSubsystem& Owner) override;
	void Deinitialize() override;
	void TickDomain(const FAcFrameContextV2& Ctx, float Dt) override;
	void OnBridgeLost() override;
	bool IsWorldPresentationDomain() const override { return true; }

	/** Append active brief impact tuft presses into spare biome resting-press slots (never evicting live contacts). */
	void AddGrassPresses(TArray<FAcBiomeRestingPressV1::FStamp>& OutPresses) const;

private:
#if WITH_DEV_AUTOMATION_TESTS
	friend class FAcSpellGroundPressTest;
#endif

	struct FRing
	{
		FVector AbsoluteCm{FVector::ZeroVector};
		double StartSeconds = -1.0;
		float Cover = 0.0f;
		float RadiusCm = 0.0f;
	};

	struct FGrassPress
	{
		FVector AbsoluteCm{FVector::ZeroVector};
		double StartSeconds = -1.0;
		float Strength = 0.0f;
		float RadiusCm = 0.0f;
		float YawRadians = 0.0f;
	};

	static constexpr int32 PuffCount = 6;
	static constexpr int32 RingCount = 8;
	static constexpr int32 FrostCount = 8;
	static constexpr int32 PressCount = 6;

	/** The drawn ground under a strike (absolute cm), NaN where nothing world-static lies within MaxHeightCm. */
	static double TraceGround(const UWorld& World, const FVector& AbsoluteCm, float MaxHeightCm);
	bool EnsureRig(UWorld& World);
	void ClearWinterRig();
	void Clear();
	/** Throw a puff of powder up from the snow at Ground (absolute cm); false when every puff is still airborne. */
	bool Puff(UWorld& World, const FVector& Ground, const FVector& Direction, float Cover);
	/** Stamp a decal mark into Pool at Ground (absolute cm), over the oldest when all are in use. */
	static void StampDecal(TArrayView<FRing> Pool, const FVector& Ground, float Cover, float BaseRadiusCm, double Now);
	/** Age a decal pool and keep its marks on the ground across a rebase. */
	static void DrawDecalPool(const UWorld& World, double Now, TArrayView<FRing> Pool,
		const TArray<TObjectPtr<UDecalComponent>>& Decals,
		const TArray<TObjectPtr<UMaterialInstanceDynamic>>& Materials,
		double LifeSeconds, float DepthCm, FName CenterParam, FName AgeParam, FName CoverParam);
	/** Record a brief tuft-flattening press at Ground (absolute cm), over the oldest when all are in use. */
	void PressGrass(const FVector& Ground, const FVector& Direction, float Strength, double Now);
	/** Rebuild the nearest active tuft-press stamps for BiomeMotion; empties them under reduced motion. */
	void RefreshGrassPresses(const FVector& ViewAbsoluteCm, double Now, float SeasonWeight, bool bMotion);

	UPROPERTY(Transient)
	TObjectPtr<UAcSeasonDomain> Season = nullptr;
	UPROPERTY(Transient)
	TObjectPtr<UAcSpellWakeDomain> SpellWakes = nullptr;
	UPROPERTY(Transient)
	TObjectPtr<UAcWorldStreamer> Streamer = nullptr;
	UPROPERTY(Transient)
	TObjectPtr<UAcSpringPetalDomain> SpringPetals = nullptr;
	UPROPERTY(Transient)
	TObjectPtr<UAcSurfaceResponseDomain> SurfaceResponse = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<AActor> Rig = nullptr;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UNiagaraComponent>> Puffs;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UDecalComponent>> RingDecals;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> RingMaterials;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UDecalComponent>> FrostDecals;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> FrostMaterials;
	FRing Rings[RingCount];
	FRing Frosts[FrostCount];
	FGrassPress Presses[PressCount];
	TArray<FAcBiomeRestingPressV1::FStamp> GrassStamps;
	int32 NextPuff = 0;
	/** The rig's assets are missing: stay off for this world rather than retry every strike. */
	bool bRigFailed = false;
};
