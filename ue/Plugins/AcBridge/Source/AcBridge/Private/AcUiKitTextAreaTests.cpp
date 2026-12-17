#include "Kit/AcUiTextArea.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcUiFocusPolicy.h"
#include "AcUiPresentation.h"
#include "AcUiTheme.h"

#include "Framework/Application/SlateApplication.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "UObject/Package.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"

#include "AcUiSlateTestHost.h"

// ADR 0046 P3 kit: UAcUiTextArea, hosted in a registered virtual window (no OS window) and typed
// into through Slate's own routing, as the text field tests do.

// Focus in the area is text entry for the game's input rules, and Enter inserts a new line there
// instead of handing the keyboard back. It paints from the theme, and a contrast change while it
// holds the keyboard repaints it from the widget's own style.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcUiKitTextAreaTextEntryTest,
	"Mattekar.UI.Kit.TextArea.IsTextEntryAndEnterIsNewline",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcUiKitTextAreaTextEntryTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	if (!FSlateApplication::IsInitialized())
	{
		AddWarning(TEXT("No Slate application: the text entry checks are skipped"));
		return true;
	}
	const TOptional<bool> PriorOverride = AcUiPresentation::GetHighContrastOverride();
	ON_SCOPE_EXIT { AcUiPresentation::SetHighContrastOverride(PriorOverride); };
	UAcUiTextArea* Area = NewObject<UAcUiTextArea>(GetTransientPackage(),
		MakeUniqueObjectName(GetTransientPackage(), UAcUiTextArea::StaticClass(), FName(TEXT("KitTestNotes"))));
	const TSharedRef<SWidget> Built = Area->TakeWidget();
	ON_SCOPE_EXIT { Area->ReleaseSlateResources(true); };
	TestTrue(TEXT("the area's widget is still the engine's multi-line box"),
		Built->GetType() == FName(TEXT("SMultiLineEditableTextBox")));
	TestTrue(TEXT("it wraps by default"), Area->GetAutoWrapText());
	FAcUiSlateTestHost Host(Built, FVector2D(400.0, 200.0));

	Area->SetKeyboardFocus();
	FAcUiSlateTestHost::Type(TEXT("Drudges"));
	const TSharedPtr<SWidget> Focused = FSlateApplication::Get().GetKeyboardFocusedWidget();
	TestTrue(TEXT("focus in the area is text entry"), Focused.IsValid() && AcUiFocusPolicy::IsTextEntryWidget(*Focused));
	FAcUiSlateTestHost::PressEnter();
	FAcUiSlateTestHost::Type(TEXT("north"));
	const FString Text = Area->GetText().ToString();
	TestTrue(FString::Printf(TEXT("Enter inserts a new line (%s)"), *Text.ReplaceCharWithEscapedChar()),
		Text.StartsWith(TEXT("Drudges")) && Text.EndsWith(TEXT("north")) && Text.Contains(TEXT("\n")));
	TestTrue(TEXT("and leaves the keyboard in the area"), Area->HasKeyboardFocus());

	const TSharedRef<const FAcUiResolvedTheme> Theme = AcUiTheme::GetShared();
	const TSharedRef<SMultiLineEditableTextBox> Box = StaticCastSharedRef<SMultiLineEditableTextBox>(Built);
	const bool bStart = AcUiPresentation::IsHighContrast();
	for (const bool bHighContrast : {!bStart, bStart})
	{
		AcUiPresentation::SetHighContrastOverride(bHighContrast);
		if (const TSharedPtr<SWidget> FocusedNow = FSlateApplication::Get().GetKeyboardFocusedWidget())
		{
			// The focused text ticks (it syncs its text style from the box's style) and lays out.
			FocusedNow->Tick(FocusedNow->GetCachedGeometry(), FSlateApplication::Get().GetCurrentTime(), 0.016f);
		}
		Host.Prepass();
		const FString Variant = bHighContrast ? TEXT("high contrast") : TEXT("normal");
		TestEqual(Variant + TEXT(": the area is control.fieldFill"),
			Area->WidgetStyle.BackgroundImageNormal.TintColor.GetSpecifiedColor(),
			Theme->Get(TEXT("control.fieldFill"), bHighContrast));
		TestEqual(Variant + TEXT(": its focused edge is color.accent"),
			Area->WidgetStyle.BackgroundImageFocused.OutlineSettings.Color.GetSpecifiedColor(),
			Theme->Get(TEXT("color.accent"), bHighContrast));
		TestTrue(Variant + TEXT(": the box draws the widget's own focused brush"),
			Box->GetBorderImage() == &Area->WidgetStyle.BackgroundImageFocused);
		TestTrue(Variant + TEXT(": the typed text is untouched"), Area->GetText().ToString() == Text);
	}
	return true;
}

