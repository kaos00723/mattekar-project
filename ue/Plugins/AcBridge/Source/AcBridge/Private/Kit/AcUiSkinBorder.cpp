#include "Kit/AcUiSkinBorder.h"

#include "AcUiSkin.h"
#include "Kit/AcUiKitSkin.h"
#include "Kit/AcUiSkinFrame.h"

#include "Components/BorderSlot.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"

/** The Slate border of a UAcUiSkinBorder: the skin's piece or thin border while the skin has it; else SBorder's. */
class SAcUiSkinBorder final : public SBorder
{
public:
	void SetFamily(FName InFamily)
	{
		if (Family != InFamily)
		{
			Family = InFamily;
			Invalidate(EInvalidateWidgetReason::Paint);
		}
	}

	void SetButtonFamily(FName InFamily)
	{
		if (ButtonFamily != InFamily)
		{
			ButtonFamily = InFamily;
			Invalidate(EInvalidateWidgetReason::Paint);
		}
	}

	void SetThinBorder(bool bInThinBorder)
	{
		if (bThinBorder != bInThinBorder)
		{
			bThinBorder = bInThinBorder;
			Invalidate(EInvalidateWidgetReason::Paint);
		}
	}

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle,
		bool bParentEnabled) const override
	{
		if (!ButtonFamily.IsNone())
		{
			static const FName ButtonType(TEXT("SButton"));
			static const FName RedLow(TEXT("button_red_low"));
			static const FName RedFull(TEXT("button_red"));
			static const FName GreyFull(TEXT("button_grey"));
			bool bEnabled = ShouldBeEnabled(bParentEnabled);
			AcUiKitSkin::EInteraction Interaction = AcUiKitSkin::GetInteraction(bEnabled, false, false);
			for (TSharedPtr<SWidget> Parent = GetParentWidget(); Parent; Parent = Parent->GetParentWidget())
			{
				if (Parent->GetType() == ButtonType)
				{
					const SButton& Button = static_cast<const SButton&>(*Parent);
					bEnabled = Button.IsEnabled();
					Interaction = AcUiKitSkin::GetInteraction(bEnabled, Button.IsPressed(), Button.IsHovered());
					break;
				}
			}
			const FName LookupFamily = Interaction == AcUiKitSkin::EInteraction::Disabled
				? (ButtonFamily == RedLow ? RedFull : GreyFull) : ButtonFamily;
			if (const AcUiSkin::FPiece* Piece = AcUiSkin::Find(LookupFamily, AcUiKitSkin::PressState(Interaction)))
			{
				AcUiSkin::Draw(*Piece, OutDrawElements, LayerId, AllottedGeometry, FVector2f::ZeroVector,
					FVector2f(AllottedGeometry.GetLocalSize()), ESlateDrawEffect::None,
					InWidgetStyle.GetColorAndOpacityTint());
				return SCompoundWidget::OnPaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId + 1,
					InWidgetStyle, bEnabled);
			}
		}
		if (bThinBorder && AcUiSkinFrame::IsShown())
		{
			const FSlateBrush* Brush = GetBorderImage();
			if (Brush && Brush->DrawAs != ESlateBrushDrawType::NoDrawType)
			{
				const bool bEnabled = ShouldBeEnabled(bParentEnabled);
				const ESlateDrawEffect Effect = bEnabled ? ESlateDrawEffect::None : ESlateDrawEffect::DisabledEffect;
				const FLinearColor WidgetTint = InWidgetStyle.GetColorAndOpacityTint();
				int32 TopLayer = LayerId;
				const AcUiSkin::FPiece* GroundPiece = Family.IsNone() ? nullptr : AcUiSkin::Find(Family);
				if (GroundPiece)
				{
					// #8689 hover card (hover_card/item.json): the tooltip piece's interior fills the card inside the
					// thin border while its 2-unit bevel frame is clipped outside [2, 2, W-4, H-4].
					static constexpr float FrameInset = 2.0f;
					static constexpr float FrameExpand = 8.0f;
					const FVector2f Size = FVector2f(AllottedGeometry.GetLocalSize());
					const FVector2f InnerSize(FMath::Max(0.0f, Size.X - 2.0f * FrameInset),
						FMath::Max(0.0f, Size.Y - 2.0f * FrameInset));
					if (InnerSize.X > 0.0f && InnerSize.Y > 0.0f)
					{
						OutDrawElements.PushClip(FSlateClippingZone(AllottedGeometry.ToPaintGeometry(
							InnerSize, FSlateLayoutTransform(FVector2f(FrameInset, FrameInset)))));
						AcUiSkin::Draw(*GroundPiece, OutDrawElements, LayerId, AllottedGeometry,
							FVector2f(-FrameExpand, -FrameExpand),
							Size + FVector2f(2.0f * FrameExpand, 2.0f * FrameExpand), Effect, WidgetTint);
						OutDrawElements.PopClip();
					}
					if (AcUiSkinFrame::PaintThinBorder(AllottedGeometry, OutDrawElements, LayerId + 1, Effect,
						WidgetTint, FLinearColor::Transparent, {}, TopLayer))
					{
						return SCompoundWidget::OnPaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements,
							TopLayer + 1, InWidgetStyle, bEnabled);
					}
				}
				else
				{
					const FLinearColor FillColor = Brush->TintColor.GetColor(InWidgetStyle) *
						GetBorderBackgroundColor().GetColor(InWidgetStyle);
					if (AcUiSkinFrame::PaintThinBorder(AllottedGeometry, OutDrawElements, LayerId, Effect,
						WidgetTint, FillColor, {}, TopLayer))
					{
						return SCompoundWidget::OnPaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements,
							TopLayer + 1, InWidgetStyle, bEnabled);
					}
				}
			}
		}
		const AcUiSkin::FPiece* Piece = Family.IsNone() ? nullptr : AcUiSkin::Find(Family);
		if (!Piece)
		{
			return SBorder::OnPaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle,
				bParentEnabled);
		}
		// The piece on a layer of its own under the content (Slate batches a layer by texture).
		AcUiSkin::Draw(*Piece, OutDrawElements, LayerId, AllottedGeometry, FVector2f::ZeroVector,
			FVector2f(AllottedGeometry.GetLocalSize()), ESlateDrawEffect::None, InWidgetStyle.GetColorAndOpacityTint());
		return SCompoundWidget::OnPaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId + 1, InWidgetStyle,
			ShouldBeEnabled(bParentEnabled));
	}

