#include "Kit/AcUiKitSkin.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcBarberWidget.h"
#include "AcChat.h"
#include "AcChatSettingsWidget.h"
#include "AcHudLayoutTestViewport.h"
#include "AcLobbyScreen.h"
#include "AcMusicLabWidget.h"
#include "AcPreWorldScreen.h"
#include "AcPreWorldScreenTestFixture.h"
#include "AcSettingsWidget.h"
#include "AcSettingsWidgetTestAccess.h"
#include "AcTargetHud.h"
#include "AcUiPresentation.h"
#include "AcUiTheme.h"
#include "Kit/AcUiButton.h"
#include "Kit/AcUiDropdown.h"
#include "Kit/AcUiKitMetrics.h"
#include "Kit/AcUiKitStyle.h"
#include "Kit/AcUiSkinScrollBar.h"
#include "Kit/AcUiTextArea.h"
#include "Kit/AcUiTextWrap.h"

#include "Blueprint/WidgetTree.h"
#include "Components/ScrollBox.h"
#include "Components/VerticalBoxSlot.h"
#include "HAL/IConsoleManager.h"
#include "Input/Events.h"
#include "InputCoreTypes.h"
#include "Layout/ArrangedChildren.h"
#include "Layout/Geometry.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateTypes.h"
#include "UObject/Package.h"
#include "Widgets/Layout/SScrollBar.h"

// #8689: a control's pointer state maps to the skin's state names in each family's vocabulary, and its role and size
// to a family: the strongest interaction wins, a press is "held" where the family says so, and a short plated button
// takes its low piece.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcUiKitSkinStateTest, "Mattekar.UI.Kit.Skin.States",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcUiKitSkinStateTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace AcUiKitSkin;
	TestTrue(TEXT("disabled beats a press"), GetInteraction(false, true, true) == EInteraction::Disabled);
	TestTrue(TEXT("a press beats a hover"), GetInteraction(true, true, true) == EInteraction::Pressed);
	TestTrue(TEXT("a hover"), GetInteraction(true, false, true) == EInteraction::Hover);
	TestTrue(TEXT("at rest"), GetInteraction(true, false, false) == EInteraction::Ready);

	TestEqual(TEXT("a button's press"), PressState(EInteraction::Pressed), FName(TEXT("pressed")));
	TestEqual(TEXT("a held family's press"), HeldState(EInteraction::Pressed), FName(TEXT("held")));
	TestEqual(TEXT("at rest is ready"), HeldState(EInteraction::Ready), FName(TEXT("ready")));
	TestEqual(TEXT("a check box held while on"), OnOffState(true, EInteraction::Pressed), FName(TEXT("on_held")));
	TestEqual(TEXT("a check box hovered while off"), OnOffState(false, EInteraction::Hover), FName(TEXT("off_hover")));
	TestEqual(TEXT("a disabled check box keeps its value"), OnOffState(true, EInteraction::Disabled),
		FName(TEXT("disabled_on")));
	TestEqual(TEXT("an unlit gem's press is held"), GemState(false, EInteraction::Pressed), FName(TEXT("held")));
	TestEqual(TEXT("a lit gem hovered"), GemState(true, EInteraction::Hover), FName(TEXT("on_hover")));
	TestEqual(TEXT("a disabled gem"), GemState(true, EInteraction::Disabled), FName(TEXT("disabled")));
	TestEqual(TEXT("a sign over a lit gem"), SignState(true), FName(TEXT("on")));

	TestEqual(TEXT("primary is red"), ButtonFamily(EAcUiButtonRole::Primary, 32.0f), FName(TEXT("button_red")));
	TestEqual(TEXT("destructive is red"), ButtonFamily(EAcUiButtonRole::Destructive, 32.0f), FName(TEXT("button_red")));
	TestEqual(TEXT("secondary is grey"), ButtonFamily(EAcUiButtonRole::Secondary, 32.0f), FName(TEXT("button_grey")));
	TestEqual(TEXT("a short button is low"), ButtonFamily(EAcUiButtonRole::Secondary, 24.0f),
		FName(TEXT("button_grey_low")));
	TestEqual(TEXT("an unknown height is full"), ButtonFamily(EAcUiButtonRole::Primary, 0.0f), FName(TEXT("button_red")));
	TestTrue(TEXT("an icon button has no plate"), ButtonFamily(EAcUiButtonRole::Icon, 32.0f).IsNone());
	TestEqual(TEXT("a large gem"), GemFamily(38.0f), FName(TEXT("gem")));
	TestEqual(TEXT("a small gem"), GemFamily(28.0f), FName(TEXT("gem_sm")));
	TestEqual(TEXT("a tiny gem"), GemFamily(20.0f), FName(TEXT("gem_xs")));
	TestEqual(TEXT("a toggle"), CheckFamily(EAcUiCheckBoxLook::Toggle), FName(TEXT("toggle")));
	return true;
}

