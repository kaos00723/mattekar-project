#pragma once

#include "CoreTypes.h"
#include "Containers/ArrayView.h"
#include "Containers/Map.h"
#include <filesystem>
#include <vector>

struct FAcRuntimeMaterialBindingData;
struct FAcRuntimeTextureData;

// An object's ObjDesc look over the DAT surfaces it draws (#8396): its SurfaceTexture changes (old 0x05 -> new 0x05)
// and the composed palette its palette-indexed textures decode with in place of the surface's own.
struct FAcDatSurfaceLook
{
	const TMap<uint32, uint32>* TextureRemap = nullptr;
	TConstArrayView<uint32> Palette;
};

namespace AcDatRoom
{
	bool ReadPortalRecord(const std::filesystem::path& Portal, uint32 Id, std::vector<uint8>& OutBytes);
	bool LoadSurface(const std::filesystem::path& Portal, uint32 Id, FAcRuntimeMaterialBindingData& OutBinding,
		FAcRuntimeTextureData& OutTexture, const FAcDatSurfaceLook* Look = nullptr);
}
