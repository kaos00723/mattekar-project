#include "AcCompassArrow.h"

#include "AcUiPresentation.h"
#include "AcUiTheme.h"

#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"
#include "Types/SlateVector2.h"
#include "Widgets/SLeafWidget.h"

static FLinearColor AcCompassArrowColor(FName Token, bool bPointable, float Opacity)
{
	FLinearColor Color = AcUiTheme::Get().Get(Token, AcUiPresentation::IsHighContrast());
	if (!bPointable)
	{
		// compass.md: "each color made grey (the average of its three values) at half alpha".
		const FColor Srgb = Color.ToFColor(true);
		const uint8 Grey = static_cast<uint8>((static_cast<int32>(Srgb.R) + Srgb.G + Srgb.B) / 3);
		Color = FLinearColor(FColor(Grey, Grey, Grey, Srgb.A));
		Color.A *= 0.5f;
	}
	Color.A *= Opacity;
	return Color;
}

void UAcCompassArrow::Draw(FSlateWindowElementList& OutDrawElements, int32 LayerId, const FGeometry& Geometry,
	const FVector2f& Center, float Scale, bool bPointable, float RelativeBearingDegrees, float Opacity)
{
	if (!FSlateApplication::IsInitialized() || !FSlateApplication::Get().GetRenderer() || Scale <= 0.0f)
	{
		return;
	}
	// Unturned, measured from layouts/windows/compass/holtburg.json (its arrow at 32 deg, turned back to point up).
	const float Turn = bPointable ? FMath::DegreesToRadians(RelativeBearingDegrees) : 0.0f;
	const float Sin = FMath::Sin(Turn);
	const float Cos = FMath::Cos(Turn);
	const auto Place = [&](float X, float Y)
	{
		return Center + FVector2f(X * Cos - Y * Sin, X * Sin + Y * Cos) * Scale;
	};
	const float HalfLength = Length * 0.5f;
	const float HalfWidth = Width * 0.5f;
	const FVector2f Tip = Place(0.0f, -HalfLength);
	const FVector2f Right = Place(HalfWidth, HalfLength);
	const FVector2f Notch = Place(0.0f, 8.0f);
	const FVector2f Left = Place(-HalfWidth, HalfLength);

	const FColor LeftColor = AcCompassArrowColor(TEXT("radar.destinationArrowLeft"), bPointable, Opacity).ToFColor(true);
	const FColor RightColor = AcCompassArrowColor(TEXT("radar.destinationArrowRight"), bPointable, Opacity).ToFColor(true);
	const FLinearColor Edge = AcCompassArrowColor(TEXT("radar.destinationArrowEdge"), bPointable, Opacity);
	const FSlateRenderTransform& Transform = Geometry.GetAccumulatedRenderTransform();
	TArray<FSlateVertex> Vertices;
	Vertices.Reserve(6);
	for (const FVector2f& Point : {Tip, Notch, Left})
	{
		Vertices.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(Transform, Point, FVector2f::ZeroVector, LeftColor));
	}
	for (const FVector2f& Point : {Tip, Right, Notch})
	{
		Vertices.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(Transform, Point, FVector2f::ZeroVector, RightColor));
	}
	TArray<SlateIndex> Indices = {0, 1, 2, 3, 4, 5};
	const FSlateResourceHandle WhiteHandle = FSlateApplication::Get().GetRenderer()->GetResourceHandle(
		*FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")));
	FSlateDrawElement::MakeCustomVerts(OutDrawElements, LayerId, WhiteHandle, Vertices, Indices, nullptr, 0, 0);
	FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 1, Geometry.ToPaintGeometry(),
		TArray<FVector2f>{Tip, Right, Notch, Left, Tip}, ESlateDrawEffect::None, Edge, true, FMath::Max(1.0f, Scale));
}

class SAcCompassArrow final : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SAcCompassArrow) {}
	SLATE_END_ARGS()

	void Construct(const FArguments&)
	{
		SetCanTick(false);
	}

	void Set(bool bInShown, bool bInPointable, float InBearing, float InScale)
	{
		if (bShown == bInShown && bPointable == bInPointable && Bearing == InBearing && Scale == InScale)
		{
			return;
		}
		const bool bResized = Scale != InScale;
		bShown = bInShown;
		bPointable = bInPointable;
		Bearing = InBearing;
		Scale = InScale;
		Invalidate(bResized ? EInvalidateWidgetReason::Layout : EInvalidateWidgetReason::Paint);
	}

	virtual FVector2D ComputeDesiredSize(float) const override
	{
		const float Room = UAcCompassArrow::GetTurnRoom(Scale);
		return FVector2D(Room, Room);
	}

	virtual int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& Style, bool) const override
	{
		if (bShown)
		{
			UAcCompassArrow::Draw(OutDrawElements, LayerId, Geometry,
				UE::Slate::CastToVector2f(Geometry.GetLocalSize()) * 0.5f, Scale, bPointable, Bearing,
				Style.GetColorAndOpacityTint().A);
		}
		return LayerId + 1;
	}

private:
	bool bShown = false;
	bool bPointable = false;
	float Bearing = 0.0f;
	float Scale = 1.0f;
};

float UAcCompassArrow::GetTurnRoom(float InScale)
{
	const float Reach = FMath::Sqrt(FMath::Square(Width * 0.5f) + FMath::Square(Length * 0.5f));
	return 2.0f * Reach * FMath::Max(0.0f, InScale);
}

void UAcCompassArrow::SetArrow(bool bInShown, bool bInPointable, float RelativeBearingDegrees)
{
	bShown = bInShown;
	bPointable = bInPointable;
	BearingDegrees = RelativeBearingDegrees;
	if (ArrowSlate)
	{
		ArrowSlate->Set(bShown, bPointable, BearingDegrees, Scale);
	}
}

void UAcCompassArrow::SetArrowScale(float InScale)
{
	Scale = FMath::Max(0.01f, InScale);
	if (ArrowSlate)
	{
		ArrowSlate->Set(bShown, bPointable, BearingDegrees, Scale);
	}
}

void UAcCompassArrow::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	ArrowSlate.Reset();
}

TSharedRef<SWidget> UAcCompassArrow::RebuildWidget()
{
	ArrowSlate = SNew(SAcCompassArrow);
	ArrowSlate->Set(bShown, bPointable, BearingDegrees, Scale);
	return ArrowSlate.ToSharedRef();
}
