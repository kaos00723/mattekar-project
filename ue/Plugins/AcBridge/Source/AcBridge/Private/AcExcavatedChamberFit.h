#pragma once

#include "Containers/Map.h"
#include "Math/Transform.h"
#include "Templates/Function.h"

struct FAcEnvCell;
struct FAcEnvCellPortal;

namespace AcChamberFit
{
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
