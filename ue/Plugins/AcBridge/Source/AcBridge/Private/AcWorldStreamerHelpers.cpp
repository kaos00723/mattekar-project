// The AcWorldStreamerPrivate helpers placed objects share across the streamer's files and their presentation
// owners: the source-model stamp, scenery components and effects holders.

#include "AcWorldStreamerHelpers.h"
#include "AcAssetLibrary.h"
#include "AcAuthoredPropComponent.h"
#include "AcAuthoredPropPolicy.h"
#include "AcCharacterPresentationDomain.h"
#include "AcDarkDestinyScenery.h"
#include "AcDungeonAmbientChannels.h"
#include "AcEffectsDomain.h"
#include "AcInstancedLod.h"
#include "AcParticlePrograms.h"
#include "AcSandstoneVariation.h"
#include "AcSeasonAssets.h"
#include "AcStaticParticles.h"
#include "AcTextureScroll.h"
#include "AcWinterSpindrift.h"
#include "AcWorldStreamer.h"
#include "Util/AcSeasonVegetation.h"
#include "Util/AcAutumnGround.h"
#include "Util/AcMeshCollision.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

static bool IsIceFormation(uint32 ModelId)
{
	return (ModelId >= 0x020007E1 && ModelId <= 0x020007E4) || ModelId == 0x01001B2A || ModelId == 0x01001BB2;
}

// The ice feet are several metres across. The two sides of a placement can
// lie on different terrain triangles, especially on a ridge or cell edge.
// M_IceTrees reads the ground point and four outward slopes after snow 0/1.
static void AppendIceGround(const UAcWorldStreamer& Streamer, const FVector& AbsoluteCm, TArray<float>& OutData)
{
	const double X = AbsoluteCm.X;
	const double Y = AbsoluteCm.Y;
	float Height = 0.0f;
	if (!Streamer.GetTerrainHeightAtAcCm(X, -Y, Height))
	{
		OutData.AddZeroed(7);
		return;
	}
	OutData.Add(static_cast<float>(X));
	OutData.Add(static_cast<float>(Y));
	OutData.Add(Height);
	for (const FVector2D& Direction : {FVector2D(1, 0), FVector2D(-1, 0), FVector2D(0, 1), FVector2D(0, -1)})
	{
		constexpr float RadiusCm = 220.0f;
		float Edge = 0.0f;
		const bool bFound = Streamer.GetTerrainHeightAtAcCm(
			X + Direction.X * RadiusCm, -Y - Direction.Y * RadiusCm, Edge);
		OutData.Add(bFound ? (Edge - Height) / RadiusCm : 0.0f);
	}
}

void AcWorldStreamerPrivate::AppendScenerySurfaceData(const UAcWorldStreamer& Streamer, uint32 LandblockWord,
	uint32 ModelId, const FVector& Position, const AcAutumnGround::FGrassField& Autumn, TArray<float>& OutData)
{
	if (IsIceFormation(ModelId))
	{
		AppendIceGround(Streamer, AcSandstoneVariation::NativeAbsoluteCentimetres(LandblockWord, Position), OutData);
	}
	else if (AcSandstoneVariation::IsSupported(ModelId))
	{
		OutData.Add(static_cast<float>(AcSandstoneVariation::PlacementSeed(ModelId,
			AcSandstoneVariation::NativeAbsoluteCentimetres(LandblockWord, Position))));
	}
	else
	{
		OutData.Add(AcSeasonVegetation::IsDustedConifer(ModelId)
			? Streamer.SampleWinterLoad(LandblockWord, Position)
			: AcSeasonVegetation::OasisWinterCover(Streamer, LandblockWord, ModelId, Position,
				Streamer.SampleWinterCover(LandblockWord, Position)));
		if (ModelId == AcSeasonVegetation::WorldFern)
		{
			OutData.Add(AcAutumnGround::RustStand(LandblockWord, Position, Autumn.Exposure(Position.X, Position.Y),
				Streamer.SampleAutumnWoodland(LandblockWord, Position)));
		}
	}
}

