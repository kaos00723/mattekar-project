#pragma once

#include "Kit/AcUiKitStyle.h"
#include "Math/Vector2D.h"
#include "Misc/Attribute.h"
#include "Misc/Optional.h"
#include "Templates/SharedPointer.h"
#include "Types/SlateEnums.h"

class SScrollBar;
class SWidget;
class UScrollBox;

/**
 * #8689: a scroll bar drawn from the skin in effect at its own density with its glow, which the bar's style slots
 * cannot do (SAcUiSkinPaint). A box inside the bar's background border draws the full-length track behind, places
 * clickable arrow caps at the two ends when the skin provides them and the bar scrolls (keeping the track and thumb
 * strictly between the caps, as ACUI's layouts do), and paints the caps above the thumb's glow; a painter in the thumb
 * draws the thumb in its state (held while dragged, hover under the pointer) and, on the standard thumb, its ridges
 * whole at the middle. A lying bar draws the hscroll_* pieces. UScrollBox builds its bar itself, so a watched box is
 * fitted again whenever its Slate widget is rebuilt; bars owned by Slate widgets (SMultiLineEditableTextBox, SComboBox)
 * are fitted directly through Fit / FitUnder. Game thread only.
 */
namespace AcUiSkinScrollBar
{
	/** True when the skin in effect has Look's upright pieces (its track and thumb). */
	bool HasPieces(EAcUiScrollLook Look);

	/** True when the skin in effect has Look's arrow cap pieces for Orientation. */
	bool HasCapPieces(EAcUiScrollLook Look, EOrientation Orientation = Orient_Vertical);

	/**
	 * Watch ScrollBox: fit its bar with the painter now if its Slate widget exists, and again whenever it is rebuilt.
	 * Look replaces the look a watched box had.
	 */
	void Watch(UScrollBox& ScrollBox, EAcUiScrollLook Look);

	/** Stop watching ScrollBox and silence any painter fitted onto its current Slate bar. */
	void Unwatch(UScrollBox& ScrollBox);

	/**
	 * Opt a watched vertical scroll box into (or out of) ACUI's list_box frame even when its content is read-only
	 * rows rather than clickable UAcUiListRow widgets (e.g. Character sheet's Information tab).
	 */
	void SetListBoxOverride(UScrollBox& ScrollBox, bool bForceListBox);

	/**
	 * #8779: ScrollBox is a table whose head row is drawn inside its list_box frame, above the rows (UAcUiHeadedList):
	 * while the skin has list_box the box is framed whether or not it has rows, and its rows start HeadHeight below the
	 * frame's top, beside a bar that runs the frame's full height. An unset HeadHeight clears it.
	 */
	void SetListHead(UScrollBox& ScrollBox, TAttribute<float> HeadHeight);

	/**
	 * Fit Bar with the painter in Look (idempotent: a bar already fitted updates its look and activates without
	 * wrapping again). True when Bar's Slate track and thumb are fitted.
	 */
	bool Fit(const TSharedRef<SScrollBar>& Bar, EAcUiScrollLook Look);

	/**
	 * Fit every SScrollBar under Root with the painter in Look, optionally overriding each bar's Slate thickness
	 * (SMultiLineEditableTextBox fixes its bars' thickness at construction, so its style's Thickness alone is ignored).
	 * Returns how many bars are fitted.
	 */
	int32 FitUnder(const TSharedRef<SWidget>& Root, EAcUiScrollLook Look, TOptional<FVector2D> Thickness = {});

	/** Silence or re-enable a fitted bar's painter (a live theme or surface change). */
	void SetActive(const SScrollBar& Bar, bool bActive);

	/** Silence or re-enable every fitted bar under Root, optionally restoring each bar's Slate thickness. */
	void SetActiveUnder(const TSharedRef<SWidget>& Root, bool bActive, TOptional<FVector2D> Thickness = {});

	/** True when ScrollBox's current Slate bar carries an active painter (tests). */
	bool IsFitted(const UScrollBox& ScrollBox);

	/** True when ScrollBox's current Slate widget draws the skin's list_box frame around its rows (tests). */
	bool HasListBoxFrame(const UScrollBox& ScrollBox);

	/** True when Bar carries an active painter (tests). */
	bool IsFitted(const SScrollBar& Bar);

	/** True when any SScrollBar under Root carries an active painter (tests). */
	bool IsAnyFittedUnder(const TSharedRef<SWidget>& Root);

	/** The look of ScrollBox's active fitted painter, or unset (tests). */
	TOptional<EAcUiScrollLook> GetFittedLook(const UScrollBox& ScrollBox);

	/** The look of the first active fitted painter under Root, or unset (tests). */
	TOptional<EAcUiScrollLook> GetFittedLookUnder(const TSharedRef<SWidget>& Root);
}
