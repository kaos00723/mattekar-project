#pragma once

#include "Containers/ArrayView.h"
#include "Math/Box2D.h"
#include "Math/Vector2D.h"

/**
 * #8721: where Edit HUD's name bar row (the name bar, the settings button, a top-right resize grip) sits by its element's
 * frame. Stacked default zones leave only 6-8 units between frames, less than the row is tall, so "always above" put
 * the row over the element above it (Pinned effects over Effects, Action bar over the jump meter).
 */
enum class EAcEditHudNameBarSide : uint8
{
	/** Above the frame. */
	Above,
	/** Below the frame. */
	Below,
	/** Right of the frame, its top on the frame's. */
	BesideRight,
	/** Left of the frame, its top on the frame's. */
	BesideLeft,
	/** Over the frame's own top edge: the last resort, which covers only the element itself. */
	Inside,
};

struct FAcEditHudNameBarPlacement
{
	EAcEditHudNameBarSide Side = EAcEditHudNameBarSide::Above;
	/** The row ends at (or past) the frame's right edge and starts inside it: it is measured from that edge. */
	bool bFromRight = false;
	/** The row on the canvas (layout units). */
	FBox2D Rect{ForceInit};
};

namespace AcEditHudNameBarPlacement
{
	/**
	 * The row's place by Frame (both on the canvas, layout units), clear of every Obstacle (the other elements' frames and
	 * the rows placed before it) and inside the canvas: above the frame, else right of it, left of it, below it, else
	 * over its own top edge. Along each side it starts at the frame's left edge (its right one where the left would run
	 * off the canvas; at the top beside it), then the other end, then slides a Gap past each obstacle's edge, as long as
	 * at least half of it (or of a shorter side) stays along the frame. Gap is also the room between the row and the frame.
	 */
	FAcEditHudNameBarPlacement Place(const FBox2D& Frame, const FVector2D& RowSize, double Gap, const FVector2D& CanvasSize,
		TConstArrayView<FBox2D> Obstacles);

	/** True when Rect overlaps none of Obstacles (an invalid one is skipped). */
	bool IsClear(const FBox2D& Rect, TConstArrayView<FBox2D> Obstacles);

	/** True when A and B share more than a sliver (half a unit each way): touching edges do not overlap. */
	bool Overlaps(const FBox2D& A, const FBox2D& B);
}
