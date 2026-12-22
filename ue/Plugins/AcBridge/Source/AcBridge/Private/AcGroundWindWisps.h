#pragma once

#include "Math/Color.h"
#include "Math/IntVector.h"
#include "Math/Vector.h"
#include "Math/Vector2D.h"
#include "Templates/Function.h"
#include "UObject/Object.h"

#include "AcGroundWindWisps.generated.h"

class AActor;
class UAcWorldStreamer;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UProceduralMeshComponent;
class UWorld;

/** What terrain surface sources a ground-hugging wind ribbon at a sampled world point (#8997). */
enum class EAcGroundWispSource : uint8
{
	None = 0,
	Snow,
	Sand,
};

/** Per-frame presentation parameters for ground-hugging snow spindrift and desert sand wisps (#8997). */
struct FAcGroundWindWispParams
{
	bool bVisible = false;
	FVector PlayerLocation = FVector::ZeroVector;
	FIntVector WorldOrigin = FIntVector::ZeroValue;
	FVector2D WindDir = FVector2D(0.819f, 0.574f);
	float WindStrength = 0.0f;
	float GustFactor = 0.0f;         // 0..1 normalized AcWindGust surge at the player
	float SnowWispIntensity = 0.0f;  // 0..1 blowing snow spindrift strength
	float SandWispIntensity = 0.0f;  // 0..1 blowing desert sand wisp strength
	float Shelter = 0.0f;            // 0..1 roof/canopy shelter
	float NightBlend = 0.0f;
	float DeltaSeconds = 0.0f;
	FVector SunDirection = FVector(0.0, 0.0, 1.0);
	FLinearColor SunColor = FLinearColor::White;
	FLinearColor FogTint = FLinearColor(0.45f, 0.50f, 0.55f, 1.0f);
	UAcWorldStreamer* Streamer = nullptr;
	/** Per-point terrain classifier (AbsAcXcm, AbsAcYcm) -> Snow, Sand, or None (water/grass/road). */
	TFunctionRef<EAcGroundWispSource(double AbsAcXcm, double AbsAcYcm)> ClassifyTerrain;

	explicit FAcGroundWindWispParams(
		TFunctionRef<EAcGroundWispSource(double AbsAcXcm, double AbsAcYcm)> InClassifyTerrain)
		: ClassifyTerrain(InClassifyTerrain)
	{
	}
};

/**
 * Ground-hugging snow spindrift and desert sand wisps (#8997) owned by UAcWeatherDomain.
 * Places up to 64 wind-aligned, 9-station terrain-smoothed ribbons across a 3.5..62 m ring
 * around the player in one fixed-topology UProceduralMeshComponent draw call, advected downwind on a
 * player-relative world grid and surging with AcWindGust::AirVelocity. Each ribbon queries its own
 * ground terrain so snow spindrift only spawns on snow-covered ground and sand wisps only on desert
 * sand, skipping water, grass oases, and sheltered interiors, and renders display-referred in
 * MTP_AfterMotionBlur (zero TSR/DLSS shimmer).
 */
UCLASS()
class UAcGroundWindWisps final : public UObject
{
	GENERATED_BODY()

public:
	static constexpr int32 MaxRibbons = 64;
	static constexpr int32 StationsPerRibbon = 9;
	static constexpr int32 VertsPerRibbon = StationsPerRibbon * 2;
	static constexpr int32 TrisPerRibbon = (StationsPerRibbon - 1) * 2;

	void Update(UWorld& World, const FAcGroundWindWispParams& Params);
	void Hide();
	void Reset();

	/**
	 * Compute per-station visibility weights (0..1) from baked roof sky exposure, cross-ribbon wall
	 * blocks, and along-ribbon wall crossings so ribbons fade cleanly ahead of walls and never
	 * pierce buildings or freestanding town walls. Pure helper for automation tests.
	 */
	static void ApplyObstacleMask(
		int32 Count,
		const float* SkyExposure,
		const bool* CrossBlocked,
		const bool* SegmentBlocked,
		float* OutStationScale);

	/**
	 * Build far-to-near sorted terrain-hugging wind ribbons around PlayerLocation.
	 * SampleGround(UeX, UeY, OutUeGroundZ, OutAbsGroundZ, OutSource) returns true when valid terrain exists;
	 * EvaluateObstacles computes per-station 0..1 clear-air multipliers for each surviving ribbon.
	 * Pure geometry for automation tests.
	 */
	static void BuildWispRibbons(
		const FVector& PlayerLocation,
		const FVector2D& AdvectOffsetCm,
		const FVector2D& WindDir,
		float GustWeight,
		float SnowIntensity,
		float SandIntensity,
		TFunctionRef<bool(double UeX, double UeY, double& OutUeGroundZ, double& OutAbsGroundZ,
			EAcGroundWispSource& OutSource)> SampleGround,
		TFunctionRef<void(const FVector* BottomPts, const FVector* TopPts, int32 Count,
			float* OutStationScale)> EvaluateObstacles,
		TArray<FVector>& OutVerts,
		TArray<int32>& OutTris,
		TArray<FVector>& OutNormals,
		TArray<FVector2D>& OutUVs,
		TArray<FLinearColor>& OutColors);

private:
	bool EnsureRig(UWorld& World);

	UPROPERTY(Transient)
	TObjectPtr<AActor> Rig = nullptr;
	UPROPERTY(Transient)
	TObjectPtr<UProceduralMeshComponent> Shells = nullptr;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> ParentMaterial = nullptr;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> DynamicMaterial = nullptr;
	FVector2D AdvectOffsetCm = FVector2D::ZeroVector;
	float FlowPhase = 0.0f;
	bool bMeshCreated = false;
	bool bVisible = false;
	bool bRigFailed = false;
};
