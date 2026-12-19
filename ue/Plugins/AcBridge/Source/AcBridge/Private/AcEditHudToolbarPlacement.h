#pragma once

#include "Containers/ArrayView.h"
#include "Math/Box2D.h"
#include "Math/Vector2D.h"

/**
 * #8836: where the Edit HUD toolbar sits. Its home is top centre under the Remote Arrow's zone
 * (UAcEditHudWidget::TopOffset), but on a small layout (1024x768 at UI Scale 1.5) that covered the lifted item shortcuts
 * and menu bar, which then could not be grabbed. It takes the free spot nearest its home instead.
 */
namespace AcEditHudToolbarPlacement
{
	/**
	 * The toolbar's top-left on a canvas of CanvasSize (layout units) for a plate of ToolbarSize: Home when the plate
	 * there keeps Gap clear of every Obstacle (the shown HUD elements' frames), else Current when that still does (so it
	 * does not hop about), else the clear spot nearest Home, kept Margin inside the canvas. Candidates are Home's row and
	 * column and the places just past each obstacle's edges. Where nothing is clear, the candidate covering the smallest
	 * share of any one obstacle (nearest Home on a tie). Current is skipped when invalid (bIsValid false on CurrentRect).
	 */
	FVector2D Place(const FVector2D& ToolbarSize, const FVector2D& CanvasSize, const FVector2D& Home,
		const FBox2D& CurrentRect, TConstArrayView<FBox2D> Obstacles, double Gap, double Margin);
}
