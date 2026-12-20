#pragma once

#include "AcExcavatedPassageMesh.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "Math/Transform.h"
#include "Templates/Function.h"

struct FAcEnvCell;
struct FAcEnvCellPortal;
namespace AcDungeonGeneration
{
struct FBlockSnapshot;
}

namespace AcChamberFit
{
enum class EPart : uint8
{
	None,
	Center,
	PositiveX,
	NegativeX,
	PositiveY,
	Bend,
	Connector,
	Descent,
	GrayStraight,
	GrayElbow,
	ElbowNorthMouth,
	ElbowToConnector,
	Reducer,
	Landing,
	LandingNorth,
	LandingEntry,
	LandingSouth,
	LandingFar,
	Narrow,
	DarkChamber,
	ChamberEntry,
	ChamberThroat,
	ChamberBank,
	ChamberFloor,
	ChamberExit,
	ChamberExitThroat,
	ChamberCorner,
	ChamberCapCorner,
	ChamberCapEdge,
	ChamberCapEntry,
	ChamberCapCenter,
	ChamberBody,
	VaultedChamber
};

struct FGradeFit
{
	TArray<AcExcavatedPassageMesh::FGradeEnd, TInlineAllocator<2>> Ends;
	int32 FlightIndex = 0;
};

TMap<uint32, FGradeFit> FindGradeFits(const AcDungeonGeneration::FBlockSnapshot& Block,
	const TMap<uint32, EPart>& Accepted, const TSet<uint32>& JoinedSockets);
bool Reciprocal(const FAcEnvCell& Other, uint32 Id, const FAcEnvCellPortal& Portal, const FAcEnvCell& Cell);
bool FitsConnectorFrame(const FAcEnvCell& Bay, const FTransform& Frame, const FAcEnvCell& Connector);
FTransform ChamberFrame(int32 Key);
bool HasOchreCorner(const FAcEnvCell& Cell);
uint8 MeasureSmallChamber(uint32 EntryId, TFunctionRef<const FAcEnvCell*(uint32)> FindCell,
	TMap<uint32, int32>& OutFrames);
bool IsSideChamberCenter(const FAcEnvCell& Cell);
uint8 MeasureSideChamber(uint32 CenterId, TFunctionRef<const FAcEnvCell*(uint32)> FindCell,
	TMap<uint32, int32>& OutFrames);
}
