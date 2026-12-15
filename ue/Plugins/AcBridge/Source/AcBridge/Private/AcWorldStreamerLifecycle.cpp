// UAcWorldStreamer lifecycle: domain Initialize / Deinitialize and the bridge-loss teardown,
// moved verbatim out of AcWorldStreamer.cpp (pure code motion; behavior unchanged).

#include "AcWorldStreamer.h"
#include "AcBakedTerrainReader.h"
#include "AcWorldStreamerHelpers.h"
#include "AcWorldTeardownHelpers.h"
#include "AcAssetLibrary.h"
#include "AcBridgeSubsystem.h"
#include "AcCharacterPresentationDomain.h"
#include "AcDungeonDressing.h"
#include "AcEffectsDomain.h"
#include "AcHoltburgDetailStreamer.h"
#include "AcWinterRoofSnow.h"
#include "AcRoadPavingStreamer.h"
#include "AcSeasonDrifts.h"
#include "AcWinterSpindrift.h"
#include "AcObjectMirror.h"
#include "AcPrefabLightService.h"
#include "AcRuntimeContentCacheMeshRep.h"
#include "UObject/UObjectIterator.h"
#include "AcPresentationFrameDomain.h"
#include "AcTeleportGate.h"
#include "AcVegetationWindDomain.h"
#include "MattekarMeshRepresentation.h"
#include "MattekarRenditionSubsystem.h"

#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInterface.h"
#include "UObject/UObjectGlobals.h"

#include "AcBridgeLog.h"

using AcWorldStreamerPrivate::DrainRetiredStreamActors;
using AcWorldStreamerPrivate::SurfaceDebugOpenObjects;

UAcWorldStreamer::UAcWorldStreamer()
	: BakedTerrain(MakePimpl<FAcBakedTerrainReader>())
{
}

void UAcWorldStreamer::Initialize(UAcBridgeSubsystem& Owner)
{
	Subsystem = &Owner;
	// Registration order guarantees the asset library exists (it registers first; ADR 0010).
	Assets = Owner.GetDomain<UAcAssetLibrary>();
	VolcanicPillarMaterial = LoadObject<UMaterialInterface>(nullptr,
		TEXT("/Game/Mattekar/RuntimeContent/VolcanicGroundSurface/"
			"MI_VolcanicObsidianPillar.MI_VolcanicObsidianPillar"));
	// ADR 0027 P3-A: refresh resident terrain MIDs when a World Art rendition commit swaps the
	// terrain array. The asset library owns the array + the shared region MID but cannot reach the
	// streamer-owned per-landblock TerrainActors, so it broadcasts and we do the traversal.
	if (Assets)
	{
		Assets->OnTerrainSplatArrayChanged.RemoveAll(this);
		Assets->OnTerrainSplatArrayChanged.AddUObject(
			this, &UAcWorldStreamer::RefreshTerrainSplatArray);
		Assets->OnSurfaceShaderTierChanged.RemoveAll(this);
		Assets->OnSurfaceShaderTierChanged.AddUObject(
			this, &UAcWorldStreamer::RefreshSurfaceShaderTier);
		Assets->OnAuthoredSurfaceTierFamiliesReady.RemoveAll(this);
		Assets->OnAuthoredSurfaceTierFamiliesReady.AddUObject(
			this, &UAcWorldStreamer::RefreshAuthoredSurfaceTierFamilies);
	}
	// ...and the object mirror (registered right after the assets, before the streamer): the
	// spawn paths attach setup lights / particle emitters through its mirror services.
	Mirror = Owner.GetDomain<UAcObjectMirror>();
	CharacterPresentation = Owner.GetDomain<UAcCharacterPresentationDomain>();
	Effects = Owner.GetDomain<UAcEffectsDomain>();
	PresentationFrame = Owner.GetDomain<UAcPresentationFrameDomain>();
	VegetationWind = Owner.GetDomain<UAcVegetationWindDomain>();
	// Registered after the streamer; only read for its hold, a frame late (ADR 0010 backward read).
	TeleportGate = Owner.GetDomain<UAcTeleportGate>();
	PrefabLights = NewObject<UAcPrefabLightService>(this);
	PrefabLights->Initialize(Assets, Effects, Mirror);
	DungeonDressing = NewObject<UAcDungeonDressing>(this);
	DungeonDressing->Initialize(*this);
	HoltburgDetail = NewObject<UAcHoltburgDetailStreamer>(this);
	WinterRoofSnow = NewObject<UAcWinterRoofSnow>(this);
	RoadPaving = NewObject<UAcRoadPavingStreamer>(this);
	SeasonDrifts = NewObject<UAcSeasonDrifts>(this);
	WinterSpindrift = NewObject<UAcWinterSpindrift>(this);
	RenditionSubsystem = Owner.GetWorld() && Owner.GetWorld()->GetGameInstance()
		? Owner.GetWorld()->GetGameInstance()->GetSubsystem<UMattekarRenditionSubsystem>()
		: nullptr;
	RegisterWaterRenditionParticipant();
	ReloadLocalWorldData();
	SurfaceDebugOpenObjectsValue = SurfaceDebugOpenObjects();
	TerrainMeshRepCompleted = MakeShared<
		TQueue<TUniquePtr<FAcTerrainMeshRepResult>, EQueueMode::Mpsc>, ESPMode::ThreadSafe>();
	TerrainMeshRepCancellation = MakeShared<TAtomic<bool>, ESPMode::ThreadSafe>(false);
	FCoreUObjectDelegates::GetPostGarbageCollect().AddWeakLambda(this,
		[this]() { RetiredTerrainDistanceFieldBytes = 0; });
}

