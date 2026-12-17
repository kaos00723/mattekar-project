#pragma once

#include "AcWorldStreamerRecords.h"
#include "AcWorldStreamerTypes.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/Map.h"
#include "Math/Color.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "UObject/Object.h"
#include "UObject/ObjectPtr.h"
#include "AcWaterOwnershipService.generated.h"

class IMattekarRenditionParticipant;
class UAcWorldStreamer;
class UMaterialInstanceDynamic;
class UMattekarRenditionSubsystem;
class UTexture2D;

/**
 * The world streamer's terrain-water ownership state (ADR 0031): the per-landblock ownership
 * resources (state plus the coverage/validity, route-boundary and shore textures written into the
 * terrain MID), the ownership revision and owner epoch, water's landblock lifecycle sink, and the
 * terrain-water rendition participant. Owned by UAcWorldStreamer as a default subobject; the
 * streamer keeps the terrain-dependent work (binding preparation, currency checks, building the
 * planes) and hands the result here.
 */
UCLASS()
class UAcWaterOwnershipService final : public UObject
{
	GENERATED_BODY()

public:
	void RegisterRenditionParticipant(UMattekarRenditionSubsystem* InRenditionSubsystem);
	void UnregisterRenditionParticipant();

	void SetLifecycleSink(TFunction<bool(const FAcWaterLandblockLifecycleEventV1&)> InSink);
	void ClearLifecycleSink();
	bool PublishLifecycle(EAcWaterLandblockLifecycleV1 Kind, uint32 Landblock, uint64 StreamGeneration);

	uint64 AllocateOwnerEpoch();
	uint64 GetRevision() const { return Revision; }
	int32 GetResourceCount() const { return ResourceStates.Num(); }
	bool HasLandblockState(uint32 BoundLandblock) const { return ResourceStates.Contains(BoundLandblock); }

	bool HasResources(const FAcWaterTerrainOwnershipBindingV1& Binding) const;
	void RemoveResources(uint32 BoundLandblock);
	/** Replace the bound landblock's resources with freshly built textures and write them into the
	 *  terrain MID as TerrainClassic. SurfProximity is the coastal tessellation field (empty for
	 *  open water). On failure the landblock is left without resources. */
	bool InstallResources(const FAcWaterTerrainOwnershipBindingV1& Binding,
		UTexture2D& CoverageTexture, UTexture2D& BoundaryTexture, UTexture2D& ShoreTexture,
		TArray<uint8>&& SurfProximity, FString& OutError);
	/** Mark staged resources dedicated. The caller has checked the binding is current and staged. */
	bool CommitDedicated(const FAcWaterTerrainOwnershipBindingV1& Binding, FString& OutError);
	bool Restore(const FAcWaterTerrainOwnershipBindingV1& Binding, FString& OutError);
	bool CanRestore(const FAcWaterTerrainOwnershipBindingV1& Binding);
	bool IsDedicated(const FAcWaterTerrainOwnershipBindingV1& Binding) const;
	bool GetTextures(const FAcWaterTerrainOwnershipBindingV1& Binding,
		UTexture2D*& OutCoverageValidity, UTexture2D*& OutRouteBoundary,
		UTexture2D*& OutShoreDistance, TConstArrayView<uint8>& OutSurfProximity) const;
	FLinearColor GetNeighborOwners(uint32 BoundLandblock) const;
	bool Release(const FAcWaterTerrainOwnershipBindingV1& Binding);

	/** Drop every landblock's resources (bridge lost, terrain cleared). Revision and epoch carry on. */
	void ResetResources();
	/** Deinitialize: drop the resources and the rendition subsystem. */
	void Reset();

private:
	UAcWorldStreamer& GetStreamer() const;
	void BumpRevision();
	UMaterialInstanceDynamic* ResolveTerrainMid(uint32 BoundLandblock, FAcWaterOwnershipResourceState& State);
	bool WriteMaterialState(const FAcWaterTerrainOwnershipBindingV1& Binding,
		FAcWaterOwnershipResourceState& State, bool bDedicated, FString& OutError);

	uint64 NextOwnerEpoch = 1;
	uint64 Revision = 1;
	TFunction<bool(const FAcWaterLandblockLifecycleEventV1&)> LifecycleSink;
	UPROPERTY(Transient)
	TObjectPtr<UMattekarRenditionSubsystem> RenditionSubsystem = nullptr;
	TSharedPtr<IMattekarRenditionParticipant> RenditionParticipant;
	TMap<uint32, FAcWaterOwnershipResourceState> ResourceStates;
	UPROPERTY(Transient)
	TMap<uint32, TObjectPtr<UTexture2D>> CoverageValidityTextures;
	UPROPERTY(Transient)
	TMap<uint32, TObjectPtr<UTexture2D>> RouteBoundaryTextures;
	// ADR 0031 P4B: per-landblock shore texture (RGBA8: shore band, shore proximity, type weight)
	// for the wave fade, the shore foam, and the #1164 depth ramp.
	UPROPERTY(Transient)
	TMap<uint32, TObjectPtr<UTexture2D>> ShoreDistanceTextures;
};
