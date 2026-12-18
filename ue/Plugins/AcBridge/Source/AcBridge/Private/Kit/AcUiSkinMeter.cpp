#include "Kit/AcUiSkinMeter.h"

#include "AcUiSkin.h"

#include "Layout/FlowDirection.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Notifications/SProgressBar.h"

namespace AcUiSkinMeter
{
	/** A vital's full picture comes in these heights (its states), in layout units. */
	static constexpr int32 Heights[] = {13, 15, 17, 19, 21, 23, 25};
	/** The least share of its own height a meter's picture is drawn at. */
	static constexpr float MinimumHeightShare = 0.5f;
	/** Width of each rounded glossy end cap on a 600-unit vital capsule, in layout units (ACUI's vitals layouts). */
	static constexpr float OwnWidthEndCap = 12.0f;

	FName HeightState(float BoxHeight)
	{
		int32 Chosen = Heights[0];
		for (const int32 Height : Heights)
		{
			if (static_cast<float>(Height) <= BoxHeight + UE_KINDA_SMALL_NUMBER)
			{
				Chosen = Height;
			}
		}
		return FName(*FString::FromInt(Chosen));
	}

	FArt Pair(const AcUiSkin::FPiece* Full, const AcUiSkin::FPiece* Empty, float BoxHeight)
	{
		FArt Art;
		// Both pictures or neither: a full picture over no track would draw on black rather than the bar's own style.
		if (!Full || !Empty)
		{
			return Art;
		}
		// Its picture stretches only along the bar: a box under half its height (a 6-unit fellow's meter) keeps the
		// bar's own drawing rather than a squashed picture.
		if (BoxHeight < MinimumHeightShare * static_cast<float>(Full->GetBoxSize().Y))
		{
			return Art;
		}
		Art.Full = Full;
		Art.Empty = Empty;
		return Art;
	}

	FArt Find(FName Family, float BoxHeight)
	{
		static const FName FullState(TEXT("full"));
		static const FName EmptyState(TEXT("empty"));
		FArt Art;
		if (Family.IsNone())
		{
			return Art;
		}
		// A meter with empty and full pictures; else a vital's, by height (it has no resting picture to fall back to).
		if (const AcUiSkin::FPiece* Full = AcUiSkin::Find(Family, FullState))
		{
			return Pair(Full, AcUiSkin::Find(Family, EmptyState), BoxHeight);
		}
		Art.Full = AcUiSkin::Find(Family, HeightState(BoxHeight));
		Art.bOwnWidth = Art.Full != nullptr;
		return Art;
	}

	TArray<FSlice, TInlineAllocator<2>> Plan(float FullBoxWidth, float Pad, bool bOwnWidth, float Share,
		bool bRightToLeft, float PositionX, float BoxWidth)
	{
		TArray<FSlice, TInlineAllocator<2>> Slices;
		const float ClampedShare = FMath::Clamp(Share, 0.0f, 1.0f);
		const float Filled = BoxWidth * ClampedShare;
		if (BoxWidth <= 0.0f || Filled <= 0.0f)
		{
			return Slices;
		}
		const bool bFull = ClampedShare >= 1.0f - UE_KINDA_SMALL_NUMBER;
		const float TrailPad = bFull ? Pad : 0.0f;
		// A 600-unit vital strip is a capsule with rounded 12-unit end caps at both ends ([0, 12] on the left and
		// [FullBoxWidth - 12, FullBoxWidth] on the right). A partial bar keeps its leading cap and clips cleanly at
		// the fill edge; at 100% in a box narrower than the picture, draw the leading body plus the opposite 12-unit
		// end cap at the trailing edge so both rounded ends show whole (as ACUI's vitals layouts draw it).
		if (bOwnWidth && bFull && FullBoxWidth > BoxWidth + UE_KINDA_SMALL_NUMBER)
		{
			const float CapWidth = FMath::Min(OwnWidthEndCap, BoxWidth * 0.5f);
			const float BodyWidth = BoxWidth - CapWidth;
			if (bRightToLeft)
			{
				// Leading body keeps the right end cap at PositionX + BoxWidth; trailing slice adds the left end cap.
				if (BodyWidth > 0.0f)
				{
					Slices.Add({PositionX + BoxWidth - FullBoxWidth, FullBoxWidth, PositionX + CapWidth, BodyWidth + Pad});
				}
				Slices.Add({PositionX, FullBoxWidth, PositionX - TrailPad, CapWidth + TrailPad});
			}
			else
			{
				// Leading body keeps the left end cap at PositionX; trailing slice adds the right end cap.
				if (BodyWidth > 0.0f)
				{
					Slices.Add({PositionX, FullBoxWidth, PositionX - Pad, BodyWidth + Pad});
				}
				Slices.Add({PositionX + BoxWidth - FullBoxWidth, FullBoxWidth, PositionX + BodyWidth, CapWidth + TrailPad});
			}
			return Slices;
		}
		const float Width = bOwnWidth ? FMath::Max(BoxWidth, FullBoxWidth) : BoxWidth;
		const float DrawX = bRightToLeft ? PositionX + BoxWidth - Width : PositionX;
		const float ClipX = bRightToLeft ? PositionX + BoxWidth - Filled - TrailPad : PositionX - Pad;
		Slices.Add({DrawX, Width, ClipX, Filled + Pad + TrailPad});
		return Slices;
	}