void UAcWorldStreamer::ReloadLocalWorldData()
{
	BakedTerrain = MakePimpl<FAcBakedTerrainReader>();
	WorldTerrain.Reset();
	WorldHeightTable.Reset();
	TerrainGroundCache.Reset();
	TerrainGroundCacheOrder.Reset();
	CoverageTextureCache.Reset();
	CoverageSeasonPending.Reset();
	CoverageTextureRoots.Reset();
	SceneObjectsBin = {};
	SceneryBin = {};
	EnvCellsBin = {};
	SceneObjectCells = {};
	EnvCellPortals = {};
	LandblockScenePlacements.Reset();
	LandblockScenery.Reset();
	ClearDatOutdoorCache();
	ResetHoltburgDetail(/*bKeepCache*/ false);
	LoadTerrainWorld();
	LoadTerrainCutMask();
	LoadCoverageWorld();
	LoadTownWear();
	LoadLandblockObjectMap();
	LoadLandblockSceneryMap();
	LoadEnvCellManifest();
}

void UAcWorldStreamer::CancelPendingLoadsForTeardown()
{
	if (TerrainMeshRepCancellation.IsValid())
	{
		TerrainMeshRepCancellation->Store(true);
	}
	ResetHoltburgDetail(/*bKeepCache*/ false);
	if (DungeonDressing)
	{
		DungeonDressing->Reset();
	}
}