// #8689: under ACUI's skin every family the kit asks for is there (so no control silently keeps its token drawing),
// and under Mattekar's and Classic's themes none is, so those draw exactly as before. A plated button follows: its
// style plates draw nothing while the skin paints it, and keep their rounded box otherwise.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcUiKitSkinFallbackTest, "Mattekar.UI.Kit.Skin.Fallback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcUiKitSkinFallbackTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	IConsoleVariable* SkinVariable = IConsoleManager::Get().FindConsoleVariable(TEXT("ac.Ui.Skin"));
	if (!TestNotNull(TEXT("the skin switch exists"), SkinVariable))
	{
		return false;
	}
	const FString SkinBefore = SkinVariable->GetString();
	const TOptional<EAcUiStyle> OverrideBefore = AcUiPresentation::GetUiStyleOverride();
	// A developer's forced theme (ac.Ui.Style) would win over the override below: the test chooses its own.
	IConsoleVariable* Forced = IConsoleManager::Get().FindConsoleVariable(TEXT("ac.Ui.Style"));
	const int32 ForcedBefore = Forced ? Forced->GetInt() : -1;
	if (Forced)
	{
		Forced->Set(-1, ECVF_SetByConsole);
	}
	ON_SCOPE_EXIT
	{
		if (Forced)
		{
			Forced->Set(ForcedBefore, ECVF_SetByConsole);
		}
		SkinVariable->Set(*SkinBefore, ECVF_SetByConsole);
		AcUiPresentation::SetUiStyleOverride(OverrideBefore);
		AcUiTheme::Reload();
	};
	static const TCHAR* const Families[] = {
		TEXT("button_red"), TEXT("button_red_low"), TEXT("button_grey"), TEXT("button_grey_low"),
		TEXT("gem"), TEXT("gem_sm"), TEXT("gem_xs"), TEXT("check"), TEXT("radio"), TEXT("toggle"),
		TEXT("slider_track"), TEXT("slider_handle"), TEXT("scroll_track"), TEXT("scroll_thumb"),
		TEXT("drop"), TEXT("drop_list"), TEXT("drop_row"), TEXT("input"), TEXT("input_low"),
		TEXT("stepper_field"), TEXT("stepper_up"), TEXT("stepper_down"), TEXT("winbtn"), TEXT("winbtn_close"),
		TEXT("sym_character_xs"), TEXT("sym_spells_xs"), TEXT("sym_community_xs"), TEXT("sym_world_xs"),
	};
	const auto MakePrimary = []()
	{
		UAcUiButton* Button = NewObject<UAcUiButton>(GetTransientPackage(),
			MakeUniqueObjectName(GetTransientPackage(), UAcUiButton::StaticClass(), TEXT("SkinFallback")));
		Button->SetRole(EAcUiButtonRole::Primary);
		return Button;
	};

	SkinVariable->Set(TEXT(""), ECVF_SetByConsole);
	for (const EAcUiStyle Style : {EAcUiStyle::Mattekar, EAcUiStyle::Classic})
	{
		AcUiPresentation::SetUiStyleOverride(Style);
		AcUiTheme::Reload();
		for (const TCHAR* Family : Families)
		{
			TestFalse(FString::Printf(TEXT("%s is not drawn from a skin under style %d"), Family,
				static_cast<int32>(Style)), AcUiKitSkin::HasFamily(Family));
		}
		const UAcUiButton* Button = MakePrimary();
		TestFalse(TEXT("a primary button keeps its own drawing"), Button->IsSkinDrawn());
		TestTrue(TEXT("so its plate draws"),
			Button->GetStyle().Normal.DrawAs.GetValue() != ESlateBrushDrawType::NoDrawType);
	}

	SkinVariable->Set(TEXT("acui"), ECVF_SetByConsole);
	AcUiPresentation::SetUiStyleOverride(EAcUiStyle::Mattekar);
	AcUiTheme::Reload();
	if (!AcUiKitSkin::HasFamily(TEXT("button_red")))
	{
		AddWarning(TEXT("ACUI's kit is not imported here: its family checks are skipped"));
		return true;
	}
	for (const TCHAR* Family : Families)
	{
		TestTrue(FString::Printf(TEXT("ACUI has %s"), Family), AcUiKitSkin::HasFamily(Family));
	}
	const UAcUiButton* Button = MakePrimary();
	TestTrue(TEXT("a primary button is drawn from the skin"), Button->IsSkinDrawn());
	TestTrue(TEXT("so its own plate draws nothing"),
		Button->GetStyle().Normal.DrawAs.GetValue() == ESlateBrushDrawType::NoDrawType);

	// A dropdown refreshes from its current style: leaving ACUI must bring back the token arrow the skin hid.
	const FComboBoxStyle& Engine = FCoreStyle::Get().GetWidgetStyle<FComboBoxStyle>(TEXT("ComboBox"));
	const FComboBoxStyle Skinned = AcUiKitStyle::MakeDropdownStyle(Engine, false);
	TestTrue(TEXT("under ACUI the face carries the arrow"),
		Skinned.ComboButtonStyle.DownArrowImage.DrawAs.GetValue() == ESlateBrushDrawType::NoDrawType);
	SkinVariable->Set(TEXT(""), ECVF_SetByConsole);
	AcUiTheme::Reload();
	const FComboBoxStyle Restored = AcUiKitStyle::MakeDropdownStyle(Skinned, false);
	TestTrue(TEXT("after ACUI the token arrow draws again"),
		Restored.ComboButtonStyle.DownArrowImage.DrawAs.GetValue() == ESlateBrushDrawType::Image);
	return true;
}

// #8689: under ACUI a panel's scroll box is fitted with the skin's painter (its style slots draw nothing, at the
// skin's width); under Mattekar's theme and on a vellum page it keeps the kit's bar and nothing is fitted.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcUiKitSkinScrollBarTest, "Mattekar.UI.Kit.Skin.ScrollBar",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcUiKitSkinScrollBarTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	IConsoleVariable* SkinVariable = IConsoleManager::Get().FindConsoleVariable(TEXT("ac.Ui.Skin"));
	if (!TestNotNull(TEXT("the skin switch exists"), SkinVariable))
	{
		return false;
	}
	const FString SkinBefore = SkinVariable->GetString();
	const TOptional<EAcUiStyle> OverrideBefore = AcUiPresentation::GetUiStyleOverride();
	IConsoleVariable* Forced = IConsoleManager::Get().FindConsoleVariable(TEXT("ac.Ui.Style"));
	const int32 ForcedBefore = Forced ? Forced->GetInt() : -1;
	if (Forced)
	{
		Forced->Set(-1, ECVF_SetByConsole);
	}
	ON_SCOPE_EXIT
	{
		if (Forced)
		{
			Forced->Set(ForcedBefore, ECVF_SetByConsole);
		}
		SkinVariable->Set(*SkinBefore, ECVF_SetByConsole);
		AcUiPresentation::SetUiStyleOverride(OverrideBefore);
		AcUiTheme::Reload();
	};
	const auto MakeBuiltBox = []()
	{
		UScrollBox* Box = NewObject<UScrollBox>(GetTransientPackage(),
			MakeUniqueObjectName(GetTransientPackage(), UScrollBox::StaticClass(), TEXT("SkinScrollBar")));
		Box->TakeWidget();
		return Box;
	};

	SkinVariable->Set(TEXT(""), ECVF_SetByConsole);
	AcUiPresentation::SetUiStyleOverride(EAcUiStyle::Mattekar);
	AcUiTheme::Reload();
	UScrollBox* Plain = MakeBuiltBox();
	AcUiKitStyle::ApplyScrollBar(*Plain, false, EAcUiSurface::Panel, EAcUiScrollLook::Chain);
	TestFalse(TEXT("without a skin nothing is fitted"), AcUiSkinScrollBar::IsFitted(*Plain));
	TestEqual(TEXT("and the bar keeps the kit's width"), Plain->GetScrollbarThickness().X,
		static_cast<double>(AcUiKitStyle::ScrollBarThickness()));

	SkinVariable->Set(TEXT("acui"), ECVF_SetByConsole);
	AcUiTheme::Reload();
	if (!AcUiSkinScrollBar::HasPieces(EAcUiScrollLook::Standard) || !AcUiSkinScrollBar::HasPieces(EAcUiScrollLook::Chain))
	{
		AddWarning(TEXT("ACUI's kit is not imported here: its scroll bar checks are skipped"));
		return true;
	}
	UScrollBox* Chain = MakeBuiltBox();
	AcUiKitStyle::ApplyScrollBar(*Chain, false, EAcUiSurface::Panel, EAcUiScrollLook::Chain);
	TestTrue(TEXT("under ACUI a panel's bar is fitted with the painter"), AcUiSkinScrollBar::IsFitted(*Chain));
	TestTrue(TEXT("so its thumb slot draws nothing"),
		Chain->GetWidgetBarStyle().NormalThumbImage.DrawAs.GetValue() == ESlateBrushDrawType::NoDrawType);
	TestEqual(TEXT("at the skin's width"), Chain->GetScrollbarThickness().X,
		static_cast<double>(AcUiKitStyle::ScrollBarThickness()));
	AcUiKitStyle::ApplyScrollBar(*Chain, false, EAcUiSurface::Panel, EAcUiScrollLook::Chain);
	TestTrue(TEXT("a refresh keeps the one painter"), AcUiSkinScrollBar::IsFitted(*Chain));

	UScrollBox* Page = MakeBuiltBox();
	AcUiKitStyle::ApplyScrollBar(*Page, false, EAcUiSurface::Vellum);
	TestFalse(TEXT("a vellum page keeps its ink bar"), AcUiSkinScrollBar::IsFitted(*Page));
	return true;
}

