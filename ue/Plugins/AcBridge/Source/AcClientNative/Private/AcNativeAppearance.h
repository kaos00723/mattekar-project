#pragma once

#include "AcCore/AcCreateObject.h"
#include "AcCore/AcDatContainer.h"
#include "Containers/UnrealString.h"

#include <map>

namespace AcCore
{
	class FShadowState;
}
struct AcBridgeFrame;
struct FAcNativeObjectAppearance;

/** Cached DAT colors and part identities used to complete a native world frame. */
class FAcNativeAppearance final
{
public:
	void Apply(const AcCore::FShadowState& World, const FString& DatDirectory, AcBridgeFrame& Frame);
	/**
	 * #8701: Object's model and dress as Apply would publish it for a world row (its part swaps, texture overrides and
	 * composed palette), for an object the frame need not carry (an item in a pack). False with no model.
	 */
	bool ComposeObject(const AcCore::FCreateObject& Object, const FString& DatDirectory, FAcNativeObjectAppearance& Out);

private:
	struct FCachedPalette
	{
		uint32 Base = 0;
		std::vector<AcCore::FSubpalette> Ranges;
		std::vector<uint32> Colors;
		uint64 Seen = 0;
	};
	bool EnsurePortal(const FString& Directory);
	std::vector<uint32> FindDefaultParts(uint32 Model);
	uint32 FindPartPalette(uint32 GfxObj);
	void AppendPalette(const AcCore::FCreateObject& Object, const std::vector<uint32>& Parts, AcBridgeFrame& Frame);
	void AppendPlayerSources(const AcCore::FShadowState& World, const std::vector<uint32>& Parts, AcBridgeFrame& Frame) const;

	AcCore::FDatContainer Portal;
	bool bTriedOpen = false;
	bool bOpened = false;
	uint64 Generation = 0;
	std::map<uint32, std::vector<uint32>> Setups;
	std::map<uint32, uint32> PartPalettes;
	std::map<uint32, FCachedPalette> Palettes;
	/** ComposeObject's last composed palette (a preview asks for the same object frame after frame). */
	FCachedPalette ComposedPalette;
};
