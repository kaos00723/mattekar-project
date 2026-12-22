#pragma once

#include "AcCore/AcCoreApi.h"
#include <cstdint>
#include <vector>

namespace AcCore
{
	class FDatContainer;
	struct FSubpalette;

	// Palette records and palette-set records are both counted arrays of words.
	bool ReadDatPaletteWords(const FDatContainer& Portal, uint32_t Id, std::vector<uint32_t>& Out);
	AC_CORE_API std::vector<uint32_t> ComposeObjectPalette(const FDatContainer& Portal,
		uint32_t Id, const std::vector<FSubpalette>& Subpalettes);
	// First original surface palette of an applied GfxObj, or zero when absent/unreadable.
	AC_CORE_API uint32_t FindDatPartPalette(const FDatContainer& Portal, uint32_t GfxObjId);
	// Original 0x05 SurfaceTexture IDs of an applied GfxObj's surfaces (one entry per textured surface).
	// False when the GfxObj or any of its surfaces could not be read from Portal.
	AC_CORE_API bool FindDatPartTextures(const FDatContainer& Portal, uint32_t GfxObjId, std::vector<uint32_t>& OutTextures);
}
