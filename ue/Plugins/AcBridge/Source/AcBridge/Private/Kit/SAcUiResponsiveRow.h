#pragma once

#include "Layout/ArrangedChildren.h"
#include "Layout/Children.h"
#include "Misc/Attribute.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SPanel.h"

/**
 * Two-slot row (Leading wrapping text, Trailing actions) that lays out side-by-side when Leading
 * keeps at least MinLeadingWidth layout units, and stacks Leading full-width above right-aligned
 * Trailing when narrower. Used by UAcUiConfirmation and SAcUiWindowFrame's footer so narrow widths
 * and large text scales wrap cleanly without squeezing or overflowing the text into the buttons.
 */
class SAcUiResponsiveRow final : public SPanel
{
public:
	SLATE_BEGIN_ARGS(SAcUiResponsiveRow)
		: _HorizontalGap(0.0f)
		, _VerticalGap(0.0f)
		, _MinLeadingWidth(0.0f)
		, _TrailingOnlyLeftPadding(0.0f)
	{}
		SLATE_NAMED_SLOT(FArguments, Leading)
		SLATE_NAMED_SLOT(FArguments, Trailing)
		SLATE_ATTRIBUTE(float, HorizontalGap)
		SLATE_ATTRIBUTE(float, VerticalGap)
		SLATE_ATTRIBUTE(float, MinLeadingWidth)
		SLATE_ATTRIBUTE(float, TrailingOnlyLeftPadding)
	SLATE_END_ARGS()

	SAcUiResponsiveRow()
		: Children(this)
	{
	}

	void Construct(const FArguments& InArgs)
	{
		HorizontalGap = InArgs._HorizontalGap;
		VerticalGap = InArgs._VerticalGap;
		MinLeadingWidth = InArgs._MinLeadingWidth;
		TrailingOnlyLeftPadding = InArgs._TrailingOnlyLeftPadding;
		FBasicLayoutWidgetSlot::FSlotArguments LeadingSlot(MakeUnique<FBasicLayoutWidgetSlot>());
		LeadingSlot.AttachWidget(InArgs._Leading.Widget);
		Children.AddSlot(MoveTemp(LeadingSlot));
		FBasicLayoutWidgetSlot::FSlotArguments TrailingSlot(MakeUnique<FBasicLayoutWidgetSlot>());
		TrailingSlot.AttachWidget(InArgs._Trailing.Widget);
		Children.AddSlot(MoveTemp(TrailingSlot));
	}

	bool IsStacked() const { return bStacked; }