void UAcWorldStreamer::Deinitialize()
{
	if (WinterSpindrift) { WinterSpindrift->Reset(); }
	if (SeasonDrifts)
	{
		SeasonDrifts->Reset();
	}
	FCoreUObjectDelegates::GetPostGarbageCollect().RemoveAll(this);
	TArray<uint32> PendingSceneryWords;
	PendingSceneryBuilds.GetKeys(PendingSceneryWords);
	for (const uint32 Word : PendingSceneryWords) { CancelPendingScenery(Word); }
	DrainRetiredStreamActors(RetiredActors, 0.0);
	// Cancel the terrain mesh-representation tasks and hand them to the module, which waits for
	// them at shutdown (#7307), as the content cache does with its own builds (#5679). They sit
	// on the shared FIFO pool behind every cache's backlog, and those caches cancel only after
	// this domain (reverse registration order), so waiting here held world cleanup for minutes
	// at exit. A task that has not started returns at once once it runs. The tasks capture only
	// shared state: a build finishing later enqueues into the orphaned completion queue, which
	// frees with the last reference. When the process is exiting (not a PIE stop or a map change),
	// every representation build stops now, so neither the module nor the pool waits out the rest.
	if (IsEngineExitRequested())
	{
		MattekarMeshRepresentation::StopRepresentationBuildsForExit();
	}
	if (TerrainMeshRepCancellation.IsValid())
	{
		TerrainMeshRepCancellation->Store(true);
	}
	// Pending terrain fills join the tasks first: the terrain entries clear only after this.
	PrunePendingTerrainBuilds(nullptr);
	AcRuntimeContentCachePrivate::DetachMeshRepresentationBuilds(MoveTemp(TerrainMeshRepTasks));
	TerrainMeshRepTasks.Reset();
	TerrainMeshRepCancellation.Reset();
	TerrainMeshRepCompleted.Reset();
	ResetHoltburgDetail(/*bKeepCache*/ false);
	UnregisterWaterRenditionParticipant();
	ClearWaterLifecycleSink();
	if (Assets)
	{
		Assets->ClearStreamedSetupMeshResidency();
		Assets->ClearContextualMeshResidency();
	}
	ResetStreamedResidencyRetention();
	BakedTerrain->CloseRuntimeTerrainFiles();
	TerrainGroundCache.Empty(); // the ground decoded from it
	TerrainGroundCacheOrder.Empty();
	BakedTerrain->CloseCoverageWorld();
	CoverageTextureCache.Empty();
	CoverageSeasonPending.Empty();
	TownWear.Reset();
	TownWearTextures.Empty();
	TownWearTextureRoots.Empty();
	TownWearZeroTexture = nullptr;
	EnvironmentSurfaceSemanticTiles.Empty();
	EnvironmentSurfaceSemanticUseSerial = 1;
	SurfaceWeatherMIDCache.Empty();
	SurfaceWeatherSourceByWrapper.Empty();
	SurfaceWeatherKeyByWrapper.Empty();
	SurfaceWeatherKeepWords.Empty();
	CoverageTextureRoots.Empty();
	SurfaceWeatherMIDRoots.Empty();
	SurfaceWeatherSourceRoots.Empty();
	bSurfaceWeatherSourceRootsDirty = false;
	VolcanicPillarMaterial = nullptr;
	StaticSnowBindings.Empty();
	PublishStaticSnowBindingsChange();
	StaticSnowChangedKeys.Reset();
	StaticSnowRemovedKeys.Reset();
	StaticSnowDeltaBaseRevision = MAX_uint64;
	TerrainStreamGenerations.Empty();
	WaterOwnershipResourceStates.Empty();
	WaterCoverageValidityTextures.Empty();
	WaterRouteBoundaryTextures.Empty();
	WaterShoreDistanceTextures.Empty();
	RenditionSubsystem = nullptr;
	if (PrefabLights) { PrefabLights->Reset(); }
	PrefabLights = nullptr;
	if (DungeonDressing) { DungeonDressing->Reset(); }
	DungeonDressing = nullptr;
	Mirror = nullptr;
	TeleportGate = nullptr;
	HoldBudgetScale = 1.0;
	CharacterPresentation = nullptr;
	Effects = nullptr;
	PresentationFrame = nullptr;
	AnimatedScenery.Reset();
	AnimatedSceneryWakeCursor = 0;
	LastAnimatedSceneryWinterWeight = -1.0f;
	if (Assets)
	{
		Assets->OnTerrainSplatArrayChanged.RemoveAll(this);
		Assets->OnSurfaceShaderTierChanged.RemoveAll(this);
		Assets->OnAuthoredSurfaceTierFamiliesReady.RemoveAll(this);
	}
	Assets = nullptr;
	Subsystem = nullptr;
}