// #8714: a panel text area's internal scroll bars carry the skin painter (standard by default, chain for an
// inscription) at the skin's thickness, while vellum pages and non-skinned themes keep their own bar and restore
// SMultiLineEditableTextBox's default thickness on a live theme change.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcUiKitSkinTextAreaScrollBarTest, "Mattekar.UI.Kit.Skin.TextAreaScrollBar",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcUiKitSkinTextAreaScrollBarTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	IConsoleVariable* SkinVariable = IConsoleManager::Get().FindConsoleVariable(TEXT("ac.Ui.Skin"));
	if (!TestNotNull(TEXT("the skin switch exists"), SkinVariable))
	{
		return false;
	}
	const FString SkinBefore = SkinVariable->GetString();
	const TOptional<EAcUiStyle> OverrideBefore = AcUiPresentation::GetUiStyleOverride();
	IConsoleVariable* Forced = IConsoleManager::Get().FindConsoleVariable(TEXT("ac.Ui.Style"));
	const int32 ForcedBefore = Forced ? Forced->GetInt() : -1;
	if (Forced)
	{
		Forced->Set(-1, ECVF_SetByConsole);
	}
	ON_SCOPE_EXIT
	{
		if (Forced)
		{
			Forced->Set(ForcedBefore, ECVF_SetByConsole);
		}
		SkinVariable->Set(*SkinBefore, ECVF_SetByConsole);
		AcUiPresentation::SetUiStyleOverride(OverrideBefore);
		AcUiTheme::Reload();
	};

	SkinVariable->Set(TEXT(""), ECVF_SetByConsole);
	AcUiPresentation::SetUiStyleOverride(EAcUiStyle::Mattekar);
	AcUiTheme::Reload();

	UAcUiTextArea* Area = NewObject<UAcUiTextArea>(GetTransientPackage(),
		MakeUniqueObjectName(GetTransientPackage(), UAcUiTextArea::StaticClass(), TEXT("SkinTextArea")));
	Area->TakeWidget();
	TestFalse(TEXT("without a skin the text area bar is not fitted"), Area->IsScrollBarSkinFitted());
	TestTrue(TEXT("and its thumb style draws"),
		Area->WidgetStyle.ScrollBarStyle.NormalThumbImage.DrawAs.GetValue() != ESlateBrushDrawType::NoDrawType);

	SkinVariable->Set(TEXT("acui"), ECVF_SetByConsole);
	AcUiTheme::Reload();
	if (!AcUiSkinScrollBar::HasPieces(EAcUiScrollLook::Standard) || !AcUiSkinScrollBar::HasPieces(EAcUiScrollLook::Chain))
	{
		AddWarning(TEXT("ACUI's kit is not imported here: text area scroll bar checks are skipped"));
		return true;
	}
	TestTrue(TEXT("switching to ACUI fits the text area's bar"), Area->IsScrollBarSkinFitted());
	TestTrue(TEXT("its thumb style draws nothing while the painter paints it"),
		Area->WidgetStyle.ScrollBarStyle.NormalThumbImage.DrawAs.GetValue() == ESlateBrushDrawType::NoDrawType);
	const TSharedPtr<SWidget> SlateArea = Area->GetCachedWidget();
	TestTrue(TEXT("default look is Standard"),
		SlateArea.IsValid() && AcUiSkinScrollBar::GetFittedLookUnder(SlateArea.ToSharedRef()) == EAcUiScrollLook::Standard);

	Area->SetUseChainScrollBar(true);
	TestTrue(TEXT("inscription look switches to Chain"),
		SlateArea.IsValid() && AcUiSkinScrollBar::GetFittedLookUnder(SlateArea.ToSharedRef()) == EAcUiScrollLook::Chain);

	Area->SetSurface(EAcUiSurface::Vellum);
	TestFalse(TEXT("vellum surface silences the skin painter"), Area->IsScrollBarSkinFitted());
	TestTrue(TEXT("vellum surface restores its ink thumb"),
		Area->WidgetStyle.ScrollBarStyle.NormalThumbImage.DrawAs.GetValue() != ESlateBrushDrawType::NoDrawType);

	Area->SetSurface(EAcUiSurface::Panel);
	TestTrue(TEXT("returning to panel re-enables the skin painter"), Area->IsScrollBarSkinFitted());

	SkinVariable->Set(TEXT(""), ECVF_SetByConsole);
	AcUiTheme::Reload();
	TestFalse(TEXT("leaving ACUI silences the text area painter"), Area->IsScrollBarSkinFitted());
	TestTrue(TEXT("leaving ACUI restores the kit thumb brush"),
		Area->WidgetStyle.ScrollBarStyle.NormalThumbImage.DrawAs.GetValue() != ESlateBrushDrawType::NoDrawType);
	return true;
}

