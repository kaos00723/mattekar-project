#include "AcRadarAcui.h"

#include "AcTextStyle.h"
#include "AcUiClassicArt.h"
#include "AcUiModel.h"
#include "AcUiPresentation.h"
#include "AcUiSkin.h"
#include "AcUiTheme.h"
#include "AcUiThemeFonts.h"

#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/Border.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBoxSlot.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Math/UnrealMathUtility.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"

namespace
{
	constexpr int32 GRingSegments = 128;
	/** Reference disc radius in ACUI's Holtburg layout (337 px disc -> 168.5 radius). */
	constexpr float GReferenceDiscRadius = 168.5f;

	FLinearColor RadarToken(FName Token, float Opacity = 1.0f)
	{
		FLinearColor Color = AcUiTheme::Get().Get(Token, AcUiPresentation::IsHighContrast());
		Color.A *= Opacity;
		return Color;
	}

	FSlateFontInfo MakeAcuiBoldFont(float Points)
	{
		return AcUiThemeFonts::MakeFont(AcUiThemeFonts::ESlot::Functional, Points, FName(TEXT("Bold")), 0);
	}
}

namespace AcRadarAcui
{
	bool IsActive()
	{
		return !AcUiClassicArt::FindRadarArt() && AcUiTheme::Get().Refs.Size.CompassRing > 0.0f;
	}

	float RingDiameter()
	{
		const float Ring = AcUiTheme::Get().Refs.Size.CompassRing;
		return Ring > 0.0f ? Ring : RingDesiredSize;
	}

	FSlateFontInfo MakeBoldFont(float Points)
	{
		return MakeAcuiBoldFont(Points);
	}

	float OuterRadius(const FVector2f& Size)
	{
		return FMath::Max(RingBandWidth + 1.0f, FMath::Min(Size.X, Size.Y) * 0.5f - RingOuterRimInset);
	}

	float InnerRadius(const FVector2f& Size)
	{
		return FMath::Max(1.0f, OuterRadius(Size) - RingBandWidth);
	}

	float ContactRadius(const FVector2f& Size)
	{
		return FMath::Max(1.0f, InnerRadius(Size) - 0.5f);
	}

	bool GetGraduationTick(int32 Degree, float& OutLength, float& OutWidth)
	{
		const int32 Normalized = ((Degree % 360) + 360) % 360;
		if (Normalized % 5 != 0 || Normalized % 90 == 0)
		{
			return false;
		}
		if (Normalized % 90 == 45)
		{
			OutLength = 8.0f;
			OutWidth = 1.8f;
			return true;
		}
		if (Normalized % 15 == 0)
		{
			OutLength = 5.5f;
			OutWidth = 1.4f;
			return true;
		}
		OutLength = 3.2f;
		OutWidth = 1.1f;
		return true;
	}

	FString FormatCoordinates(bool bCoordinatesValid, float EastWest, float NorthSouth)
	{
		if (!bCoordinatesValid)
		{
			return TEXT("Dungeon");
		}
		return FString::Printf(TEXT("%.2f%s, %.2f%s"),
			FMath::Abs(NorthSouth), NorthSouth >= 0.0f ? TEXT("N") : TEXT("S"),
			FMath::Abs(EastWest), EastWest >= 0.0f ? TEXT("E") : TEXT("W"));
	}

	void DrawDisc(FSlateWindowElementList& OutDrawElements, int32 LayerId, const FGeometry& Geometry,
		const FVector2f& Center, float DiscRadius, float Opacity)
	{
		const float Diameter = DiscRadius * 2.0f;
		if (Diameter <= 0.0f)
		{
			return;
		}
		const FSlateRoundedBoxBrush DiscBrush(FLinearColor::White, DiscRadius);
		const FLinearColor Fill = RadarToken(TEXT("radar.discFill"), Opacity);
		FSlateDrawElement::MakeBox(OutDrawElements, LayerId,
			Geometry.ToPaintGeometry(FVector2f(Diameter, Diameter),
				FSlateLayoutTransform(Center - FVector2f(DiscRadius, DiscRadius))),
			&DiscBrush, ESlateDrawEffect::None, Fill);
	}

