#include "Kit/SAcUiHeadedList.h"

#include "Kit/AcUiKitMetrics.h"
#include "Layout/ArrangedChildren.h"
#include "Layout/Geometry.h"

SAcUiHeadedList::SAcUiHeadedList()
	: Children(this)
{
}

void SAcUiHeadedList::Construct(const FArguments& InArgs)
{
	InListBox = InArgs._InListBox;
	HeaderGap = InArgs._HeaderGap;
	bWasInListBox = InListBox.Get(false);
}

FBasicLayoutWidgetSlot& SAcUiHeadedList::AddSlot(const TSharedRef<SWidget>& Widget, const FMargin& Padding)
{
	FBasicLayoutWidgetSlot::FSlotArguments Arguments(MakeUnique<FBasicLayoutWidgetSlot>());
	Arguments.AttachWidget(Widget);
	Arguments.Padding(Padding);
	Children.AddSlot(MoveTemp(Arguments));
	Invalidate(EInvalidateWidgetReason::Layout);
	return Children[Children.Num() - 1];
}

void SAcUiHeadedList::RemoveSlot(const TSharedRef<SWidget>& Widget)
{
	Children.Remove(Widget);
	Invalidate(EInvalidateWidgetReason::Layout);
}

void SAcUiHeadedList::SetBelow(int32 Index, float InRowsShare, float InBelowShare, float InBelowGap)
{
	BelowIndex = Index;
	RowsShare = FMath::Max(0.0f, InRowsShare);
	BelowShare = FMath::Max(0.0f, InBelowShare);
	BelowGap = InBelowGap;
	Invalidate(EInvalidateWidgetReason::Layout);
}

bool SAcUiHeadedList::IsShown(int32 Index) const
{
	return Index >= 0 && Index < Children.Num() &&
		Children[Index].GetWidget()->GetVisibility() != EVisibility::Collapsed;
}

double SAcUiHeadedList::RowsHeight(double Height) const
{
	if (!IsShown(BelowIndex))
	{
		return FMath::Max(0.0, Height);
	}
	const double Shares = static_cast<double>(RowsShare) + BelowShare;
	const double Available = FMath::Max(0.0, Height - BelowGap);
	return Shares > 0.0 ? Available * RowsShare / Shares : 0.0;
}

float SAcUiHeadedList::GetHeadHeight() const
{
	return IsShown(HeaderIndex) ? static_cast<float>(Children[HeaderIndex].GetWidget()->GetDesiredSize().Y) : 0.0f;
}

FChildren* SAcUiHeadedList::GetChildren()
{
	return &Children;
}

void SAcUiHeadedList::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SPanel::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);
	const bool bInListBox = InListBox.Get(false);
	if (bInListBox != bWasInListBox)
	{
		bWasInListBox = bInListBox;
		Invalidate(EInvalidateWidgetReason::Layout);
	}
}