void UAcWorldStreamer::OnBridgeLost()
{
	if (WinterSpindrift) { WinterSpindrift->Reset(); }
	if (SeasonDrifts)
	{
		SeasonDrifts->Reset();
	}
	RestoreWorldDatEnvCells();
	WorldDatOverlayGeneration = 0;
	UnreadableTerrainGridWarned.Reset();
	PendingDungeonMapStart = 0;
	DrainRetiredStreamActors(RetiredActors, 0.0);
	QueuedTerrainDistanceFieldBytes = 0;
	RetiredTerrainDistanceFieldBytes = 0;
	PortalBulkCompleteLandblock = 0;
	UnresolvableTerrain.Reset();
	if (Assets)
	{
		Assets->ClearStreamedSetupMeshResidency();
		Assets->ClearContextualMeshResidency();
	}
	ResetStreamedResidencyRetention();
	// Terrain actors share the mirrored-actor lifecycle: drop them on stall / out-of-world / Deinit.
	for (TPair<uint32, TWeakObjectPtr<AActor>>& Pair : TerrainActors)
	{
		PublishWaterLifecycle(EAcWaterLandblockLifecycleV1::WorldGone, Pair.Key,
			TerrainStreamGenerations.FindRef(Pair.Key));
		if (AActor* Actor = Pair.Value.Get())
		{
			AcWorldTeardown::DestroyActorUnlessTearingDown(Actor);
		}
	}
	ClearTerrainActorEntries();
	VolcanicThermalLightCandidatesAc.Reset();
	++VolcanicThermalCandidateRevision;
	bLastThermalRefreshValid = false;
	if (IsValid(VolcanicThermalLightOwner))
	{
		AcWorldTeardown::DestroyActorUnlessTearingDown(VolcanicThermalLightOwner);
	}
	VolcanicThermalLightOwner = nullptr;
	VolcanicThermalLightPool.Reset();
	// The pool's hysteresis memory must die with the pool, or the first refresh after a reconnect
	// would treat lights that no longer exist as current members and shadow keys.
	VolcanicThermalPoolKeys.Reset();
	TerrainContextualMeshGenerations.Reset();
	TerrainStreamGenerations.Reset();
	WaterOwnershipResourceStates.Reset();
	WaterCoverageValidityTextures.Reset();
	WaterRouteBoundaryTextures.Reset();
	WaterShoreDistanceTextures.Reset();
	SceneSetupMeshGenerations.Reset();
	ScenerySetupMeshGenerations.Reset();
	EnvCellSetupMeshGenerations.Reset();
	EnvCellContextualMeshGenerations.Reset();

	// Static scene actors (buildings/props) share the terrain lifecycle.
	for (TPair<uint32, TArray<TWeakObjectPtr<AActor>>>& Pair : SceneActors)
	{
		for (TWeakObjectPtr<AActor>& Weak : Pair.Value)
		{
			if (AActor* Actor = Weak.Get())
			{
				AcWorldTeardown::DestroyActorUnlessTearingDown(Actor);
			}
		}
	}
	SceneActors.Reset();
	MarkResidencyChanged();
	// The shells those details were for are gone; the built meshes stay for the reconnect.
	ResetHoltburgDetail(/*bKeepCache*/ true);
	TArray<uint32> PendingSceneWords;
	PendingSceneBuilds.GetKeys(PendingSceneWords);
	for (const uint32 Word : PendingSceneWords) { CancelPendingSceneObjects(Word); }
	ClearDatOutdoorCache();

	// Scenery actors (one per landblock, holding HISM components) share the terrain lifecycle.
	for (TPair<uint32, TWeakObjectPtr<AActor>>& Pair : SceneryActors)
	{
		if (AActor* Actor = Pair.Value.Get())
		{
			AcWorldTeardown::DestroyActorUnlessTearingDown(Actor);
		}
	}
	SceneryActors.Reset();
	MarkResidencyChanged();
	TArray<uint32> PendingSceneryWords;
	PendingSceneryBuilds.GetKeys(PendingSceneryWords);
	for (const uint32 Word : PendingSceneryWords) { CancelPendingScenery(Word); }
	DrainRetiredStreamActors(RetiredActors, 0.0);
	NextTravelSpawnSystem = 0;
	StaticSnowBindings.Reset();
	PublishStaticSnowBindingsChange();
	StaticSnowChangedKeys.Reset();
	StaticSnowRemovedKeys.Reset();
	StaticSnowDeltaBaseRevision = MAX_uint64;

	// Dungeon/interior EnvCell actors (ADR 0003 P3) share the terrain lifecycle.
	for (TPair<uint32, TArray<TWeakObjectPtr<AActor>>>& Pair : EnvCellActors)
	{
		for (TWeakObjectPtr<AActor>& Weak : Pair.Value)
		{
			if (AActor* Actor = Weak.Get()) { AcWorldTeardown::DestroyActorUnlessTearingDown(Actor); }
		}
	}
	EnvCellActors.Reset();
	EnvCellContainedStatics.Reset();
	ProbeEnvCells.Reset();
	++EnvCellSession;
	if (PrefabLights) { PrefabLights->Reset(); }
	// The shells these recorded are destroyed above; the depth-nudge map is otherwise only swept on
	// a cvar change, so clear it with them rather than carrying a dead session into the next one.
	ShellSpawnTransforms.Reset();
	EnvCellRoomOverlap.Reset();
	// Mirrored actors are the mirror's to reap; only drop this pass's tracking of them.
	MirroredOccupantLightingActors.Reset();
	OccupantLightingParentById.Reset();
	TArray<uint32> PendingEnvCellIds;
	PendingEnvCellBuilds.GetKeys(PendingEnvCellIds);
	for (const uint32 FullId : PendingEnvCellIds) { CancelPendingEnvCell(FullId); }

	// Every actor using these wrappers was destroyed above or by the earlier mirror-domain
	// teardown. Drop the complete session cache so reconnecting into the same resident window
	// cannot retain per-object wrappers from the disconnected session.
	SurfaceWeatherMIDCache.Empty();
	SurfaceWeatherSourceByWrapper.Empty();
	SurfaceWeatherKeepWords.Empty();
	SurfaceWeatherMIDRoots.Empty();
	SurfaceWeatherSourceRoots.Empty();
	bSurfaceWeatherSourceRootsDirty = false;
}