// #8714: a dropdown's open list draws drop_list at density with glow (MenuBorderBrush NoDrawType, padding 2) and fits
// AcUiSkinScrollBar onto its internal SScrollBar; Mattekar and Classic keep their own border and scroll bar.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcUiKitSkinDropdownListTest, "Mattekar.UI.Kit.Skin.DropdownList",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcUiKitSkinDropdownListTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	IConsoleVariable* SkinVariable = IConsoleManager::Get().FindConsoleVariable(TEXT("ac.Ui.Skin"));
	if (!TestNotNull(TEXT("the skin switch exists"), SkinVariable))
	{
		return false;
	}
	const FString SkinBefore = SkinVariable->GetString();
	const TOptional<EAcUiStyle> OverrideBefore = AcUiPresentation::GetUiStyleOverride();
	IConsoleVariable* Forced = IConsoleManager::Get().FindConsoleVariable(TEXT("ac.Ui.Style"));
	const int32 ForcedBefore = Forced ? Forced->GetInt() : -1;
	if (Forced)
	{
		Forced->Set(-1, ECVF_SetByConsole);
	}
	ON_SCOPE_EXIT
	{
		if (Forced)
		{
			Forced->Set(ForcedBefore, ECVF_SetByConsole);
		}
		SkinVariable->Set(*SkinBefore, ECVF_SetByConsole);
		AcUiPresentation::SetUiStyleOverride(OverrideBefore);
		AcUiTheme::Reload();
	};

	SkinVariable->Set(TEXT(""), ECVF_SetByConsole);
	AcUiPresentation::SetUiStyleOverride(EAcUiStyle::Mattekar);
	AcUiTheme::Reload();

	UAcUiDropdown* Dropdown = NewObject<UAcUiDropdown>(GetTransientPackage(),
		MakeUniqueObjectName(GetTransientPackage(), UAcUiDropdown::StaticClass(), TEXT("SkinDropdown")));
	Dropdown->SetOptions({
		{TEXT("One"), FText::FromString(TEXT("One"))},
		{TEXT("Two"), FText::FromString(TEXT("Two"))},
	});
	Dropdown->TakeWidget();
	TestFalse(TEXT("without a skin the dropdown scroll bar is not fitted"), Dropdown->IsListScrollBarFitted());
	TestFalse(TEXT("without a skin the dropdown list frame is not skin-painted"), Dropdown->IsListFrameSkinPainted());
	TestTrue(TEXT("without a skin the dropdown's item panels clip to bounds"), Dropdown->AreListItemsClipped());
	TestTrue(TEXT("without a skin MenuBorderBrush draws"),
		Dropdown->GetWidgetStyle().ComboButtonStyle.MenuBorderBrush.DrawAs.GetValue() != ESlateBrushDrawType::NoDrawType);
	TestTrue(TEXT("without a skin the list scroll bar thumb draws"),
		Dropdown->GetScrollBarStyle().NormalThumbImage.DrawAs.GetValue() != ESlateBrushDrawType::NoDrawType);

	SkinVariable->Set(TEXT("acui"), ECVF_SetByConsole);
	AcUiTheme::Reload();
	if (!AcUiSkinScrollBar::HasPieces(EAcUiScrollLook::Standard) || !AcUiKitSkin::HasFamily(AcUiKitStyle::DropdownFaceFamily))
	{
		AddWarning(TEXT("ACUI's kit is not imported here: dropdown list checks are skipped"));
		return true;
	}
	TestTrue(TEXT("under ACUI the dropdown list frame is painted from drop_list"), Dropdown->IsListFrameSkinPainted());
	TestTrue(TEXT("under ACUI the dropdown's item panels still clip scrolled rows to bounds"),
		Dropdown->AreListItemsClipped());
	TestEqual(TEXT("open list padding stays at DropdownMenuPadding"),
		Dropdown->GetWidgetStyle().ComboButtonStyle.MenuBorderPadding,
		FMargin(AcUiKitMetrics::DropdownMenuPadding));
	TestTrue(TEXT("under ACUI the dropdown list scroll bar is fitted"), Dropdown->IsListScrollBarFitted());
	TestTrue(TEXT("its thumb style draws nothing while the painter paints it"),
		Dropdown->GetScrollBarStyle().NormalThumbImage.DrawAs.GetValue() == ESlateBrushDrawType::NoDrawType);
	TestEqual(TEXT("its style thickness matches the skin"),
		Dropdown->GetScrollBarStyle().Thickness, AcUiKitStyle::ScrollBarThickness());

	SkinVariable->Set(TEXT(""), ECVF_SetByConsole);
	AcUiTheme::Reload();
	TestFalse(TEXT("leaving ACUI silences the dropdown list scroll bar"), Dropdown->IsListScrollBarFitted());
	TestFalse(TEXT("leaving ACUI stops skin-painting the list frame"), Dropdown->IsListFrameSkinPainted());
	TestTrue(TEXT("leaving ACUI keeps the dropdown's item panels clipped to bounds"), Dropdown->AreListItemsClipped());
	TestTrue(TEXT("leaving ACUI restores MenuBorderBrush"),
		Dropdown->GetWidgetStyle().ComboButtonStyle.MenuBorderBrush.DrawAs.GetValue() != ESlateBrushDrawType::NoDrawType);
	TestTrue(TEXT("leaving ACUI restores the kit scroll bar thumb"),
		Dropdown->GetScrollBarStyle().NormalThumbImage.DrawAs.GetValue() != ESlateBrushDrawType::NoDrawType);
	return true;
}

