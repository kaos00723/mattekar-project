#pragma once

#include "Layout/BasicLayoutWidgetSlot.h"
#include "Layout/Children.h"
#include "Misc/Attribute.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SPanel.h"

class FArrangedChildren;

/**
 * #8779: UAcUiHeadedList's panel. Its first child is a table's head row, its second the table's scroll box of rows,
 * and any others lie over the rows' area (a state block), top-aligned and full-width inside their slot's padding.
 *
 * Out of a list_box frame (InListBox false) it stacks the head row over the rows with HeaderGap between them, as a
 * vertical box of the two would. In one, the rows' scroll box takes the whole area (its frame and bar run its full
 * height) and the head row lies inside the frame at its top, inset like the rows; the scroll box starts its rows
 * GetHeadHeight() lower (AcUiSkinScrollBar::SetListHead).
 */
class SAcUiHeadedList final : public SPanel
{
public:
	SLATE_BEGIN_ARGS(SAcUiHeadedList)
		: _HeaderGap(0.0f)
	{}
		SLATE_ATTRIBUTE(bool, InListBox)
		SLATE_ARGUMENT(float, HeaderGap)
	SLATE_END_ARGS()

	SAcUiHeadedList();

	void Construct(const FArguments& InArgs);

	/** Add Widget as the next child (head row, rows, then overlays); Padding places an overlay. */
	FBasicLayoutWidgetSlot& AddSlot(const TSharedRef<SWidget>& Widget, const FMargin& Padding);

	void RemoveSlot(const TSharedRef<SWidget>& Widget);

	/**
	 * Child Index lies under the rows, BelowGap lower, and shares the height the head row leaves with the rows,
	 * RowsShare to BelowShare (as two fill slots of a vertical box under an auto head row would). INDEX_NONE: none.
	 */
	void SetBelow(int32 Index, float InRowsShare, float InBelowShare, float InBelowGap);

	/** The head row's height (0 while it is collapsed or missing). */
	float GetHeadHeight() const;

	FChildren* GetChildren() override;

	void OnArrangeChildren(const FGeometry& AllottedGeometry, FArrangedChildren& ArrangedChildren) const override;

	void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;

protected:
	FVector2D ComputeDesiredSize(float LayoutScaleMultiplier) const override;

private:
	static constexpr int32 HeaderIndex = 0;
	static constexpr int32 RowsIndex = 1;
	static constexpr int32 FirstOverlayIndex = 2;

	bool IsShown(int32 Index) const;

	/** The rows' share of Height (what the below child and its gap leave them). */
	double RowsHeight(double Height) const;

	TPanelChildren<FBasicLayoutWidgetSlot> Children;
	TAttribute<bool> InListBox;
	float HeaderGap = 0.0f;
	int32 BelowIndex = INDEX_NONE;
	float RowsShare = 1.0f;
	float BelowShare = 0.0f;
	float BelowGap = 0.0f;
	/** InListBox at the last tick: a change lays the panel out again. */
	bool bWasInListBox = false;
};