UInstancedStaticMeshComponent* AcWorldStreamerPrivate::CreateSceneryInstancedComponent(
	AActor& Actor, USceneComponent& Root, UStaticMesh& MeshAsset, uint32 ModelId, int32 PlacementCount, uint64 StableKey)
{
	UInstancedStaticMeshComponent* Hism = AcInstancedLod::NewComponent(Actor);
	// The crown turn, its leaf drifts (GatherCrownVariation) and every other per-instance variation follow
	// the placement, not the spawn order.
	AcInstancedLod::SeedVariation(*Hism, StableKey);
	Hism->SetStaticMesh(&MeshAsset);
	Hism->SetupAttachment(&Root);
	Hism->SetMobility(EComponentMobility::Static);
	Hism->SetGenerateOverlapEvents(false);
	Hism->SetCanEverAffectNavigation(false);
	// Terrain-generated scenery leaves the terrain as its GI proxy (#4109, #7330). On the
	// GPU-scene ISM path (AcInstancedLod::NewComponent), keeping the defaults adds tens of
	// thousands of instances to FLumenSceneData and fragments the surface-cache atlas (#7618).
	Hism->SetAffectDistanceFieldLighting(false);
	Hism->SetAffectDynamicIndirectLighting(false);
	// Terrain-generated scenery is set dressing: an authored model (a boulder, a rock, a fern) takes
	// the prop share of the traced ambient (ac.RemasteredPropWorldAmbientScale), as authored trees and
	// bushes do, not the native share sized for retail's textures. Retail meshes keep the native share.
	if (AcDungeonAmbientChannels::IsAuthoredArt(MeshAsset))
	{
		AcDungeonAmbientChannels::SelectProp(*Hism);
	}
	const uint32 PresentationModelId = AcDarkDestinyScenery::PresentationSetup(ModelId);
	if (AcSeasonVegetation::IsWaterLily(PresentationModelId))
	{
		Hism->SetCastShadow(false);
	}
	UAcWinterSpindrift::TagCrown(*Hism, PresentationModelId);
	Hism->NumCustomDataFloats = AcSandstoneVariation::IsSupported(PresentationModelId) ||
		AcSeasonVegetation::IsWinterResponsiveScenery(PresentationModelId) ? 3 : 2;
	if (IsIceFormation(PresentationModelId))
	{
		Hism->NumCustomDataFloats = 9;
		// Screen-space rays through the masked snow edge draw a dark lip
		// on the terrain below. Keep the formation's shadow map instead.
		Hism->SetCastContactShadow(false);
	}
	else
	{
		// A native tree stops the camera at its trunk, not its cut-out leaves (#8963). An ice formation's
		// cut-out snow edge is no canopy, so it keeps its render-triangle camera body.
		AcUtil::UseNativeFoliageCameraCore(MeshAsset);
		if (PresentationModelId == AcSeasonVegetation::WorldFern)
		{
			Hism->NumCustomDataFloats = AcSeasonVegetation::SceneryFernStandCustomData + 1;
		}
	}
	Hism->PreAllocateInstancesMemory(PlacementCount);
	AcInstancedLod::DeferTreeBuild(*Hism);
	AcWorldStreamerPrivate::TagSourceModel(*Hism, ModelId);
	return Hism;
}

static FName SourceModelTag(uint32 ModelId)
{
	return FName(*FString::Printf(TEXT("AcSource_0x%08X"), ModelId));
}

void AcWorldStreamerPrivate::TagSourceModel(USceneComponent& Component, uint32 ModelId)
{
	Component.ComponentTags.AddUnique(SourceModelTag(ModelId));
}

void AcWorldStreamerPrivate::SelectStaticAmbient(
	const UStaticMesh& Asset, UStaticMeshComponent& Mesh, UMeshComponent& Presented, bool bInDungeonCell)
{
	if (bInDungeonCell)
	{
		Mesh.ComponentTags.AddUnique(AcDungeonAmbientChannels::DungeonCellTag);
	}
	if (AcDungeonAmbientChannels::IsAuthoredArt(Asset))
	{
		AcDungeonAmbientChannels::SelectProp(Mesh);
		AcDungeonAmbientChannels::SelectProp(Presented);
	}
}

