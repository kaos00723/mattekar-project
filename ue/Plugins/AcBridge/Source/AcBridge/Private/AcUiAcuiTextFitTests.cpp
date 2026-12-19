#include "Kit/AcUiConfirmation.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcAppearanceEditor.h"
#include "AcBarberWidget.h"
#include "AcBookWidget.h"
#include "AcChatSettingsWidget.h"
#include "AcFeedbackWidget.h"
#include "AcHudLayoutTestViewport.h"
#include "AcMusicLabWidget.h"
#include "AcSocialWidget.h"
#include "AcTradeDomain.h"
#include "AcTradeWidget.h"
#include "AcUiPresentation.h"
#include "AcUiTextCheck.h"
#include "AcUiTheme.h"
#include "AcUiWindowManager.h"
#include "Blueprint/WidgetTree.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/PanelWidget.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Kit/AcUiButton.h"
#include "Kit/AcUiKitChrome.h"
#include "Kit/AcUiKitStyle.h"
#include "Kit/AcUiListRow.h"
#include "Kit/AcUiStepper.h"
#include "Kit/AcUiWindowFrame.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "UObject/Package.h"

namespace AcUiAcuiTextFitTests
{
	struct FScopedThemeAndTextScale
	{
		TSharedRef<const FAcUiResolvedTheme> SavedTheme;
		TOptional<float> SavedTextScale;

		FScopedThemeAndTextScale(EAcUiStyle Style, float TextScale)
			: SavedTheme(AcUiTheme::GetShared())
			, SavedTextScale(AcUiPresentation::GetTextScaleOverride())
		{
			AcUiPresentation::SetTextScaleOverride(TextScale);
			AcUiTheme::Apply(AcUiTheme::LoadFromDisk(Style));
		}

		~FScopedThemeAndTextScale()
		{
			AcUiPresentation::SetTextScaleOverride(SavedTextScale);
			AcUiTheme::Apply(SavedTheme);
		}
	};

	static int32 CountTextOverflowRuns(const TSharedPtr<SWidget>& Slate)
	{
		TArray<FAcUiTextRun> Runs;
		bool bTruncated = false;
		if (Slate.IsValid())
		{
			AcUiTextCheck::CollectSlateRuns(*Slate, FVector2D::ZeroVector, Runs, bTruncated);
		}
		int32 Overflows = 0;
		for (const FAcUiTextRun& Run : Runs)
		{
			if (Run.OverflowPx > 0)
			{
				++Overflows;
			}
		}
		return Overflows;
	}

	static int32 CountTextOverflowRuns(const UUserWidget& Widget)
	{
		return CountTextOverflowRuns(Widget.GetCachedWidget());
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcUiAcuiWindowFrameLongTitleTest,
	"Mattekar.UI.AcuiTextFit.WindowFrameLongTitleElides",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcUiAcuiWindowFrameLongTitleTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	if (!FApp::CanEverRender())
	{
		AddWarning(TEXT("No renderer: painted title test skipped"));
		return true;
	}
	FHudLayoutTestViewport Viewport;
	UWidgetTree* Tree = NewObject<UWidgetTree>(GetTransientPackage());
	USizeBox* Box = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("FrameSize"));
	Box->SetWidthOverride(360.0f);
	Box->SetHeightOverride(240.0f);
	Tree->RootWidget = Box;
	UAcUiWindowFrame* Frame = Tree->ConstructWidget<UAcUiWindowFrame>(
		UAcUiWindowFrame::StaticClass(), TEXT("TestFrame"));
	Frame->SetTitle(FText::FromString(FString::ChrN(120, TEXT('W'))));
	Box->AddChild(Frame);
	const TSharedRef<SWidget> Slate = Box->TakeWidget();
	Viewport.Layer->AddSlot().HAlign(HAlign_Left).VAlign(VAlign_Top)[Slate];
	ON_SCOPE_EXIT { Box->ReleaseSlateResources(true); };

