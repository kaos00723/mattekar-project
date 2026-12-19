#include "Kit/AcUiSkinPanel.h"

#include "Components/BorderSlot.h"
#include "Kit/AcUiSkinFrame.h"
#include "Layout/Geometry.h"
#include "Widgets/Layout/SBorder.h"

/** The room the title bar keeps below its title, in layout units. */
static constexpr float AcUiSkinPanelTitleGap = 4.0f;

/** The panel's Slate border: the skin's window art in place of its brush while a skin has it. */
class SAcUiSkinPanelBorder final : public SBorder
{
public:
	SLATE_BEGIN_ARGS(SAcUiSkinPanelBorder) {}
		SLATE_ARGUMENT(TWeakObjectPtr<const UAcUiSkinPanel>, Panel)
		SLATE_ARGUMENT(bool, bFlipForRightToLeftFlowDirection)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs)
	{
		Panel = InArgs._Panel;
		SBorder::Construct(SBorder::FArguments().FlipForRightToLeftFlowDirection(InArgs._bFlipForRightToLeftFlowDirection));
	}

	int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle,
		bool bParentEnabled) const override
	{
		const UAcUiSkinPanel* Owner = Panel.Get();
		if (Owner && AcUiSkinFrame::IsShown())
		{
			const bool bEnabled = ShouldBeEnabled(bParentEnabled);
			const ESlateDrawEffect Effect = bEnabled ? ESlateDrawEffect::None : ESlateDrawEffect::DisabledEffect;
			const FLinearColor Tint = InWidgetStyle.GetColorAndOpacityTint();
			int32 TopLayer = LayerId;
			if (AcUiSkinFrame::PaintWindowGround(AllottedGeometry, OutDrawElements, LayerId, Effect, Tint,
				Owner->GetTitleHeight(AllottedGeometry), true, {}, TopLayer))
			{
				// The content over the ground, then the frame's rail last over the content (guide/03_drawing_slices.md).
				const int32 ContentLayer = SCompoundWidget::OnPaint(Args, AllottedGeometry, MyCullingRect,
					OutDrawElements, TopLayer + 1, InWidgetStyle, bEnabled);
				const int32 FrameLayer = ContentLayer + 1;
				return AcUiSkinFrame::PaintWindowFrame(AllottedGeometry, OutDrawElements, FrameLayer, Effect, Tint, {})
					? FrameLayer : ContentLayer;
			}
		}
		return SBorder::OnPaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle,
			bParentEnabled);
	}

private:
	TWeakObjectPtr<const UAcUiSkinPanel> Panel;
};

void UAcUiSkinPanel::SetTitleWidgets(const TArray<UWidget*>& InTitleWidgets)
{
	TitleWidgets.Reset();
	for (UWidget* Title : InTitleWidgets)
	{
		TitleWidgets.Add(Title);
	}
}

bool UAcUiSkinPanel::IsShownInPanel(const UWidget& Widget) const
{
	// A title shows only while every container between it and the card does (a page of the card can be hidden whole).
	for (const UWidget* Each = &Widget; Each && Each != this; Each = Each->GetParent())
	{
		if (!Each->IsVisible())
		{
			return false;
		}
	}
	return true;
}

float UAcUiSkinPanel::GetTitleHeight(const FGeometry& Geometry) const
{
	for (const TObjectPtr<UWidget>& Title : TitleWidgets)
	{
		const TSharedPtr<SWidget> Slate = Title ? Title->GetCachedWidget() : nullptr;
		if (!Slate || !IsShownInPanel(*Title))
		{
			continue;
		}
		// Last frame's place (the title paints after the card): the card's layout holds still while it is open.
		const FGeometry& TitleGeometry = Slate->GetPaintSpaceGeometry();
		const FVector2D Bottom = Geometry.AbsoluteToLocal(TitleGeometry.LocalToAbsolute(
			FVector2D(0.0, TitleGeometry.GetLocalSize().Y)));
		return FMath::Max(0.0f, static_cast<float>(Bottom.Y) + AcUiSkinPanelTitleGap - AcUiSkinFrame::FrameBand);
	}
	return 0.0f;
}

TSharedRef<SWidget> UAcUiSkinPanel::RebuildWidget()
{
	MyBorder = SNew(SAcUiSkinPanelBorder)
		.Panel(this)
		.bFlipForRightToLeftFlowDirection(bFlipForRightToLeftFlowDirection);
	if (GetChildrenCount() > 0)
	{
		Cast<UBorderSlot>(GetContentSlot())->BuildSlot(MyBorder.ToSharedRef());
	}
	return MyBorder.ToSharedRef();
}

#if WITH_EDITOR
const FText UAcUiSkinPanel::GetPaletteCategory()
{
	return NSLOCTEXT("MattekarKit", "MattekarPaletteCategory", "Mattekar");
}
#endif
