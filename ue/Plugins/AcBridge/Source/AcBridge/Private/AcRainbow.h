#pragma once

#include "Math/Color.h"
#include "Math/Vector.h"
#include "Math/Vector2D.h"
#include "UObject/Object.h"

#include "AcRainbow.generated.h"

class AActor;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UProceduralMeshComponent;
class UWorld;

/** Per-frame presentation parameters for physically oriented rainbows (#9068). */
struct FAcRainbowParams
{
	bool bVisible = false;
	FVector SunDirection = FVector(0.0, 0.0, 1.0);
	FLinearColor SunColor = FLinearColor::White;
	FVector2D MacroTravelUV = FVector2D::ZeroVector;
	float MacroScaleCm = 620000.0f;
	FVector2D WindDir = FVector2D(0.819f, 0.574f);
	float DetailPhase = 0.0f;
	float Coverage = 0.0f;
	float CloudType = 0.5f;
	float LayerBottomKm = 2.5f;
	float RainIntensity = 0.0f;
	float RecentRainTail = 0.0f;
	float NightBlend = 0.0f;
	bool bStormCapable = false;
};

/**
 * Physically oriented atmospheric rainbow & faint secondary bow (#9068) owned by UAcWeatherDomain.
 * Builds a single lightweight inward-facing spherical-annulus mesh (34..56 deg around local +X)
 * once at radius 3.2 km, aims it strictly along the antisolar axis (-SunDirection) centered on the
 * camera each visible frame with zero vertex rebuilds, and evaluates spectral dispersion + volumetric
 * sun-break/rain-curtain gating in MTP_AfterMotionBlur (zero TSR/DLSS cloud shimmer, clean hardware
 * depth occlusion behind nearer hills, trees, and buildings).
 */
UCLASS()
class UAcRainbow final : public UObject
{
	GENERATED_BODY()

public:
	static constexpr double DomeRadiusCm = 320000.0;
	static constexpr float MinConeAngleDeg = 34.0f;
	static constexpr float MaxConeAngleDeg = 56.0f;

	void Update(UWorld& World, const FAcRainbowParams& Params);
	void Hide();
	void Reset();

	/** Build the inward-facing 34..56 deg spherical-annulus dome around local +X. Pure geometry. */
	static void BuildRainbowDome(double RadiusCm,
		TArray<FVector>& OutVerts,
		TArray<int32>& OutTris,
		TArray<FVector>& OutNormals,
		TArray<FVector2D>& OutUVs);

private:
	bool EnsureRig(UWorld& World);

	UPROPERTY(Transient)
	TObjectPtr<AActor> Rig = nullptr;
	UPROPERTY(Transient)
	TObjectPtr<UProceduralMeshComponent> Shell = nullptr;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> ParentMaterial = nullptr;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> DynamicMaterial = nullptr;
	bool bMeshCreated = false;
	bool bVisible = false;
	bool bRigFailed = false;
};
