#include "Kit/AcUiTextArea.h"

#include "AcTextStyle.h"
#include "AcUiPresentation.h"
#include "AcUiSkin.h"
#include "Kit/AcUiKitSkin.h"
#include "Kit/AcUiKitStyle.h"
#include "Kit/AcUiSkinScrollBar.h"
#include "Kit/SAcUiSkinPaint.h"

#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/SOverlay.h"

#define LOCTEXT_NAMESPACE "MattekarKit"

UAcUiTextArea::UAcUiTextArea(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// Notes read as paragraphs; a designer may still turn wrapping off.
	SetAutoWrapText(true);
}

void UAcUiTextArea::SetSurface(EAcUiSurface InSurface)
{
	Surface = InSurface;
	ApplyTheme();
}

void UAcUiTextArea::SetUseChainScrollBar(bool bInUseChainScrollBar)
{
	bUseChainScrollBar = bInUseChainScrollBar;
	ApplyTheme();
}

bool UAcUiTextArea::IsScrollBarSkinFitted() const
{
	return MyEditableTextBlock.IsValid() && AcUiSkinScrollBar::IsAnyFittedUnder(MyEditableTextBlock.ToSharedRef());
}

bool UAcUiTextArea::IsSkinDrawn() const
{
	return AcUiKitStyle::ResolveSurface(Surface) != EAcUiSurface::Vellum && AcUiKitSkin::HasFamily(TEXT("input"));
}

int32 UAcUiTextArea::PaintSkinWell(const SMultiLineEditableTextBox& Box, FSlateWindowElementList& OutDrawElements,
	int32 LayerId, ESlateDrawEffect Effect, const FLinearColor& Tint) const
{
	if (!IsSkinDrawn())
	{
		return LayerId;
	}
	const bool bEnabled = Box.IsEnabled() && !GetIsReadOnly();
	const AcUiSkin::FPiece* Piece = AcUiSkin::Find(TEXT("input"), AcUiKitSkin::HeldState(
		AcUiKitSkin::GetInteraction(bEnabled, Box.HasKeyboardFocus(), Box.IsHovered())));
	if (Piece)
	{
		const FGeometry& Geometry = Box.GetPaintSpaceGeometry();
		AcUiSkin::Draw(*Piece, OutDrawElements, LayerId, Geometry, FVector2f::ZeroVector,
			FVector2f(Geometry.GetLocalSize()), Effect, Tint);
	}
	return LayerId;
}

TSharedRef<SWidget> UAcUiTextArea::RebuildWidget()
{
	// Painted before the engine builds the box, which takes the style's address (the widget's own).
	ApplyTheme();
	TSharedRef<SWidget> Built = Super::RebuildWidget();
	if (MyEditableTextBlock.IsValid())
	{
		const TSharedRef<SWidget> Existing = MyEditableTextBlock->GetContent();
		const TWeakObjectPtr<UAcUiTextArea> WeakThis(this);
		const TWeakPtr<SMultiLineEditableTextBox> WeakBox = MyEditableTextBlock;
		MyEditableTextBlock->SetContent(
			SNew(SOverlay)
			+ SOverlay::Slot()
			[
				// #8689: the skin's input well over the whole box, under the text, at its density with its glow.
				SNew(SAcUiSkinPaint)
				.Paint([WeakThis, WeakBox](const SWidget&, const FGeometry&, FSlateWindowElementList& OutDrawElements,
					int32 LayerId, ESlateDrawEffect Effect, const FLinearColor& Tint)
				{
					const UAcUiTextArea* Area = WeakThis.Get();
					const TSharedPtr<SMultiLineEditableTextBox> Box = WeakBox.Pin();
					return Area && Box ? Area->PaintSkinWell(*Box, OutDrawElements, LayerId, Effect, Tint) : LayerId;
				})
			]
			+ SOverlay::Slot()
			[
				Existing
			]);
	}
	const EAcUiScrollLook Look = bUseChainScrollBar ? EAcUiScrollLook::Chain : EAcUiScrollLook::Standard;
	SyncScrollBars(AcUiKitStyle::ResolveSurface(Surface) == EAcUiSurface::Panel && AcUiSkinScrollBar::HasPieces(Look));
	if (!IsTemplate() && !IsDesignTime() && !PresentationRefreshHandle.IsValid())
	{
		// Text Scale, High Contrast and a theme reload repaint the area (AcTextStyle).
		PresentationRefreshHandle = AcTextStyle::OnPresentationRefresh().AddWeakLambda(this,
			[this]() { ApplyTheme(); });
	}
	return Built;
}

void UAcUiTextArea::SynchronizeProperties()
{
	// The engine re-points the Slate box at WidgetStyle here; the theme's paint goes in first.
	ApplyTheme();
	Super::SynchronizeProperties();
}

static FString WithPlainNewLines(const FString& Text)
{
	FString Plain = Text.Replace(TEXT("\r\n"), TEXT("\n"), ESearchCase::CaseSensitive);
	Plain.ReplaceCharInline(TEXT('\r'), TEXT('\n'), ESearchCase::CaseSensitive);
	return Plain;
}

