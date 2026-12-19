#include "Kit/AcUiKitHeading.h"

#include "AcTextStyle.h"
#include "AcUiSkin.h"
#include "Kit/AcUiHeadingLine.h"
#include "Kit/AcUiSkinBorder.h"

#include "Blueprint/WidgetTree.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "UObject/WeakObjectPtr.h"

static const FName GAcHeadingMarkerFamily(TEXT("heading_marker"));
static const FName GAcHeadingLineFamily(TEXT("heading_line"));
/** Room between the marker and the title, and between the title and the line, in layout units. */
static constexpr float GAcHeadingMarkerGap = 6.0f;
static constexpr float GAcKitHeadingLineGap = 10.0f;

/** The marker's box comes from the skin's piece (at least the 7 by 16 it is drawn for). */
static void SizeHeadingMarker(USizeBox& MarkerSize)
{
	const AcUiSkin::FPiece* Marker = AcUiSkin::Find(GAcHeadingMarkerFamily);
	const FVector2D MarkerBox = Marker ? Marker->GetBoxSize() : FVector2D::ZeroVector;
	MarkerSize.SetWidthOverride(static_cast<float>(FMath::Max(7.0, MarkerBox.X)));
	MarkerSize.SetHeightOverride(static_cast<float>(FMath::Max(16.0, MarkerBox.Y)));
}

/** The line's height comes from the skin's piece (at least the 2 it is drawn for). */
static void SizeHeadingLine(USizeBox& LineSize)
{
	const AcUiSkin::FPiece* Line = AcUiSkin::Find(GAcHeadingLineFamily);
	LineSize.SetHeightOverride(FMath::Max(2.0f, Line ? static_cast<float>(Line->GetBoxSize().Y) : 0.0f));
}

/** A piece's name after the row it sits in (RowNameMarker); none for an unnamed row. */
static FName HeadingPieceName(FName RowName, const TCHAR* Piece)
{
	return RowName.IsNone() ? FName() : FName(*(RowName.ToString() + Piece));
}

static USizeBox* MakeHeadingMarker(UWidgetTree& Tree, FName RowName)
{
	USizeBox* MarkerSize = Tree.ConstructWidget<USizeBox>(USizeBox::StaticClass(),
		HeadingPieceName(RowName, TEXT("Marker")));
	SizeHeadingMarker(*MarkerSize);
	UAcUiSkinBorder* MarkerArt = Tree.ConstructWidget<UAcUiSkinBorder>(UAcUiSkinBorder::StaticClass());
	MarkerArt->SetSkinFamily(GAcHeadingMarkerFamily);
	MarkerSize->AddChild(MarkerArt);
	return MarkerSize;
}

/** The line; its slot fills the row (PlaceHeadingLine). */
static USizeBox* MakeHeadingLine(UWidgetTree& Tree, FName RowName)
{
	USizeBox* LineSize = Tree.ConstructWidget<USizeBox>(USizeBox::StaticClass(), HeadingPieceName(RowName, TEXT("Line")));
	SizeHeadingLine(*LineSize);
	UAcUiSkinBorder* LineArt = Tree.ConstructWidget<UAcUiSkinBorder>(UAcUiSkinBorder::StaticClass());
	LineArt->SetSkinFamily(GAcHeadingLineFamily);
	LineSize->AddChild(LineArt);
	return LineSize;
}

static void PlaceHeadingMarker(UWidget& Marker)
{
	if (UHorizontalBoxSlot* MarkerSlot = Cast<UHorizontalBoxSlot>(Marker.Slot))
	{
		MarkerSlot->SetVerticalAlignment(VAlign_Center);
		MarkerSlot->SetPadding(FMargin(0.0f, 0.0f, GAcHeadingMarkerGap, 0.0f));
	}
}

static void PlaceHeadingLine(UWidget& Line)
{
	if (UHorizontalBoxSlot* LineSlot = Cast<UHorizontalBoxSlot>(Line.Slot))
	{
		LineSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		LineSlot->SetVerticalAlignment(VAlign_Center);
		LineSlot->SetPadding(FMargin(GAcKitHeadingLineGap, 0.0f, 0.0f, 0.0f));
	}
}

