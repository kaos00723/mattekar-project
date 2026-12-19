#include "AcWorldStreamerState.h"

// The public accessors that read the private state (AcWorldStreamerState.h).

const TSharedPtr<const FAcTownWearArtifact>& UAcWorldStreamer::GetTownWear() const
{
	return State().TownWear;
}

int32 UAcWorldStreamer::GetTerrainActorCount() const
{
	return State().TerrainActors.Num();
}

int32 UAcWorldStreamer::GetSceneActorCount() const
{
	int32 Count = 0;
	for (const TPair<uint32, TArray<TWeakObjectPtr<AActor>>>& P : State().SceneActors)
	{
		Count += P.Value.Num();
	}
	return Count;
}

int32 UAcWorldStreamer::GetSceneryActorCount() const
{
	return State().SceneryActors.Num();
}

int32 UAcWorldStreamer::GetEnvCellActorCount() const
{
	return State().EnvCellActors.Num();
}

uint64 UAcWorldStreamer::GetDatRoomGeometryRevision() const
{
	return State().DatRoomGeometryRevision;
}

const FAcEnvCell* UAcWorldStreamer::FindEnvCellData(uint32 FullCellId) const
{
	return State().EnvCellsByCell.Find(FullCellId);
}

void UAcWorldStreamer::SetProbeEnvCells(const TSet<uint32>& Cells)
{
	State().ProbeEnvCells = Cells;
}

void UAcWorldStreamer::SetHeldEnvCellBlocks(const TSet<uint32>& Landblocks)
{
	State().HeldEnvCellBlocks = Landblocks;
}

const TSet<uint32>& UAcWorldStreamer::GetHeldEnvCellBlocks() const
{
	return State().HeldEnvCellBlocks;
}

uint32 UAcWorldStreamer::GetEnvCellSession() const
{
	return State().EnvCellSession;
}

uint64 UAcWorldStreamer::GetEnvCellBuildCount() const
{
	return State().EnvCellBuildCount;
}

bool UAcWorldStreamer::IsEnvCellRealized(uint32 FullCellId) const
{
	return State().EnvCellActors.Contains(FullCellId);
}

bool UAcWorldStreamer::IsPortalBulkComplete(uint32 LandblockWord) const
{
	return LandblockWord != 0 && State().PortalBulkCompleteLandblock == LandblockWord;
}

uint64 UAcWorldStreamer::GetResidencyRevision() const
{
	return State().ResidencyRevision;
}

bool UAcWorldStreamer::IsLandblockSceneBuilt(uint32 LandblockWord) const
{
	return State().SceneActors.Contains(LandblockWord);
}
