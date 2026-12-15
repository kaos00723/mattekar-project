#pragma once

#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"
#include "Misc/Optional.h"

/**
 * #8410: one key's held state as each layer sees it, for a bug report. A key the engine holds while the OS says it is
 * up was released where the engine never saw it, so its next press is a repeat and does nothing.
 */
struct FAcHeldKeyState
{
	FString Key;
	/** PlayerInput's state, which Enhanced Input reads. */
	bool bEngineDown = false;
	/** Slate's modifier state, for Shift, Ctrl and Alt only. */
	TOptional<bool> SlateModifierDown;
	/** GetAsyncKeyState; unset where the OS has no state for the key. */
	TOptional<bool> OsDown;
	/** The release gate waits for this key to be let go before it acts again. */
	bool bAwaitingRelease = false;
	/** A gameplay binding of this key is held now. */
	bool bBindingActive = false;
};

namespace AcHeldKeyReport
{
	/** The OS state is known and the engine or Slate holds the key otherwise. */
	bool IsMismatch(const FAcHeldKeyState& State);

	/** "LeftShift: engine=down slate=down os=up gate=no binding=no MISMATCH". */
	FString DescribeKey(const FAcHeldKeyState& State);

	/** "run_key=up; " then every key's description, "; "-joined: one log line. */
	FString DescribeAll(TConstArrayView<FAcHeldKeyState> Keys, bool bRunKeyHeld);

	/** "LeftShift engine=down os=up" for each mismatch, "; "-joined, or "none": a report tag (200 characters). */
	FString SummarizeMismatches(TConstArrayView<FAcHeldKeyState> Keys);
}
