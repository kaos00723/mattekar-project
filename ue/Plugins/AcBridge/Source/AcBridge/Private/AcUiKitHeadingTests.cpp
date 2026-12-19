#include "Kit/AcUiKitHeading.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcUiPresentation.h"
#include "AcUiTheme.h"
#include "Kit/AcUiHeadingLine.h"

#include "Blueprint/WidgetTree.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "HAL/IConsoleManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

// #8689: ACUI's group heading (marker, title, line) is offered only by a skin with its pieces; Mattekar and Classic
// keep their own headings. The row Make builds hands back its title, which FindTitle finds again for a kept row.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcUiKitHeadingThemeTest,
	"Mattekar.UI.Kit.Heading.Theme",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcUiKitHeadingThemeTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	IConsoleVariable* SkinVariable = IConsoleManager::Get().FindConsoleVariable(TEXT("ac.Ui.Skin"));
	IConsoleVariable* Forced = IConsoleManager::Get().FindConsoleVariable(TEXT("ac.Ui.Style"));
	IConsoleVariable* Acui = IConsoleManager::Get().FindConsoleVariable(TEXT("ac.Ui.Acui"));
	if (!TestNotNull(TEXT("ac.Ui.Skin exists"), SkinVariable) || !TestNotNull(TEXT("ac.Ui.Style exists"), Forced) ||
		!TestNotNull(TEXT("ac.Ui.Acui exists"), Acui))
	{
		return false;
	}
	const FString SkinBefore = SkinVariable->GetString();
	const int32 ForcedBefore = Forced->GetInt();
	const int32 AcuiBefore = Acui->GetInt();
	const auto SetByOf = [](const IConsoleVariable& Variable)
	{
		return static_cast<EConsoleVariableFlags>(Variable.GetFlags() & ECVF_SetByMask);
	};
	const EConsoleVariableFlags SkinSetBy = SetByOf(*SkinVariable);
	const EConsoleVariableFlags ForcedSetBy = SetByOf(*Forced);
	const EConsoleVariableFlags AcuiSetBy = SetByOf(*Acui);
	const TOptional<EAcUiStyle> OverrideBefore = AcUiPresentation::GetUiStyleOverride();
	ON_SCOPE_EXIT
	{
		Forced->Set(ForcedBefore, ForcedSetBy);
		Acui->Set(AcuiBefore, AcuiSetBy);
		SkinVariable->Set(*SkinBefore, SkinSetBy);
		AcUiPresentation::SetUiStyleOverride(OverrideBefore);
		AcUiTheme::Reload();
	};
	Forced->Set(-1, ForcedSetBy);
	Acui->Set(1, AcuiSetBy);
	SkinVariable->Set(TEXT(""), SkinSetBy);

	AcUiPresentation::SetUiStyleOverride(EAcUiStyle::Acui);
	AcUiTheme::Reload();
	if (!TestTrue(TEXT("ACUI's skin has the heading pieces"), AcUiKitHeading::IsSkinned()))
	{
		return false;
	}
	UWidgetTree* Tree = NewObject<UWidgetTree>();
	UTextBlock* Title = nullptr;
	const FText Words = FText::FromString(TEXT("Trained"));
	UHorizontalBox* Row = AcUiKitHeading::Make(*Tree, TEXT("HeadingRow"), Words, Title);
	if (!TestNotNull(TEXT("the row is built"), Row) || !TestNotNull(TEXT("with its title"), Title))
	{
		return false;
	}
	TestEqual(TEXT("marker, title and line"), Row->GetChildrenCount(), 3);
	TestEqual(TEXT("the title shows the words"), Title->GetText().ToString(), Words.ToString());
	TestTrue(TEXT("FindTitle finds the same title"), AcUiKitHeading::FindTitle(*Row) == Title);

	// A heading built once (Vendor's "For Sale" ahead of its filter) is dressed in place and follows the theme.
	UHorizontalBox* Dressed = Tree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("DressedRow"));
	UTextBlock* DressedTitle = Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("DressedTitle"));
	UTextBlock* Trailing = Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("DressedTrailing"));
	Cast<UHorizontalBoxSlot>(Dressed->AddChild(DressedTitle))->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	Dressed->AddChild(Trailing);
	AcUiKitHeading::Dress(*Tree, *Dressed, *DressedTitle);
	if (!TestEqual(TEXT("marker, title, line, then the row's own control"), Dressed->GetChildrenCount(), 4))
	{
		return false;
	}
	const UWidget* DressedMarker = Dressed->GetChildAt(0);
	const UWidget* DressedLine = Dressed->GetChildAt(2);
	TestTrue(TEXT("the title stays between them"), Dressed->GetChildAt(1) == DressedTitle);
	TestTrue(TEXT("the row's own control stays last"), Dressed->GetChildAt(3) == Trailing);
	const auto TitleRule = [DressedTitle]()
	{
		return Cast<UHorizontalBoxSlot>(DressedTitle->Slot)->GetSize().SizeRule;
	};
	TestEqual(TEXT("under ACUI the marker shows"), DressedMarker->GetVisibility(), ESlateVisibility::HitTestInvisible);
	TestEqual(TEXT("and the line"), DressedLine->GetVisibility(), ESlateVisibility::HitTestInvisible);
	TestTrue(TEXT("the line paints over the title's slot, taking no room"), DressedLine->IsA<UAcUiHeadingLine>());
	TestEqual(TEXT("so the title keeps its fill (a long name wraps)"), TitleRule(), ESlateSizeRule::Fill);
	TestEqual(TEXT("the pieces are named after the row"), DressedMarker->GetName(), FString(TEXT("DressedRowMarker")));

	// ACUI's own marker box, from a row dressed under it.
	const USizeBox* AcuiMarker = Cast<USizeBox>(DressedMarker);
	if (!TestNotNull(TEXT("the marker is sized"), AcuiMarker))
	{
		return false;
	}
	const FVector2D AcuiMarkerSize(AcuiMarker->GetWidthOverride(), AcuiMarker->GetHeightOverride());

	AcUiPresentation::SetUiStyleOverride(EAcUiStyle::Mattekar);
	AcUiTheme::Reload();
	TestFalse(TEXT("Mattekar keeps its own headings"), AcUiKitHeading::IsSkinned());
	TestEqual(TEXT("a theme switch collapses the marker"), DressedMarker->GetVisibility(), ESlateVisibility::Collapsed);
	TestEqual(TEXT("and the line"), DressedLine->GetVisibility(), ESlateVisibility::Collapsed);
	TestEqual(TEXT("and the title still fills its row"), TitleRule(), ESlateSizeRule::Fill);

	// A row dressed under Mattekar takes ACUI's marker box when the theme switches to ACUI.
	UHorizontalBox* Late = Tree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("LateRow"));
	UTextBlock* LateTitle = Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("LateTitle"));
	Cast<UHorizontalBoxSlot>(Late->AddChild(LateTitle))->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	AcUiKitHeading::Dress(*Tree, *Late, *LateTitle);
	const USizeBox* LateMarker = Cast<USizeBox>(Late->GetChildAt(0));
	if (!TestNotNull(TEXT("the late row has its marker"), LateMarker))
	{
		return false;
	}
	TestEqual(TEXT("dressed under Mattekar, its marker is collapsed"), LateMarker->GetVisibility(),
		ESlateVisibility::Collapsed);

	AcUiPresentation::SetUiStyleOverride(EAcUiStyle::Classic);
	AcUiTheme::Reload();
	TestFalse(TEXT("and so does Classic"), AcUiKitHeading::IsSkinned());

	AcUiPresentation::SetUiStyleOverride(EAcUiStyle::Acui);
	AcUiTheme::Reload();
	TestEqual(TEXT("back under ACUI the marker shows again"), DressedMarker->GetVisibility(),
		ESlateVisibility::HitTestInvisible);
	TestEqual(TEXT("the late row's marker takes ACUI's box"),
		FVector2D(LateMarker->GetWidthOverride(), LateMarker->GetHeightOverride()), AcuiMarkerSize);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