/**
 * Show a dressed heading's marker and line only where the skin has them, the marker sized from its piece (a row built
 * under another theme takes ACUI's size on the switch). The title's own slot is never changed.
 */
static void ApplyDressedHeading(USizeBox& Marker, UAcUiHeadingLine& Line)
{
	const ESlateVisibility PieceVisibility = AcUiKitHeading::IsSkinned() ? ESlateVisibility::HitTestInvisible
		: ESlateVisibility::Collapsed;
	SizeHeadingMarker(Marker);
	Marker.SetVisibility(PieceVisibility);
	Line.SetVisibility(PieceVisibility);
}

namespace AcUiKitHeading
{
	bool IsSkinned()
	{
		return AcUiSkin::Find(GAcHeadingMarkerFamily) != nullptr && AcUiSkin::Find(GAcHeadingLineFamily) != nullptr;
	}

	UHorizontalBox* Make(UWidgetTree& Tree, FName Name, const FText& Title, UTextBlock*& OutTitle)
	{
		UHorizontalBox* Row = Tree.ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), Name);
		Row->SetVisibility(ESlateVisibility::SelfHitTestInvisible);

		USizeBox* Marker = MakeHeadingMarker(Tree, Name);
		Row->AddChild(Marker);
		PlaceHeadingMarker(*Marker);

		const FName TitleName = HeadingPieceName(Name, TEXT("Title"));
		OutTitle = AcTextStyle::MakeText(&Tree, TitleName, Title, AcTextStyle::EAcTextRole::Heading,
			AcTextStyle::EAcTextSurface::Hud);
		AcTextStyle::RegisterTextColor(OutTitle, AcTextStyle::EAcPaletteRole::Accent);
		if (UHorizontalBoxSlot* TitleSlot = Row->AddChildToHorizontalBox(OutTitle))
		{
			TitleSlot->SetVerticalAlignment(VAlign_Center);
		}

		USizeBox* Line = MakeHeadingLine(Tree, Name);
		Row->AddChild(Line);
		PlaceHeadingLine(*Line);
		return Row;
	}

	UTextBlock* FindTitle(const UHorizontalBox& Row)
	{
		return Row.GetChildrenCount() == 3 ? Cast<UTextBlock>(Row.GetChildAt(1)) : nullptr;
	}

	void Dress(UWidgetTree& Tree, UHorizontalBox& Row, UWidget& Title)
	{
		const int32 TitleIndex = Row.GetChildIndex(&Title);
		if (TitleIndex == INDEX_NONE)
		{
			return;
		}
		// The line takes no room: it paints over the rest of the title's slot, after its words.
		UAcUiHeadingLine* Line = Tree.ConstructWidget<UAcUiHeadingLine>(UAcUiHeadingLine::StaticClass(),
			HeadingPieceName(Row.GetFName(), TEXT("Line")));
		Line->SetTitle(Title);
		Row.InsertChildAt(TitleIndex + 1, Line);
		if (UHorizontalBoxSlot* LineSlot = Cast<UHorizontalBoxSlot>(Line->Slot))
		{
			LineSlot->SetVerticalAlignment(VAlign_Fill);
		}
		USizeBox* Marker = MakeHeadingMarker(Tree, Row.GetFName());
		Row.InsertChildAt(TitleIndex, Marker);
		PlaceHeadingMarker(*Marker);
		ApplyDressedHeading(*Marker, *Line);

		// A theme switch while the window is open shows or hides them again.
		const TWeakObjectPtr<USizeBox> WeakMarker(Marker);
		const TWeakObjectPtr<UAcUiHeadingLine> WeakLine(Line);
		AcTextStyle::OnPresentationRefresh().AddWeakLambda(&Row, [WeakMarker, WeakLine]()
		{
			if (WeakMarker.IsValid() && WeakLine.IsValid())
			{
				ApplyDressedHeading(*WeakMarker, *WeakLine);
			}
		});
	}
}
