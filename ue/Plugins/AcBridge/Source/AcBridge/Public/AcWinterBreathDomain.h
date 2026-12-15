#pragma once

#include "AcDomain.h"
#include "Containers/Map.h"
#include "Math/IntVector.h"
#include "Templates/SharedPointer.h"
#include "UObject/ObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "AcWinterBreathDomain.generated.h"

class AActor;
class FAcMusicCreatureTable;
class UAcAssetLibrary;
class UAcObjectMirror;
class UAcSeasonDomain;
class UAcWorldStreamer;
class UInstancedStaticMeshComponent;
class UMaterialParameterCollection;
class USkeletalMesh;
class USkeletalMeshComponent;
struct AcObject;

/**
 * Winter breath (#7944): while Winter stands (ADR 0062 section 8: from the start of the ease-in to the end of the
 * ease-out), the players, NPCs and creatures nearest the camera out of doors breathe small puffs from their heads.
 * Breath is budgeted (AcWinterBreath::Budget breathers, MaxPuffs puffs) and culled by distance; the puffs are one
 * instanced mesh whose material fades with MPC_AcWorld.SeasonWinter, so breath eases in and out with the season.
 * Purely cosmetic and local. Registered after the object mirror (the actors), the season (whether Winter stands),
 * the world streamer (each breather's snow-climate landblock, #8379) and the weather (the wind the puffs drift on).
 */
UCLASS()
class ACBRIDGE_API UAcWinterBreathDomain final : public UAcDomain
{
	GENERATED_BODY()

public:
	//~ UAcDomain
	void Initialize(UAcBridgeSubsystem& Owner) override;
	void Deinitialize() override;
	void TickDomain(const FAcFrameContextV2& Ctx, float Dt) override;
	void OnBridgeLost() override;
	bool IsWorldPresentationDomain() const override { return true; }

	/** How many characters breathe and how many puffs are alive (ac.Seasons.Status-style diagnostics). */
	int32 GetBreatherCount() const { return Breathers.Num(); }
	int32 GetPuffCount() const { return Puffs.Num(); }

private:
	struct FHeadAnchor
	{
		/** The head part's bone, None when the rig has no head. */
		FName Bone = NAME_None;
		/** The rig's reference height (cm, unscaled), which sizes the mouth's offset from the head part. */
		double HeightCm = 0.0;
	};
	struct FBreather
	{
		TWeakObjectPtr<AActor> Actor;
		FVector LastLocation = FVector::ZeroVector;
		float SpeedCmPerSecond = 0.0f;
		float SinceBreath = 0.0f;
		double LastSeenSeconds = 0.0;
		bool bHasLocation = false;
	};
	struct FPuff
	{
		FVector Location = FVector::ZeroVector;
		FVector Velocity = FVector::ZeroVector;
		float Age = 0.0f;
		float SizeCm = 0.0f;
		float HeadingRadians = 0.0f;
		float CurlPhase = 0.0f;
	};

	bool EnsureRig(UWorld& World);
	void Clear();
	void DestroyRig();
	bool Breathes(const AcObject& Object);
	bool IsSnowClimateLandblock(uint32 LandblockWord);
	const FHeadAnchor& FindHeadAnchor(USkeletalMesh& Mesh);
	bool FindMouth(const AActor& Actor, FVector& OutMouth, FVector& OutForward, double& OutHeightCm);
	void Breathe(const FAcFrameContextV2& Ctx, const FVector& Camera, float Dt);
	void FollowOrigin(const UWorld& World);
	void Drift(UWorld& World, float Dt);
	void Draw();

	UPROPERTY(Transient) TObjectPtr<UAcAssetLibrary> Assets = nullptr;
	UPROPERTY(Transient) TObjectPtr<UAcObjectMirror> Mirror = nullptr;
	UPROPERTY(Transient) TObjectPtr<UAcSeasonDomain> Season = nullptr;
	UPROPERTY(Transient) TObjectPtr<UAcWorldStreamer> Streamer = nullptr;
	UPROPERTY(Transient) TObjectPtr<UMaterialParameterCollection> Weather = nullptr;
	UPROPERTY(Transient) TObjectPtr<AActor> Rig = nullptr;
	UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> Instances = nullptr;
	TSharedPtr<const FAcMusicCreatureTable> CreatureTypes;
	TMap<TWeakObjectPtr<USkeletalMesh>, FHeadAnchor> HeadAnchors;
	/** Cached per-landblock Winter snow-climate decision (#8379), cleared on overlay/residency/season/world reset. */
	TMap<uint32, bool> LandblockSnowClimate;
	uint64 CachedOverlayGeneration = 0;
	uint64 CachedResidencyRevision = 0;
	TMap<uint32, FBreather> Breathers;
	TArray<FPuff> Puffs;
	/** The world origin the cached positions (puffs, breathers' last mouths) are relative to. */
	FIntVector CachedOrigin = FIntVector::ZeroValue;
	bool bRigFailed = false;
};