	void DrawRingAndCompass(const FAcUiRadarState& Radar, FSlateWindowElementList& OutDrawElements,
		int32 LayerId, const FGeometry& Geometry, const FVector2f& Center, float Opacity)
	{
		if (!FSlateApplication::IsInitialized() || !FSlateApplication::Get().GetRenderer())
		{
			return;
		}
		const FVector2f Size = UE::Slate::CastToVector2f(Geometry.GetLocalSize());
		const float ROut = OuterRadius(Size);
		const float RIn = InnerRadius(Size);

		// 1. Beveled metallic gold ring band (holtburg.json radial profile from inner dark rim to outer shadow).
		const FLinearColor Edge = RadarToken(TEXT("radar.ringEdge"), Opacity);
		const FLinearColor Highlight = RadarToken(TEXT("radar.ringHighlight"), Opacity);
		const FLinearColor Mid = RadarToken(TEXT("radar.ring"), Opacity);
		const FLinearColor Shadow = RadarToken(TEXT("radar.ringShadow"), Opacity);
		const FLinearColor OuterBevel = FMath::Lerp(Shadow, Highlight, 0.38f);
		const FLinearColor EdgeClear(Edge.R, Edge.G, Edge.B, 0.0f);
		const FLinearColor EdgeSoft(Edge.R, Edge.G, Edge.B, Edge.A * 0.85f);

		struct FRadialStop
		{
			float Radius;
			FColor Color;
		};
		const FRadialStop Stops[] = {
			{ FMath::Max(0.5f, RIn - 1.0f), EdgeClear.ToFColor(true) },
			{ FMath::Max(0.5f, RIn - 0.4f), Edge.ToFColor(true) },
			{ RIn + 0.6f, Edge.ToFColor(true) },
			{ RIn + 1.6f, Highlight.ToFColor(true) },
			{ RIn + 6.5f, Mid.ToFColor(true) },
			{ ROut - 2.6f, Shadow.ToFColor(true) },
			{ ROut - 1.5f, OuterBevel.ToFColor(true) },
			{ ROut - 0.5f, Edge.ToFColor(true) },
			{ ROut + 0.3f, EdgeSoft.ToFColor(true) },
			{ ROut + 1.0f, EdgeClear.ToFColor(true) },
		};
		constexpr int32 NumStops = static_cast<int32>(UE_ARRAY_COUNT(Stops));
		const FSlateRenderTransform& Transform = Geometry.GetAccumulatedRenderTransform();
		TArray<FSlateVertex> Vertices;
		Vertices.Reserve((GRingSegments + 1) * NumStops);
		for (int32 Seg = 0; Seg <= GRingSegments; ++Seg)
		{
			const float Angle = 2.0f * UE_PI * static_cast<float>(Seg) / static_cast<float>(GRingSegments);
			const FVector2f Dir(FMath::Cos(Angle), FMath::Sin(Angle));
			for (int32 StopIndex = 0; StopIndex < NumStops; ++StopIndex)
			{
				const FVector2f Pos = Center + Dir * Stops[StopIndex].Radius;
				Vertices.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(
					Transform, Pos, FVector2f::ZeroVector, Stops[StopIndex].Color));
			}
		}
		TArray<SlateIndex> Indices;
		Indices.Reserve(GRingSegments * (NumStops - 1) * 6);
		for (int32 Seg = 0; Seg < GRingSegments; ++Seg)
		{
			const int32 BaseA = Seg * NumStops;
			const int32 BaseB = (Seg + 1) * NumStops;
			for (int32 StopIndex = 0; StopIndex < NumStops - 1; ++StopIndex)
			{
				const SlateIndex V0 = static_cast<SlateIndex>(BaseA + StopIndex);
				const SlateIndex V1 = static_cast<SlateIndex>(BaseA + StopIndex + 1);
				const SlateIndex V2 = static_cast<SlateIndex>(BaseB + StopIndex + 1);
				const SlateIndex V3 = static_cast<SlateIndex>(BaseB + StopIndex);
				Indices.Add(V0);
				Indices.Add(V1);
				Indices.Add(V2);
				Indices.Add(V0);
				Indices.Add(V2);
				Indices.Add(V3);
			}
		}
		const FSlateResourceHandle WhiteHandle = FSlateApplication::Get().GetRenderer()->GetResourceHandle(
			*FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")));
		FSlateDrawElement::MakeCustomVerts(OutDrawElements, LayerId, WhiteHandle, Vertices, Indices, nullptr, 0, 0);

		// 2. Graduations along the outer edge of the gold band pointing inward (#302110).
		const FPaintGeometry PaintGeometry = Geometry.ToPaintGeometry();
		const FLinearColor TickColor = RadarToken(TEXT("radar.graduation"), Opacity);
		const float TickOuterRadius = ROut - 1.0f;
		TArray<FVector2f> TickPoints;
		TickPoints.SetNumUninitialized(2);
		for (int32 Degree = 0; Degree < 360; Degree += 5)
		{
			float TickLength = 0.0f;
			float TickWidth = 0.0f;
			if (!GetGraduationTick(Degree, TickLength, TickWidth))
			{
				continue;
			}
			const float Angle = FMath::DegreesToRadians(static_cast<float>(Degree) - Radar.HeadingDegrees);
			const FVector2f Dir(FMath::Sin(Angle), -FMath::Cos(Angle));
			TickPoints[0] = Center + Dir * TickOuterRadius;
			TickPoints[1] = Center + Dir * (TickOuterRadius - TickLength);
			FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 1, PaintGeometry, TickPoints,
				ESlateDrawEffect::None, TickColor, true, TickWidth);
		}

