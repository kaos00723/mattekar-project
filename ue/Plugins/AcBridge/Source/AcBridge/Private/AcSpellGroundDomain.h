#pragma once

#include "AcBiomeRestingPress.h"
#include "AcDomain.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/Map.h"
#include "Math/Vector.h"
#include "UObject/NameTypes.h"
#include "UObject/ObjectPtr.h"
#include "Util/AcSpellScour.h"
#include "Util/AcWeaponMelt.h"
#include "AcSpellGroundDomain.generated.h"

class AActor;
class UAcAssetLibrary;
class UAcSeasonDomain;
class UAcSpellWakeDomain;
class UAcSpringPetalDomain;
class UAcSurfaceResponseDomain;
class UAcWeaponElementDomain;
class UAcWorldStreamer;
class UDecalComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UNiagaraComponent;
struct FAcEnvironmentSpatialSampleV1;
struct FAcSpellAuraBurst;
struct FAcSpellCastBurst;
struct FAcSpellFlightStep;
struct FAcSpellImpact;

namespace AcSpellGround
{
	/** A strike higher than this over the ground (a bolt bursting on a creature's chest is about a metre) still
	 *  reaches the ground below it, cm. */
	inline constexpr float MaxStrikeHeightCm = 250.0f;
	/** A low-flying bolt within this height of the ground scours a track and lifts powder/leaves/petals, cm. */
	inline constexpr float MaxTravelHeightCm = 330.0f;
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
	/** How long a scoured cast ring, travel track or impact crater takes to refill (snow drifts back / leaves blow in), s. */
	inline constexpr double CastRingLifeSeconds = 36.0;
	inline constexpr double TrackLifeSeconds = 32.0;
	inline constexpr double CraterLifeSeconds = 42.0;
	/** A clearing or mark retired early to make room for a newer strike fades out over this long instead of popping
	 *  back (#8622), s. */
	inline constexpr double RetireFadeSeconds = 1.5;

	/** Where a strike meets the snow: the ground under it and how much snow lies there. */
	struct FMark
	{
		float GroundZ = 0.0f;
		float Cover = 0.0f;
	};

	/** Derived scour dimensions and intensity from a spell's wake table entry. */
	struct FScourMetrics
	{
		float RadiusCm = 0.0f;
		float Strength = 0.0f;
		float ParticleScale = 1.0f;
	};

	/** Multi-projectile launch formation detected when several bolts leave together. */
	enum class ELaunchClusterShape : uint8
	{
		Single,
		BlastOrWall,
		Ring
	};

	struct FLaunchClusterSample
	{
		FVector StartAbsoluteCm{FVector::ZeroVector};
		FVector2D Direction2D{FVector2D::UnitX()};
	};

	struct FLaunchClusterResult
	{
		ELaunchClusterShape Shape = ELaunchClusterShape::Single;
		FVector CenterAbsoluteCm{FVector::ZeroVector};
		FVector SpanStartAbsoluteCm{FVector::ZeroVector};
		FVector SpanEndAbsoluteCm{FVector::ZeroVector};
		int32 Count = 0;
	};

	/** The snowy open ground a strike at ImpactZ (absolute cm) over Spatial reaches; false when it reaches none. The
	 *  sample's terrain height is the drawn ground under the strike (UAcSpellGroundDomain::TraceGround). */
	bool FindMark(const FAcEnvironmentSpatialSampleV1& Spatial, double ImpactZ, FMark& OutMark,
		float MaxHeightCm = MaxStrikeHeightCm);

	/** Open, non-protected ground under a Spring or Autumn spell (using the traced ground height in Spatial). */
	bool FindOpenGround(const FAcEnvironmentSpatialSampleV1& Spatial, double ImpactZ, float MaxHeightCm,
		bool bClimateProtected, float& OutGroundZ);

	/** Whether Element is a force or wind spell (Shock Wave, Whirling Blade, or lookdev force/wind). */
	bool IsForceOrWindElement(FName Element);

	/** Strength envelope (0..1) of a brief impact tuft press at AgeSeconds: snappy crush, short hold, smooth rise. */
	float PressEnvelope(double AgeSeconds);