	void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override
	{
		SPanel::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);
		if (bLastTickStacked != bStacked)
		{
			bLastTickStacked = bStacked;
			Invalidate(EInvalidateWidgetReason::Layout);
		}
	}

	FChildren* GetChildren() override
	{
		return &Children;
	}

	void OnArrangeChildren(const FGeometry& AllottedGeometry, FArrangedChildren& ArrangedChildren) const override
	{
		const TSharedRef<SWidget>& Leading = Children[0].GetWidget();
		const TSharedRef<SWidget>& Trailing = Children[1].GetWidget();
		const bool bShowLeading = Leading->GetVisibility() != EVisibility::Collapsed;
		const bool bShowTrailing = Trailing->GetVisibility() != EVisibility::Collapsed;
		if (!bShowLeading && !bShowTrailing)
		{
			bStacked = false;
			return;
		}
		const float Width = static_cast<float>(AllottedGeometry.GetLocalSize().X);
		const float Height = static_cast<float>(AllottedGeometry.GetLocalSize().Y);
		if (bShowLeading && !bShowTrailing)
		{
			bStacked = false;
			const float LeadingH = FMath::Min(Height, static_cast<float>(Leading->GetDesiredSize().Y));
			ArrangedChildren.AddWidget(Leading->GetVisibility(),
				AllottedGeometry.MakeChild(Leading, FVector2D(0.0, (Height - LeadingH) * 0.5),
					FVector2D(Width, LeadingH)));
			return;
		}
		if (!bShowLeading && bShowTrailing)
		{
			bStacked = false;
			const float LeadPad = TrailingOnlyLeftPadding.Get(0.0f);
			const float InnerWidth = FMath::Max(0.0f, Width - LeadPad);
			const FVector2D TrailingDesired = Trailing->GetDesiredSize();
			const float TrailingWidth = FMath::Min(InnerWidth, static_cast<float>(TrailingDesired.X));
			const float TrailingHeight = FMath::Min(Height, static_cast<float>(TrailingDesired.Y));
			const float TrailingX = LeadPad + FMath::Max(0.0f, InnerWidth - TrailingWidth);
			ArrangedChildren.AddWidget(Trailing->GetVisibility(),
				AllottedGeometry.MakeChild(Trailing, FVector2D(TrailingX, (Height - TrailingHeight) * 0.5),
					FVector2D(TrailingWidth, TrailingHeight)));
			return;
		}
		const float HGap = HorizontalGap.Get(0.0f);
		const float VGap = VerticalGap.Get(0.0f);
		const FVector2D TrailingDesired = Trailing->GetDesiredSize();
		const float Remaining = Width - static_cast<float>(TrailingDesired.X) - HGap;
		const bool bNowStacked = Width > 1.0f && Remaining < MinLeadingWidth.Get(0.0f);
		bStacked = bNowStacked;
		if (!bNowStacked)
		{
			const float TrailingWidth = FMath::Min(Width, static_cast<float>(TrailingDesired.X));
			const float LeadingWidth = FMath::Max(0.0f, Width - TrailingWidth - HGap);
			const float LeadingH = FMath::Min(Height, static_cast<float>(Leading->GetDesiredSize().Y));
			const float TrailingH = FMath::Min(Height, static_cast<float>(TrailingDesired.Y));
			ArrangedChildren.AddWidget(Leading->GetVisibility(),
				AllottedGeometry.MakeChild(Leading, FVector2D(0.0, (Height - LeadingH) * 0.5),
					FVector2D(LeadingWidth, LeadingH)));
			ArrangedChildren.AddWidget(Trailing->GetVisibility(),
				AllottedGeometry.MakeChild(Trailing, FVector2D(Width - TrailingWidth, (Height - TrailingH) * 0.5),
					FVector2D(TrailingWidth, TrailingH)));
			return;
		}
		const float LeadingHeight = static_cast<float>(Leading->GetDesiredSize().Y);
		const float TrailingWidth = FMath::Min(Width, static_cast<float>(TrailingDesired.X));
		const float TrailingHeight = static_cast<float>(TrailingDesired.Y);
		ArrangedChildren.AddWidget(Leading->GetVisibility(),
			AllottedGeometry.MakeChild(Leading, FVector2D::ZeroVector, FVector2D(Width, LeadingHeight)));
		ArrangedChildren.AddWidget(Trailing->GetVisibility(),
			AllottedGeometry.MakeChild(Trailing,
				FVector2D(FMath::Max(0.0f, Width - TrailingWidth), LeadingHeight + VGap),
				FVector2D(TrailingWidth, TrailingHeight)));
	}

protected:
	FVector2D ComputeDesiredSize(float LayoutScaleMultiplier) const override
	{
		(void)LayoutScaleMultiplier;
		const TSharedRef<SWidget>& Leading = Children[0].GetWidget();
		const TSharedRef<SWidget>& Trailing = Children[1].GetWidget();
		const bool bShowLeading = Leading->GetVisibility() != EVisibility::Collapsed;
		const bool bShowTrailing = Trailing->GetVisibility() != EVisibility::Collapsed;
		if (!bShowLeading && !bShowTrailing)
		{
			return FVector2D::ZeroVector;
		}
		const FVector2D LeadingDesired = bShowLeading ? Leading->GetDesiredSize() : FVector2D::ZeroVector;
		const FVector2D TrailingDesired = bShowTrailing ? Trailing->GetDesiredSize() : FVector2D::ZeroVector;
		if (bShowLeading && !bShowTrailing)
		{
			return LeadingDesired;
		}
		if (!bShowLeading && bShowTrailing)
		{
			const float LeadPad = TrailingOnlyLeftPadding.Get(0.0f);
			return FVector2D(TrailingDesired.X + LeadPad, TrailingDesired.Y);
		}
		if (bStacked)
		{
			return FVector2D(FMath::Max(LeadingDesired.X, TrailingDesired.X),
				LeadingDesired.Y + VerticalGap.Get(0.0f) + TrailingDesired.Y);
		}
		return FVector2D(LeadingDesired.X + HorizontalGap.Get(0.0f) + TrailingDesired.X,
			FMath::Max(LeadingDesired.Y, TrailingDesired.Y));
	}

private:
	TPanelChildren<FBasicLayoutWidgetSlot> Children;
	TAttribute<float> HorizontalGap;
	TAttribute<float> VerticalGap;
	TAttribute<float> MinLeadingWidth;
	TAttribute<float> TrailingOnlyLeftPadding;
	mutable bool bStacked = false;
	bool bLastTickStacked = false;
};
