#include "AcWorldStreamer.h"
#include "AcWorldStreamerState.h"
#include "AcWaterBuild.h"
#include "AcWorldStreamerWaterFlow.h"

#include "GameFramework/Actor.h"

// WITH_DEV_AUTOMATION_TESTS-only seams that expose UAcWorldStreamer's water-ownership internals to the
// water automation tests, consolidated out of AcWorldStreamerWater.cpp (two separate guarded blocks).
// Verbatim motion -- each is a thin forwarder onto the production method it wraps.
#if WITH_DEV_AUTOMATION_TESTS

bool UAcWorldStreamer::BuildPaddedWaterOwnershipPlanesForTesting(
	const FAcWaterTerrainOwnershipBindingV1& Binding, const FAcWaterArtifactGroup& Artifacts,
	TArray<uint8>& OutCoverageValidity, TArray<uint8>& OutRouteBoundary,
	TArray<uint8>& OutShoreBand, FString& OutError, TArray<uint8>* OutTypeWeight)
{
	TArray<uint8> ScratchTypeWeight;
	return AcWaterBuild::BuildPaddedPlanes(
		CaptureWaterTerrain(Binding.BoundLandblock).View(), Binding, Artifacts, OutCoverageValidity, OutRouteBoundary, OutShoreBand,
		OutTypeWeight ? *OutTypeWeight : ScratchTypeWeight, OutError);
}

void UAcWorldStreamer::SetTerrainWorldForWaterTesting(int32 VertexDim, float CellSizeM,
	const TArray<float>& HeightTableMeters)
{
	State().WorldVertexDim = VertexDim;
	State().WorldCellSizeM = CellSizeM;
	State().WorldHeightTable = HeightTableMeters;
}

void UAcWorldStreamer::SetTerrainRecordForWaterTesting(uint32 LandblockWord,
	const TArray<uint8>& HeightIndices, const TArray<uint8>& TerrainTypes)
{
	FAcLandblockTerrain& Record = State().WorldTerrain.FindOrAdd(LandblockWord);
	Record.Height = HeightIndices;
	Record.Terrain.Reset(TerrainTypes.Num());
	for (const uint8 Type : TerrainTypes)
	{
		Record.Terrain.Add(static_cast<uint16>(static_cast<uint16>(Type & 0x1f) << 2));
	}
}

void UAcWorldStreamer::BuildRiverFlowForWaterTesting()
{
	AcWorldStreamerWaterFlow::BuildRiverFlowField(
		State().WorldTerrain, State().WorldHeightTable, State().WorldVertexDim, State().RiverFlowField);
}

bool UAcWorldStreamer::BuildWaterOwnershipBindingForTesting(
	const FAcWaterArtifactGroup& Artifacts, uint32 BoundLandblock,
	uint64 CandidateGeneration, uint64 StreamGeneration, uint64 OwnerEpoch,
	FAcWaterTerrainOwnershipBindingV1& OutBinding, FString& OutError)
{
	return BuildWaterOwnershipBinding(
		Artifacts, BoundLandblock, CandidateGeneration, StreamGeneration, OwnerEpoch,
		OutBinding, OutError);
}

bool UAcWorldStreamer::BuildWaterOwnershipResourcePlanesForTesting(
	const FAcWaterTerrainOwnershipBindingV1& Binding,
	TArray<uint8>& OutCoverageValidity, TArray<uint8>& OutRouteBoundary,
	TArray<uint8>& OutShoreBand, FString& OutError)
{
	return AcWaterBuild::BuildResourcePlanes(
		Binding, OutCoverageValidity, OutRouteBoundary, OutShoreBand, OutError);
}

void UAcWorldStreamer::SetTerrainActorForWaterTesting(
	uint32 BoundLandblock, AActor* Actor, uint64 StreamGeneration)
{
	check(IsInGameThread());
	AddTerrainActorEntry(BoundLandblock, Actor);
	State().TerrainStreamGenerations.Add(BoundLandblock, StreamGeneration);
}

void UAcWorldStreamer::ClearTerrainActorForWaterTesting(uint32 BoundLandblock)
{
	check(IsInGameThread());
	PublishWaterLifecycle(EAcWaterLandblockLifecycleV1::Unrealizing, BoundLandblock,
		State().TerrainStreamGenerations.FindRef(BoundLandblock));
	RemoveWaterOwnershipResources(BoundLandblock);
	RemoveTerrainActorEntry(BoundLandblock);
	State().TerrainStreamGenerations.Remove(BoundLandblock);
}

#endif // WITH_DEV_AUTOMATION_TESTS