	int32 Paint(const FArt& Art, float Share, bool bRightToLeft, const FGeometry& Geometry,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FVector2f& Position, const FVector2f& Size,
		const FLinearColor& Tint)
	{
		int32 Layer = LayerId;
		if (Art.Empty)
		{
			AcUiSkin::Draw(*Art.Empty, OutDrawElements, Layer++, Geometry, Position, Size, ESlateDrawEffect::None, Tint);
		}
		else
		{
			// A vital's track: black under the full picture, as ACUI's vitals draw it.
			FSlateDrawElement::MakeBox(OutDrawElements, Layer++, Geometry.ToPaintGeometry(Size, FSlateLayoutTransform(Position)),
				FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")), ESlateDrawEffect::None, FLinearColor::Black * Tint);
		}
		if (!Art.Full)
		{
			return Layer - 1;
		}
		const float Pad = Art.Full->Pad;
		const TArray<FSlice, TInlineAllocator<2>> Slices = Plan(static_cast<float>(Art.Full->GetBoxSize().X), Pad,
			Art.bOwnWidth, Share, bRightToLeft, Position.X, Size.X);
		if (Slices.IsEmpty())
		{
			return Layer - 1;
		}
		for (const FSlice& Slice : Slices)
		{
			const FVector2f ClipAt(Slice.ClipX, Position.Y - Pad);
			const FVector2f ClipSize(Slice.ClipWidth, Size.Y + 2.0f * Pad);
			OutDrawElements.PushClip(FSlateClippingZone(Geometry.ToPaintGeometry(ClipSize, FSlateLayoutTransform(ClipAt))));
			AcUiSkin::Draw(*Art.Full, OutDrawElements, Layer, Geometry, FVector2f(Slice.DrawX, Position.Y),
				FVector2f(Slice.DrawWidth, Size.Y), ESlateDrawEffect::None, Tint);
			OutDrawElements.PopClip();
		}
		return Layer;
	}
}

/** The Slate bar of a UAcUiSkinMeter: the skin's meter while it has one and fills left to right, else SProgressBar's. */
class SAcUiSkinProgressBar final : public SProgressBar
{
public:
	void SetOwner(UAcUiSkinMeter& InOwner)
	{
		Owner = &InOwner;
	}

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle,
		bool bParentEnabled) const override
	{
		const UAcUiSkinMeter* Meter = Owner.Get();
		const FVector2f Size = FVector2f(AllottedGeometry.GetLocalSize());
		const AcUiSkinMeter::FArt Art = Meter && Meter->GetBarFillType() == EProgressBarFillType::LeftToRight
			? AcUiSkinMeter::Find(Meter->GetSkinFamily(), Size.Y) : AcUiSkinMeter::FArt();
		if (!Art.Full)
		{
			return SProgressBar::OnPaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle,
				bParentEnabled);
		}
		return AcUiSkinMeter::Paint(Art, Meter->GetPercent(), GSlateFlowDirection == EFlowDirection::RightToLeft,
			AllottedGeometry, OutDrawElements, LayerId, FVector2f::ZeroVector, Size, InWidgetStyle.GetColorAndOpacityTint());
	}

private:
	TWeakObjectPtr<const UAcUiSkinMeter> Owner;
};

void UAcUiSkinMeter::SetSkinFamily(FName InFamily)
{
	if (SkinFamily != InFamily)
	{
		SkinFamily = InFamily;
		if (MyProgressBar.IsValid())
		{
			MyProgressBar->Invalidate(EInvalidateWidgetReason::Paint);
		}
	}
}

TSharedRef<SWidget> UAcUiSkinMeter::RebuildWidget()
{
	TSharedRef<SAcUiSkinProgressBar> Bar = SNew(SAcUiSkinProgressBar);
	Bar->SetOwner(*this);
	MyProgressBar = Bar;
	return Bar;
}

#if WITH_EDITOR
const FText UAcUiSkinMeter::GetPaletteCategory()
{
	return NSLOCTEXT("MattekarKit", "MattekarPaletteCategory", "Mattekar");
}
#endif
