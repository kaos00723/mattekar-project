// ============================================================================
// Static-snow bindings, streamer side: binding a resident static mesh and the per-placement
// snow MIDs that carry its snow state. The bindings, their history writes and the revisioned
// delta stream live in UAcStaticSnowBindingService (AcStaticSnowBindingService.cpp).
// ============================================================================

#include "AcWorldStreamer.h"
#include "AcStaticSnowBindingService.h"
#include "AcSurfaceWeatherService.h"
#include "AcBridgeSubsystem.h"
#include "Util/AcFrameMath.h"

#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"

#include "AcBridgeLog.h"

bool UAcWorldStreamer::SetStaticSurfaceSnowHistory(uint32 LandblockWord, uint32 PlacementId,
	float History, uint8 Mode)
{
	return StaticSnow->SetHistory(LandblockWord, PlacementId, History, Mode);
}

void UAcWorldStreamer::SetStaticSurfaceSnowRestingFloor(const UMeshComponent& Mesh, float Floor)
{
	StaticSnow->SetWinterRestingFloor(Mesh, Floor);
}

bool UAcWorldStreamer::FollowsPlacementSnow(const UMeshComponent& Mesh, const UMaterialInterface& Finish) const
{
	const FAcStaticSnowBinding* Binding = StaticSnow->FindBindingForComponent(Mesh);
	return Binding && Binding->MaterialInstances.ContainsByPredicate(
		[&Finish](const TWeakObjectPtr<UMaterialInstanceDynamic>& Worn) { return Worn.Get() == &Finish; });
}

bool UAcWorldStreamer::GetStaticSurfaceSnowPlacementChanges(uint64& InOutRevision,
	bool& bOutFullSnapshot, TArray<FAcStaticSnowPlacementSample>& OutUpserts,
	TArray<uint64>& OutRemovedKeys)
{
	return StaticSnow->GetPlacementChanges(InOutRevision, bOutFullSnapshot, OutUpserts, OutRemovedKeys);
}

bool UAcWorldStreamer::GetBiomeOriginalMotionBindings(uint64& InOutRevision,
	TArray<FBiomeOriginalMotionBindingV1>& OutBindings) const
{
	return StaticSnow->GetBiomeOriginalMotionBindings(InOutRevision, OutBindings);
}

bool UAcWorldStreamer::SetBiomeOriginalMotion(
	const FBiomeOriginalMotionBindingV1& Binding, float Strength, float Archetype)
{
	return StaticSnow->SetBiomeOriginalMotion(Binding, Strength, Archetype);
}

void UAcWorldStreamer::PopulateStaticSnowPlacement(FAcStaticSnowBinding& Binding,
	uint32 LandblockWord, const FTransform& WorldTransform) const
{
	FVector AbsoluteCm = WorldTransform.GetLocation();
	if (const UWorld* World = Subsystem ? Subsystem->GetWorld() : nullptr)
	{
		AbsoluteCm += FVector(World->OriginLocation);
	}
	const float WorldAcX = AbsoluteCm.X / AcUtil::AcToUe;
	const float WorldAcY = -AbsoluteCm.Y / AcUtil::AcToUe;
	const float BlockX = static_cast<float>((LandblockWord >> 8) & 0xff);
	const float BlockY = static_cast<float>(LandblockWord & 0xff);
	Binding.AcLocalOrigin = FVector(
		FMath::Clamp(WorldAcX - BlockX * AcUtil::AcLandblockMeters,
			0.0f, AcUtil::AcLandblockMeters - KINDA_SMALL_NUMBER),
		FMath::Clamp(WorldAcY - BlockY * AcUtil::AcLandblockMeters,
			0.0f, AcUtil::AcLandblockMeters - KINDA_SMALL_NUMBER),
		0.0f);
	Binding.OrientationRetention = FMath::Clamp(
		WorldTransform.GetUnitAxis(EAxis::Z).Z, 0.0f, 1.0f);
}

void UAcWorldStreamer::AddStaticSnowBinding(uint32 LandblockWord, uint32 PlacementId,
	FAcStaticSnowBinding&& Binding)
{
	StaticSnow->Add(LandblockWord, PlacementId, MoveTemp(Binding));
}

void UAcWorldStreamer::CommitStaticSnowBindings(
	TMap<uint64, FAcStaticSnowBinding>& Bindings)
{
	StaticSnow->Commit(Bindings);
}

