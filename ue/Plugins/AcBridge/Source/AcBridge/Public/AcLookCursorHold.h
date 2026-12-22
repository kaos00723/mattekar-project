#pragma once

#include "Math/IntPoint.h"
#include "Misc/Optional.h"
#include "Templates/Function.h"

/**
 * #9172: a mouse-look leaves the cursor as if the mouse had never moved. The look reads raw input with the cursor
 * hidden, but Windows moves the system cursor all the same, off the window and onto another monitor. So a look keeps it
 * inside the game viewport, and puts it back where the button was pressed when the look ends, however it ends.
 */
class FAcLookCursorHold final
{
public:
	/** The system cursor, in desktop pixels. Replaced in tests. */
	struct FCalls
	{
		TFunction<FIntPoint()> ReadCursor;
		TFunction<void(const FIntPoint&)> PlaceCursor;
		/** Keep the cursor in the game viewport; false (nothing to hold) without focus or with the cursor elsewhere. */
		TFunction<bool()> Lock;
		TFunction<void()> Unlock;
		/** Whether the game still owns the foreground: another application's cursor is never moved. */
		TFunction<bool()> HasFocus;
	};

	/** Start a look pressed at Press. A look already held keeps its own start. */
	void Begin(const FCalls& Calls, const FIntPoint& Press);
	/** End the look: always unlock, and put the cursor back while the game has focus. Harmless with no look held. */
	void End(const FCalls& Calls);
	bool IsHeld() const { return Start.IsSet(); }
	/** Where the held look was pressed; unset with none held. */
	const TOptional<FIntPoint>& GetStart() const { return Start; }

private:
	TOptional<FIntPoint> Start;
};