		// 3. Cardinal letters N, E, S, W in bold #79D279 with a crisp 1px dark outline, centred on the band.
		FSlateFontInfo CardinalFont = MakeAcuiBoldFont(CardinalFontPoints);
		CardinalFont.OutlineSettings.OutlineSize = 1;
		CardinalFont.OutlineSettings.OutlineColor = FLinearColor(0.0f, 0.0f, 0.0f, 0.85f * Opacity);
		const FLinearColor CardinalColor = RadarToken(TEXT("radar.cardinal"), Opacity);
		const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
		const float LayoutScale = Geometry.Scale > 0.0f ? Geometry.Scale : 1.0f;
		const float CapOffsetY = AcTextStyle::CapHeightOffsetY(CardinalFont);
		const float MidRadius = ROut - RingBandWidth * 0.5f;
		static const TCHAR* const Cardinals[4] = { TEXT("N"), TEXT("E"), TEXT("S"), TEXT("W") };
		for (int32 Index = 0; Index < 4; ++Index)
		{
			const float Angle = FMath::DegreesToRadians(90.0f * static_cast<float>(Index) - Radar.HeadingDegrees);
			const FVector2f LetterCenter = Center + FVector2f(FMath::Sin(Angle), -FMath::Cos(Angle)) * MidRadius;
			const FString Letter(Cardinals[Index]);
			const FVector2f Measured = FVector2f(Measure->Measure(Letter, CardinalFont, LayoutScale)) / LayoutScale;
			const FVector2f Position = LetterCenter - Measured * 0.5f + FVector2f(0.0f, CapOffsetY);
			FSlateDrawElement::MakeText(OutDrawElements, LayerId + 2,
				Geometry.ToPaintGeometry(FSlateLayoutTransform(Position)),
				Letter, CardinalFont, ESlateDrawEffect::None, CardinalColor);
		}
	}

	void DrawPlayerArrow(FSlateWindowElementList& OutDrawElements, int32 LayerId, const FGeometry& Geometry,
		const FVector2f& Center, float DiscRadius, float Opacity, float TurnDegrees)
	{
		if (!FSlateApplication::IsInitialized() || !FSlateApplication::Get().GetRenderer())
		{
			return;
		}
		// Unrotated dart proportions measured from layouts/windows/compass/holtburg.json.
		const float Scale = FMath::Clamp(DiscRadius / GReferenceDiscRadius, 0.65f, 1.25f);
		const FVector2f Tip = Center + TurnOffset(FVector2f(0.0f, -16.3f) * Scale, TurnDegrees);
		const FVector2f Right = Center + TurnOffset(FVector2f(11.4f, 14.5f) * Scale, TurnDegrees);
		const FVector2f Notch = Center + TurnOffset(FVector2f(0.0f, 6.2f) * Scale, TurnDegrees);
		const FVector2f Left = Center + TurnOffset(FVector2f(-11.4f, 14.5f) * Scale, TurnDegrees);

		const FColor FillPacked = RadarToken(TEXT("radar.playerArrow"), Opacity).ToFColor(true);
		const FLinearColor EdgeColor = RadarToken(TEXT("radar.playerArrowEdge"), Opacity);
		const FSlateRenderTransform& Transform = Geometry.GetAccumulatedRenderTransform();
		TArray<FSlateVertex> Vertices;
		Vertices.Reserve(4);
		for (const FVector2f& Point : { Tip, Right, Notch, Left })
		{
			Vertices.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(
				Transform, Point, FVector2f::ZeroVector, FillPacked));
		}
		TArray<SlateIndex> Indices = { 0, 1, 2, 0, 2, 3 };
		const FSlateResourceHandle WhiteHandle = FSlateApplication::Get().GetRenderer()->GetResourceHandle(
			*FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")));
		FSlateDrawElement::MakeCustomVerts(OutDrawElements, LayerId, WhiteHandle, Vertices, Indices, nullptr, 0, 0);
		FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 1, Geometry.ToPaintGeometry(),
			TArray<FVector2f>{ Tip, Right, Notch, Left, Tip }, ESlateDrawEffect::None, EdgeColor, true, 1.5f);
	}

	FVector2f TurnOffset(const FVector2f& Offset, float Degrees)
	{
		if (Degrees == 0.0f)
		{
			return Offset;
		}
		float Sin = 0.0f;
		float Cos = 1.0f;
		FMath::SinCos(&Sin, &Cos, FMath::DegreesToRadians(Degrees));
		return FVector2f(Offset.X * Cos - Offset.Y * Sin, Offset.X * Sin + Offset.Y * Cos);
	}

	void ApplyCoordinatesChrome(bool bAcui, USizeBox* PlateFrame, UBorder* PlateOuter, UBorder* PlateInner,
		UTextBlock* CoordinatesText, UVerticalBoxSlot* CoordinatesSlot)
	{
		if (CoordinatesSlot)
		{
			CoordinatesSlot->SetPadding(FMargin(0.0f, bAcui ? PlateTopGap : 5.0f, 0.0f, 0.0f));
		}
		if (PlateFrame)
		{
			if (bAcui)
			{
				PlateFrame->SetMinDesiredWidth(PlateMinWidth);
				PlateFrame->SetMinDesiredHeight(PlateMinHeight);
			}
			else
			{
				PlateFrame->ClearMinDesiredWidth();
				PlateFrame->ClearMinDesiredHeight();
			}
		}
		if (PlateOuter)
		{
			if (bAcui)
			{
				const bool bHighContrast = AcUiPresentation::IsHighContrast();
				const FLinearColor DarkEdge(0.0f, 0.0f, 0.0f, bHighContrast ? 1.0f : (0xD9 / 255.0f));
				PlateOuter->SetBrush(FSlateRoundedBoxBrush(FLinearColor::Transparent, PlateCornerRadius, DarkEdge, 1.0f));
				PlateOuter->SetPadding(FMargin(1.0f));
			}
			else
			{
				PlateOuter->SetBrush(FSlateNoResource());
				PlateOuter->SetPadding(FMargin(0.0f));
			}
		}
		if (bAcui && PlateInner)
		{
			const bool bHighContrast = AcUiPresentation::IsHighContrast();
			const FLinearColor Fill = AcUiTheme::Get().Get(TEXT("radar.plateFill"), bHighContrast);
			const FLinearColor Line = AcUiTheme::Get().Get(TEXT("control.fieldEdge"), bHighContrast);
			PlateInner->SetBrush(FSlateRoundedBoxBrush(Fill, FMath::Max(1.0f, PlateCornerRadius - 1.0f), Line, 1.0f));
			PlateInner->SetPadding(FMargin(8.0f, 2.0f));
		}
		if (CoordinatesText)
		{
			if (bAcui)
			{
				const FSlateFontInfo PlateFont = MakeAcuiBoldFont(PlateFontPoints);
				CoordinatesText->SetFont(PlateFont);
				CoordinatesText->SetColorAndOpacity(FSlateColor(AcTextStyle::Text()));
				CoordinatesText->SetRenderTranslation(FVector2D(0.0, AcTextStyle::CapHeightOffsetY(PlateFont)));
			}
			else
			{
				CoordinatesText->SetFont(AcTextStyle::Font(AcTextStyle::EAcTextRole::Badge,
					AcTextStyle::EAcTextSurface::Hud, 11));
				CoordinatesText->SetColorAndOpacity(FSlateColor(AcTextStyle::Accent()));
				CoordinatesText->SetRenderTranslation(FVector2D::ZeroVector);
			}
		}
	}
}