bool AcWorldStreamerPrivate::HasSourceModel(const AActor& Actor, uint32 ModelId)
{
	const FName Tag = SourceModelTag(ModelId);
	TInlineComponentArray<USceneComponent*> Components(&Actor);
	return Components.ContainsByPredicate([&Tag](const USceneComponent* Component) { return Component->ComponentHasTag(Tag); });
}

AActor* AcWorldStreamerPrivate::SpawnMeshlessEffectsHolder(UWorld& World,
	const UAcAssetLibrary& Assets, UAcEffectsDomain* Effects, uint32 SetupId,
	const FTransform& SpawnTransform, bool bOutdoor, uint32 ParticleCellId, FName LightTag, uint32 SourceCellId)
{
	// Missing or failed art is NOT a marker: only a setup the corpus marks empty by design, and
	// that owns lights or a default particle script, gets a holder -- anything else stays skipped.
	const TSharedPtr<const FAcParticleProgramLibrary>& Programs = Assets.GetParticlePrograms();
	const FAcParticleSetupProgram* Program = Programs ? Programs->Setups.Find(SetupId) : nullptr;
	const bool bCarriesEffects = Assets.SetupLightDefs.Contains(SetupId) ||
		(Program && Program->DefaultScript != 0);
	if (!Effects || !bCarriesEffects || !Assets.IsSetupMeshEmptyByDesign(SetupId))
	{
		return nullptr;
	}
	FActorSpawnParameters Params;
	Params.ObjectFlags |= RF_Transient;
	AActor* Actor = World.SpawnActor<AActor>(AActor::StaticClass(), SpawnTransform, Params);
	if (Actor == nullptr)
	{
		return nullptr;
	}
	USceneComponent* Root = NewObject<USceneComponent>(Actor);
	Actor->SetRootComponent(Root);
	Actor->SetActorTransform(SpawnTransform);
	Root->SetMobility(EComponentMobility::Static);
	TagSourceModel(*Root, SetupId);
	Root->RegisterComponent();
	// No housing mesh to treat, so no fixture treatment.
	if (!LightTag.IsNone()) Actor->Tags.Add(LightTag);
	Effects->AttachSetupLights(Actor, SetupId, /*bActive*/ true, /*OutComponents*/ nullptr,
		bOutdoor, /*bFixtureHousing*/ false, /*bCreatureLight*/ false, SourceCellId);
	Effects->AttachStaticParticleProgram(Actor, SetupId, ParticleCellId);
	return Actor;
}

UAcStaticParticleComponent* AcWorldStreamerPrivate::AttachPlacementEffects(UAcEffectsDomain& Effects, AActor& Actor,
	uint32 ModelId, bool bOutdoor, uint32 SourceCellId, uint32 ParticleCellId, const UAcAssetLibrary* Assets)
{
	const uint32 SetupId = AcAuthoredProp::EffectsSetup(ModelId);
	// A placed lava or acid floor slides its texture as retail's script sets it to (the Mag-Ma! sheet's twins).
	if (Assets)
	{
		const FVector2f Rate = Assets->FindSetupTextureVelocity(ModelId);
		if (!Rate.IsZero()) { AcTextureScroll::ApplyToActor(Actor, Rate); }
	}
	Effects.AttachSetupLights(&Actor, SetupId, /*bActive*/ true, /*OutComponents*/ nullptr, bOutdoor,
		/*bFixtureHousing*/ true, /*bCreatureLight*/ false, SourceCellId, ModelId);
	UAcStaticParticleComponent* Program = Effects.AttachStaticParticleProgram(&Actor, SetupId, ParticleCellId);
	if (Program && SetupId != ModelId) { Program->SetRelativeTransform(UAcAuthoredPropComponent::RestingMount(ModelId)); }
	return Program;
}

