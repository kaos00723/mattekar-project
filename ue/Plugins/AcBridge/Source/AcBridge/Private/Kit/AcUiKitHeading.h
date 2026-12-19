#pragma once

#include "Containers/UnrealString.h"
#include "Internationalization/Text.h"
#include "UObject/NameTypes.h"

class UHorizontalBox;
class UTextBlock;
class UWidget;
class UWidgetTree;

/**
 * A skinned group heading (gvbz ACUI standards/05_controls.md "Headings and rules"): the skin's `heading_marker`
 * diamond, the title in the heading face and the accent colour, and `heading_line` fading out to the right. Only a
 * skin with both pieces has it (ACUI); the other themes keep their own headings.
 */
namespace AcUiKitHeading
{
	/** The room a heading row keeps from a list's left and right edges, in layout units. */
	inline constexpr float GInset = 8.0f;

	/** True when the skin in effect has `heading_marker` and `heading_line`. */
	bool IsSkinned();

	/**
	 * A heading row named Name in Tree with Title: the marker (Name + "Marker"), the title (OutTitle, Name + "Title", to
	 * change its words later) and the line (Name + "Line"), which fills the rest of the row. It draws nothing of its own under a skin without the
	 * pieces, so build it only when IsSkinned(), for a page that is built again on a theme switch.
	 */
	UHorizontalBox* Make(UWidgetTree& Tree, FName Name, const FText& Title, UTextBlock*& OutTitle);

	/** The title of a row Make built; null for any other widget. */
	UTextBlock* FindTitle(const UHorizontalBox& Row);

	/**
	 * For a heading built once whose title sits in a row (alone, or ahead of a filter or totals): put the marker
	 * before Title and the line (UAcUiHeadingLine, which takes no room) after it. Under a skin with the pieces they
	 * show and the line paints from the end of the title's words to the end of its slot; under any other they
	 * collapse. Title's own slot is left as the caller set it (usually filling the row, so a long name wraps), so the
	 * row lays out the same under every theme but for the marker. Each presentation refresh (a theme switch) applies
	 * this again. Title must already be a child of Row. The pieces are named after the row (RowMarker, RowLine). A
	 * heading that comes and goes shows or hides Row, not Title, so the pieces go with it.
	 */
	void Dress(UWidgetTree& Tree, UHorizontalBox& Row, UWidget& Title);
}
