#include "AcBookWidget.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcTextStyle.h"
#include "AcUiClassicArt.h"
#include "AcUiPresentation.h"
#include "AcUiTheme.h"
#include "Blueprint/WidgetTree.h"
#include "Components/TextBlock.h"
#include "HAL/IConsoleManager.h"
#include "Kit/AcUiPage.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

#include "AcBookTestFixture.h"

// #8689 (C04): a window's own page (the Book, the Journal's pages and contract details) stands on the window's dark
// inset under ACUI and on the document parchment under every other theme; the Map and the pre-world lore keep the
// parchment everywhere.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcBookSheetFollowsThemeTest,
	"Mattekar.UI.Book.SheetFollowsTheme",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcBookSheetFollowsThemeTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	IConsoleVariable* Forced = IConsoleManager::Get().FindConsoleVariable(TEXT("ac.Ui.Style"));
	IConsoleVariable* Acui = IConsoleManager::Get().FindConsoleVariable(TEXT("ac.Ui.Acui"));
	// The developer skin switch outranks the theme's skin, so the test clears it.
	IConsoleVariable* Skin = IConsoleManager::Get().FindConsoleVariable(TEXT("ac.Ui.Skin"));
	if (!TestNotNull(TEXT("ac.Ui.Style exists"), Forced) || !TestNotNull(TEXT("ac.Ui.Acui exists"), Acui) ||
		!TestNotNull(TEXT("ac.Ui.Skin exists"), Skin))
	{
		return false;
	}
	const int32 ForcedBefore = Forced->GetInt();
	const int32 AcuiBefore = Acui->GetInt();
	const FString SkinBefore = Skin->GetString();
	const EConsoleVariableFlags ForcedSetBy = static_cast<EConsoleVariableFlags>(Forced->GetFlags() & ECVF_SetByMask);
	const EConsoleVariableFlags AcuiSetBy = static_cast<EConsoleVariableFlags>(Acui->GetFlags() & ECVF_SetByMask);
	const EConsoleVariableFlags SkinSetBy = static_cast<EConsoleVariableFlags>(Skin->GetFlags() & ECVF_SetByMask);
	const TOptional<EAcUiStyle> OverrideBefore = AcUiPresentation::GetUiStyleOverride();
	ON_SCOPE_EXIT
	{
		Forced->Set(ForcedBefore, ForcedSetBy);
		Acui->Set(AcuiBefore, AcuiSetBy);
		Skin->Set(*SkinBefore, SkinSetBy);
		AcUiPresentation::SetUiStyleOverride(OverrideBefore);
		AcUiTheme::Reload();
	};
	Forced->Set(-1, ForcedSetBy);
	Acui->Set(1, AcuiSetBy);
	Skin->Set(TEXT(""), SkinSetBy);
	AcUiPresentation::SetUiStyleOverride(EAcUiStyle::Mattekar);
	AcUiTheme::Reload();

	AcBookTests::FBookFixture Fixture;
	Fixture.OpenNumberedBook(2);
	UWidgetTree* Tree = Fixture.Window->WidgetTree.Get();
	if (!TestNotNull(TEXT("the book has its tree"), Tree))
	{
		return false;
	}
	const UAcUiPage* Page = Cast<UAcUiPage>(Tree->FindWidget(TEXT("BookPage")));
	const UTextBlock* Text = Cast<UTextBlock>(Tree->FindWidget(TEXT("BookPageText")));
	if (!TestNotNull(TEXT("the book's page"), Page) || !TestNotNull(TEXT("the page's words"), Text))
	{
		return false;
	}

	using AcTextStyle::PaletteColor;
	using AcTextStyle::EAcPaletteRole;
	const auto ExpectParchment = [this, Page, Text](const FString& Theme)
	{
		TestEqual(Theme + TEXT(": the sheet ground is the document's"), PaletteColor(EAcPaletteRole::SheetGround, false),
			PaletteColor(EAcPaletteRole::DocumentGround, false));
		TestEqual(Theme + TEXT(": the sheet ink is the document's"), PaletteColor(EAcPaletteRole::SheetInk, false),
			PaletteColor(EAcPaletteRole::DocumentInk, false));
		TestEqual(Theme + TEXT(": the page's words are document ink"), Text->GetColorAndOpacity().GetSpecifiedColor(),
			PaletteColor(EAcPaletteRole::DocumentInk, false));
		if (const FSlateBrush* Parchment = AcUiClassicArt::FindParchment())
		{
			TestTrue(Theme + TEXT(": the page draws the parchment"),
				Page->Background.GetResourceObject() == Parchment->GetResourceObject());
		}
		else
		{
			TestEqual(Theme + TEXT(": the page's ground is the document's"),
				Page->Background.TintColor.GetSpecifiedColor(), PaletteColor(EAcPaletteRole::DocumentGround, false));
		}
	};
	ExpectParchment(TEXT("Mattekar"));

	AcUiPresentation::SetUiStyleOverride(EAcUiStyle::Acui);
	AcUiTheme::Reload();
	const FAcUiResolvedTheme& Theme = AcUiTheme::Get();
	const FLinearColor Inset = Theme.Get(TEXT("color.panelInset"), false);
	const FLinearColor Ink = Theme.Get(TEXT("color.text"), false);
	TestEqual(TEXT("ACUI: the sheet ground is the window's inset"), PaletteColor(EAcPaletteRole::SheetGround, false),
		Inset);
	TestEqual(TEXT("ACUI: the sheet ink is the window's text"), PaletteColor(EAcPaletteRole::SheetInk, false), Ink);
	TestNotEqual(TEXT("ACUI: the document keeps its own ground"), PaletteColor(EAcPaletteRole::DocumentGround, false),
		Inset);
	TestEqual(TEXT("ACUI: the page stands on the inset"), Page->Background.TintColor.GetSpecifiedColor(), Inset);
	TestEqual(TEXT("ACUI: the page's words are the window's text"), Text->GetColorAndOpacity().GetSpecifiedColor(),
		Ink);

	AcUiPresentation::SetUiStyleOverride(EAcUiStyle::Classic);
	AcUiTheme::Reload();
	ExpectParchment(TEXT("Classic"));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