	/** Height response (0..1) from full at a skim to zero at MaxTravelHeightCm. */
	float TravelHeightFactor(double HeightCm);

	/** Gentle cast windup ring dimensions and intensity (buffs, heals, pre-launch windup). */
	FScourMetrics ComputeCastRingMetrics(float Stage, float WakeStrength, float WakeReachCm);

	/** Full-strength war cast ring surge when a projectile spell launches from a caster. */
	FScourMetrics ComputeWarCastRingMetrics(float WakeStrength, float WakeReachCm);

	/** Gentle scour ring dimensions for a non-projectile spell aura landing on a target or instant cast. */
	FScourMetrics ComputeAuraScourMetrics(float Level, bool bHarmful);

	/** Classify simultaneous same-element projectile launches as single, blast/wall, or 360-degree ring. */
	FLaunchClusterResult ClassifyLaunchCluster(TConstArrayView<FLaunchClusterSample> Samples);

	/** The indices of the events within ReachCm of Eye, at most Cap of them and the nearest first to be kept, returned
	 *  in their original order: a crowd's casting must not crowd out the player's own spells (#8622). */
	void SelectNearestEvents(TConstArrayView<FVector> Positions, const FVector& Eye, double ReachCm, int32 Cap,
		TArray<int32>& OutIndices);

	/** Travel track width and intensity from wake table parameters and TravelHeightFactor. */
	FScourMetrics ComputeTrackMetrics(float WakeStrength, float WakeReachCm, float WakeSpread, float HeightFactor);

	/** Impact crater radius and intensity from wake table parameters. */
	FScourMetrics ComputeCraterMetrics(float WakeStrength, float WakeReachCm, float WakeSpread);

	/** Resolve representative wake parameters for a dev-command element name (matching spell_wakes_v1.json). */
	void ResolveTestElementWake(FName Element, float& OutStrength, float& OutReachCm, float& OutSpread);
}

/**
 * Spells disturb seasonal ground (#8207, #8503):
 * - Shared scour mask (MPC_AcWorld + MF_AcSpellScour): pooled cast rings (from windup bursts), swept travel tracks
 *   (from low-flying projectiles) and impact craters clear terrain snow, Winter drifts, grass frost tips, Autumn A1
 *   leaf beds, loose leaf litter and river-bend snag edges, refilling smoothly over tens of seconds.
 * - Winter: blows spindrift powder along the cast ring, flight trail and impact; briefly flattens nearby tufts; leaves
 *   a refreezing melt ring on fire strikes (M_WinterMeltRing) and a crystalline frost bloom on frost strikes
 *   (M_WinterFrostBloom).
 * - Autumn: scatters folded leaves from A1 beds and ground litter along the cast ring, flight trail and impact, shakes
 *   nearby crowns on force/wind spells, and briefly flattens nearby tufts.
 * - Winter: a wielded fire weapon melts the snow at the player's feet, two faster than one, never as deep as a
 *   fire spell (#8687; AcWeaponMelt, ac.Seasons.WeaponMelt.*).
 * - Spring: shakes nearby blooming crowns and lifts buttercup/stitchwort petals from open meadows along the cast ring,
 *   flight trail and impact, and briefly flattens nearby tufts.
 *
 * All stamps and particles are capped and pooled for crowded fights, respect season protections (desert, tropical,
 * volcanic), roofs and indoors, draw nothing in Original View / Default / Summer, and yield particle motion to Reduce
 * Environmental Motion while keeping the still cleared ground. Presentation only. Registered after the spell wakes,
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

	/** Latest published scour state (rebased world cm), for tests and diagnostics. */
	const AcSpellScour::FState& GetPublishedScourState() const { return PublishedScour; }

private:
#if WITH_DEV_AUTOMATION_TESTS
	friend class FAcSpellGroundPressTest;
	friend class FAcSpellGroundScourTest;
	friend class FAcSpellGroundBurstTest;
	friend class FAcSpellGroundDecalReadinessTest;
