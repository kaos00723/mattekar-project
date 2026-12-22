#pragma once

#include "Math/Color.h"
#include "Math/Vector.h"
#include "Math/Vector2D.h"
#include "UObject/Object.h"

#include "AcRainCurtains.generated.h"

class AActor;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UProceduralMeshComponent;
class UWorld;

/** Per-frame presentation parameters for distant horizon rain curtains / virga (#8998). */
struct FAcRainCurtainParams
{
	bool bVisible = false;
	FVector2D MacroTravelUV = FVector2D::ZeroVector;
	float MacroScaleCm = 900000.0f;
	FVector2D WindDir = FVector2D(0.819f, 0.574f);
	float WindStrength = 0.35f;
	float Coverage = 0.0f;
	float CloudType = 0.5f;
	float LayerBottomKm = 2.5f;
	float RainIntensity = 0.0f;
	float StormBlend = 0.0f;
	float NightBlend = 0.0f;
	float DeltaSeconds = 0.0f;
	FVector SunDirection = FVector(0.0, 0.0, 1.0);
	FLinearColor FogTint = FLinearColor(0.35f, 0.40f, 0.46f, 1.0f);
	FVector LightningPosKm = FVector::ZeroVector;
	float LightningIntensity = 0.0f;
};

/**
 * Distant horizon rain curtains & virga (#8998) owned by UAcWeatherDomain.
 * Places world-anchored, cloud-drifting vertical billboard rain-curtain sheets across
 * a 3.6..15.2 km distant-shower band around the viewer, sorted far-to-near in one
 * procedural mesh component and locked to M_AcVolumetricCloud's AcCloudSampleMacro
 * StormCell field. Each sheet seats cleanly at sea level (Z = 0) up into the cloud base
 * (never below translucent ocean water), feathers smoothly to zero on all four edges,
 * and renders soft atmospheric falling rain veils in MTP_AfterMotionBlur (zero TSR/DLSS shimmer).
 */
UCLASS()
class UAcRainCurtains final : public UObject
{
	GENERATED_BODY()

public:
	void Update(UWorld& World, const FAcRainCurtainParams& Params);
	void Hide();
	void Reset();

	/** Build far-to-near sorted cylindrical-billboard rain-curtain cards around ViewLocationXY. Pure geometry. */
	static void BuildCurtainCards(const FVector2D& ViewLocationXY,
		const FVector2D& CloudTravelCm,
		const FVector2D& WindDir,
		double CloudBottomCm,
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
	float FallPhase = 0.0f;
	bool bMeshCreated = false;
	bool bVisible = false;
	bool bRigFailed = false;
};
