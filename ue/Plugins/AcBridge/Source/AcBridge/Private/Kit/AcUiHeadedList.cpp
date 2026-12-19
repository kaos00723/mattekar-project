#include "Kit/AcUiHeadedList.h"

#include "Blueprint/WidgetTree.h"
#include "Components/ScrollBox.h"
#include "Kit/AcUiListRow.h"
#include "Kit/AcUiSkinScrollBar.h"
#include "Kit/SAcUiHeadedList.h"
#include "Widgets/SNullWidget.h"

void UAcUiHeadedListSlot::SetPadding(const FMargin& InPadding)
{
	Padding = InPadding;
	if (SlateSlot)
	{
		SlateSlot->SetPadding(InPadding);
	}
}

void UAcUiHeadedListSlot::BuildSlot(SAcUiHeadedList& Panel)
{
	SlateSlot = &Panel.AddSlot(Content ? Content->TakeWidget() : SNullWidget::NullWidget, Padding);
}

void UAcUiHeadedListSlot::SynchronizeProperties()
{
	SetPadding(Padding);
}

void UAcUiHeadedListSlot::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	SlateSlot = nullptr;
}

UAcUiHeadedList::UAcUiHeadedList()
{
	bIsVariable = false;
	SetVisibilityInternal(ESlateVisibility::SelfHitTestInvisible);
}

UAcUiHeadedList* UAcUiHeadedList::Make(UWidgetTree& Tree, FName Name, UAcUiListRow& Header, UScrollBox& InRows,
	float InHeaderGap, bool bHeaderKeepsBarRoom)
{
	UAcUiHeadedList* List = Tree.ConstructWidget<UAcUiHeadedList>(UAcUiHeadedList::StaticClass(), Name);
	List->Rows = &InRows;
	List->HeaderGap = InHeaderGap;
	Header.FollowScrollBarRoom(InRows, !bHeaderKeepsBarRoom);
	Header.bHeadsListBox = true;
	List->AddChild(&Header);
	List->AddChild(&InRows);
	return List;
}

UAcUiHeadedListSlot* UAcUiHeadedList::AddOverlay(UWidget& Overlay, const FMargin& Padding)
{
	UAcUiHeadedListSlot* OverlaySlot = Cast<UAcUiHeadedListSlot>(AddChild(&Overlay));
	if (OverlaySlot)
	{
		OverlaySlot->SetPadding(Padding);
	}
	return OverlaySlot;
}

void UAcUiHeadedList::SetBelow(UWidget& InBelow, float InRowsShare, float InBelowShare, float InBelowGap)
{
	RowsShare = InRowsShare;
	BelowShare = InBelowShare;
	BelowGap = InBelowGap;
	if (InBelow.GetParent() != this)
	{
		AddChild(&InBelow);
	}
	Below = &InBelow;
	ApplyBelow();
}

void UAcUiHeadedList::ApplyBelow()
{
	if (MyList)
	{
		MyList->SetBelow(Below ? GetChildIndex(Below) : INDEX_NONE, RowsShare, BelowShare, BelowGap);
	}
}

bool UAcUiHeadedList::IsHeadInListBox() const
{
	return Rows && AcUiSkinScrollBar::HasListBoxFrame(*Rows);
}

TSharedRef<SWidget> UAcUiHeadedList::RebuildWidget()
{
	const TWeakObjectPtr<UScrollBox> WeakRows(Rows);
	MyList = SNew(SAcUiHeadedList)
		.HeaderGap(HeaderGap)
		.InListBox(TAttribute<bool>::CreateLambda([WeakRows]()
			{
				const UScrollBox* Box = WeakRows.Get();
				return Box && AcUiSkinScrollBar::HasListBoxFrame(*Box);
			}));
	for (UPanelSlot* PanelSlot : Slots)
	{
		if (UAcUiHeadedListSlot* ListSlot = Cast<UAcUiHeadedListSlot>(PanelSlot))
		{
			ListSlot->Parent = this;
			ListSlot->BuildSlot(*MyList);
		}
	}
	ApplyBelow();
	if (Rows)
	{
		const TWeakPtr<SAcUiHeadedList> WeakList = MyList;
		AcUiSkinScrollBar::SetListHead(*Rows, TAttribute<float>::CreateLambda([WeakList]()
			{
				const TSharedPtr<SAcUiHeadedList> List = WeakList.Pin();
				return List ? List->GetHeadHeight() : 0.0f;
			}));
	}
	return MyList.ToSharedRef();
}

void UAcUiHeadedList::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	if (Rows && MyList)
	{
		AcUiSkinScrollBar::SetListHead(*Rows, TAttribute<float>());
	}
	MyList.Reset();
}

#if WITH_EDITOR
const FText UAcUiHeadedList::GetPaletteCategory()
{
	return NSLOCTEXT("MattekarKit", "MattekarPaletteCategory", "Mattekar");
}
#endif

UClass* UAcUiHeadedList::GetSlotClass() const
{
	return UAcUiHeadedListSlot::StaticClass();
}

void UAcUiHeadedList::OnSlotAdded(UPanelSlot* InSlot)
{
	if (MyList)
	{
		CastChecked<UAcUiHeadedListSlot>(InSlot)->BuildSlot(*MyList);
	}
}

void UAcUiHeadedList::OnSlotRemoved(UPanelSlot* InSlot)
{
	if (MyList && InSlot->Content)
	{
		if (const TSharedPtr<SWidget> Widget = InSlot->Content->GetCachedWidget())
		{
			MyList->RemoveSlot(Widget.ToSharedRef());
		}
	}
	if (InSlot->Content && InSlot->Content == Below)
	{
		Below = nullptr;
	}
	ApplyBelow();
}
