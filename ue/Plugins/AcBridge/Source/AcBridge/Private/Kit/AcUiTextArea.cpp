#include "Kit/AcUiTextArea.h"

#include "AcTextStyle.h"
#include "AcUiPresentation.h"
#include "Kit/AcUiKitStyle.h"

#include "Widgets/Input/SMultiLineEditableTextBox.h"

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

TSharedRef<SWidget> UAcUiTextArea::RebuildWidget()
{
	// Painted before the engine builds the box, which takes the style's address (the widget's own).
	ApplyTheme();
	TSharedRef<SWidget> Built = Super::RebuildWidget();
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

void UAcUiTextArea::ApplyTheme()
{
	const bool bHighContrast = AcUiPresentation::IsHighContrast();
	WidgetStyle = AcUiKitStyle::MakeTextFieldStyle(AcUiKitStyle::ResolveTextField(bHighContrast, Surface),
		AcTextStyle::Font(AcTextStyle::EAcTextRole::Body, AcTextStyle::EAcTextSurface::Hud));
	WidgetStyle.SetScrollBarStyle(AcUiKitStyle::MakeScrollBarStyle(bHighContrast, Surface));
	if (MyEditableTextBlock.IsValid())
	{
		// The box keeps pointers into the style it was given; hand it the widget's own copy again so
		// it reads the new paint (never a temporary, which a live contrast toggle would free).
		MyEditableTextBlock->SetStyle(&WidgetStyle);
	}
}

#if WITH_EDITOR
const FText UAcUiTextArea::GetPaletteCategory()
{
	return LOCTEXT("MattekarPaletteCategory", "Mattekar");
}
#endif

#undef LOCTEXT_NAMESPACE