	PaintHudLayoutTestViewport(Viewport, FIntPoint(1920, 1080));
	const UTextBlock* Title = Cast<UTextBlock>(AcUiKitChrome::Resolve(*Tree, Frame, TEXT("WindowTitle")));
	const UAcUiButton* Close = Cast<UAcUiButton>(AcUiKitChrome::Resolve(*Tree, Frame, TEXT("WindowClose")));
	if (!TestNotNull(TEXT("title text"), Title) || !TestNotNull(TEXT("close button"), Close))
	{
		return false;
	}
	TestEqual(TEXT("title uses ellipsis overflow"), Title->GetTextOverflowPolicy(), ETextOverflowPolicy::Ellipsis);
	TestEqual(TEXT("title clips to bounds"), Title->GetClipping(), EWidgetClipping::ClipToBounds);
	const FGeometry TitleGeom = Title->GetCachedGeometry();
	const FGeometry CloseGeom = Close->GetCachedGeometry();
	TestTrue(TEXT("title ends left of close button"),
		TitleGeom.GetAbsolutePosition().X + TitleGeom.GetAbsoluteSize().X <= CloseGeom.GetAbsolutePosition().X + 0.5);
	TestEqual(TEXT("eliding title reports zero overflow"), AcUiAcuiTextFitTests::CountTextOverflowRuns(Slate), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcUiAcuiConfirmationStacksTest,
	"Mattekar.UI.AcuiTextFit.ConfirmationStacksWhenNarrow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcUiAcuiConfirmationStacksTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	if (!FApp::CanEverRender())
	{
		AddWarning(TEXT("No renderer: painted confirmation test skipped"));
		return true;
	}
	AcUiAcuiTextFitTests::FScopedThemeAndTextScale Theme(EAcUiStyle::Acui, 1.0f);
	FHudLayoutTestViewport Viewport;
	UWidgetTree* Tree = NewObject<UWidgetTree>(GetTransientPackage());
	USizeBox* Box = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("ConfirmWidth"));
	Box->SetWidthOverride(300.0f);
	Tree->RootWidget = Box;
	UAcUiConfirmation* Confirm = Tree->ConstructWidget<UAcUiConfirmation>(
		UAcUiConfirmation::StaticClass(), TEXT("TestConfirm"));
	UAcUiButton* Trigger = Tree->ConstructWidget<UAcUiButton>(
		UAcUiButton::StaticClass(), TEXT("TestTrigger"));
	Trigger->SetLabel(FText::FromString(TEXT("Salvage")));
	Confirm->SetContent(Trigger);
	Box->AddChild(Confirm);
	const TSharedRef<SWidget> Slate = Box->TakeWidget();
	Viewport.Layer->AddSlot().HAlign(HAlign_Left).VAlign(VAlign_Top)[Slate];
	ON_SCOPE_EXIT { Box->ReleaseSlateResources(true); };

	FAcUiPayload Payload;
	Payload.Key = TEXT("Salvage");
	Confirm->Ask(
		FText::FromString(TEXT("Salvage 1 item, including Very Long Crafted Weapon of Endless Destruction? This cannot be undone.")),
		FText::FromString(TEXT("Salvage")), EAcUiButtonRole::Destructive, Payload);
	PaintHudLayoutTestViewport(Viewport, FIntPoint(1920, 1080));
	PaintHudLayoutTestViewport(Viewport, FIntPoint(1920, 1080));

