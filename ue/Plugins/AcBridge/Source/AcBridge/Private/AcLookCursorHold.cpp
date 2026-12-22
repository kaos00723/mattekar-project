#include "AcLookCursorHold.h"

void FAcLookCursorHold::Begin(const FCalls& Calls, const FIntPoint& Press)
{
	if (!Start.IsSet() && Calls.Lock())
	{
		Start = Press;
	}
}

void FAcLookCursorHold::End(const FCalls& Calls)
{
	if (!Start.IsSet())
	{
		return;
	}
	const FIntPoint Press = Start.GetValue();
	Start.Reset();
	// Unlock first: the viewport may have moved or shrunk since the press.
	Calls.Unlock();
	if (Calls.HasFocus() && Calls.ReadCursor() != Press)
	{
		Calls.PlaceCursor(Press);
	}
}