#endif

	enum class EPuffMode : uint8
	{
		Impact,
		CastRing,
		Trail
	};

	enum class EScourKind : uint8
	{
		None,
		CastRing,
		FlightTrack,
		ImpactCrater,
		AreaBlast
	};

	struct FRing
	{
		FVector AbsoluteCm{FVector::ZeroVector};
		double StartSeconds = -1.0;
		float Cover = 0.0f;
		float RadiusCm = 0.0f;
		/** When the mark began fading out early to free its slot (-1: it lives its full life), and its life (0..1) then. */
		double FadeStartSeconds = -1.0;
		float FadeFromAge = 0.0f;
	};

	struct FGrassPress
	{
		FVector AbsoluteCm{FVector::ZeroVector};
		double StartSeconds = -1.0;
		float Strength = 0.0f;
		float RadiusCm = 0.0f;
		float YawRadians = 0.0f;
	};

	struct FScourRecord
	{
		FVector StartAbsoluteCm{FVector::ZeroVector};
		FVector CurrentEndAbsoluteCm{FVector::ZeroVector};
		FVector TargetEndAbsoluteCm{FVector::ZeroVector};
		double GroundZ = 0.0;
		double BirthSeconds = -1.0;
		double StartSeconds = -1.0;
		double LifeSeconds = 0.0;
		double ExpandSeconds = 0.22;
		float StartRadiusCm = 0.0f;
		float CurrentRadiusCm = 0.0f;
		float TargetRadiusCm = 0.0f;
		float InitialStrength = 0.0f;
		float TrackStartStrength = 0.0f;
		FVector2D BlastDirection{FVector2D::ZeroVector};
		float RingInnerRatio = 0.0f;
		uint64 MergeKey = 0;
		EScourKind Kind = EScourKind::None;
	};

	struct FCastWaveState
	{
		FVector GroundAbsoluteCm{FVector::ZeroVector};
		double LastSurgeSeconds = 0.0;
		double LastEmitSeconds = -1.0;
		float Cover = 0.0f;
		float ParticleScale = 1.0f;
		float AngleOffset = 0.0f;
	};

	struct FTrailEmitState
	{
		double AccumulatedCm = 0.0;
		double LastSeenSeconds = 0.0;
		float SideSign = 1.0f;
	};

	struct FRecentLaunch
	{
		uint32 ObjectId = 0;
		FVector StartGroundAbsoluteCm{FVector::ZeroVector};
		FVector2D Direction2D{FVector2D::UnitX()};
		FName Element = NAME_None;
		double TimeSeconds = 0.0;
	};

	/** Simulated dev-command cast+flight+impact for testing rings, tracks, craters and volleys without a fight. */
	struct FTestFlight
	{
		uint32 SyntheticObjectId = 0;
		uint64 SyntheticCasterKey = 0;
		FVector OriginAbsoluteCm{FVector::ZeroVector};
		FVector LastPosAbsoluteCm{FVector::ZeroVector};
		FVector Direction{FVector::ForwardVector};
		FName Element = NAME_None;
		float Strength = 1.6f;
		float ReachCm = 220.0f;
		float Spread = 0.4f;
		double TotalDistanceCm = 1600.0;
		double ElapsedSeconds = 0.0;
		double TraveledCm = 0.0;
		int32 WindupStageSent = 0;
		bool bIncludeCastRing = true;
		bool bHasLastPos = false;
	};

	static constexpr int32 PuffCount = 24;
	// A strike never recycles a puff thrown in its own frame, so even the low tier holds a full frame of strikes
	// (twelve) beside that frame's trail and cast-ring puffs (three on low).
	static constexpr int32 LowTierPuffCount = 16;
	// A ring spell lands nine strikes at once: every pool below holds one ring with room to spare.
	static constexpr int32 RingCount = 12;
	static constexpr int32 FrostCount = 12;
	static constexpr int32 PressCount = 12;
	static constexpr int32 ScourCount = AcSpellScour::MaxSlots;
	static constexpr int32 LowTierScourCount = 8;

	/** The drawn ground under a position (absolute cm), NaN where nothing world-static lies within MaxHeightCm. */
	static double TraceGround(const UWorld& World, const FVector& AbsoluteCm, float MaxHeightCm);
	bool EnsureRig(UWorld& World);
	void ClearWinterRig();
	void ClearScour(UWorld* World);
	void Clear(UWorld* World = nullptr);
	/** Throw powder up from the snow at Ground (absolute cm); false when no puff slot is spare. A strike's puff
	 *  (bMayRecycle) restarts the oldest slot when none is free; trail and cast-ring puffs only take a free one. */
	bool Puff(UWorld& World, const FVector& Ground, const FVector& Direction, float Cover,
		float Scale = 1.0f, EPuffMode Mode = EPuffMode::Impact, float SideSign = 1.0f, bool bMayRecycle = false);
	/** Stamp a decal mark into Pool at Ground (absolute cm): refreshes a live mark it lands on, else takes a free slot
	 *  or the oldest, and fades the next oldest out early so a burst of strikes finds free slots (#8622). */
	static void StampDecal(TArrayView<FRing> Pool, const FVector& Ground, float Cover, float BaseRadiusCm, double Now,
		double LifeSeconds);
	/** A mark's life (0..1) at Now, including an early fade-out; 1 or more when it has ended. */
	static double DecalAge(const FRing& Mark, double Now, double LifeSeconds);
	/** Start a background compile of any of Materials' shaders not yet compiled (the editor compiles on first draw). */
	static void RequestDecalShaders(TArrayView<UMaterialInterface* const> Materials);
	/** Whether a decal material draws as authored: false while its shaders compile, when the engine would draw a
	 *  fallback square in its place. True in a cooked build, whose shaders are compiled ahead. */
	static bool IsDecalMaterialReady(const UMaterialInterface* Material);
	/** Age a decal pool and keep its marks on the ground across a rebase (Origin: the world origin, cm). A pool whose
	 *  material is not ready keeps its marks aging but hidden, so a mark appears mid-life once it is. */
	static void DrawDecalPool(const FVector& Origin, double Now, bool bMaterialReady, TArrayView<FRing> Pool,
		const TArray<TObjectPtr<UDecalComponent>>& Decals,
		const TArray<TObjectPtr<UMaterialInstanceDynamic>>& Materials,
		double LifeSeconds, float DepthCm, FName CenterParam, FName AgeParam, FName CoverParam);
	/** Record a brief tuft-flattening press at Ground (absolute cm), over the oldest when all are in use. */
	void PressGrass(const FVector& Ground, const FVector& Direction, float Strength, double Now);
	/** Rebuild the nearest active tuft-press stamps for BiomeMotion; empties them under reduced motion. */
	void RefreshGrassPresses(const FVector& ViewAbsoluteCm, double Now, float SeasonWeight, bool bMotion);
	/** Allocate a scour pool slot within ActiveCap: an empty or fully refilled one; INDEX_NONE when every clearing is
	 *  still showing. Then fades live clearings out early, the first to
	 *  retire first, while fewer than the headroom are free or fading, so the next strikes find free slots rather than
	 *  cut a clearing off (#8622). */
	int32 AllocateScourSlot(double Now, int32 ActiveCap = ScourCount);
	/** The record a new stamp writes: a slot from AllocateScourSlot once no stamp is waiting, else a pending one, queued
	 *  behind those, that takes the first slot to free up (AdmitPendingScours), so a burst never overwrites a visible
	 *  clearing. Valid until the next claim. */
	FScourRecord& ClaimScourRecord(double Now, int32 ActiveCap);
	/** Move pending stamps into slots as clearings finish fading; their refill keeps its original schedule. */
	void AdmitPendingScours(double Now, int32 Limit);
	/** How ready a live clearing is to retire: its age, plus its distance from the camera as extra age, so a busy
	 *  town's distant casting gives way before the clearings around the player. */
	double ScourRetireScore(const FScourRecord& Record, double Now) const;
	/** Whether a scour slot holds no live clearing at Now. */
	static bool IsScourFree(const FScourRecord& Record, double Now);
	/** Whether a live clearing is already within its final fade at Now. */
	static bool IsScourFading(const FScourRecord& Record, double Now);
	/** Whether fewer than the headroom slots within Limit are free at Now: new strikes then merge where they can. */
	bool IsScourPoolTight(double Now, int32 Limit) const;
	/** In a tight pool, merge a stamp (capsule Start..End of RadiusCm) lying inside a live clearing into it, refreshing
	 *  that clearing; true when merged. */
	bool AbsorbScour(const FVector& StartGroundAbsCm, const FVector& EndGroundAbsCm, float RadiusCm, float Strength,
		double LifeSeconds, double Now, int32 Limit);
	/** Coalesce or stamp a cast windup ring into the scour pool. */
	void StampCastRingScour(uint64 CasterKey, const FVector& GroundAbsCm, float RadiusCm, float Strength, double Now,
		int32 ActiveCap = ScourCount, const FVector2D& Direction = FVector2D::ZeroVector);
	/** Coalesce or stamp a projectile flight track segment into the scour pool. */
	void StampTrackScour(uint32 ObjectId, const FVector& StartGroundAbsCm, const FVector& EndGroundAbsCm,
		float RadiusCm, float Strength, double Now, int32 ActiveCap = ScourCount, bool bLaunch = false);
	/** Stamp an impact crater into the scour pool. */
	void StampCraterScour(const FVector& GroundAbsCm, float RadiusCm, float Strength, double Now,
		int32 ActiveCap = ScourCount, const FVector& Direction = FVector::ZeroVector);
	/** Stamp or coalesce a wide ring/blast/wall area clearing into the scour pool. */
	bool StampAreaBlastScour(const FVector& StartGroundAbsCm, const FVector& EndGroundAbsCm, float RadiusCm,
		float Strength, double Now, int32 ActiveCap = ScourCount);
	/** Upgrade an active cast ring near GroundAbsCm to full war power when a projectile launches. */
	void SurgeCastRingForLaunch(const FVector& GroundAbsCm, float WakeStrength, float WakeReachCm, float Cover,
		double Now, int32 ActiveCap, bool bWinter, bool bMotion, const FVector& Direction);
	/** Whether an active cast ring already sits near GroundAbsCm (avoids double-stamping self-buff auras). */
	bool HasRecentCastRingNear(const FVector& GroundAbsCm, double Now, double RadiusCm) const;
	/** Record a newly launched projectile and classify whether it forms a ring, blast, or wall cluster. */
	AcSpellGround::FLaunchClusterResult RecordAndClassifyLaunch(uint32 ObjectId, const FVector& GroundAbsCm,
		const FVector& Direction, FName Element, double Now);
	/** Advance the player's fire-weapon melt (#8687) from the heat they hold and the snow under their feet. */
	void AdvanceWeaponMelt(const UWorld& World, const FVector& Origin, uint64 EnvironmentGeneration, uint32 PlayerId,
		const FVector& PlayerFeetAbsCm, bool bWinter, bool bHavePlayer, double Now, float Dt);
	/** Append the fire-weapon melt patches as scour slots, in whatever room the spells left below Limit. */
	void AppendWeaponMeltSlots(const FVector& Origin, double Now, float SeasonWeight, int32 Limit);
	/** Advance per-frame blast expansion/sweep, build rebased scour state (capped to ActiveCap) and publish to MPC_AcWorld. */
	void PublishScour(UWorld* World, const FVector& Origin, double Now, float Dt, float SeasonWeight,
		int32 ActiveCap = ScourCount);
	/** Look up the current expanding radius (cm) of a caster's active cast ring, or 0 if none. */
	float FindCastRingCurrentRadius(uint64 CasterKey) const;
	/** Emit outward-moving powder bursts along actively expanding Winter cast-ring rims. */
	void TickCastWaveParticles(UWorld& World, double Now, bool bWinter, bool bMotion);
	/** Whether GroundAbsCm lies on open, non-arid Spring meadow ground with blooming flowers. */
	bool IsSpringFlowerMeadow(const FVector& GroundAbsCm, uint32 LandblockWord) const;
	/** Step any simulated dev-command flights, appending their synthetic cast bursts, flight steps and impacts. */
	void AdvanceTestFlights(const UWorld& World, float Dt,
		TArray<FAcSpellCastBurst, TInlineAllocator<8>>& OutCastBursts,
		TArray<FAcSpellFlightStep, TInlineAllocator<12>>& OutFlightSteps,
		TArray<FAcSpellImpact, TInlineAllocator<8>>& OutImpacts);
	/** Consume any pending ac.Seasons.SpellGround.Strike dev command into synthetic events or simulated flights. */
	void ConsumeTestCommand(UWorld& World, const FVector& Origin, const class APlayerCameraManager* Camera,
		const struct FAcCoherentPresentationFrameV1& Presentation,
		TArray<FAcSpellCastBurst, TInlineAllocator<8>>& OutCastBursts,
		TArray<FAcSpellImpact, TInlineAllocator<8>>& OutImpacts);
	/** Trace and query environment spatial state for a world position; false indoors or outside streamed ground. */
	bool QueryTracedSpatial(const UWorld& World, const FVector& Origin, uint64 EnvironmentGeneration,
		const FVector& AbsoluteCm, float MaxTraceHeightCm,
		FAcEnvironmentSpatialSampleV1& OutSpatial, double& OutHeightfieldZ) const;
	/** Process cast windup bursts into cast-ring scour stamps and outward particles. */
	void ProcessCastBursts(UWorld& World, const FVector& Origin, const FVector& Eye, double Now,
		uint64 EnvironmentGeneration, float SeasonWeight, bool bWinter, bool bSpring, bool bAutumn, bool bMotion,
		bool bReport, TConstArrayView<FAcSpellCastBurst> CastBursts);
	/** Process active projectile flight steps into swept scour tracks, ring/blast shapes and blowing trails. */
	void ProcessFlightSteps(UWorld& World, const FVector& Origin, const FVector& Eye, double Now,
		uint64 EnvironmentGeneration, float SeasonWeight, bool bWinter, bool bSpring, bool bAutumn, bool bMotion,
		bool bReport, TConstArrayView<FAcSpellFlightStep> FlightSteps);
	/** Process non-projectile spell auras (buffs, heals, debuffs, dispels, portals) into gentle scour rings. */
	void ProcessAuraBursts(UWorld& World, const FVector& Origin, const FVector& Eye, double Now,
		uint64 EnvironmentGeneration, float SeasonWeight, bool bWinter, bool bSpring, bool bAutumn, bool bMotion,
		bool bReport, TConstArrayView<FAcSpellAuraBurst> AuraBursts);
	/** Process spell impacts into craters, puffs, melt/frost decals, tuft presses and petal/leaf scatter. */
	void ProcessImpacts(UWorld& World, const FVector& Origin, const FVector& Eye, double Now,
		uint64 EnvironmentGeneration, float SeasonWeight, bool bWinter, bool bSpring, bool bAutumn, bool bMotion,
		bool bReport, TConstArrayView<FAcSpellImpact> Impacts);

	UPROPERTY(Transient)
	TObjectPtr<UAcAssetLibrary> Assets = nullptr;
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
	TObjectPtr<UAcWeaponElementDomain> WeaponElements = nullptr;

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
	FScourRecord Scours[ScourCount];
	/** Stamps waiting for a slot while every clearing is still visible, oldest first (at most ScourCount). */
	TArray<FScourRecord> PendingScours;
	double PuffStartSeconds[PuffCount] = {};
	AcSpellScour::FState PublishedScour;
	/** The player's fire-weapon melt patches (#8687). */
	AcWeaponMelt::FState WeaponMelt;
	TArray<FAcBiomeRestingPressV1::FStamp> GrassStamps;
	TMap<uint32, FTrailEmitState> TrailStates;
	TMap<uint64, double> CastParticleCooldowns;
	TMap<uint64, FCastWaveState> CastWaveStates;
	TArray<FRecentLaunch> RecentLaunches;
	TArray<FTestFlight> TestFlights;
	uint32 NextTestObjectId = 0xF0000001u;
	int32 NextPuff = 0;
	int32 PuffsEmittedThisFrame = 0;
	int32 MaxPuffsThisFrame = 6;
	int32 ActivePuffCap = PuffCount;
	float PuffQualityScale = 1.0f;
	int32 ActiveScourCap = ScourCount;
	bool bScourPublished = false;
	/** The camera this frame (absolute cm), which the scour pool keeps its clearings around. */
	FVector ScourFocusAbsCm{FVector::ZeroVector};
	bool bHaveScourFocus = false;
	/** The rig's assets are missing: stay off for this world rather than retry every strike. */
	bool bRigFailed = false;
	/** The rig's decal materials have been seen ready to draw (logged once per rig). */
	bool bDecalMaterialsReady = false;
};
