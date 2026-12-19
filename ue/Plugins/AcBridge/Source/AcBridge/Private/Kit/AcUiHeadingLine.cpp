#include "Kit/AcUiHeadingLine.h"

#include "AcUiSkin.h"
#include "Kit/SAcUiSkinPaint.h"

/** Room between the title's words and the line, in layout units (as AcUiKitHeading::Make's). */
static constexpr float GAcHeadingLineGap = 10.0f;
/** A line shorter than this is not drawn. */
static constexpr float GAcHeadingLineMinimum = 4.0f;

void UAcUiHeadingLine::SetTitle(UWidget& InTitle)
{
	Title = &InTitle;
}

bool UAcUiHeadingLine::GetLineSpan(const FGeometry& Allotted, float& OutStartX, float& OutEndX, float& OutCenterY) const
{
	const UWidget* TitleWidget = Title.Get();
	const TSharedPtr<SWidget> TitleSlate = TitleWidget ? TitleWidget->GetCachedWidget() : nullptr;
	if (!TitleSlate.IsValid())
	{
		return false;
	}
	// The title fills its slot; its words end at its desired width (the widest line of a wrapped name).
	const FGeometry& TitleGeometry = TitleSlate->GetPaintSpaceGeometry();
	const FVector2D TitleSize = FVector2D(TitleGeometry.GetLocalSize());
	const double WordsEnd = FMath::Min(TitleSlate->GetDesiredSize().X, TitleSize.X);
	const FVector2D WordsEndLocal = Allotted.AbsoluteToLocal(TitleGeometry.LocalToAbsolute(
		FVector2D(WordsEnd, TitleSize.Y * 0.5)));
	const FVector2D SlotEndLocal = Allotted.AbsoluteToLocal(TitleGeometry.LocalToAbsolute(
		FVector2D(TitleSize.X, 0.0)));
	OutStartX = static_cast<float>(WordsEndLocal.X) + GAcHeadingLineGap;
	OutEndX = static_cast<float>(SlotEndLocal.X);
	OutCenterY = static_cast<float>(WordsEndLocal.Y);
	return OutEndX - OutStartX >= GAcHeadingLineMinimum;
}

TSharedRef<SWidget> UAcUiHeadingLine::RebuildWidget()
{
	const TWeakObjectPtr<UAcUiHeadingLine> WeakSelf(this);
	return SNew(SAcUiSkinPaint)
		.Paint([WeakSelf](const SWidget&, const FGeometry& Allotted, FSlateWindowElementList& OutDrawElements,
			int32 LayerId, ESlateDrawEffect Effect, const FLinearColor& Tint) -> int32
		{
			const UAcUiHeadingLine* Self = WeakSelf.Get();
			const AcUiSkin::FPiece* Line = AcUiSkin::Find(TEXT("heading_line"));
			float StartX = 0.0f;
			float EndX = 0.0f;
			float CenterY = 0.0f;
			if (!Self || !Line || !Self->GetLineSpan(Allotted, StartX, EndX, CenterY))
			{
				return LayerId;
			}
			const float LineHeight = FMath::Max(2.0f, static_cast<float>(Line->GetBoxSize().Y));
			AcUiSkin::Draw(*Line, OutDrawElements, LayerId, Allotted, FVector2f(StartX, CenterY - LineHeight * 0.5f),
				FVector2f(EndX - StartX, LineHeight), Effect, Tint);
			return LayerId;
		});
}

#if WITH_EDITOR
const FText UAcUiHeadingLine::GetPaletteCategory()
{
	return NSLOCTEXT("MattekarKit", "MattekarPaletteCategory", "Mattekar");
}
#endif