private:
	FName Family;
	FName ButtonFamily;
	bool bThinBorder = false;
};

void UAcUiSkinBorder::SetSkinFamily(FName InFamily)
{
	SkinFamily = InFamily;
	if (MyBorder.IsValid())
	{
		StaticCastSharedPtr<SAcUiSkinBorder>(MyBorder)->SetFamily(SkinFamily);
	}
}

void UAcUiSkinBorder::SetButtonSkinFamily(FName InFamily)
{
	ButtonSkinFamily = InFamily;
	if (MyBorder.IsValid())
	{
		StaticCastSharedPtr<SAcUiSkinBorder>(MyBorder)->SetButtonFamily(ButtonSkinFamily);
	}
}

void UAcUiSkinBorder::SetThinBorder(bool bInThinBorder)
{
	bThinBorder = bInThinBorder;
	if (MyBorder.IsValid())
	{
		StaticCastSharedPtr<SAcUiSkinBorder>(MyBorder)->SetThinBorder(bThinBorder);
	}
}

bool UAcUiSkinBorder::IsSkinDrawn() const
{
	if (!ButtonSkinFamily.IsNone() && AcUiSkin::Find(ButtonSkinFamily, TEXT("ready")) != nullptr)
	{
		return true;
	}
	if (bThinBorder && AcUiSkinFrame::IsShown())
	{
		return Background.DrawAs != ESlateBrushDrawType::NoDrawType;
	}
	return !SkinFamily.IsNone() && AcUiSkin::Find(SkinFamily) != nullptr;
}

TSharedRef<SWidget> UAcUiSkinBorder::RebuildWidget()
{
	// UBorder's own build, with the skinned Slate border.
	TSharedRef<SAcUiSkinBorder> Built = SNew(SAcUiSkinBorder).FlipForRightToLeftFlowDirection(bFlipForRightToLeftFlowDirection);
	Built->SetFamily(SkinFamily);
	Built->SetButtonFamily(ButtonSkinFamily);
	Built->SetThinBorder(bThinBorder);
	// As UBorder's own build: a bound OnMouseButtonDownEvent takes the press (#8750: a held hover card swallows it).
	Built->SetOnMouseButtonDown(BIND_UOBJECT_DELEGATE(FPointerEventHandler, HandleMouseButtonDown));
	MyBorder = Built;
	if (GetChildrenCount() > 0)
	{
		Cast<UBorderSlot>(GetContentSlot())->BuildSlot(Built);
	}
	return Built;
}

#if WITH_EDITOR
const FText UAcUiSkinBorder::GetPaletteCategory()
{
	return NSLOCTEXT("MattekarKit", "MattekarPaletteCategory", "Mattekar");
}
#endif