// MATTEKAR-2F: a window that filters what is typed puts the kept text back while the player types. Text that
// differs only in the area's own CRLF line ends is left alone, and a real change keeps the caret where it was, so
// typing in the middle of a multi-line inscription or book page stays in the middle.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcUiKitTextAreaKeepsCursorTest,
	"Mattekar.UI.Kit.TextArea.SetTextKeepsCursor",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcUiKitTextAreaKeepsCursorTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	if (!FSlateApplication::IsInitialized())
	{
		AddWarning(TEXT("No Slate application: the caret checks are skipped"));
		return true;
	}
	UAcUiTextArea* Area = NewObject<UAcUiTextArea>(GetTransientPackage(),
		MakeUniqueObjectName(GetTransientPackage(), UAcUiTextArea::StaticClass(), FName(TEXT("KitTestInscription"))));
	const TSharedRef<SWidget> Built = Area->TakeWidget();
	ON_SCOPE_EXIT { Area->ReleaseSlateResources(true); };
	FAcUiSlateTestHost Host(Built, FVector2D(400.0, 200.0));
	const TSharedRef<SMultiLineEditableTextBox> Box = StaticCastSharedRef<SMultiLineEditableTextBox>(Built);

	Area->SetKeyboardFocus();
	FAcUiSlateTestHost::Type(TEXT("Bind: Chimera"));
	FAcUiSlateTestHost::PressEnter();
	FAcUiSlateTestHost::Type(TEXT("I: Umbral"));
	Box->GoTo(FTextLocation(0, 4));
	FAcUiSlateTestHost::Type(TEXT("s"));

	// What a filter keeps of it: the same words with plain new lines.
	const FString Kept = Area->GetText().ToString().Replace(TEXT("\r\n"), TEXT("\n"));
	TestEqual(TEXT("the letter went in the middle"), Kept, FString(TEXT("Binds: Chimera\nI: Umbral")));
	TestFalse(TEXT("line ends alone are no change"), Area->SetTextKeepingCursor(FText::FromString(Kept)));
	TestTrue(TEXT("and leave the caret after the letter"), Box->GetCursorLocation() == FTextLocation(0, 5));

	// A filter that drops a character: the caret keeps its line and column.
	TestTrue(TEXT("a real change is set"),
		Area->SetTextKeepingCursor(FText::FromString(TEXT("Binds Chimera\nI: Umbral"))));
	TestTrue(TEXT("with the caret where it was"), Box->GetCursorLocation() == FTextLocation(0, 5));
	FAcUiSlateTestHost::Type(TEXT("!"));
	TestEqual(TEXT("so the next letter goes there too"), Area->GetText().ToString().Replace(TEXT("\r\n"), TEXT("\n")),
		FString(TEXT("Binds! Chimera\nI: Umbral")));

	// Shorter text clamps the caret to it.
	Area->SetTextKeepingCursor(FText::FromString(TEXT("Bi")));
	TestTrue(TEXT("a caret past the text's end is clamped"), Box->GetCursorLocation() == FTextLocation(0, 2));

	// New text (another book page) puts the caret at its end, even when it reads the same as the old text.
	Area->SetTextKeepingCursor(FText::FromString(TEXT("Same\nwords")));
	Box->GoTo(FTextLocation(0, 1));
	TestFalse(TEXT("the same words are no change"), Area->SetTextCursorAtEnd(FText::FromString(TEXT("Same\nwords"))));
	TestTrue(TEXT("but the caret starts again at their end"), Box->GetCursorLocation() == FTextLocation(1, 5));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
