#pragma once

#include "Containers/Array.h"
#include "Math/Color.h"
#include "UObject/NameTypes.h"

class FSlateWindowElementList;
struct FGeometry;

/**
 * #8689: a kit tab drawn from an interface skin's tab family ("tab"), as ACUI's client draws it (layouts/windows/*
 * "part"): a closed tab is its face mask at 35% (the window's ground shows darkened through it) under its frame; the
 * open tab is its frame alone over the ground. Under the pointer the face is the hover picture's own (its lighter
 * face is the hover look). A tab standing over the world (bFilledFace: Chat's) draws its whole picture instead. The
 * frame and face-mask parts are families of their own, <family>_frame and <family>_face_mask, which the importer
 * (tools/interface_art/acui_kit.py) splits from each tab picture.
 */
namespace AcUiSkinTab
{
	extern const FName Ready;
	extern const FName Hover;
	extern const FName Held;
	extern const FName Selected;

	/** A closed tab's face over the ground (ACUI's 0x59 tint). */
	inline constexpr float FaceAlpha = 0x59 / 255.0f;
	/** An off tab's whole drawing. */
	inline constexpr float DisabledAlpha = 0.5f;

	/** One picture of a tab's drawing, bottom first. */
	struct FLayer
	{
		FName Family;
		FName State;
		float Alpha = 1.0f;
	};

	/** What a tab of Family in State draws, bottom first. Pure. */
	TArray<FLayer, TInlineAllocator<2>> Plan(FName Family, FName State, bool bFilledFace);

	/** The skin in effect draws Family's tabs: its frame, its face mask and its whole picture resolve. */
	bool IsShown(FName Family);

	/** Draw Plan's layers over Geometry from the skin in effect, each on a layer of its own; the top layer used. */
	int32 Paint(FName Family, FName State, bool bFilledFace, const FGeometry& Geometry,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FLinearColor& Tint);
}
