#pragma once

#include "Components/PanelWidget.h"
#include "Kit/AcUiHeadedListSlot.h"
#include "Layout/Margin.h"

#include "AcUiHeadedList.generated.h"

class SAcUiHeadedList;
class UAcUiListRow;
class UScrollBox;
class UWidgetTree;

/**
 * #8779: a table -- its head row over its scroll box of rows, with any state block lying over the rows -- laid out
 * the way the theme draws tables. Out of a list_box frame (Mattekar, Classic) the head row stands above the rows,
 * HeaderGap over them, exactly as a vertical box of the two. Under ACUI, whose kit frames a list in list_box, the head
 * row sits inside the frame at its top (gvbz standards/05_controls.md "Lists and tables"): the frame and the bar run
 * the full height beside it, the rows start under it, and its rule runs from the frame's rim to the bar. The head row
 * steps in by the room the bar takes (UAcUiListRow::FollowScrollBarRoom) either way. Make builds one; AddOverlay adds
 * a state block over the rows' area.
 */
UCLASS(meta = (DisplayName = "Headed List (Mattekar)"))
class ACBRIDGE_API UAcUiHeadedList final : public UPanelWidget
{
	GENERATED_BODY()

public:
	UAcUiHeadedList();

	/**
	 * A table of Header over Rows, constructed in Tree under Name. bHeaderKeepsBarRoom: the header steps in by the
	 * bar's room on every theme (a list that keeps its bar's room, UAcHudPanel::KeepScrollBarRoom); otherwise only in
	 * a list_box frame, where the bar gives up its room while nothing scrolls.
	 */
	static UAcUiHeadedList* Make(UWidgetTree& Tree, FName Name, UAcUiListRow& Header, UScrollBox& Rows,
		float HeaderGap, bool bHeaderKeepsBarRoom);

	/** Lay Overlay over the rows' area (under the head row), top-aligned and full-width inside Padding. */
	UAcUiHeadedListSlot* AddOverlay(UWidget& Overlay, const FMargin& Padding = FMargin(0.0f));

	/**
	 * Lay Below under the rows, BelowGap lower, sharing the height the head row leaves with them RowsShare to
	 * BelowShare: what two fill slots of a vertical box under the head row give (Journal's contract sheet), with the
	 * head row's height counted outside the share on every theme.
	 */
	void SetBelow(UWidget& Below, float RowsShare, float BelowShare, float BelowGap);

	/** True while the head row sits inside its rows' list_box frame (tests). */
	bool IsHeadInListBox() const;

	void ReleaseSlateResources(bool bReleaseChildren) override;
#if WITH_EDITOR
	const FText GetPaletteCategory() override;
#endif

protected:
	TSharedRef<SWidget> RebuildWidget() override;
	UClass* GetSlotClass() const override;
	void OnSlotAdded(UPanelSlot* InSlot) override;
	void OnSlotRemoved(UPanelSlot* InSlot) override;

private:
	UPROPERTY()
	TObjectPtr<UScrollBox> Rows = nullptr;

	UPROPERTY()
	TObjectPtr<UWidget> Below = nullptr;

	float HeaderGap = 0.0f;
	float RowsShare = 1.0f;
	float BelowShare = 0.0f;
	float BelowGap = 0.0f;
	TSharedPtr<SAcUiHeadedList> MyList;

	/** Tell MyList which of its children is Below. */
	void ApplyBelow();
};
