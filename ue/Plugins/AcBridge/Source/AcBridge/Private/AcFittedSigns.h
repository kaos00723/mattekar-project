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
bool Mount(UMeshComponent& Source, FName Socket, const FSoftObjectPath& Model, UTexture& Painting,
	uint32 BannerSetup = 0);
}