void UAcWorldStreamer::OnWorldPresentationHibernated()
{
	OnBridgeLost();
	if (TerrainMeshRepCancellation.IsValid())
	{
		TerrainMeshRepCancellation->Store(true);
	}
	PrunePendingTerrainBuilds(nullptr);
	AcRuntimeContentCachePrivate::DetachMeshRepresentationBuilds(MoveTemp(TerrainMeshRepTasks));
	TerrainMeshRepTasks.Reset();
	TerrainMeshRepCompleted = MakeShared<
		TQueue<TUniquePtr<FAcTerrainMeshRepResult>, EQueueMode::Mpsc>, ESPMode::ThreadSafe>();
	TerrainMeshRepCancellation = MakeShared<TAtomic<bool>, ESPMode::ThreadSafe>(false);
	PendingTerrainTextures.Reset();
	ResetHoltburgDetail(/*bKeepCache*/ false);
	ResetTownDecorationAssets();
	if (DungeonDressing)
	{
		DungeonDressing->Hibernate();
	}
	if (RoadPaving)
	{
		RoadPaving->ResetForHibernation();
	}
	CoverageTextureCache.Reset();
	CoverageSeasonPending.Reset();
	CoverageTextureRoots.Reset();
	TownWearTextures.Reset();
	TownWearTextureRoots.Reset();
	VolcanicAshClutterMeshes.Reset();
}

const UAcPrefabLightService* UAcWorldStreamer::GetPrefabLightService() const
{
	return PrefabLights;
}

const UAcDungeonDressing* UAcWorldStreamer::GetDungeonDressing() const
{
	return DungeonDressing;
}

void UAcWorldStreamer::OnPrefabLightTableChanged()
{
	if (PrefabLights) { PrefabLights->OnTableChanged(FPlatformTime::Seconds()); }
}

void UAcWorldStreamer::OnAnyPrefabLightTableChanged()
{
	for (TObjectIterator<UAcWorldStreamer> It; It; ++It)
	{
		if (!It->HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject)) { It->OnPrefabLightTableChanged(); }
	}
}

void UAcWorldStreamer::SetPrefabLightGhosts(bool bEnabled)
{
	if (PrefabLights) { PrefabLights->SetShowUnlitSlots(bEnabled, FPlatformTime::Seconds()); }
}
