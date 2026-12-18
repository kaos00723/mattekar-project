#include "AcAttackPowerMeter.h"

#include "AcCombatBand.h"
#include "AcTextStyle.h"
#include "AcUiSkin.h"
#include "HAL/PlatformTime.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "Widgets/SLeafWidget.h"

using AcTextStyle::EAcPaletteRole;

/** The meter's Slate leaf: paints FAcAttackPowerMeterState, owns no state of its own past it. */
class SAcAttackPowerMeter final : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SAcAttackPowerMeter) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs)
	{
		SetCanTick(false);
	}

	void SetMeterState(const FAcAttackPowerMeterState& InState)
	{
		MeterState = InState;
		Invalidate(EInvalidateWidgetReason::Paint);
	}

	FVector2D ComputeDesiredSize(float LayoutScaleMultiplier) const override
	{
		return FVector2D(120.0, 14.0);
	}

	int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& WidgetStyle,
		bool bParentEnabled) const override;

private:
	void DrawRect(FSlateWindowElementList& OutDrawElements, int32 Layer, const FGeometry& Geometry,
		const FVector2f& Position, const FVector2f& Size, const FLinearColor& Color) const
	{
		if (Size.X <= 0.0f || Size.Y <= 0.0f)
		{
			return;
		}
		FSlateDrawElement::MakeBox(OutDrawElements, Layer,
			Geometry.ToPaintGeometry(Size, FSlateLayoutTransform(Position)), FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")),
			ESlateDrawEffect::None, Color);
	}

	FAcAttackPowerMeterState MeterState;
};

