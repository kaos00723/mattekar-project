#pragma once

#include "AcWorldStreamerRecords.h"
#include "AcWorldStreamerTypes.h"
#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "UObject/Object.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "AcStaticSnowBindingService.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UMeshComponent;

/**
 * The world streamer's bounded static-snow bindings: one per resident static placement (a static
 * component or one HISM instance), keyed by UAcWorldStreamer::StaticSnowKey, with the snow history
 * written into its materials or instance data, and the revisioned upsert/removal delta stream the
 * surface-response domain and biome original motion read. Owned by UAcWorldStreamer as a default
 * subobject; the streamer keeps building the per-placement snow MIDs (their outer is the streamer).
 */
UCLASS()
class UAcStaticSnowBindingService final : public UObject
{
	GENERATED_BODY()

public:
	bool SetHistory(uint32 LandblockWord, uint32 PlacementId, float History, uint8 Mode);
	bool GetPlacementChanges(uint64& InOutRevision, bool& bOutFullSnapshot,
		TArray<FAcStaticSnowPlacementSample>& OutUpserts, TArray<uint64>& OutRemovedKeys);
	bool GetBiomeOriginalMotionBindings(uint64& InOutRevision,
		TArray<FBiomeOriginalMotionBindingV1>& OutBindings) const;
	bool SetBiomeOriginalMotion(const FBiomeOriginalMotionBindingV1& Binding, float Strength, float Archetype);

	void Add(uint32 LandblockWord, uint32 PlacementId, FAcStaticSnowBinding&& Binding);
	void Commit(TMap<uint64, FAcStaticSnowBinding>& InBindings);
	uint64 AllocateStreamGeneration();
	void Remove(const TSet<uint32>& LandblockWords, EAcStaticSnowSpatialKindV1 SpatialKind);

	/** Re-collect each material-driven binding's MIDs from what its component (and followers) wear. */
	void RefreshMaterialInstances();
	/** Source's placement rests under Floor of winter cover in clear weather (no roof slab fits it). */
	void SetWinterRestingFloor(const UMeshComponent& Source, float Floor);
	/** The binding whose primary component is Source, or null; an instanced component has one per instance, so null. */
	FAcStaticSnowBinding* FindBindingForComponent(const UMeshComponent& Source);
	/** Part draws in Source's place, instance for instance: it takes each instance's snow now and as it changes.
	 *  False when Source carries no snow in its instance data. */
	bool AddInstancedFollower(const UInstancedStaticMeshComponent& Source, UInstancedStaticMeshComponent& Part);
	void CollectMaterialInstances(TSet<UMaterialInstanceDynamic*>& OutMaterialInstances) const;

	/** Deinitialize: drop every binding and publish the change. */
	void Reset();
	/** Bridge lost: the same, keeping the map's allocation. */
	void ResetSession();

private:
	friend class FAcStaticSnowBindingDeltaTest;
	friend class FAcWorldStreamerBindingRetirementTest;
	friend class FAcWorldStreamerSceneryLifecycleTest;
	friend class FAcAuthoredSurfaceTierAsyncTest;

	void PublishChange();
	void ForgetDelta();
	void Store(uint64 Key, FAcStaticSnowBinding&& Binding);

	TMap<uint64, FAcStaticSnowBinding> Bindings;
	/** The key of the binding that owns a whole component; instanced placements are not in it. */
	TMap<TWeakObjectPtr<UMeshComponent>, uint64> KeyByComponent;
	TMap<TWeakObjectPtr<UMeshComponent>, TArray<TWeakObjectPtr<UInstancedStaticMeshComponent>>> InstancedFollowers;
	uint64 Revision = 1;
	TSet<uint64> ChangedKeys;
	TSet<uint64> RemovedKeys;
	uint64 DeltaBaseRevision = MAX_uint64;
	uint64 NextStreamGeneration = 1;
};