void SAcUiHeadedList::OnArrangeChildren(const FGeometry& AllottedGeometry, FArrangedChildren& ArrangedChildren) const
{
	const FVector2D Size = AllottedGeometry.GetLocalSize();
	const double Width = Size.X;
	const bool bInListBox = InListBox.Get(false);
	const double HeadHeight = GetHeadHeight();
	const double Inset = bInListBox ? AcUiKitMetrics::ListBoxContentInset : 0.0;
	// Out of a frame the head row stands HeaderGap over the rows; in one it lies inside the rows' box, at its top.
	// The head row's room (and its gap) stays outside the split with Below in both modes, so Below stands at the same
	// height whether or not the head row is in the frame; in the frame that room is the top of the rows' box.
	const double HeadRoom = HeadHeight > 0.0 ? HeadHeight + HeaderGap : 0.0;
	const double RowsTop = bInListBox ? 0.0 : HeadRoom;
	const double RowsBoxHeight = RowsHeight(Size.Y - HeadRoom) + (bInListBox ? HeadRoom : 0.0);
	// The rows' area: under the head row, inside the frame's inset while there is one.
	const double AreaTop = bInListBox ? Inset + HeadHeight : RowsTop;
	const double AreaLeft = Inset;
	const double AreaWidth = FMath::Max(0.0, Width - Inset * 2.0);
	const double AreaHeight = FMath::Max(0.0, RowsTop + RowsBoxHeight - AreaTop - Inset);

	// The rows first, so the head row inside their frame paints over them.
	if (IsShown(RowsIndex))
	{
		const TSharedRef<SWidget>& Rows = Children[RowsIndex].GetWidget();
		ArrangedChildren.AddWidget(Rows->GetVisibility(), AllottedGeometry.MakeChild(Rows,
			FVector2D(0.0, RowsTop), FVector2D(Width, RowsBoxHeight)));
	}
	if (IsShown(HeaderIndex))
	{
		const TSharedRef<SWidget>& Header = Children[HeaderIndex].GetWidget();
		ArrangedChildren.AddWidget(Header->GetVisibility(), AllottedGeometry.MakeChild(Header,
			FVector2D(Inset, Inset), FVector2D(AreaWidth, FMath::Min(HeadHeight, FMath::Max(0.0, Size.Y - Inset)))));
	}
	for (int32 Index = FirstOverlayIndex; Index < Children.Num(); ++Index)
	{
		if (!IsShown(Index))
		{
			continue;
		}
		const FBasicLayoutWidgetSlot& ChildSlot = Children[Index];
		const TSharedRef<SWidget>& Child = ChildSlot.GetWidget();
		if (Index == BelowIndex)
		{
			const double BelowTop = RowsTop + RowsBoxHeight + BelowGap;
			ArrangedChildren.AddWidget(Child->GetVisibility(), AllottedGeometry.MakeChild(Child,
				FVector2D(0.0, BelowTop), FVector2D(Width, FMath::Max(0.0, Size.Y - BelowTop))));
			continue;
		}
		const FMargin Padding = ChildSlot.GetPadding();
		const double OverlayWidth = FMath::Max(0.0, AreaWidth - Padding.Left - Padding.Right);
		const double OverlayHeight = FMath::Min(static_cast<double>(Child->GetDesiredSize().Y),
			FMath::Max(0.0, AreaHeight - Padding.Top - Padding.Bottom));
		ArrangedChildren.AddWidget(Child->GetVisibility(), AllottedGeometry.MakeChild(Child,
			FVector2D(AreaLeft + Padding.Left, AreaTop + Padding.Top), FVector2D(OverlayWidth, OverlayHeight)));
	}
}

FVector2D SAcUiHeadedList::ComputeDesiredSize(float LayoutScaleMultiplier) const
{
	(void)LayoutScaleMultiplier;
	const bool bInListBox = InListBox.Get(false);
	const FVector2D HeadSize = IsShown(HeaderIndex) ? Children[HeaderIndex].GetWidget()->GetDesiredSize() : FVector2D::ZeroVector;
	const FVector2D RowsSize = IsShown(RowsIndex) ? Children[RowsIndex].GetWidget()->GetDesiredSize() : FVector2D::ZeroVector;
	FVector2D OverlaysSize = FVector2D::ZeroVector;
	FVector2D BelowSize = FVector2D::ZeroVector;
	for (int32 Index = FirstOverlayIndex; Index < Children.Num(); ++Index)
	{
		if (!IsShown(Index))
		{
			continue;
		}
		if (Index == BelowIndex)
		{
			BelowSize = Children[Index].GetWidget()->GetDesiredSize() + FVector2D(0.0, BelowGap);
			continue;
		}
		const FVector2D OverlaySize = Children[Index].GetWidget()->GetDesiredSize() +
			Children[Index].GetPadding().GetDesiredSize();
		OverlaysSize = FVector2D(FMath::Max(OverlaysSize.X, OverlaySize.X), FMath::Max(OverlaysSize.Y, OverlaySize.Y));
	}
	if (!bInListBox)
	{
		const double Gap = HeadSize.Y > 0.0 ? HeaderGap : 0.0;
		return FVector2D(FMath::Max(FMath::Max3(HeadSize.X, RowsSize.X, OverlaysSize.X), BelowSize.X),
			HeadSize.Y + Gap + FMath::Max(RowsSize.Y, OverlaysSize.Y) + BelowSize.Y);
	}
	// In a frame the rows' scroll box already counts the head row's room above its rows. With Below the arrange also
	// keeps HeaderGap out of the split (as outside a frame), so the desired height carries it too.
	const double Inset = AcUiKitMetrics::ListBoxContentInset;
	const double SplitGap = HeadSize.Y > 0.0 && IsShown(BelowIndex) ? HeaderGap : 0.0;
	return FVector2D(FMath::Max(FMath::Max3(RowsSize.X, HeadSize.X + Inset * 2.0, OverlaysSize.X + Inset * 2.0), BelowSize.X),
		FMath::Max(RowsSize.Y, Inset * 2.0 + HeadSize.Y + OverlaysSize.Y) + SplitGap + BelowSize.Y);
}