// #8714: Chat (chain), Settings and Credits (standard, keeping row wrap reservation), and Target Details (chain) wear
// the skin painter under ACUI and leave Mattekar and Classic untouched.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcUiKitSkinWindowScrollBarsTest, "Mattekar.UI.Kit.Skin.WindowScrollBars",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcUiKitSkinWindowScrollBarsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	IConsoleVariable* SkinVariable = IConsoleManager::Get().FindConsoleVariable(TEXT("ac.Ui.Skin"));
	if (!TestNotNull(TEXT("the skin switch exists"), SkinVariable))
	{
		return false;
	}
	const FString SkinBefore = SkinVariable->GetString();
	const TOptional<EAcUiStyle> OverrideBefore = AcUiPresentation::GetUiStyleOverride();
	IConsoleVariable* Forced = IConsoleManager::Get().FindConsoleVariable(TEXT("ac.Ui.Style"));
	const int32 ForcedBefore = Forced ? Forced->GetInt() : -1;
	if (Forced)
	{
		Forced->Set(-1, ECVF_SetByConsole);
	}
	FHudLayoutTestViewport Viewport;
	ON_SCOPE_EXIT
	{
		if (Forced)
		{
			Forced->Set(ForcedBefore, ECVF_SetByConsole);
		}
		SkinVariable->Set(*SkinBefore, ECVF_SetByConsole);
		AcUiPresentation::SetUiStyleOverride(OverrideBefore);
		AcUiTheme::Reload();
	};

	SkinVariable->Set(TEXT(""), ECVF_SetByConsole);
	AcUiPresentation::SetUiStyleOverride(EAcUiStyle::Mattekar);
	AcUiTheme::Reload();

	UAcChatWidget* Chat = CreateWidget<UAcChatWidget>(Viewport.World);
	UAcTargetHudWidget* Target = CreateWidget<UAcTargetHudWidget>(Viewport.World);
	UAcSettingsWidget* Settings = CreateWidget<UAcSettingsWidget>(Viewport.World);
	if (!TestNotNull(TEXT("chat created"), Chat) || !TestNotNull(TEXT("target created"), Target) ||
		!TestNotNull(TEXT("settings created"), Settings))
	{
		return false;
	}
	ON_SCOPE_EXIT
	{
		Chat->RemoveFromParent();
		Target->RemoveFromParent();
		Settings->RemoveFromParent();
	};
	FAcSettingsWidgetTestAccess::Initialize(*Settings);
	Settings->ShowSettings(true, TEXT("Interface"));
	Chat->AddToViewport();
	Target->AddToViewport();
	Settings->AddToViewport();

	UScrollBox* ChatScroll = Cast<UScrollBox>(Chat->WidgetTree->FindWidget(TEXT("ChatScroll")));
	UScrollBox* TargetScroll = Cast<UScrollBox>(Target->WidgetTree->FindWidget(TEXT("TargetDetailsScroll")));
	UScrollBox* SettingsScroll = Cast<UScrollBox>(Settings->WidgetTree->FindWidget(TEXT("SettingsScroll")));
	UScrollBox* CreditsScroll = Cast<UScrollBox>(Settings->WidgetTree->FindWidget(TEXT("CreditsScroll")));
	if (!TestNotNull(TEXT("ChatScroll exists"), ChatScroll) ||
		!TestNotNull(TEXT("TargetDetailsScroll exists"), TargetScroll) ||
		!TestNotNull(TEXT("SettingsScroll exists"), SettingsScroll) ||
		!TestNotNull(TEXT("CreditsScroll exists"), CreditsScroll))
	{
		return false;
	}

	const double DefaultThickness = GetDefault<UScrollBox>()->GetScrollbarThickness().X;
	TestFalse(TEXT("Mattekar ChatScroll is not skin-fitted"), AcUiSkinScrollBar::IsFitted(*ChatScroll));
	TestFalse(TEXT("Mattekar TargetDetailsScroll is not skin-fitted"), AcUiSkinScrollBar::IsFitted(*TargetScroll));
	TestFalse(TEXT("Mattekar SettingsScroll is not skin-fitted"), AcUiSkinScrollBar::IsFitted(*SettingsScroll));
	TestFalse(TEXT("Mattekar CreditsScroll is not skin-fitted"), AcUiSkinScrollBar::IsFitted(*CreditsScroll));
	TestEqual(TEXT("Mattekar SettingsScroll keeps default thickness"), SettingsScroll->GetScrollbarThickness().X,
		DefaultThickness);

	SkinVariable->Set(TEXT("acui"), ECVF_SetByConsole);
	AcUiTheme::Reload();
	if (!AcUiSkinScrollBar::HasPieces(EAcUiScrollLook::Standard) || !AcUiSkinScrollBar::HasPieces(EAcUiScrollLook::Chain))
	{
		AddWarning(TEXT("ACUI's kit is not imported here: window scroll bar checks are skipped"));
		return true;
	}
	const double SkinThickness = static_cast<double>(AcUiKitStyle::ScrollBarThickness());
	TestTrue(TEXT("ACUI ChatScroll is fitted with Chain"),
		AcUiSkinScrollBar::GetFittedLook(*ChatScroll) == EAcUiScrollLook::Chain);
	TestTrue(TEXT("ACUI TargetDetailsScroll is fitted with Chain"),
		AcUiSkinScrollBar::GetFittedLook(*TargetScroll) == EAcUiScrollLook::Chain);
	TestTrue(TEXT("ACUI SettingsScroll is fitted with Standard"),
		AcUiSkinScrollBar::GetFittedLook(*SettingsScroll) == EAcUiScrollLook::Standard);
	TestTrue(TEXT("ACUI CreditsScroll is fitted with Standard"),
		AcUiSkinScrollBar::GetFittedLook(*CreditsScroll) == EAcUiScrollLook::Standard);
	TestEqual(TEXT("ACUI SettingsScroll uses skin thickness"), SettingsScroll->GetScrollbarThickness().X, SkinThickness);
	const float AcuiReserved = AcUiTextWrap::ReserveScrollBarRoom(*SettingsScroll);
	TestTrue(TEXT("SettingsScroll reserves at least the skin bar's width"), AcuiReserved >= SkinThickness);

	SkinVariable->Set(TEXT(""), ECVF_SetByConsole);
	AcUiTheme::Reload();
	TestFalse(TEXT("leaving ACUI unfits ChatScroll"), AcUiSkinScrollBar::IsFitted(*ChatScroll));
	TestFalse(TEXT("leaving ACUI unfits TargetDetailsScroll"), AcUiSkinScrollBar::IsFitted(*TargetScroll));
	TestFalse(TEXT("leaving ACUI unfits SettingsScroll"), AcUiSkinScrollBar::IsFitted(*SettingsScroll));
	TestFalse(TEXT("leaving ACUI unfits CreditsScroll"), AcUiSkinScrollBar::IsFitted(*CreditsScroll));
	TestEqual(TEXT("leaving ACUI restores SettingsScroll thickness"), SettingsScroll->GetScrollbarThickness().X,
		DefaultThickness);
	return true;
}

