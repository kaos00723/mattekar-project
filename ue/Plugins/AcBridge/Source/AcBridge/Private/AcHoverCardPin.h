#pragma once

#include "Kit/AcUiHoverCard.h"
#include "Math/Box2D.h"
#include "Math/Vector2D.h"

/**
 * #8750: holding Shift on an item's hover card (gvbz's ACUI, standards/windows/hover_card.md "Behavior";
 * guide/features/hover_descriptions.md "Holding Shift"). Pure, so the shared tooltip surface feeds it what it reads
 * each frame and the tests feed it states.
 *
 * - Shift down while an item card shows (or pressed before it opens) holds the card: it stays when the pointer leaves
 *   the slot, and the pointer can move onto it.
 * - While held, the spell row or Enchantments line under the pointer opens the side window; leaving them closes it.
 * - Releasing Shift closes the side window, and the card too unless the pointer rests on the card's own slot (it then
 *   goes on as an ordinary hover).
 * - A held card also closes on a press, when the game loses focus (Shift then counts as up), and when its slot or its
 *   item goes.
 */
namespace AcHoverCardPin
{
	/** What the surface reads this frame. */
	struct FInput
	{
		bool bShiftDown = false;
		/** The game has the application's focus. */
		bool bAppActive = true;
		/** A mouse button went down since the last frame. */
		bool bPressed = false;
		/** An item card (one that holds) shows now. */
		bool bItemCardShown = false;
		/** The held card's slot is still there and its card still describes the held item. */
		bool bSourceAlive = true;
		/** The pointer rests on the held card's own slot. */
		bool bPointerOnSource = false;
		/** What in the held card the pointer rests on. */
		FAcUiHoverCardHot Hot;
	};

	struct FState
	{
		bool bHeld = false;
		/** What the side window shows; None while it is closed. */
		FAcUiHoverCardHot Side;
	};

	/** What the surface does with the card after a step. */
	enum class EOutcome : uint8
	{
		/** Nothing changes for the card (it shows or hides as an ordinary hover). */
		None,
		/** The card was just held. */
		Held,
		/** The card stays held. */
		StaysHeld,
		/** The card is let go and goes on as an ordinary hover (Shift released over its slot). */
		Released,
		/** The card closes now. */
		Close,
	};

	ACBRIDGE_API EOutcome Step(FState& State, const FInput& Input);

	/**
	 * Where the side window goes, in the layer's units: Gap right of the card, or Gap left of it when there is no room
	 * at the right; a spell card's top at AnchorTop (the hovered row's band less the rise), the Enchantments window's
	 * foot on the card's foot (bAlignFoot) with its top never above the card's; kept on the Viewport.
	 */
	ACBRIDGE_API FVector2D PlaceSideWindow(const FBox2D& Card, const FVector2D& SideSize, const FVector2D& Viewport,
		double Gap, bool bAlignFoot, double AnchorTop);
}
