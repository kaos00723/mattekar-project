#pragma once

#include "UObject/SoftObjectPath.h"

class UMeshComponent;
class UTexture;

namespace AcFittedSigns
{
extern const FSoftObjectPath Marker;
extern const FSoftObjectPath Arch;
extern const FSoftObjectPath Mask;

uint32 DefaultFace(uint32 Setup);
const FSoftObjectPath* ShopModel(uint32 Texture);
/** The relief baked from a round face's own cracks; empty for a face that shares the board's grain. */
FSoftObjectPath ShopRelief(uint32 Texture);
bool Mount(UMeshComponent& Source, FName Socket, const FSoftObjectPath& Model, UTexture& Painting,
	uint32 BannerSetup = 0, UTexture* Relief = nullptr);
}
