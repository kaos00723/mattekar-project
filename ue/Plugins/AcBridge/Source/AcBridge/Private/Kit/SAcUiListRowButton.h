#pragma once

#include "AcUiSkin.h"
#include "InputCoreTypes.h"
#include "Kit/AcUiKitSkin.h"
#include "Widgets/Input/SButton.h"

/**
 * The Slate button a kit list row (UAcUiListRow) builds: an SButton that offers a left double-click
 * to its row before SButton turns it into a second press, and a right press (#7127). The row answers
 * Handled only while its window listens, so a row nobody listens to behaves exactly as SButton does.
 * #8689: when SetSkinRow is active, paints the skin's row piece (row_ready, row_hover, row_held or
 * row_selected) through AcUiSkin::Draw at the skin's density instead of SButton's style plates.
 */
class SAcUiListRowButton final : public SButton
{
public:
	void Construct(const SButton::FArguments& InArgs, FPointerEventHandler InDoubleClicked,
		FPointerEventHandler InRightPressed)
	{
		DoubleClicked = MoveTemp(InDoubleClicked);
		RightPressed = MoveTemp(InRightPressed);
		SButton::Construct(InArgs);
	}

	void SetSkinRow(bool bInSkinRow, bool bInSelected)
	{
		if (bSkinRow != bInSkinRow || bSkinSelected != bInSelected)
		{
			bSkinRow = bInSkinRow;
			bSkinSelected = bInSelected;
			Invalidate(EInvalidateWidgetReason::Paint);
		}
	}

	bool IsSkinRow() const { return bSkinRow; }

	/** The skin's row piece for Interaction (selected keeps row_selected in every state); null when unskinned. */
	const AcUiSkin::FPiece* FindSkinPiece(AcUiKitSkin::EInteraction Interaction) const
	{
		if (!bSkinRow)
		{
			return nullptr;
		}
		static const FName Family(TEXT("row"));
		static const FName SelectedState(TEXT("selected"));
		return AcUiSkin::Find(Family, bSkinSelected ? SelectedState : AcUiKitSkin::HeldState(Interaction));
	}

	int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle,
		bool bParentEnabled) const override
	{
		if (bSkinRow)
		{
			const bool bEnabled = ShouldBeEnabled(bParentEnabled);
			const AcUiKitSkin::EInteraction Interaction = AcUiKitSkin::GetInteraction(bEnabled, IsPressed(), IsHovered());
			if (const AcUiSkin::FPiece* Piece = FindSkinPiece(Interaction))
			{
				const ESlateDrawEffect Effect = bEnabled ? ESlateDrawEffect::None : ESlateDrawEffect::DisabledEffect;
				AcUiSkin::Draw(*Piece, OutDrawElements, LayerId, AllottedGeometry, FVector2f::ZeroVector,
					FVector2f(AllottedGeometry.GetLocalSize()), Effect, InWidgetStyle.GetColorAndOpacityTint());
				return SCompoundWidget::OnPaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId + 1,
					InWidgetStyle, bEnabled);
			}
		}
		return SButton::OnPaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle,
			bParentEnabled);
	}

	virtual FReply OnMouseButtonDoubleClick(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override
	{
		if (InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton && DoubleClicked.IsBound())
		{
			const FReply Reply = DoubleClicked.Execute(InGeometry, InMouseEvent);
			if (Reply.IsEventHandled())
			{
				return Reply;
			}
		}
		return SButton::OnMouseButtonDoubleClick(InGeometry, InMouseEvent);
	}

	virtual FReply OnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override
	{
		if (InMouseEvent.GetEffectingButton() == EKeys::RightMouseButton && RightPressed.IsBound())
		{
			const FReply Reply = RightPressed.Execute(InGeometry, InMouseEvent);
			if (Reply.IsEventHandled())
			{
				return Reply;
			}
		}
		return SButton::OnMouseButtonDown(InGeometry, InMouseEvent);
	}

private:
	FPointerEventHandler DoubleClicked;
	FPointerEventHandler RightPressed;
	bool bSkinRow = false;
	bool bSkinSelected = false;
};
