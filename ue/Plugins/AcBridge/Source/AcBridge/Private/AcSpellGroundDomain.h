#pragma once

#include "AcDomain.h"
#include "Math/Vector.h"
#include "UObject/NameTypes.h"
#include "UObject/ObjectPtr.h"
#include "AcSpellGroundDomain.generated.h"

class AActor;
class UAcSeasonDomain;
class UAcSpellWakeDomain;
class UAcSurfaceResponseDomain;
class UDecalComponent;
class UMaterialInstanceDynamic;
class UNiagaraComponent;
struct FAcEnvironmentSpatialSampleV1;

namespace AcSpellGround
{
	/** A strike higher than this over the ground (a bolt bursting on a creature's chest is about a metre) still
	 *  reaches the snow below it, cm. */
	inline constexpr float MaxStrikeHeightCm = 250.0f;
	/** Below the ground by more than this is a cellar or a dungeon, cm. A bolt can end a little inside a slope. */
	inline constexpr float MaxStrikeDepthCm = 60.0f;
	/** Under a roof or a porch the ground is not open snow. */
	inline constexpr float MinSkyExposure = 0.5f;
	/** Less visible snow than this has no powder to throw or melt. */
	inline constexpr float MinSnowCover = 0.35f;

	/** Where a strike meets the snow: the ground under it and how much snow lies there. */
	struct FMark
	{
		float GroundZ = 0.0f;
		float Cover = 0.0f;
	};

	/** The snowy open ground a strike at ImpactZ (absolute cm) over Spatial reaches; false when it reaches none. The
	 *  sample's terrain height is the drawn ground under the strike (UAcSpellGroundDomain::TraceGround). */
	bool FindMark(const FAcEnvironmentSpatialSampleV1& Spatial, double ImpactZ, FMark& OutMark);
}

/**
 * Spells disturb seasonal ground (#8207): while Winter stands, a spell projectile that strikes on or above open
 * snowy ground (UAcSpellWakeDomain's flights, the same ones that stir the vegetation wind) kicks up a puff of fine
 * powder there (the #8162 spindrift system), and a fire strike leaves a melted, darkened ring in the snow that
 * refreezes over AcSpellGround ring life. Both are capped and pooled for crowded fights (PuffCount, RingCount; a strike
 * past them is dropped, the oldest ring is reused), the snow test is the visible cover the footsteps read (season
 * protections such as desert and tropical carry none), nothing is drawn in Original View (whose season is Default),
 * and the puff yields to Reduce Environmental Motion. Presentation only. Registered after the spell wakes (the
 * impacts), the season and the surface response (the ground sample of this frame). ac.Seasons.SpellGround 0 turns
 * it off.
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

private:
	struct FRing
	{
		FVector AbsoluteCm{FVector::ZeroVector};
		double StartSeconds = -1.0;
		float Cover = 0.0f;
		float RadiusCm = 0.0f;
	};

	static constexpr int32 PuffCount = 6;
	static constexpr int32 RingCount = 8;

	/** The drawn ground under a strike (absolute cm), NaN where nothing world-static lies within its reach. */
	static double TraceGround(const UWorld& World, const FVector& AbsoluteCm);
	bool EnsureRig(UWorld& World);
	void Clear();
	/** Throw a puff of powder up from the snow at Ground (absolute cm); false when every puff is still airborne. */
	bool Puff(UWorld& World, const FVector& Ground, const FVector& Direction, float Cover);
	/** Leave a melt ring at Ground (absolute cm), over the oldest when all are in use. */
	void Melt(const FVector& Ground, float Cover, double Now);
	/** Age the rings and keep them on the ground across a rebase. */
	void DrawRings(const UWorld& World, double Now);

	UPROPERTY(Transient)
	TObjectPtr<UAcSeasonDomain> Season = nullptr;
	UPROPERTY(Transient)
	TObjectPtr<UAcSpellWakeDomain> SpellWakes = nullptr;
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
	FRing Rings[RingCount];
	int32 NextPuff = 0;
	/** The rig's assets are missing: stay off for this world rather than retry every strike. */
	bool bRigFailed = false;
};
