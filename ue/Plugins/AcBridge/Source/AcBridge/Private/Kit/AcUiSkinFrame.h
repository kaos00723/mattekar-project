#pragma once

#include "Containers/ArrayView.h"
#include "Math/Box2D.h"
#include "Math/Color.h"
#include "Rendering/DrawElementTypes.h"

class FSlateWindowElementList;
struct FGeometry;

/**
 * #8689: a window dressed from the skin in effect (AcUiSkin) where the skin has window art: ACUI's thin gold frame
 * (frame_thin) with its soft shadow (shadow_panel) outside it, its black title bar (titlebar), and the theme's ground
 * colour under the tiled stone and grain. A HUD panel's frame takes the thin border instead: a 1 unit line with a dark
 * edge outside it and 2 unit rounded corners over the stone at three quarters. Classic keeps its own art
 * (AcUiClassicArt), which is drawn from pieces of a different shape.
 */
namespace AcUiSkinFrame
{
	/** The frame band's width in layout units: what the title bar and the frame's content keep inside. */
	inline constexpr float FrameBand = 4.0f;
	/** The farthest any window piece overhangs the window (the shadow's soft edge), for clips that must keep it. */
	inline constexpr float FrameOverhang = 48.0f;

	/** True when the skin in effect has window art (and so PaintWindow draws). */
	bool IsShown();

	/** How far the frame's art reaches inside the window (its line and inner shade), in layout units; FrameBand without it. */
	float GetFrameDepth();

	/**
	 * A window's ground, body cloud/shade, shadow, the frame's inner dark line and shade (frame_thin_shade) and title
	 * bar (TitleHeight units tall, inside the frame band unless FrameClips omits that docked edge) over Geometry's box.
	 * Pair with PaintWindowFrame after painting the window's content so the frame's rail sits over children as gvbz
	 * specifies (guide/03_drawing_slices.md, 07_building_a_window.md), while a rule running frame to frame covers the
	 * dark line inside the rail and meets the rail itself, as in gvbz's windows.
	 * Paints on layers from LayerId up, the highest in OutTopLayer. False, with nothing drawn, without the art.
	 */
	bool PaintWindowGround(const FGeometry& Geometry, FSlateWindowElementList& OutDrawElements, int32 LayerId,
		ESlateDrawEffect Effect, const FLinearColor& Tint, float TitleHeight, bool bShadow,
		TConstArrayView<FBox2D> FrameClips, int32& OutTopLayer);

	/**
	 * A window's frame rail (frame_thin_rail; the whole frame_thin when the skin lacks the split) over Geometry's box,
	 * its gold the window's outermost edge (its overhang draws outside the box). FrameClips (local boxes): the
	 * frame draws only inside them, as a docked guest leaves its seams to its host's frame; empty, everywhere.
	 * Paints on LayerId, returning true when drawn.
	 */
	bool PaintWindowFrame(const FGeometry& Geometry, FSlateWindowElementList& OutDrawElements, int32 LayerId,
		ESlateDrawEffect Effect, const FLinearColor& Tint, TConstArrayView<FBox2D> FrameClips);

	/**
	 * PaintWindowGround followed immediately by PaintWindowFrame on the next layer.
	 */
	bool PaintWindow(const FGeometry& Geometry, FSlateWindowElementList& OutDrawElements, int32 LayerId,
		ESlateDrawEffect Effect, const FLinearColor& Tint, float TitleHeight, bool bShadow,
		TConstArrayView<FBox2D> FrameClips, int32& OutTopLayer);

	/**
	 * A HUD panel's stone ground (at 75% share) without its border edges. Pair with PaintThinBorderEdges after
	 * painting the panel's content so children cannot cover the border. Paints on LayerId and sets OutTopLayer.
	 * False, with nothing drawn, without the art.
	 */
	bool PaintHudPlateGround(const FGeometry& Geometry, FSlateWindowElementList& OutDrawElements, int32 LayerId,
		ESlateDrawEffect Effect, const FLinearColor& Tint, int32& OutTopLayer);

	/**
	 * ACUI's thin border edges (1-unit dark outer edge + 1-unit control.fieldEdge inner line, 2-unit rounded outer
	 * corners). EdgeClips (local boxes): the border draws only inside them, as a docked guest leaves its seams to its
	 * host's line; empty, everywhere. Paints on layers from LayerId up, the highest in OutTopLayer.
	 */
	bool PaintThinBorderEdges(const FGeometry& Geometry, FSlateWindowElementList& OutDrawElements, int32 LayerId,
		ESlateDrawEffect Effect, const FLinearColor& Tint, TConstArrayView<FBox2D> EdgeClips, int32& OutTopLayer);

	/**
	 * A HUD panel's plate: PaintHudPlateGround followed immediately by PaintThinBorderEdges.
	 */
	bool PaintHudPlate(const FGeometry& Geometry, FSlateWindowElementList& OutDrawElements, int32 LayerId,
		ESlateDrawEffect Effect, const FLinearColor& Tint, TConstArrayView<FBox2D> EdgeClips, int32& OutTopLayer);

	/**
	 * A HUD panel's plain plate in ACUI's thin border (Vitals, Chat: no stone, standards/04_frames.md): FillColor
	 * rounded inside a 1-unit control.fieldEdge (#907854) line and a 1-unit dark outer edge, all within Geometry's box.
	 * Paints on layers from LayerId up, the highest in OutTopLayer. False, with nothing drawn, without the art.
	 */
	bool PaintThinBorder(const FGeometry& Geometry, FSlateWindowElementList& OutDrawElements, int32 LayerId,
		ESlateDrawEffect Effect, const FLinearColor& Tint, const FLinearColor& FillColor,
		TConstArrayView<FBox2D> EdgeClips, int32& OutTopLayer);
}