uint64 UAcWorldStreamer::AllocateStaticSnowStreamGeneration()
{
	return StaticSnow->AllocateStreamGeneration();
}

void UAcWorldStreamer::BindStaticSurfaceSnow(UMeshComponent* Mesh, uint32 LandblockWord,
	uint32 PlacementId)
{
	if (!Mesh) { return; }
	FAcStaticSnowBinding Binding;
	Binding.Component = Mesh;
	Binding.Mode = PlacementId != 0 ? 1 : 0;
	Binding.StableGroupKey = StaticSnowKey(LandblockWord, PlacementId);
	Binding.StreamGeneration = AllocateStaticSnowStreamGeneration();
	Binding.GroupPlacementCount = PlacementId != 0 ? 1 : 0;
	Binding.SpatialKind = EAcStaticSnowSpatialKindV1::StaticComponent;
	PopulateStaticSnowPlacement(Binding, LandblockWord, Mesh->GetComponentTransform());
	AddStaticSnowMaterials(*Mesh, Binding);
	if (PlacementId != 0 && Binding.MaterialInstances.Num() > 0)
	{
		AddStaticSnowBinding(LandblockWord, PlacementId, MoveTemp(Binding));
	}
}

void UAcWorldStreamer::AddStaticSnowMaterials(UMeshComponent& Mesh, FAcStaticSnowBinding& Binding, bool bWrappedOnly)
{
	for (int32 Slot = 0; Slot < Mesh.GetNumMaterials(); ++Slot) { AddStaticSnowMaterial(Mesh, Slot, Binding, bWrappedOnly); }
}

UMaterialInstanceDynamic* UAcWorldStreamer::AddStaticSnowMaterial(UMeshComponent& Mesh, int32 Slot,
	FAcStaticSnowBinding& Binding, bool bWrappedOnly)
{
	// Never flatten a transient dissolve override into this per-placement binding: see
	// ResolveStableSurfaceSource. Its parent is a dissolve master, so the flattening below would
	// leave the mesh wearing a frozen fade with no albedo under it.
	UMaterialInterface* Current = ResolveStableSurfaceSource(Mesh.GetMaterial(Slot));
	if (!Current || (bWrappedOnly && !SurfaceWeather->FindSurfaceWeatherKey(Current))) { return nullptr; }
	// ApplySurfaceWeatherMaterials normally leaves a cached runtime MID in this slot. UE does
	// not permit a MID to parent another MID. Flatten the per-placement instance onto the
	// wrapper's legal material/MIC parent, then copy every runtime override so source textures,
	// palette/override state, coverage, and response parameters survive intact.
	UMaterialInterface* ValidParent = Current;
	UMaterialInstanceDynamic* WeatherMID = Cast<UMaterialInstanceDynamic>(Current);
	if (WeatherMID && WeatherMID->Parent) { ValidParent = WeatherMID->Parent; }
	if (Cast<UMaterialInstanceDynamic>(ValidParent))
	{
		UE_LOG(LogAcWorldStream, Error,
			TEXT("AC surface snow: refusing nested MID parent on slot %d of %s"),
			Slot, *GetNameSafe(&Mesh));
		return nullptr;
	}
	UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(ValidParent, this);
	if (!MID) { return nullptr; }
	if (WeatherMID) { MID->CopyParameterOverrides(WeatherMID); }
	// A part joining a live binding takes the placement's current history.
	MID->SetScalarParameterValue(TEXT("SurfaceSnowHistory"), Binding.History);
	MID->SetScalarParameterValue(TEXT("SurfaceSnowHistoryMode"), static_cast<float>(Binding.Mode));
	Mesh.SetMaterial(Slot, MID);
	Binding.MaterialInstances.Add(MID);
	SurfaceWeather->RegisterStaticSnowWrapper(*MID, *Current);
	return MID;
}

void UAcWorldStreamer::RemoveStaticSnowBindings(uint32 LandblockWord,
	EAcStaticSnowSpatialKindV1 SpatialKind)
{
	TSet<uint32> Words;
	Words.Add(LandblockWord);
	RemoveStaticSnowBindings(Words, SpatialKind);
}

void UAcWorldStreamer::RemoveStaticSnowBindings(const TSet<uint32>& LandblockWords,
	EAcStaticSnowSpatialKindV1 SpatialKind)
{
	StaticSnow->Remove(LandblockWords, SpatialKind);
}