// #8722: Barber, ChatSettings, MusicLab, Lobby (all four pages' lists and detail scrolls) and PreWorld
// (PreWorldRosterScroll and CreationSkillDetailScroll, leaving vellum PreWorldLoreScroll on ink) wear the Standard
// skin painter under ACUI and restore engine defaults on leave.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcUiKitSkinRemainingScrollBoxesTest, "Mattekar.UI.Kit.Skin.RemainingScrollBoxes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcUiKitSkinRemainingScrollBoxesTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	IConsoleVariable* SkinVariable = IConsoleManager::Get().FindConsoleVariable(TEXT("ac.Ui.Skin"));
	if (!TestNotNull(TEXT("the skin switch exists"), SkinVariable))
	{
		return false;
	}
	const FString SkinBefore = SkinVariable->GetString();
	const TOptional<EAcUiStyle> OverrideBefore = AcUiPresentation::GetUiStyleOverride();
	IConsoleVariable* Forced = IConsoleManager::Get().FindConsoleVariable(TEXT("ac.Ui.Style"));
	const int32 ForcedBefore = Forced ? Forced->GetInt() : -1;
	if (Forced)
	{
		Forced->Set(-1, ECVF_SetByConsole);
	}
	FHudLayoutTestViewport Viewport;
	ON_SCOPE_EXIT
	{
		if (Forced)
		{
			Forced->Set(ForcedBefore, ECVF_SetByConsole);
		}
		SkinVariable->Set(*SkinBefore, ECVF_SetByConsole);
		AcUiPresentation::SetUiStyleOverride(OverrideBefore);
		AcUiTheme::Reload();
	};

	SkinVariable->Set(TEXT(""), ECVF_SetByConsole);
	AcUiPresentation::SetUiStyleOverride(EAcUiStyle::Mattekar);
	AcUiTheme::Reload();

	UAcBarberWidget* Barber = CreateWidget<UAcBarberWidget>(Viewport.World);
	UAcChatSettingsWidget* ChatSettings = CreateWidget<UAcChatSettingsWidget>(Viewport.World);
	UAcMusicLabWidget* MusicLab = CreateWidget<UAcMusicLabWidget>(Viewport.World);
	UAcLobbyScreen* Lobby = CreateWidget<UAcLobbyScreen>(Viewport.World);
	UAcPreWorldScreen* PreWorld = CreateWidget<UAcPreWorldScreen>(Viewport.World);
	if (!TestNotNull(TEXT("barber created"), Barber) ||
		!TestNotNull(TEXT("chat settings created"), ChatSettings) ||
		!TestNotNull(TEXT("music lab created"), MusicLab) ||
		!TestNotNull(TEXT("lobby created"), Lobby) ||
		!TestNotNull(TEXT("pre-world created"), PreWorld))
	{
		return false;
	}
	ON_SCOPE_EXIT
	{
		Barber->RemoveFromParent();
		ChatSettings->RemoveFromParent();
		MusicLab->RemoveFromParent();
		Lobby->RemoveFromParent();
		PreWorld->RemoveFromParent();
	};
	Lobby->NativeOnInitialized();
	FAcPreWorldScreenTestAccess::Initialize(*PreWorld);
	Barber->AddToViewport();
	ChatSettings->AddToViewport();
	MusicLab->AddToViewport();
	Lobby->AddToViewport();
	PreWorld->AddToViewport();

	struct FNamedScroll
	{
		const TCHAR* Name;
		UScrollBox* Scroll;
	};
	TArray<FNamedScroll> SkinnedScrolls;
	const auto RequireScroll = [this, &SkinnedScrolls](UUserWidget* Owner, const TCHAR* Name) -> bool
	{
		UScrollBox* Scroll = Cast<UScrollBox>(Owner->WidgetTree->FindWidget(FName(Name)));
		if (!TestNotNull(FString::Printf(TEXT("%s exists"), Name), Scroll))
		{
			return false;
		}
		SkinnedScrolls.Add({Name, Scroll});
		return true;
	};
	const bool bAllFound =
		RequireScroll(Barber, TEXT("BarberRowsScroll")) &&
		RequireScroll(ChatSettings, TEXT("ChatSettingsKinds")) &&
		RequireScroll(ChatSettings, TEXT("ChatSettingsEditorScroll")) &&
		RequireScroll(MusicLab, TEXT("MusicLabScroll")) &&
		RequireScroll(Lobby, TEXT("LobbyPlayDetailScroll")) &&
		RequireScroll(Lobby, TEXT("LobbyPlayServers")) &&
		RequireScroll(Lobby, TEXT("LobbyBrowseDetailScroll")) &&
		RequireScroll(Lobby, TEXT("LobbyBrowseServers")) &&
		RequireScroll(Lobby, TEXT("LobbyServersDetailScroll")) &&
		RequireScroll(Lobby, TEXT("LobbyServersList")) &&
		RequireScroll(Lobby, TEXT("LobbyAccountsDetailScroll")) &&
		RequireScroll(Lobby, TEXT("LobbyAccountsList")) &&
		RequireScroll(PreWorld, TEXT("PreWorldRosterScroll")) &&
		RequireScroll(PreWorld, TEXT("CreationSkillDetailScroll"));
	UScrollBox* LoreScroll = Cast<UScrollBox>(PreWorld->WidgetTree->FindWidget(TEXT("PreWorldLoreScroll")));
	UWidget* BrowseHeader = Lobby->WidgetTree->FindWidget(TEXT("LobbyBrowseColumns"));
	if (!bAllFound || !TestNotNull(TEXT("PreWorldLoreScroll exists"), LoreScroll) ||
		!TestNotNull(TEXT("LobbyBrowseColumns exists"), BrowseHeader))
	{
		return false;
	}

	const double DefaultThickness = GetDefault<UScrollBox>()->GetScrollbarThickness().X;
	for (const FNamedScroll& Entry : SkinnedScrolls)
	{
		TestFalse(FString::Printf(TEXT("Mattekar %s is not skin-fitted"), Entry.Name),
			AcUiSkinScrollBar::IsFitted(*Entry.Scroll));
		TestEqual(FString::Printf(TEXT("Mattekar %s keeps default thickness"), Entry.Name),
			Entry.Scroll->GetScrollbarThickness().X, DefaultThickness);
	}
	TestFalse(TEXT("Mattekar PreWorldLoreScroll is not skin-fitted"), AcUiSkinScrollBar::IsFitted(*LoreScroll));

	SkinVariable->Set(TEXT("acui"), ECVF_SetByConsole);
	AcUiTheme::Reload();
	if (!AcUiSkinScrollBar::HasPieces(EAcUiScrollLook::Standard))
	{
		AddWarning(TEXT("ACUI's kit is not imported here: remaining scroll box checks are skipped"));
		return true;
	}
	const double SkinThickness = static_cast<double>(AcUiKitStyle::ScrollBarThickness());
	for (const FNamedScroll& Entry : SkinnedScrolls)
	{
		TestTrue(FString::Printf(TEXT("ACUI %s is fitted with Standard"), Entry.Name),
			AcUiSkinScrollBar::GetFittedLook(*Entry.Scroll) == EAcUiScrollLook::Standard);
		TestEqual(FString::Printf(TEXT("ACUI %s uses skin thickness"), Entry.Name),
			Entry.Scroll->GetScrollbarThickness().X, SkinThickness);
	}
	TestFalse(TEXT("ACUI PreWorldLoreScroll stays on vellum (not skin-fitted)"), AcUiSkinScrollBar::IsFitted(*LoreScroll));
	if (UVerticalBoxSlot* HeaderSlot = Cast<UVerticalBoxSlot>(BrowseHeader->Slot))
	{
		TestTrue(TEXT("ACUI LobbyBrowseColumns reserves at least the skin bar's width"),
			HeaderSlot->GetPadding().Right >= SkinThickness);
	}

	SkinVariable->Set(TEXT(""), ECVF_SetByConsole);
	AcUiTheme::Reload();
	for (const FNamedScroll& Entry : SkinnedScrolls)
	{
		TestFalse(FString::Printf(TEXT("leaving ACUI unfits %s"), Entry.Name),
			AcUiSkinScrollBar::IsFitted(*Entry.Scroll));
		TestEqual(FString::Printf(TEXT("leaving ACUI restores %s thickness"), Entry.Name),
			Entry.Scroll->GetScrollbarThickness().X, DefaultThickness);
	}
	TestFalse(TEXT("leaving ACUI keeps PreWorldLoreScroll unfitted"), AcUiSkinScrollBar::IsFitted(*LoreScroll));
	return true;
}

