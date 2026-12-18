#pragma once

#include "AcCore/AcCreateObject.h"
#include "Containers/Array.h"
#include "HAL/Platform.h"
#include "ac_bridge_protocol.h"

/**
 * #8701: one object's model and dress as the native session holds it from the object's CreateObject, in the world
 * frame's own types: what the examine preview needs to stand the object in (UAcExaminePreviewDomain). It is
 * answered for any object the session knows, an item in a pack included, which the world frame never carries (it has
 * no position). PaletteShifts' palette_index points into Palettes.
 */
struct FAcNativeObjectAppearance
{
	uint32 SetupId = 0;
	/** The weenie class: a Remastered item can be drawn per weenie (AcItemReplacement::FindWeeniePayload). */
	uint32 WeenieClassId = 0;
	TArray<AcPartSwap> PartSwaps;
	TArray<AcTextureOverride> TextureOverrides;
	TArray<AcPalShift> PaletteShifts;
	TArray<AcPalette> Palettes;
	TArray<AcCore::FTextureMapChange> PartTextureChanges;
	/** Changes whenever the model, the weenie class or any of the dress above changes; never 0 for a composed answer. */
	uint32 Signature = 0;
};