void AcWorldStreamerPrivate::BuildSceneryBatchGroups(const TArray<FAcScenePlacement>& Placements,
	const UAcCharacterPresentationDomain* CharacterPresentation,
	TFunctionRef<bool(uint32)> HasBareTreeMeshFn,
	TFunctionRef<float(uint32, const FVector&)> SampleWinterCoverFn,
	TFunctionRef<bool(uint32, const FVector&)> IsOasisCrownFn, TArray<FSceneryBatchGroup>& OutGroups)
{
	TMap<uint32, TArray<FAcScenePlacement>> PlacementsByModel;
	for (const FAcScenePlacement& Placement : Placements)
	{
		PlacementsByModel.FindOrAdd(Placement.ModelId).Add(Placement);
	}
	TArray<uint32> ModelIds;
	PlacementsByModel.GetKeys(ModelIds);
	ModelIds.Sort();
	OutGroups.Reset();
	OutGroups.Reserve(ModelIds.Num());

	const auto EmitGroup = [&OutGroups](uint32 ModelId, bool bDefaultAnimated, bool bLeafySplit,
		TArray<FAcScenePlacement>&& GroupPlacements)
	{
		FSceneryBatchGroup& Group = OutGroups.AddDefaulted_GetRef();
		Group.ModelId = ModelId;
		Group.bDefaultAnimated = bDefaultAnimated;
		Group.bLeafySplitBatch = bLeafySplit;
		Group.Placements = MoveTemp(GroupPlacements);
		for (const FAcScenePlacement& Placement : Group.Placements)
		{
			Group.StablePlacementCount += Placement.PlacementId != 0 ? 1u : 0u;
		}
	};

	for (const uint32 ModelId : ModelIds)
	{
		const bool bDefaultAnimated = CharacterPresentation &&
			CharacterPresentation->HasRuntimeDefaultAnimation(ModelId);
		TArray<FAcScenePlacement> ModelPlacements = MoveTemp(PlacementsByModel.FindChecked(ModelId));
		const uint32 PresentationModelId = AcDarkDestinyScenery::PresentationSetup(ModelId);
		const bool bBroadleaf = !bDefaultAnimated && AcSeasonVegetation::IsWinterBroadleaf(PresentationModelId);
		if (bBroadleaf)
		{
			// #8578: the crown flag is per component, so oasis trees that turn in a sheltered block get their own batch.
			TArray<FAcScenePlacement> Oasis;
			TArray<FAcScenePlacement> Rest;
			for (const FAcScenePlacement& Placement : ModelPlacements)
			{
				(IsOasisCrownFn(PresentationModelId, Placement.AcPos) ? Oasis : Rest).Add(Placement);
			}
			if (Oasis.Num() > 0)
			{
				EmitGroup(ModelId, false, false, MoveTemp(Oasis));
				if (Rest.IsEmpty())
				{
					continue;
				}
				ModelPlacements = MoveTemp(Rest);
			}
		}
		if (bBroadleaf && ModelPlacements.Num() > 1 && HasBareTreeMeshFn(ModelId))
		{
			TArray<FAcScenePlacement> BareEligible;
			TArray<FAcScenePlacement> LeafyOnly;
			for (const FAcScenePlacement& Placement : ModelPlacements)
			{
				if (SampleWinterCoverFn(PresentationModelId, Placement.AcPos) >= AcSeasonVegetation::BareTreeRootCoverThreshold)
				{
					BareEligible.Add(Placement);
				}
				else
				{
					LeafyOnly.Add(Placement);
				}
			}
			if (BareEligible.Num() > 0 && LeafyOnly.Num() > 0)
			{
				EmitGroup(ModelId, false, false, MoveTemp(BareEligible));
				EmitGroup(ModelId, false, true, MoveTemp(LeafyOnly));
				continue;
			}
		}
		EmitGroup(ModelId, bDefaultAnimated, false, MoveTemp(ModelPlacements));
	}
}
