#pragma once

#include "Containers/Array.h"
#include "Math/Transform.h"
#include "Templates/Function.h"

struct FAcEnvCell;
struct FProcMeshSection;

namespace AcVaultedChamber
{
/** One nine-metre bay, its raised lid and one to four half-metre door returns.
 * All members share a frame. Bits follow +X, +Y, -X, -Y in render space. */
struct FRoom
{
	TArray<uint16> Members;
	uint8 Doors = 0;
	uint8 Joined = 0;
	uint8 Flared = 0;
	uint8 Variant = 0;
	bool bOchre = false;
};

bool IsCandidate(const FAcEnvCell& Cell);
bool Measure(const FAcEnvCell& Cell, TFunctionRef<const FAcEnvCell*(uint16)> FindCell, FRoom& OutRoom);
uint8 DoorBit(const FVector& Position);
FTransform Pocket(const FRoom& Room);
TArray<FProcMeshSection> Build(const FAcEnvCell& Cell, const FRoom& Room);
}
