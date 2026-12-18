#pragma once

#include "Templates/Function.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SLeafWidget.h"

/**
 * #8689: a leaf that paints a skin's pieces where an engine widget's style slots cannot: a style brush draws a
 * nine-slice's margins and a tile's repeat at one texture pixel a unit and never outside its box, so a piece at the
 * skin's density with its glow (AcUiSkin::Draw) needs a paint of its own. The leaf takes no room and no pointer; its
 * paint function draws, usually over another widget's geometry (an ancestor's GetPaintSpaceGeometry, painted earlier
 * in the same frame), and returns the last layer it used.
 */
class SAcUiSkinPaint final : public SLeafWidget
{
public:
	/**
	 * Paints at LayerId and up; returns the last layer used. Self is the leaf (to find the widgets round it) and
	 * Allotted its own geometry.
	 */
	using FPaintFunction = TFunction<int32(const SWidget& Self, const FGeometry& Allotted,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, ESlateDrawEffect Effect, const FLinearColor& Tint)>;

	SLATE_BEGIN_ARGS(SAcUiSkinPaint) {}
		SLATE_ARGUMENT(FPaintFunction, Paint)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs)
	{
		Paint = InArgs._Paint;
		SetVisibility(EVisibility::HitTestInvisible);
		SetCanTick(false);
	}

	int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle,
		bool bParentEnabled) const override
	{
		if (!Paint)
		{
			return LayerId;
		}
		const ESlateDrawEffect Effect = ShouldBeEnabled(bParentEnabled) ? ESlateDrawEffect::None
			: ESlateDrawEffect::DisabledEffect;
		return Paint(*this, AllottedGeometry, OutDrawElements, LayerId, Effect, InWidgetStyle.GetColorAndOpacityTint());
	}

private:
	FVector2D ComputeDesiredSize(float) const override { return FVector2D::ZeroVector; }

	FPaintFunction Paint;
};