bool UAcUiTextArea::SetTextKeepingCursor(const FText& InText)
{
	const FString Wanted = WithPlainNewLines(InText.ToString());
	if (WithPlainNewLines(GetText().ToString()).Equals(Wanted, ESearchCase::CaseSensitive))
	{
		return false;
	}
	if (!MyEditableTextBlock.IsValid())
	{
		SetText(InText);
		return true;
	}
	const FTextLocation Caret = MyEditableTextBlock->GetCursorLocation();
	SetText(InText);
	if (Caret.IsValid())
	{
		TArray<FString> Lines;
		Wanted.ParseIntoArray(Lines, TEXT("\n"), false);
		const int32 Line = Lines.IsEmpty() ? 0 : FMath::Clamp(Caret.GetLineIndex(), 0, Lines.Num() - 1);
		const int32 Offset = Lines.IsEmpty() ? 0 : FMath::Clamp(Caret.GetOffset(), 0, Lines[Line].Len());
		MyEditableTextBlock->GoTo(FTextLocation(Line, Offset));
	}
	return true;
}

bool UAcUiTextArea::SetTextCursorAtEnd(const FText& InText)
{
	const bool bChanged = !WithPlainNewLines(GetText().ToString()).Equals(WithPlainNewLines(InText.ToString()),
		ESearchCase::CaseSensitive);
	if (bChanged)
	{
		SetText(InText);
	}
	if (MyEditableTextBlock.IsValid())
	{
		// Even when the text is the same, the caret's old place belonged to other text.
		MyEditableTextBlock->GoTo(ETextLocation::EndOfDocument);
	}
	return bChanged;
}

void UAcUiTextArea::SyncScrollBars(bool bSkinScroll)
{
	if (!MyEditableTextBlock.IsValid())
	{
		return;
	}
	const EAcUiScrollLook Look = bUseChainScrollBar ? EAcUiScrollLook::Chain : EAcUiScrollLook::Standard;
	if (bSkinScroll)
	{
		const float Thickness = AcUiKitStyle::ScrollBarThickness(EAcUiSurface::Panel);
		AcUiSkinScrollBar::FitUnder(MyEditableTextBlock.ToSharedRef(), Look, FVector2D(Thickness));
		bScrollBarSkinned = true;
		return;
	}
	if (bScrollBarSkinned)
	{
		// SMultiLineEditableTextBox constructs its internal scroll bars at 9x9; restore that when leaving a skin.
		static constexpr float EngineDefaultTextAreaScrollBarThickness = 9.0f;
		AcUiSkinScrollBar::SetActiveUnder(MyEditableTextBlock.ToSharedRef(), false,
			FVector2D(EngineDefaultTextAreaScrollBarThickness));
		bScrollBarSkinned = false;
	}
}

void UAcUiTextArea::ApplyTheme()
{
	const bool bHighContrast = AcUiPresentation::IsHighContrast();
	WidgetStyle = AcUiKitStyle::MakeTextFieldStyle(AcUiKitStyle::ResolveTextField(bHighContrast, Surface),
		AcTextStyle::Font(AcTextStyle::EAcTextRole::Body, AcTextStyle::EAcTextSurface::Hud));
	if (IsSkinDrawn())
	{
		// #8689: PaintSkinWell draws the skin's input well; SBorder's own background brush draws nothing.
		const FSlateBrush None = AcUiKitSkin::MakeNoDrawBrush();
		WidgetStyle.SetBackgroundImageNormal(None);
		WidgetStyle.SetBackgroundImageHovered(None);
		WidgetStyle.SetBackgroundImageFocused(None);
		WidgetStyle.SetBackgroundImageReadOnly(None);
	}
	const EAcUiScrollLook Look = bUseChainScrollBar ? EAcUiScrollLook::Chain : EAcUiScrollLook::Standard;
	const bool bSkinScroll = AcUiKitStyle::ResolveSurface(Surface) == EAcUiSurface::Panel &&
		AcUiSkinScrollBar::HasPieces(Look);
	WidgetStyle.SetScrollBarStyle(bSkinScroll ? AcUiKitStyle::MakeSkinScrollBarNoDrawStyle()
		: AcUiKitStyle::MakeScrollBarStyle(bHighContrast, Surface));
	if (MyEditableTextBlock.IsValid())
	{
		// The box keeps pointers into the style it was given; hand it the widget's own copy again so
		// it reads the new paint (never a temporary, which a live contrast toggle would free).
		MyEditableTextBlock->SetStyle(&WidgetStyle);
		SyncScrollBars(bSkinScroll);
	}
}

#if WITH_EDITOR
const FText UAcUiTextArea::GetPaletteCategory()
{
	return LOCTEXT("MattekarPaletteCategory", "Mattekar");
}
#endif

#undef LOCTEXT_NAMESPACE