int32 SAcAttackPowerMeter::OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& WidgetStyle, bool bParentEnabled) const
{
	const FVector2f Size = FVector2f(Geometry.GetLocalSize());
	if (Size.X <= 2.0f || Size.Y <= 2.0f)
	{
		return LayerId;
	}
	// One physical pixel in local units, so an edge never rounds away below UI Scale 1 (the trough's bottom edge
	// vanished at 1.0), and the trough snapped to whole physical pixels.
	const float Pixel = 1.0f / FMath::Max(Geometry.Scale, 0.01f);
	const float Edge = FMath::Max(1.0f, Pixel);
	auto Snap = [Pixel](float Value) { return FMath::RoundToFloat(Value / Pixel) * Pixel; };
	// The trough is the slider's height minus a little room above and below, so the thumb overhangs it.
	const float TroughHeight = Snap(FMath::Clamp(Size.Y * 0.55f, 6.0f, Size.Y));
	const float Top = Snap((Size.Y - TroughHeight) * 0.5f);
	const float Inset = FMath::Clamp(MeterState.EndInset, 0.0f, Size.X * 0.25f);
	const float Span = Size.X - 2.0f * Inset;
	auto XAt = [Inset, Span](float Value) { return Inset + Span * FMath::Clamp(Value, 0.0f, 1.0f); };
	int32 Layer = LayerId;

	// #8689: under ACUI, paint power_bar_empty / power_bar_full and power_marker while keeping the band and flash.
	static const FName PowerBarFamily(TEXT("power_bar"));
	static const FName PowerMarkerFamily(TEXT("power_marker"));
	const AcUiSkin::FPiece* SkinEmpty = AcUiSkin::Find(PowerBarFamily, TEXT("empty"));
	const AcUiSkin::FPiece* SkinFull = AcUiSkin::Find(PowerBarFamily, TEXT("full"));
	const AcUiSkin::FPiece* SkinMarker = AcUiSkin::Find(PowerMarkerFamily);
	if (SkinEmpty && SkinFull)
	{
		const FLinearColor Tint = WidgetStyle.GetColorAndOpacityTint();
		const float BarHeight = FMath::Min(Size.Y, static_cast<float>(SkinEmpty->GetBoxSize().Y));
		const float BarTop = Snap((Size.Y - BarHeight) * 0.5f);
		AcUiSkin::Draw(*SkinEmpty, OutDrawElements, Layer++, Geometry, FVector2f(0.0f, BarTop),
			FVector2f(Size.X, BarHeight), ESlateDrawEffect::None, Tint);
		const float FillShare = MeterState.bShowCharge ? MeterState.ChargePower : MeterState.DesiredPower;
		const float FillRight = XAt(FillShare);
		if (FillRight > 0.0f)
		{
			const float Pad = SkinFull->Pad;
			OutDrawElements.PushClip(FSlateClippingZone(Geometry.ToPaintGeometry(
				FVector2f(FillRight + Pad, BarHeight + 2.0f * Pad),
				FSlateLayoutTransform(FVector2f(-Pad, BarTop - Pad)))));
			AcUiSkin::Draw(*SkinFull, OutDrawElements, Layer++, Geometry, FVector2f(0.0f, BarTop),
				FVector2f(Size.X, BarHeight), ESlateDrawEffect::None, Tint);
			OutDrawElements.PopClip();
		}
		if (MeterState.bShowBand)
		{
			const float BandLeft = XAt(AcCombatBand::Low);
			const float BandRight = XAt(AcCombatBand::High);
			const FLinearColor BandEdge = AcTextStyle::Color(EAcPaletteRole::Negative, 0.9f);
			DrawRect(OutDrawElements, Layer, Geometry, FVector2f(BandLeft, BarTop + 1.0f),
				FVector2f(BandRight - BandLeft, FMath::Max(1.0f, BarHeight - 2.0f)),
				AcTextStyle::Color(EAcPaletteRole::Negative, 0.22f));
			DrawRect(OutDrawElements, Layer + 1, Geometry, FVector2f(BandLeft - 1.0f, BarTop - 1.0f),
				FVector2f(2.0f, BarHeight + 2.0f), BandEdge);
			DrawRect(OutDrawElements, Layer + 1, Geometry, FVector2f(BandRight - 1.0f, BarTop - 1.0f),
				FVector2f(2.0f, BarHeight + 2.0f), BandEdge);
			Layer += 2;
		}
		const float NotchX = FMath::RoundToFloat(XAt(MeterState.DesiredPower));
		if (SkinMarker)
		{
			const FVector2f MarkerBox = FVector2f(SkinMarker->GetBoxSize());
			const float MarkerHeight = FMath::Min(Size.Y, MarkerBox.Y > 0.0f ? MarkerBox.Y : BarHeight);
			const float MarkerWidth = MarkerBox.X > 0.0f ? MarkerBox.X * (MarkerHeight / FMath::Max(1.0f, MarkerBox.Y)) : 12.0f;
			AcUiSkin::Draw(*SkinMarker, OutDrawElements, Layer++, Geometry,
				FVector2f(NotchX - MarkerWidth * 0.5f, (Size.Y - MarkerHeight) * 0.5f),
				FVector2f(MarkerWidth, MarkerHeight), ESlateDrawEffect::None, Tint);
		}
		else
		{
			DrawRect(OutDrawElements, Layer++, Geometry, FVector2f(NotchX - 1.0f, 0.0f), FVector2f(2.0f, Size.Y),
				AcTextStyle::Color(EAcPaletteRole::AccentStrong, 1.0f));
		}
		const float Flash = UAcAttackPowerMeter::FlashAlpha(MeterState.FlashStartSeconds, FPlatformTime::Seconds());
		if (Flash > 0.0f)
		{
			DrawRect(OutDrawElements, Layer++, Geometry, FVector2f(0.0f, BarTop),
				FVector2f(Size.X, BarHeight), AcTextStyle::Color(EAcPaletteRole::AccentStrong, 0.45f * Flash));
		}
		return Layer;
	}

	// The trough; its edge is drawn over everything inside it, below.
	DrawRect(OutDrawElements, Layer, Geometry, FVector2f(0.0f, Top), FVector2f(Size.X, TroughHeight),
		AcTextStyle::Color(EAcPaletteRole::PanelInset, 1.0f));
	++Layer;

	// The Recklessness band: a danger plate with a diagonal hatch, edged at both ends.
	if (MeterState.bShowBand)
	{
		const float BandLeft = XAt(AcCombatBand::Low);
		const float BandRight = XAt(AcCombatBand::High);
		const float InnerTop = Top + 1.0f;
		const float InnerHeight = TroughHeight - 2.0f;
		DrawRect(OutDrawElements, Layer, Geometry, FVector2f(BandLeft, InnerTop),
			FVector2f(BandRight - BandLeft, InnerHeight), AcTextStyle::Color(EAcPaletteRole::PanelDanger, 1.0f));
		const FLinearColor Hatch = AcTextStyle::Color(EAcPaletteRole::Negative, 0.28f);
		const float Step = 7.0f;
		for (float X = BandLeft - InnerHeight; X < BandRight; X += Step)
		{
			// One stripe from bottom-left to top-right, clipped to the band's ends.
			float X0 = X;
			float Y0 = InnerTop + InnerHeight;
			float X1 = X + InnerHeight;
			float Y1 = InnerTop;
			if (X0 < BandLeft)
			{
				Y0 -= BandLeft - X0;
				X0 = BandLeft;
			}
			if (X1 > BandRight)
			{
				Y1 += X1 - BandRight;
				X1 = BandRight;
			}
			if (X1 <= X0)
			{
				continue;
			}
			TArray<FVector2f> Points;
			Points.Add(FVector2f(X0, Y0));
			Points.Add(FVector2f(X1, Y1));
			FSlateDrawElement::MakeLines(OutDrawElements, Layer + 1, Geometry.ToPaintGeometry(), Points,
				ESlateDrawEffect::None, Hatch, true, 1.0f);
		}
		const FLinearColor BandEdge = AcTextStyle::Color(EAcPaletteRole::Negative, 0.9f);
		DrawRect(OutDrawElements, Layer + 2, Geometry, FVector2f(BandLeft - 1.0f, Top - 2.0f),
			FVector2f(2.0f, TroughHeight + 4.0f), BandEdge);
		DrawRect(OutDrawElements, Layer + 2, Geometry, FVector2f(BandRight - 1.0f, Top - 2.0f),
			FVector2f(2.0f, TroughHeight + 4.0f), BandEdge);
		Layer += 3;
	}

	// The charge, with a bright leading edge.
	if (MeterState.bShowCharge)
	{
		// From the thumb's 0, so no charge shows no fill.
		const float Left = XAt(0.0f);
		const float Right = XAt(MeterState.ChargePower);
		DrawRect(OutDrawElements, Layer, Geometry, FVector2f(Left, Top + 2.0f),
			FVector2f(Right - Left, TroughHeight - 4.0f), AcTextStyle::Color(EAcPaletteRole::AccentStrong, 0.78f));
		if (Right > Left)
		{
			DrawRect(OutDrawElements, Layer + 1, Geometry, FVector2f(Right - 2.0f, Top + 1.0f),
				FVector2f(2.0f, TroughHeight - 2.0f), AcTextStyle::Color(EAcPaletteRole::Text, 1.0f));
		}
		Layer += 2;
	}

	// Quarter ticks along the trough's foot.
	const FLinearColor Tick = AcTextStyle::Color(EAcPaletteRole::TextMuted, 0.7f);
	for (const float Quarter : {0.25f, 0.5f, 0.75f})
	{
		const float X = FMath::RoundToFloat(XAt(Quarter));
		const float TickHeight = Quarter == 0.5f ? TroughHeight * 0.5f : TroughHeight * 0.3f;
		DrawRect(OutDrawElements, Layer, Geometry, FVector2f(X, Top + TroughHeight - 1.0f - TickHeight),
			FVector2f(1.0f, TickHeight), Tick);
	}
	++Layer;

	// The trough's edge, each side its own rect so none is covered or rounded away.
	const FLinearColor EdgeColor = AcTextStyle::Color(EAcPaletteRole::Accent, 0.65f);
	DrawRect(OutDrawElements, Layer, Geometry, FVector2f(0.0f, Top), FVector2f(Size.X, Edge), EdgeColor);
	DrawRect(OutDrawElements, Layer, Geometry, FVector2f(0.0f, Top + TroughHeight - Edge), FVector2f(Size.X, Edge),
		EdgeColor);
	DrawRect(OutDrawElements, Layer, Geometry, FVector2f(0.0f, Top), FVector2f(Edge, TroughHeight), EdgeColor);
	DrawRect(OutDrawElements, Layer, Geometry, FVector2f(Size.X - Edge, Top), FVector2f(Edge, TroughHeight), EdgeColor);
	++Layer;

	// The notch at the asked-for power, standing a little proud of the trough.
	const float NotchX = FMath::RoundToFloat(XAt(MeterState.DesiredPower));
	DrawRect(OutDrawElements, Layer, Geometry, FVector2f(NotchX - 1.0f, 0.0f), FVector2f(2.0f, Size.Y),
		AcTextStyle::Color(EAcPaletteRole::AccentStrong, 1.0f));
	++Layer;

	// The release flash: the trough lights and fades.
	const float Flash = UAcAttackPowerMeter::FlashAlpha(MeterState.FlashStartSeconds, FPlatformTime::Seconds());
	if (Flash > 0.0f)
	{
		DrawRect(OutDrawElements, Layer, Geometry, FVector2f(0.0f, Top - 1.0f),
			FVector2f(Size.X, TroughHeight + 2.0f), AcTextStyle::Color(EAcPaletteRole::AccentStrong, 0.55f * Flash));
		++Layer;
	}
	return Layer;
}

void UAcAttackPowerMeter::SetMeterState(const FAcAttackPowerMeterState& InState)
{
	MeterState = InState;
	if (MyMeter.IsValid())
	{
		MyMeter->SetMeterState(MeterState);
	}
}

float UAcAttackPowerMeter::FlashAlpha(double FlashStartSeconds, double NowSeconds)
{
	if (FlashStartSeconds < 0.0)
	{
		return 0.0f;
	}
	const double Elapsed = NowSeconds - FlashStartSeconds;
	if (Elapsed < 0.0 || Elapsed >= FlashSeconds)
	{
		return 0.0f;
	}
	return static_cast<float>(1.0 - Elapsed / FlashSeconds);
}

void UAcAttackPowerMeter::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	MyMeter.Reset();
}

TSharedRef<SWidget> UAcAttackPowerMeter::RebuildWidget()
{
	MyMeter = SNew(SAcAttackPowerMeter);
	MyMeter->SetMeterState(MeterState);
	return MyMeter.ToSharedRef();
}