// #8689: fitted ACUI scroll bars arrange clickable up/down (or left/right) arrow caps around SScrollBarTrack while
// active and needed, keep desired size unchanged, step the bar when clicked, and collapse back to full-length Track
// when un-needed or inactive (Mattekar/Classic).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcUiKitSkinScrollBarCapsTest, "Mattekar.UI.Kit.Skin.ScrollBarCaps",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcUiKitSkinScrollBarCapsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	IConsoleVariable* SkinVariable = IConsoleManager::Get().FindConsoleVariable(TEXT("ac.Ui.Skin"));
	if (!TestNotNull(TEXT("the skin switch exists"), SkinVariable))
	{
		return false;
	}
	const FString SkinBefore = SkinVariable->GetString();
	const TOptional<EAcUiStyle> OverrideBefore = AcUiPresentation::GetUiStyleOverride();
	IConsoleVariable* Forced = IConsoleManager::Get().FindConsoleVariable(TEXT("ac.Ui.Style"));
	const int32 ForcedBefore = Forced ? Forced->GetInt() : -1;
	if (Forced)
	{
		Forced->Set(-1, ECVF_SetByConsole);
	}
	ON_SCOPE_EXIT
	{
		if (Forced)
		{
			Forced->Set(ForcedBefore, ECVF_SetByConsole);
		}
		SkinVariable->Set(*SkinBefore, ECVF_SetByConsole);
		AcUiPresentation::SetUiStyleOverride(OverrideBefore);
		AcUiTheme::Reload();
	};

	SkinVariable->Set(TEXT(""), ECVF_SetByConsole);
	AcUiPresentation::SetUiStyleOverride(EAcUiStyle::Mattekar);
	AcUiTheme::Reload();
	TestFalse(TEXT("Mattekar has no vertical standard cap pieces"),
		AcUiSkinScrollBar::HasCapPieces(EAcUiScrollLook::Standard, Orient_Vertical));
	TestFalse(TEXT("Mattekar has no horizontal chain cap pieces"),
		AcUiSkinScrollBar::HasCapPieces(EAcUiScrollLook::Chain, Orient_Horizontal));

	SkinVariable->Set(TEXT("acui"), ECVF_SetByConsole);
	AcUiTheme::Reload();
	if (!AcUiSkinScrollBar::HasPieces(EAcUiScrollLook::Standard) || !AcUiSkinScrollBar::HasPieces(EAcUiScrollLook::Chain))
	{
		AddWarning(TEXT("ACUI's kit is not imported here: scroll bar cap checks are skipped"));
		return true;
	}
	TestTrue(TEXT("ACUI has vertical standard caps"),
		AcUiSkinScrollBar::HasCapPieces(EAcUiScrollLook::Standard, Orient_Vertical));
	TestTrue(TEXT("ACUI has vertical chain caps"),
		AcUiSkinScrollBar::HasCapPieces(EAcUiScrollLook::Chain, Orient_Vertical));
	TestTrue(TEXT("ACUI has horizontal standard caps"),
		AcUiSkinScrollBar::HasCapPieces(EAcUiScrollLook::Standard, Orient_Horizontal));
	TestTrue(TEXT("ACUI has horizontal chain caps"),
		AcUiSkinScrollBar::HasCapPieces(EAcUiScrollLook::Chain, Orient_Horizontal));

	const auto FindDescendant = [](const TSharedRef<SWidget>& Root, FName Type) -> TSharedPtr<SWidget>
	{
		TArray<TSharedRef<SWidget>> Level{Root};
		while (!Level.IsEmpty())
		{
			TArray<TSharedRef<SWidget>> Next;
			for (const TSharedRef<SWidget>& Widget : Level)
			{
				if (Widget->GetType() == Type)
				{
					return Widget;
				}
				FChildren* Children = Widget->GetChildren();
				for (int32 Index = 0; Children && Index < Children->Num(); ++Index)
				{
					Next.Add(Children->GetChildAt(Index));
				}
			}
			Level = MoveTemp(Next);
		}
		return nullptr;
	};

	const FScrollBarStyle BarStyle = AcUiKitStyle::MakeSkinScrollBarNoDrawStyle();
	const float Thickness = AcUiKitStyle::ScrollBarThickness();
	const auto CheckOrientation = [&](EOrientation Orientation, EAcUiScrollLook Look, const TCHAR* Label)
	{
		float LastScrolled = -1.0f;
		const TSharedRef<SScrollBar> Bar = SNew(SScrollBar)
			.Orientation(Orientation)
			.Style(&BarStyle)
			.Padding(FMargin(0.0f))
			.OnUserScrolled_Lambda([&LastScrolled](float Offset) { LastScrolled = Offset; });
		Bar->SlatePrepass(1.0f);
		const FVector2D DesiredBefore = Bar->GetDesiredSize();

		TestTrue(FString::Printf(TEXT("%s fits cleanly"), Label), AcUiSkinScrollBar::Fit(Bar, Look));
		Bar->SetState(0.0f, 0.5f, false);
		Bar->SlatePrepass(1.0f);
		TestTrue(FString::Printf(TEXT("%s keeps desired size with caps"), Label),
			Bar->GetDesiredSize().Equals(DesiredBefore, 0.01f));

		const TSharedPtr<SWidget> Track = FindDescendant(Bar, TEXT("SScrollBarTrack"));
		const TSharedPtr<SWidget> Box = Track ? Track->GetParentWidget() : nullptr;
		if (!TestNotNull(FString::Printf(TEXT("%s has cap box parent of Track"), Label), Box.Get()))
		{
			return;
		}
		const FVector2D BoxSize = Orientation == Orient_Horizontal ? FVector2D(200.0, Thickness)
			: FVector2D(Thickness, 200.0);
		const FGeometry BoxGeometry = FGeometry::MakeRoot(BoxSize, FSlateLayoutTransform());
		FArrangedChildren Arranged(EVisibility::Visible);
		Box->ArrangeChildren(BoxGeometry, Arranged);
		if (!TestEqual(FString::Printf(TEXT("%s arranges StartCap, Track, EndCap while needed"), Label), Arranged.Num(), 3))
		{
			return;
		}
		const int32 Axis = Orientation == Orient_Horizontal ? 0 : 1;
		const FGeometry StartGeom = Arranged[0].Geometry;
		const FGeometry TrackGeom = Arranged[1].Geometry;
		const FGeometry EndGeom = Arranged[2].Geometry;
		const float TrackStart = static_cast<float>(BoxGeometry.AbsoluteToLocal(TrackGeom.GetAbsolutePosition())[Axis]);
		const float EndStart = static_cast<float>(BoxGeometry.AbsoluteToLocal(EndGeom.GetAbsolutePosition())[Axis]);
		TestEqual(FString::Printf(TEXT("%s track starts right after StartCap"), Label),
			TrackStart, static_cast<float>(StartGeom.GetLocalSize()[Axis]), 0.1f);
		TestEqual(FString::Printf(TEXT("%s track spans exact space between caps"), Label),
			static_cast<float>(TrackGeom.GetLocalSize()[Axis]),
			200.0f - static_cast<float>(StartGeom.GetLocalSize()[Axis]) - static_cast<float>(EndGeom.GetLocalSize()[Axis]),
			0.1f);
		TestEqual(FString::Printf(TEXT("%s EndCap sits flush at bar end"), Label),
			EndStart + static_cast<float>(EndGeom.GetLocalSize()[Axis]), 200.0f, 0.1f);

		const FPointerEvent DownEvent(0, FVector2D::ZeroVector, FVector2D::ZeroVector, TSet<FKey>{EKeys::LeftMouseButton},
			EKeys::LeftMouseButton, 0.0f, FModifierKeysState());
		const FReply DownReply = Arranged[2].Widget->OnMouseButtonDown(EndGeom, DownEvent);
		TestTrue(FString::Printf(TEXT("%s EndCap handles click"), Label), DownReply.IsEventHandled());
		TestTrue(FString::Printf(TEXT("%s EndCap steps bar forward"), Label), Bar->DistanceFromTop() > 0.0f);
		TestTrue(FString::Printf(TEXT("%s EndCap invokes OnUserScrolled"), Label), LastScrolled > 0.0f);
		Arranged[2].Widget->OnMouseButtonUp(EndGeom, DownEvent);

		const float AfterForward = Bar->DistanceFromTop();
		const FReply UpReply = Arranged[0].Widget->OnMouseButtonDown(StartGeom, DownEvent);
		TestTrue(FString::Printf(TEXT("%s StartCap handles click"), Label), UpReply.IsEventHandled());
		TestTrue(FString::Printf(TEXT("%s StartCap steps bar back"), Label), Bar->DistanceFromTop() < AfterForward);
		Arranged[0].Widget->OnMouseButtonUp(StartGeom, DownEvent);

		// When scrolling is not needed, caps disappear and Track spans the full box.
		Bar->SetState(0.0f, 1.0f, false);
		FArrangedChildren IdleArranged(EVisibility::Visible);
		Box->ArrangeChildren(BoxGeometry, IdleArranged);
		TestEqual(FString::Printf(TEXT("%s arranges Track alone when not needed"), Label), IdleArranged.Num(), 1);
		if (IdleArranged.Num() == 1)
		{
			TestTrue(FString::Printf(TEXT("%s Track spans full length when not needed"), Label),
				FMath::IsNearlyEqual(IdleArranged[0].Geometry.GetLocalSize()[Axis], 200.0, 0.1));
		}

		// When deactivated (leaving ACUI), caps disappear even while needed.
		Bar->SetState(0.0f, 0.5f, false);
		AcUiSkinScrollBar::SetActive(*Bar, false);
		FArrangedChildren InactiveArranged(EVisibility::Visible);
		Box->ArrangeChildren(BoxGeometry, InactiveArranged);
		TestEqual(FString::Printf(TEXT("%s arranges Track alone when inactive"), Label), InactiveArranged.Num(), 1);
	};

	CheckOrientation(Orient_Vertical, EAcUiScrollLook::Standard, TEXT("Vertical Standard"));
	CheckOrientation(Orient_Vertical, EAcUiScrollLook::Chain, TEXT("Vertical Chain"));
	CheckOrientation(Orient_Horizontal, EAcUiScrollLook::Standard, TEXT("Horizontal Standard"));
	CheckOrientation(Orient_Horizontal, EAcUiScrollLook::Chain, TEXT("Horizontal Chain"));
	return true;
}

#endif
