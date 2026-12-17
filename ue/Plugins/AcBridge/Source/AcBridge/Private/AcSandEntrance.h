#pragma once

#include "Containers/Array.h"
#include "UObject/SoftObjectPath.h"

class UAcWorldStreamer;
class UStaticMeshComponent;

namespace AcSandEntrance
{
inline constexpr uint32 ExteriorId = 0x01002BEF;
inline constexpr const TCHAR* AssetRoot = TEXT("/Game/Mattekar/Rendition/WorldArt/SandEntrance/");
bool IsEntrance(uint32 Identity);
TArray<FSoftObjectPath> AssetPaths();
bool Attach(UStaticMeshComponent& Source, uint32 Identity, const TArray<uint32>* Surfaces = nullptr);
// Game thread, for a streamed exterior whose shell has no fitted dressing yet: fits it on a worker and returns true;
// TickFit then creates it and attaches every exterior that waited (#8623). False when nothing needs fitting, so the
// caller attaches at once.
bool StartFit(UAcWorldStreamer& Streamer, UStaticMeshComponent& Source, const TArray<uint32>& Surfaces);
// Game thread, every streamer tick.
void TickFit(UAcWorldStreamer& Streamer);
}
