#include "Kit/AcUiSkinMeter.h"

#include "AcUiPresentation.h"
#include "AcUiSkin.h"
#include "AcUiTheme.h"
#include "Kit/AcUiSkinFrame.h"

#include "Brushes/SlateRoundedBoxBrush.h"
#include "Containers/Map.h"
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
			Art = Pair(Full, AcUiSkin::Find(Family, EmptyState), BoxHeight);
		}
		else
		{
			Art.Full = AcUiSkin::Find(Family, HeightState(BoxHeight));
			Art.bOwnWidth = Art.Full != nullptr;
		}
		static const FName AcuiSkin(TEXT("acui"));
		if (Art.Full && AcUiPresentation::IsHighContrast() && AcUiTheme::Get().Skin == AcuiSkin)
		{
			// The red and blue textures fall below 3:1 on their tracks. Use the theme's
			// indicator palette for vitals and XP. Jump has a light label over its fill.
			static const TMap<FName, FName> FillTokens = {
				{TEXT("vital_health_full"), TEXT("meter.health")},
				{TEXT("vital_stamina_full"), TEXT("meter.stamina")},
				{TEXT("vital_mana_full"), TEXT("meter.mana")},
				{TEXT("meter_vital_sm_health"), TEXT("meter.health")},
				{TEXT("meter_vital_sm_stamina"), TEXT("meter.stamina")},
				{TEXT("meter_vital_sm_mana"), TEXT("meter.mana")},
				{TEXT("toolbar_meter_health"), TEXT("meter.health")},
				{TEXT("meter_xp"), TEXT("meter.xp")}
			};
			Art.FillToken = FillTokens.FindRef(Family);
		}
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
		if (!Art.FillToken.IsNone())
		{
			// Leave the paired picture's frame intact. A long vital has only a black track.
			const float Inset = Art.Empty ? 2.0f : 1.0f;
			const float Width = Size.X - 2.0f * Inset;
			const FVector2f FillSize(Width * FMath::Clamp(Share, 0.0f, 1.0f), Size.Y - 2.0f * Inset);
			if (FillSize.X <= 0.0f || FillSize.Y <= 0.0f)
			{
				return Layer - 1;
			}
			const FVector2f Offset(Inset + (bRightToLeft ? Width - FillSize.X : 0.0f), Inset);
			static const FSlateRoundedBoxBrush FillBrush(FLinearColor::White, 3.0f);
			FSlateDrawElement::MakeBox(OutDrawElements, Layer,
				Geometry.ToPaintGeometry(FillSize, FSlateLayoutTransform(Position + Offset)), &FillBrush,
				ESlateDrawEffect::None, AcUiTheme::Get().Get(Art.FillToken, true) * Tint);
			return Layer;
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

	FSegmentedPlan PlanSegmented(float BoxWidth, float BoxHeight, float Share, bool bRightToLeft, int32 SegmentCount,
		float EffectiveScale, float OriginX)
	{
		FSegmentedPlan Result;
		Result.BoxWidth = FMath::Max(0.0f, BoxWidth);
		Result.BoxHeight = FMath::Max(0.0f, BoxHeight);
		const float Scale = FMath::Max(0.01f, EffectiveScale);
		const float DividerPixels = FMath::Max(1.0f, FMath::RoundToFloat(Scale));
		Result.DividerWidth = DividerPixels / Scale;
		if (Result.BoxWidth <= 0.0f || Result.BoxHeight <= 0.0f)
		{
			return Result;
		}
		const float ClampedShare = FMath::Clamp(Share, 0.0f, 1.0f);
		Result.FillWidth = Result.BoxWidth * ClampedShare;
		Result.FillLeft = bRightToLeft ? (Result.BoxWidth - Result.FillWidth) : 0.0f;
		if (SegmentCount <= 1)
		{
			return Result;
		}
		const float MinGap = Result.DividerWidth + (1.0f / Scale);
		float PreviousX = -MinGap - 1.0f;
		for (int32 Index = 1; Index < SegmentCount; ++Index)
		{
			const float RawX = Result.BoxWidth * (static_cast<float>(Index) / static_cast<float>(SegmentCount));
			const float SnappedOutputX = FMath::RoundToFloat(OriginX + RawX * Scale);
			const float DividerX = (SnappedOutputX - OriginX) / Scale;
			if (DividerX < Result.DividerWidth
				|| DividerX + Result.DividerWidth > Result.BoxWidth - Result.DividerWidth
				|| DividerX < PreviousX + MinGap - UE_KINDA_SMALL_NUMBER)
			{
				continue;
			}
			const float DividerCenter = DividerX + 0.5f * Result.DividerWidth;
			const bool bOnFill = Result.FillWidth > 0.0f && (bRightToLeft
				? (DividerCenter > Result.FillLeft)
				: (DividerCenter < Result.FillLeft + Result.FillWidth));
			Result.Dividers.Add({DividerX, bOnFill});
			PreviousX = DividerX;
		}
		return Result;
	}

	int32 PaintSegmented(const FSegmentedPlan& Plan, const FLinearColor& FillColor, bool bHighContrast,
		const FGeometry& Geometry, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FLinearColor& Tint)
	{
		if (Plan.BoxWidth <= 0.0f || Plan.BoxHeight <= 0.0f)
		{
			return LayerId;
		}
		int32 Layer = LayerId;
		if (Plan.FillWidth > 0.0f)
		{
			// Subtle cylindrical vertical sheen echoing ACUI's meter_xp/meter_raise without stretching any bitmap.
			const float EdgeScale = bHighContrast ? 0.72f : 0.38f;
			const FLinearColor Peak = FillColor * Tint;
			const FLinearColor Edge(Peak.R * EdgeScale, Peak.G * EdgeScale, Peak.B * EdgeScale, Peak.A);
			TArray<FSlateGradientStop> Stops;
			Stops.Add(FSlateGradientStop(FVector2f(0.0f, 0.0f), Edge));
			Stops.Add(FSlateGradientStop(FVector2f(0.0f, Plan.BoxHeight * 0.5f), Peak));
			Stops.Add(FSlateGradientStop(FVector2f(0.0f, Plan.BoxHeight), Edge));
			FSlateDrawElement::MakeGradient(OutDrawElements, Layer,
				Geometry.ToPaintGeometry(FVector2f(Plan.FillWidth, Plan.BoxHeight),
					FSlateLayoutTransform(FVector2f(Plan.FillLeft, 0.0f))),
				MoveTemp(Stops), Orient_Horizontal, ESlateDrawEffect::None);
		}
		if (!Plan.Dividers.IsEmpty())
		{
			++Layer;
			const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
			const FLinearColor FilledCut = FLinearColor(0.0f, 0.0f, 0.0f, bHighContrast ? 0.65f : 0.45f) * Tint;
			FLinearColor EmptyTick = AcUiTheme::Get().Get(TEXT("control.fieldEdge"), bHighContrast) * Tint;
			EmptyTick.A *= bHighContrast ? 0.65f : 0.40f;
			for (const FSegmentedDivider& Divider : Plan.Dividers)
			{
				FSlateDrawElement::MakeBox(OutDrawElements, Layer,
					Geometry.ToPaintGeometry(FVector2f(Plan.DividerWidth, Plan.BoxHeight),
						FSlateLayoutTransform(FVector2f(Divider.X, 0.0f))),
					WhiteBrush, ESlateDrawEffect::None, Divider.bOnFill ? FilledCut : EmptyTick);
			}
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
		if (Meter && Meter->GetSegmentedHudCount() > 1 && Meter->GetBarFillType() == EProgressBarFillType::LeftToRight
			&& AcUiSkinFrame::IsShown())
		{
			const FSlateRenderTransform& RenderTransform = AllottedGeometry.GetAccumulatedRenderTransform();
			const float EffectiveScale = FMath::Max(0.01f,
				FMath::Abs(RenderTransform.TransformVector(FVector2f(1.0f, 0.0f)).X));
			const float OriginX = RenderTransform.TransformPoint(FVector2f::ZeroVector).X;
			const AcUiSkinMeter::FSegmentedPlan Segmented = AcUiSkinMeter::PlanSegmented(Size.X, Size.Y, Meter->GetPercent(),
				GSlateFlowDirection == EFlowDirection::RightToLeft, Meter->GetSegmentedHudCount(), EffectiveScale, OriginX);
			return AcUiSkinMeter::PaintSegmented(Segmented, Meter->GetSegmentedHudFillColor(),
				AcUiPresentation::IsHighContrast(), AllottedGeometry, OutDrawElements, LayerId,
				InWidgetStyle.GetColorAndOpacityTint());
		}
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

void UAcUiSkinMeter::SetSegmentedHudFill(int32 InSegments, const FLinearColor& InFillColor)
{
	const int32 Clamped = FMath::Max(0, InSegments);
	if (SegmentedHudCount != Clamped || !SegmentedHudFillColor.Equals(InFillColor, UE_KINDA_SMALL_NUMBER))
	{
		SegmentedHudCount = Clamped;
		SegmentedHudFillColor = InFillColor;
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
