#include "AcPreWorldSnowfall.h"

#include "AcPreWorldSeasons.h"

#include "Brushes/SlateRoundedBoxBrush.h"
#include "Rendering/DrawElements.h"
#include "Widgets/SLeafWidget.h"

class SAcPreWorldSnowfall final : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SAcPreWorldSnowfall) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs)
	{
		SetCanTick(false);
		// It moves every frame, so it repaints every frame rather than being cached.
		ForceVolatile(true);
	}

	void SetFlakeColor(const FLinearColor& Color)
	{
		FlakeColor = Color;
	}

	FVector2D ComputeDesiredSize(float) const override
	{
		return FVector2D::ZeroVector;
	}

	int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle,
		bool bParentEnabled) const override
	{
		const FVector2D Size = Geometry.GetLocalSize();
		if (Size.X <= 0.0 || Size.Y <= 0.0)
		{
			return LayerId;
		}
		const double Seconds = Args.GetCurrentTime();
		for (int32 Index = 0; Index < AcPreWorldSeasons::FlakeCount; ++Index)
		{
			const AcPreWorldSeasons::FFlake Flake = AcPreWorldSeasons::FlakeAt(Index, Seconds, Size);
			FLinearColor Tint = FlakeColor;
			Tint.A *= Flake.Opacity * InWidgetStyle.GetColorAndOpacityTint().A;
			FSlateDrawElement::MakeBox(OutDrawElements, LayerId,
				Geometry.ToPaintGeometry(FVector2f(Flake.Diameter, Flake.Diameter),
					FSlateLayoutTransform(FVector2f(Flake.Position))),
				&FlakeBrush, ESlateDrawEffect::None, Tint);
		}
		return LayerId;
	}

private:
	FLinearColor FlakeColor = FLinearColor::White;
	// A round dot: a rounded box whose radius is half its side at the largest flake.
	FSlateRoundedBoxBrush FlakeBrush{FLinearColor::White, 3.0f};
};

void UAcPreWorldSnowfall::SetFlakeColor(const FLinearColor& Color)
{
	FlakeColor = Color;
	if (Snowfall.IsValid())
	{
		Snowfall->SetFlakeColor(Color);
	}
}

void UAcPreWorldSnowfall::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	Snowfall.Reset();
}

TSharedRef<SWidget> UAcPreWorldSnowfall::RebuildWidget()
{
	Snowfall = SNew(SAcPreWorldSnowfall);
	Snowfall->SetFlakeColor(FlakeColor);
	return Snowfall.ToSharedRef();
}
