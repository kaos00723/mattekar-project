#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Templates/Function.h"
#include "UObject/SoftObjectPath.h"

class UStaticMesh;
class UStaticMeshComponent;
struct FAcEnvCell;

namespace AcEarthDoorReducer
{
/** A flared passage and its two banks share a broad mouth. The rectangular
 *  throat may carry a different finish and keeps its own dressing. */
struct FPassage
{
	uint16 Throat = 0;
	uint16 Mouth = 0;
	TArray<uint16> Banks;
	bool bOchre = false;
};
bool Measure(uint16 Center, TFunctionRef<const FAcEnvCell*(uint16)> FindCell, FPassage& OutPassage);
bool IsCandidate(const FAcEnvCell& Cell);
int32 Recognize(const UStaticMesh& Mesh);
TArray<FSoftObjectPath> AssetPaths();
bool Attach(UStaticMeshComponent& Shell, const FAcEnvCell& Cell, const TMap<FName, int32>& Slots,
	TFunctionRef<const FAcEnvCell*(uint16)> FindCell);
}