	const UTextBlock* Question = Cast<UTextBlock>(AcUiKitChrome::Resolve(*Tree, nullptr, TEXT("TestConfirm/Question")));
	const UAcUiButton* ConfirmButton = Confirm->GetConfirmButton();
	if (!TestNotNull(TEXT("question"), Question) || !TestNotNull(TEXT("confirm button"), ConfirmButton))
	{
		return false;
	}
	const FGeometry QGeom = Question->GetCachedGeometry();
	const FGeometry BGeom = ConfirmButton->GetCachedGeometry();
	TestTrue(TEXT("buttons stack below question when narrow"),
		BGeom.GetAbsolutePosition().Y >= QGeom.GetAbsolutePosition().Y + QGeom.GetAbsoluteSize().Y - 1.0);
	TestTrue(TEXT("stacked question spans full width"), QGeom.GetLocalSize().X >= 240.0);
	TestEqual(TEXT("no overflow runs in narrow confirmation"), AcUiAcuiTextFitTests::CountTextOverflowRuns(Slate), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcUiAcuiListRowStacksTest,
	"Mattekar.UI.AcuiTextFit.ListRowStacksPrimaryColumn",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcUiAcuiListRowStacksTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	if (!FApp::CanEverRender())
	{
		AddWarning(TEXT("No renderer: painted list row test skipped"));
		return true;
	}
	FHudLayoutTestViewport Viewport;
	UWidgetTree* Tree = NewObject<UWidgetTree>(GetTransientPackage());
	USizeBox* Box = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("RowWidth"));
	Box->SetWidthOverride(220.0f);
	Tree->RootWidget = Box;
	UAcUiListRow* Row = Tree->ConstructWidget<UAcUiListRow>(
		UAcUiListRow::StaticClass(), TEXT("TestRow"));
	FAcUiListColumn Col0;
	FAcUiListColumn Col1;
	Col1.FixedWidth = 56.0f;
	Col1.Align = HAlign_Right;
	FAcUiListColumn Col2;
	Col2.FixedWidth = 88.0f;
	Col2.Align = HAlign_Right;
	Row->SetColumns({Col0, Col1, Col2});
	Row->SetCells({FText::FromString(TEXT("Lytelthorpe")), FText::FromString(TEXT("ACE")), FText::FromString(TEXT("Up"))});
	Box->AddChild(Row);
	const TSharedRef<SWidget> Slate = Box->TakeWidget();
	Viewport.Layer->AddSlot().HAlign(HAlign_Left).VAlign(VAlign_Top)[Slate];
	ON_SCOPE_EXIT { Box->ReleaseSlateResources(true); };

	PaintHudLayoutTestViewport(Viewport, FIntPoint(1920, 1080));
	const TSharedPtr<SWidget> NameInline = Row->GetCellWidget(0);
	const double InlineWidth = NameInline.IsValid() ? NameInline->GetCachedGeometry().GetLocalSize().X : 0.0;

	Row->SetStackPrimaryColumn(true);
	PaintHudLayoutTestViewport(Viewport, FIntPoint(1920, 1080));
	const TSharedPtr<SWidget> NameStacked = Row->GetCellWidget(0);
	const TSharedPtr<SWidget> EmuStacked = Row->GetCellWidget(1);
	if (!TestTrue(TEXT("stacked cells exist"), NameStacked.IsValid() && EmuStacked.IsValid()))
	{
		return false;
	}
	const double StackedWidth = NameStacked->GetCachedGeometry().GetLocalSize().X;
	TestTrue(TEXT("stacked primary column is wider than inline"), StackedWidth > InlineWidth + 40.0);
	TestTrue(TEXT("metadata row sits below primary column"),
		EmuStacked->GetCachedGeometry().GetAbsolutePosition().Y >
		NameStacked->GetCachedGeometry().GetAbsolutePosition().Y + 4.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcUiAcuiStepperAndAppearanceTest,
	"Mattekar.UI.AcuiTextFit.StepperClipsAndChoiceFits",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcUiAcuiStepperAndAppearanceTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	AcUiAcuiTextFitTests::FScopedThemeAndTextScale Theme(EAcUiStyle::Acui, 1.5f);
	UWidgetTree* Tree = NewObject<UWidgetTree>(GetTransientPackage());
	UVerticalBox* Panel = Tree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("Panel"));
	Tree->RootWidget = Panel;
	UAcAppearanceEditor* Editor = NewObject<UAcAppearanceEditor>(Tree);
	Editor->Initialize(*Tree, *Panel, true);

	FAcPreWorldCreationChoiceRow ShadeRow;
	ShadeRow.Label = TEXT("Skin Shade");
	ShadeRow.Value = TEXT("Shade 10 of 25");
	ShadeRow.Field = EAcPreWorldCreationField::SkinShade;
	ShadeRow.bCanDecrease = true;
	ShadeRow.bCanIncrease = true;
	FAcPreWorldAppearancePicker Picker;
	Picker.bShadeStops = true;
	Picker.Colors.Init(FColor::White, 25);
	Picker.Values.SetNum(25);
	for (int32 Index = 0; Index < 25; ++Index)
	{
		Picker.Values[Index] = Index;
	}
	TMap<int32, FAcPreWorldAppearancePicker> Pickers;
	Pickers.Add(static_cast<int32>(EAcPreWorldCreationField::SkinShade), Picker);
	Editor->ShowRows({ShadeRow}, Pickers);

	const TArray<UAcUiStepper*> Steppers = Editor->GetShownSteppers();
	if (!TestEqual(TEXT("one choice stepper"), Steppers.Num(), 1))
	{
		return false;
	}
	const UHorizontalBoxSlot* StepperSlot = Cast<UHorizontalBoxSlot>(Steppers[0]->Slot);
	TestTrue(TEXT("large text scale widens choice stepper share past 0.58"),
		StepperSlot != nullptr && StepperSlot->GetSize().Value > 0.58f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcUiAcuiThemeFooterSpacingTest,
	"Mattekar.UI.AcuiTextFit.ThemeFooterGapsAndBottomClearance",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcUiAcuiThemeFooterSpacingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	{
		AcUiAcuiTextFitTests::FScopedThemeAndTextScale Mattekar(EAcUiStyle::Mattekar, 1.0f);
		TestEqual(TEXT("Mattekar button gap stays 8"), AcUiKitStyle::ButtonGap(), 8.0f, 0.01f);
		TestEqual(TEXT("Mattekar footer bottom extra is 0"), AcUiKitStyle::FooterBottomExtra(), 0.0f, 0.01f);
	}
	{
		AcUiAcuiTextFitTests::FScopedThemeAndTextScale Acui(EAcUiStyle::Acui, 1.0f);
		TestEqual(TEXT("ACUI button gap is 12"), AcUiKitStyle::ButtonGap(), 12.0f, 0.01f);
		TestTrue(TEXT("ACUI footer bottom extra is positive"), AcUiKitStyle::FooterBottomExtra() >= 8.0f);
		FHudLayoutTestViewport Viewport;
		UAcBookWidget* Book = CreateWidget<UAcBookWidget>(Viewport.World, UAcBookWidget::StaticClass());
		if (TestNotNull(TEXT("Book widget created"), Book))
		{
			Book->TakeWidget();
			const UAcUiButton* Prev = Cast<UAcUiButton>(Book->WidgetTree->FindWidget(TEXT("BookPrevious")));
			const UAcUiButton* Next = Cast<UAcUiButton>(Book->WidgetTree->FindWidget(TEXT("BookNext")));
			const UHorizontalBoxSlot* PrevSlot = Prev ? Cast<UHorizontalBoxSlot>(Prev->Slot) : nullptr;
			const UHorizontalBoxSlot* NextSlot = Next ? Cast<UHorizontalBoxSlot>(Next->Slot) : nullptr;
			if (TestNotNull(TEXT("BookPrevious button exists"), Prev) &&
				TestNotNull(TEXT("BookPrevious horizontal slot exists"), PrevSlot) &&
				TestNotNull(TEXT("BookNext button exists"), Next) &&
				TestNotNull(TEXT("BookNext horizontal slot exists"), NextSlot))
			{
				TestEqual(TEXT("Book footer gap follows ACUI 12"), PrevSlot->GetPadding().Right, 12.0f, 0.01f);
				TestTrue(TEXT("Book Previous adds ACUI bottom clearance"), PrevSlot->GetPadding().Bottom >= 8.0f);
				TestTrue(TEXT("Book Next adds ACUI bottom clearance"), NextSlot->GetPadding().Bottom >= 8.0f);
			}
		}
		UAcBarberWidget* Barber = CreateWidget<UAcBarberWidget>(Viewport.World, UAcBarberWidget::StaticClass());
		if (TestNotNull(TEXT("Barber widget created"), Barber))
		{
			Barber->TakeWidget();
			const UAcUiButton* Cancel = Barber->GetCancelButton();
			const UAcUiButton* Apply = Barber->GetApplyButton();
			const UHorizontalBoxSlot* CancelSlot = Cancel ? Cast<UHorizontalBoxSlot>(Cancel->Slot) : nullptr;
			const UHorizontalBoxSlot* ApplySlot = Apply ? Cast<UHorizontalBoxSlot>(Apply->Slot) : nullptr;
			if (TestNotNull(TEXT("Barber Cancel button exists"), Cancel) &&
				TestNotNull(TEXT("Barber Cancel horizontal slot exists"), CancelSlot) &&
				TestNotNull(TEXT("Barber Apply button exists"), Apply) &&
				TestNotNull(TEXT("Barber Apply horizontal slot exists"), ApplySlot))
			{
				TestEqual(TEXT("Barber footer gap follows ACUI 12"), CancelSlot->GetPadding().Right, 12.0f, 0.01f);
				TestTrue(TEXT("Barber Cancel adds ACUI bottom clearance"), CancelSlot->GetPadding().Bottom >= 8.0f);
				TestTrue(TEXT("Barber Apply adds ACUI bottom clearance"), ApplySlot->GetPadding().Bottom >= 8.0f);
			}
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcUiAcuiMusicLabStackedStatusTest,
	"Mattekar.UI.AcuiTextFit.MusicLabStacksStatusWhenTight",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcUiAcuiMusicLabStackedStatusTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	if (!FApp::CanEverRender())
	{
		AddWarning(TEXT("No renderer: painted MusicLab test skipped"));
		return true;
	}
	AcUiAcuiTextFitTests::FScopedThemeAndTextScale Acui(EAcUiStyle::Acui, 1.5f);
	FAcUiToolingLayoutScope Tooling;
	FHudLayoutTestViewport Viewport;
	UAcUiWindowManager* Manager = NewObject<UAcUiWindowManager>();
	UAcMusicLabWidget* Window = CreateWidget<UAcMusicLabWidget>(Viewport.World, UAcMusicLabWidget::StaticClass());
	Manager->Present(Window);
	Window->SetLabOpen(true);
	Window->ShowGalleryPose(TEXT("automatic"));
	ON_SCOPE_EXIT { Window->RemoveFromParent(); };

	// Three paints, as a player's first frames: the status stacks once the row's width is known, and a wrapped
	// paragraph (the help) wraps at the width its box had the frame before, so it settles a paint later still.
	for (int32 Paint = 0; Paint < 3; ++Paint)
	{
		PaintHudLayoutTestViewport(Viewport, FIntPoint(1920, 1080));
	}

	const UTextBlock* Stacked = Cast<UTextBlock>(Window->WidgetTree->FindWidget(TEXT("MusicLabStackedStatus")));
	TestTrue(TEXT("status stacks to full row at ACUI Text 1.5"),
		Stacked != nullptr && Stacked->IsVisible() &&
		Stacked->GetText().ToString().Contains(TEXT("Following your surroundings")));
	TestEqual(TEXT("MusicLab reports zero overflow runs at ACUI Text 1.5"),
		AcUiAcuiTextFitTests::CountTextOverflowRuns(*Window), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcUiAcuiChatSettingsPreviewHeightTest,
	"Mattekar.UI.AcuiTextFit.ChatSettingsFitsPreviewAtTextScale",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcUiAcuiChatSettingsPreviewHeightTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	if (!FApp::CanEverRender())
	{
		AddWarning(TEXT("No renderer: painted ChatSettings test skipped"));
		return true;
	}
	AcUiAcuiTextFitTests::FScopedThemeAndTextScale Acui(EAcUiStyle::Acui, 1.5f);
	FAcUiToolingLayoutScope Tooling;
	FHudLayoutTestViewport Viewport;
	UAcUiWindowManager* Manager = NewObject<UAcUiWindowManager>();
	UAcChatSettingsWidget* Window = CreateWidget<UAcChatSettingsWidget>(Viewport.World, UAcChatSettingsWidget::StaticClass());
	Manager->Present(Window);
	Window->SetSettingsOpen(true);
	ON_SCOPE_EXIT { Window->RemoveFromParent(); };

	PaintHudLayoutTestViewport(Viewport, FIntPoint(1920, 1080));
	PaintHudLayoutTestViewport(Viewport, FIntPoint(1920, 1080));

	const UScrollBox* EditorScroll = Cast<UScrollBox>(Window->WidgetTree->FindWidget(TEXT("ChatSettingsEditorScroll")));
	const UWidget* Preview = Window->WidgetTree->FindWidget(TEXT("ChatSettingsPreview"));
	if (!TestNotNull(TEXT("editor scroll"), EditorScroll) || !TestNotNull(TEXT("preview"), Preview))
	{
		return false;
	}
	const FGeometry ScrollGeom = EditorScroll->GetCachedGeometry();
	const FGeometry PreviewGeom = Preview->GetCachedGeometry();
	TestTrue(TEXT("preview fits inside editor scroll without bottom clipping at Text 1.5"),
		PreviewGeom.GetAbsolutePosition().Y + PreviewGeom.GetAbsoluteSize().Y <=
		ScrollGeom.GetAbsolutePosition().Y + ScrollGeom.GetAbsoluteSize().Y + 2.0);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
