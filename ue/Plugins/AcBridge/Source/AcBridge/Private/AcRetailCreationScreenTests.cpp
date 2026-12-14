#include "AcRetailCreationScreen.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcCore/AcUiDialog.h"
#include "AcOriginalViewRetailArt.h"
#include "AcPreWorldNativeCreation.h"
#include "AcPreWorldScreenTestFixture.h"
#include "AcRetailWindowSurface.h"
#include "AcUiPanelRegistry.h"
#include "Kit/AcUiTextField.h"
#include "Misc/ScopeExit.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/SVirtualWindow.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcRetailCreationHostTest,
	"Mattekar.UI.PreWorld.RetailCreatorDraftAndActions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcRetailCreationHostTest::RunTest(const FString&)
{
	if (&IAcOriginalViewUiAppearance::GetRetail().Get() == &IAcOriginalViewUiAppearance::GetDefault().Get())
	{
		AddWarning(TEXT("No player DATs: the hosted creator is unavailable"));
		return true;
	}
	using namespace AcPreWorldScreenTests;
	ExpectNoPlayerFocus(*this);
	FHudLayoutTestViewport Viewport;
	UAcPreWorldDomain* Domain = FAcUiModelTestAccess::MakePreWorldDomain();
	OpenCreation(*Domain->GetModel());
	// Presence selects native presentation state; the fixture's operation sender replaces the session.
	Domain->NativeCreation = MakeShared<FAcPreWorldNativeCreation>();
	TArray<uint32> Submitted;
	FAcUiModelTestAccess::SetPreWorldOperationSender(*Domain, [&Submitted](uint32 Operation)
	{
		Submitted.Add(Operation);
		return true;
	});
	UAcRetailCreationScreen* Retail = CreateWidget<UAcRetailCreationScreen>(Viewport.World, UAcRetailCreationScreen::StaticClass());
	if (!TestTrue(TEXT("installed creator master opens"), Retail && Retail->Prepare(*Domain))) { return false; }
	TestEqual(TEXT("the hosted creator is a pre-world input surface"), AcUiPanels::IdForSurface(Retail), FName(TEXT("PreWorld")));
	Domain->RetailCreationScreen = Retail;
	TestTrue(TEXT("the domain recognizes its hosted creator"), Domain->IsScreenPresent());
	TestEqual(TEXT("the domain reports the hosted creation page"), Domain->GetScreenCreationPage(), 0);
	Domain->RetailCreationScreen = nullptr;
	// Own the Slate host: an editor without PIE has no game viewport to lay this out.
	const TSharedRef<SVirtualWindow> Host = SNew(SVirtualWindow).Size(FVector2D(1280.0, 720.0));
	Host->SetContent(Retail->TakeWidget());
	Host->SlatePrepass(1.0f);
	const FVector2D MasterSize = Retail->GetDesiredSize();
	TestTrue(TEXT("the master has its installed aspect ratio"), MasterSize.Y > 0.0 &&
		FMath::IsNearlyEqual(MasterSize.X / MasterSize.Y, 800.0 / 600.0));
	for (int32 Page = 0; Page < 6; ++Page)
	{
		Retail->Activate(0x100003EFu + Page);
		Host->SlatePrepass(1.0f);
		TestEqual(TEXT("page content cannot resize the master"), Retail->GetDesiredSize(), MasterSize);
		TestEqual(TEXT("progress selects its shared page"), Domain->NativeCreationPage, Page);
		FIntRect Rect;
		TestTrue(TEXT("active page retains its navigation controls"), Retail->Window->FindElementRect(0x100003C6, Rect));
		for (int32 Candidate = 0; Candidate < 6; ++Candidate)
		{
			TestEqual(TEXT("only the active inherited page is shown"),
				Retail->Window->FindElementRect(0x100003D1u + Candidate, Rect), Candidate == Page);
		}
	}
	TestTrue(TEXT("navigation sends no session operation"), Submitted.IsEmpty());
	FIntRect ExitRect;
	if (TestTrue(TEXT("Exit has a visible control"), Retail->Window->FindElementRect(0x100003CA, ExitRect)))
	{
		Retail->Window->MovePointer((ExitRect.Min + ExitRect.Max) / 2);
		Retail->Window->PressPointer(0.0);
		TestEqual(TEXT("the rendered Exit releases its own button"), Retail->Window->ReleasePointer(), 0x100003CAu);
	}
	Retail->Activate(0x100003CA);
	TestTrue(TEXT("Exit opens the stock confirmation"), Retail->Question == UAcRetailCreationScreen::EQuestion::Exit);
	TestNotNull(TEXT("Exit has a visible dialog surface"), Retail->DialogSurface.Get());
	Host->SlatePrepass(1.0f);
	TestEqual(TEXT("a modal shares the master layout bounds"), Retail->GetDesiredSize(), MasterSize);
	Retail->AnswerQuestion(AcCore::UiDialogNo);
	TestTrue(TEXT("declining Exit preserves the draft"), Submitted.IsEmpty());
	Retail->SetPage(2);
	const int32 FirstSkillRow = Retail->SkillRows.IndexOfByKey(0);
	if (TestTrue(TEXT("skill zero has a row distinct from headers"), FirstSkillRow != INDEX_NONE))
	{
		Retail->ClickRow(0x100003F7, FirstSkillRow, FIntPoint::ZeroValue);
		TestEqual(TEXT("skill zero can be selected"), Retail->SelectedSkill, 0);
		Retail->ClickRow(0x100003F7, Retail->SkillRows.IndexOfByKey(INDEX_NONE), FIntPoint::ZeroValue);
		TestEqual(TEXT("a section header does not change selection"), Retail->SelectedSkill, 0);
	}
	Retail->SetPage(1);
	FIntRect PresetRect;
	if (TestTrue(TEXT("Bow Hunter has a visible control"), Retail->Window->FindElementRect(0x100003DA, PresetRect)))
	{
		Retail->Window->MovePointer(PresetRect.Min + FIntPoint(25, 25));
		Retail->Window->PressPointer(0.0);
		const uint32 Clicked = Retail->Window->ReleasePointer();
		TestEqual(FString::Printf(TEXT("the rendered preset releases its own button (got 0x%08X)"), Clicked), Clicked, 0x100003DAu);
	}
	Retail->SetPage(5);
	Retail->Activate(0x100003C8);
	TestTrue(TEXT("empty-name Finish opens the stock message"), Retail->Question == UAcRetailCreationScreen::EQuestion::Message);
	TestTrue(TEXT("empty-name Finish submits nothing"), Submitted.IsEmpty());
	Retail->AnswerQuestion(AcCore::UiDialogOk);
	FIntRect NameRect;
	if (!TestTrue(TEXT("summary name entry has its installed rectangle"), Retail->Window->FindElementRect(0x10000402, NameRect))) { return false; }
	Retail->Surface->OnEditPressed(NameRect.Min + FIntPoint(10, 10));
	for (TCHAR Character : FString(TEXT("AldricG"))) { Retail->Surface->OnEditCharacter(Character); }
	TestEqual(TEXT("G is a character while editing the name"), Domain->NativeCreationName.GetValue(), FString(TEXT("AldricG")));
	Host->SetContent(SNullWidget::NullWidget);
	UAcPreWorldScreen* Remastered = MakeScreen(*this, Viewport);
	if (!Remastered) { return false; }
	ON_SCOPE_EXIT { Remastered->RemoveFromParent(); };
	Remastered->SetPreWorldDomain(Domain);
	TestEqual(TEXT("Remastered restores the shared page"), Remastered->CreationPage, 5);
	TestEqual(TEXT("Remastered restores the unsent name"), Remastered->DraftName, FString(TEXT("AldricG")));
	Remastered->SetCreationPage(2);
	Remastered->HandleNameChanged(FText::GetEmpty());
	Remastered->RemoveFromParent();
	UAcRetailCreationScreen* Returned = CreateWidget<UAcRetailCreationScreen>(Viewport.World, UAcRetailCreationScreen::StaticClass());
	if (!TestTrue(TEXT("the hosted creator can return"), Returned && Returned->Prepare(*Domain))) { return false; }
	ON_SCOPE_EXIT { Returned->RemoveFromParent(); };
	TestEqual(TEXT("page survives the return"), Domain->NativeCreationPage, 2);
	TestTrue(TEXT("an explicitly cleared name is not replaced by an echo"), Returned->Name().IsEmpty());
	Returned->SetPage(5);
	Returned->bEditingName = true;
	for (TCHAR Character : FString(TEXT("Brenna"))) { Returned->Surface->OnEditCharacter(Character); }
	Returned->Activate(0x100003C8);
	Returned->Activate(0x100003C8);
	TestEqual(TEXT("two Finish presses submit once"), Submitted, TArray<uint32>{AC_PREWORLD_OPERATION_SUBMIT_CREATE});
	return true;
}

// #8259: in Original View a slider drag is applied once a frame, from the latest pointer position, not once per mouse
// move: each refits the build and redraws the page, and the slider trailed the pointer.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcRetailCreationSliderDragTest,
	"Mattekar.UI.PreWorld.RetailCreatorSliderDragOncePerFrame",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcRetailCreationSliderDragTest::RunTest(const FString&)
{
	if (&IAcOriginalViewUiAppearance::GetRetail().Get() == &IAcOriginalViewUiAppearance::GetDefault().Get())
	{
		AddWarning(TEXT("No player DATs: the hosted creator is unavailable"));
		return true;
	}
	using namespace AcPreWorldScreenTests;
	ExpectNoPlayerFocus(*this);
	FHudLayoutTestViewport Viewport;
	UAcPreWorldDomain* Domain = FAcUiModelTestAccess::MakePreWorldDomain();
	OpenCreation(*Domain->GetModel());
	Domain->NativeCreation = MakeShared<FAcPreWorldNativeCreation>();
	FAcUiModelTestAccess::SetPreWorldOperationSender(*Domain, [](uint32) { return true; });
	UAcRetailCreationScreen* Retail = CreateWidget<UAcRetailCreationScreen>(Viewport.World, UAcRetailCreationScreen::StaticClass());
	if (!TestTrue(TEXT("installed creator master opens"), Retail && Retail->Prepare(*Domain))) { return false; }
	ON_SCOPE_EXIT { Retail->RemoveFromParent(); };
	const TSharedRef<SVirtualWindow> Host = SNew(SVirtualWindow).Size(FVector2D(1280.0, 720.0));
	Host->SetContent(Retail->TakeWidget());
	Host->SlatePrepass(1.0f);
	Retail->SetPage(1);
	// #8259: a slider drag is applied once a frame, from the latest pointer position, not once per mouse move (each
	// refits the build and redraws the page, and the slider trailed the pointer).
	FIntRect StrengthRect;
	if (TestTrue(TEXT("Strength has its slider"), Retail->Window->FindElementRect(0x100003E6, StrengthRect)))
	{
		const auto At = [&StrengthRect](int32 Value)
		{
			return FIntPoint(StrengthRect.Min.X + FMath::RoundToInt32(166.5f + (Value - 10) * 254.0f / 90.0f),
				(StrengthRect.Min.Y + StrengthRect.Max.Y) / 2);
		};
		const auto Strength = [Domain]() { return static_cast<int32>(Domain->GetPresentedCreation().attributes[0]); };
		TestTrue(TEXT("a press on the slider holds it"), Retail->Surface->OnHold(At(20)));
		TestEqual(TEXT("the press itself moves it at once"), Strength(), 20);
		for (const int32 Value : {25, 30, 35, 40})
		{
			Retail->Surface->OnHeldMove(At(Value));
		}
		TestEqual(TEXT("moves wait for the frame"), Strength(), 20);
		Retail->ApplyHeldMove();
		TestEqual(TEXT("which takes the latest"), Strength(), 40);
		Retail->Surface->OnHeldMove(At(45));
		Retail->Surface->OnHeldEnded(false);
		TestEqual(TEXT("a release keeps where the pointer let go"), Strength(), 45);
	}
	Host->SetContent(SNullWidget::NullWidget);
	return true;
}

// #8333: a drag of the Skills list's scroll thumb scrolls a list that overflows, and the creator draws it at its next
// tick (it drew only on a draft change, so the list stood still and the creator looked hung); a list that fits stays.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcRetailCreationSkillThumbTest,
	"Mattekar.UI.PreWorld.RetailCreatorSkillListThumbDrag",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcRetailCreationSkillThumbTest::RunTest(const FString&)
{
	if (&IAcOriginalViewUiAppearance::GetRetail().Get() == &IAcOriginalViewUiAppearance::GetDefault().Get())
	{
		AddWarning(TEXT("No player DATs: the hosted creator is unavailable"));
		return true;
	}
	using namespace AcPreWorldScreenTests;
	ExpectNoPlayerFocus(*this);
	FHudLayoutTestViewport Viewport;
	for (const bool bOverflow : {false, true})
	{
		const FString Case = bOverflow ? TEXT("an overflowing list") : TEXT("a list that fits");
		UAcPreWorldDomain* Domain = FAcUiModelTestAccess::MakePreWorldDomain();
		OpenCreation(*Domain->GetModel());
		if (bOverflow)
		{
			// Enough skills to overflow the list, as every heritage's do.
			FAcPreWorldCreationCatalogState Catalog = Domain->GetModel()->GetCreationCatalog();
			FAcPreWorldCreationStateState State = Domain->GetModel()->GetCreationState();
			for (uint32 Skill = 4; Skill < 30; ++Skill)
			{
				FAcPreWorldCreationOptionState Option = MakeOption(AC_PREWORLD_CREATION_OPTION_SKILL, Skill, 0u, 0u,
					*FString::Printf(TEXT("Skill %02u"), Skill));
				Option.Flags |= AC_PREWORLD_CREATION_OPTION_FLAG_VALUE0_VALID | AC_PREWORLD_CREATION_OPTION_FLAG_VALUE1_VALID;
				Option.Value0 = 4;
				Option.Value1 = 8;
				Catalog.Options.Add(Option);
				State.Echo.skill_levels[Skill] = 1u;
			}
			State.Echo.skill_count = 30u;
			FAcUiModelTestAccess::SetPreWorldCreation(*Domain->GetModel(), MoveTemp(Catalog), MoveTemp(State));
		}
		Domain->NativeCreation = MakeShared<FAcPreWorldNativeCreation>();
		FAcUiModelTestAccess::SetPreWorldOperationSender(*Domain, [](uint32) { return true; });
		UAcRetailCreationScreen* Retail = CreateWidget<UAcRetailCreationScreen>(Viewport.World,
			UAcRetailCreationScreen::StaticClass());
		if (!TestTrue(TEXT("installed creator master opens"), Retail && Retail->Prepare(*Domain))) { return false; }
		ON_SCOPE_EXIT { Retail->RemoveFromParent(); };
		const TSharedRef<SVirtualWindow> Host = SNew(SVirtualWindow).Size(FVector2D(1280.0, 720.0));
		Host->SetContent(Retail->TakeWidget());
		ON_SCOPE_EXIT { Host->SetContent(SNullWidget::NullWidget); };
		Host->SlatePrepass(1.0f);
		Retail->SetPage(2);
		FIntRect ListRect;
		if (!TestTrue(TEXT("the skill list is shown"), Retail->Window->FindElementRect(0x100003F7, ListRect))) { return false; }
		const FIntPoint Probe = ListRect.Min + FIntPoint(20, 20);
		uint32 ListId = 0;
		int32 Before = INDEX_NONE;
		Retail->Window->FindItemSlotAt(Probe, ListId, Before);
		// The thumb at the top of the bar beside the list.
		const FIntPoint Thumb(466, 145);
		Retail->Window->MovePointer(Thumb);
		TestEqual(Case + TEXT(": the press takes the thumb"), Retail->Window->PressPointer(0.0), 1u);
		const uint32 DrawsBefore = Retail->Window->GetDrawCount();
		for (int32 Step = 1; Step <= 10; ++Step)
		{
			Retail->Window->MovePointer(Thumb + FIntPoint(0, Step * 10));
		}
		Retail->NativeTick(FGeometry(), 0.016f);
		Retail->Window->ReleasePointer();
		int32 After = INDEX_NONE;
		Retail->Window->FindItemSlotAt(Probe, ListId, After);
		if (bOverflow)
		{
			TestTrue(Case + TEXT(": the drag scrolls it"), After > Before);
			TestTrue(Case + TEXT(": the tick draws the scrolled list"), Retail->Window->GetDrawCount() > DrawsBefore);
		}
		else
		{
			TestEqual(Case + TEXT(": the drag leaves it in place"), After, Before);
		}
	}
	return true;
}

// #8355: training or untraining a skill moves it to another section of the Skills list, and the list keeps its scroll
// offset: it neither jumps nor follows the skill. Scrolled partway, a skill near the bottom of the view is trained
// through its row's arrow (it moves up into Trained), then untrained, and the row at the same point of the list is
// the same row index each time.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcRetailCreationSkillResortScrollTest,
	"Mattekar.UI.PreWorld.RetailCreatorSkillResortKeepsScroll",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcRetailCreationSkillResortScrollTest::RunTest(const FString&)
{
	if (&IAcOriginalViewUiAppearance::GetRetail().Get() == &IAcOriginalViewUiAppearance::GetDefault().Get())
	{
		AddWarning(TEXT("No player DATs: the hosted creator is unavailable"));
		return true;
	}
	using namespace AcPreWorldScreenTests;
	ExpectNoPlayerFocus(*this);
	FHudLayoutTestViewport Viewport;
	UAcPreWorldDomain* Domain = FAcUiModelTestAccess::MakePreWorldDomain();
	OpenCreation(*Domain->GetModel());
	FAcPreWorldCreationCatalogState Catalog = Domain->GetModel()->GetCreationCatalog();
	FAcPreWorldCreationStateState State = Domain->GetModel()->GetCreationState();
	for (uint32 Skill = 4; Skill < 30; ++Skill)
	{
		FAcPreWorldCreationOptionState Option = MakeOption(AC_PREWORLD_CREATION_OPTION_SKILL, Skill, 0u, 0u,
			*FString::Printf(TEXT("Skill %02u"), Skill));
		Option.Flags |= AC_PREWORLD_CREATION_OPTION_FLAG_VALUE0_VALID | AC_PREWORLD_CREATION_OPTION_FLAG_VALUE1_VALID;
		Option.Value0 = 4;
		Option.Value1 = 8;
		Catalog.Options.Add(Option);
		State.Echo.skill_levels[Skill] = 1u;
	}
	State.Echo.skill_count = 30u;
	FAcUiModelTestAccess::SetPreWorldCreation(*Domain->GetModel(), MoveTemp(Catalog), MoveTemp(State));
	Domain->NativeCreation = MakeShared<FAcPreWorldNativeCreation>();
	FAcUiModelTestAccess::SetPreWorldOperationSender(*Domain, [](uint32) { return true; });
	UAcRetailCreationScreen* Retail = CreateWidget<UAcRetailCreationScreen>(Viewport.World,
		UAcRetailCreationScreen::StaticClass());
	if (!TestTrue(TEXT("installed creator master opens"), Retail && Retail->Prepare(*Domain))) { return false; }
	ON_SCOPE_EXIT { Retail->RemoveFromParent(); };
	const TSharedRef<SVirtualWindow> Host = SNew(SVirtualWindow).Size(FVector2D(1280.0, 720.0));
	Host->SetContent(Retail->TakeWidget());
	ON_SCOPE_EXIT { Host->SetContent(SNullWidget::NullWidget); };
	Host->SlatePrepass(1.0f);
	Retail->SetPage(2);
	constexpr uint32 SkillList = 0x100003F7;
	FIntRect ListRect;
	if (!TestTrue(TEXT("the skill list is shown"), Retail->Window->FindElementRect(SkillList, ListRect))) { return false; }
	const FIntPoint Probe = ListRect.Min + FIntPoint(20, 20);
	const auto RowAt = [Retail](const FIntPoint& Pixel)
	{
		uint32 ListId = 0;
		int32 Index = INDEX_NONE;
		Retail->Window->FindItemSlotAt(Pixel, ListId, Index);
		return Index;
	};
	// Partway down, as a drag of the bar's thumb leaves it.
	const FIntPoint Thumb(466, 145);
	Retail->Window->MovePointer(Thumb);
	Retail->Window->PressPointer(0.0);
	for (int32 Step = 1; Step <= 6; ++Step)
	{
		Retail->Window->MovePointer(Thumb + FIntPoint(0, Step * 10));
	}
	Retail->Window->ReleasePointer();
	Retail->NativeTick(FGeometry(), 0.016f);
	const int32 Top = RowAt(Probe);
	if (!TestTrue(FString::Printf(TEXT("the list is scrolled partway (top row %d)"), Top), Top > 0)) { return false; }

	// A usable untrained skill near the bottom of the view.
	int32 Index = RowAt(FIntPoint(Probe.X, ListRect.Max.Y - 30));
	if (!TestTrue(TEXT("a skill row near the bottom"), Retail->SkillRows.IsValidIndex(Index) &&
		Retail->SkillRows[Index] != INDEX_NONE))
	{
		return false;
	}
	const int32 Skill = Retail->SkillRows[Index];
	FIntRect Raise;
	if (!TestTrue(TEXT("its raise arrow"), Retail->Window->FindListRowFieldRect(SkillList, Index, 0x10000304, Raise))) { return false; }
	Retail->ClickRow(SkillList, Index, Raise.Min + Raise.Size() / 2);
	Retail->NativeTick(FGeometry(), 0.016f);
	TestTrue(TEXT("training moves the skill up"), Retail->SkillRows.IndexOfByKey(Skill) < Index);
	TestEqual(TEXT("training keeps the scroll"), RowAt(Probe), Top);

	Domain->StepCreation(EAcPreWorldCreationField::Skill, Skill, -1);
	Retail->NativeTick(FGeometry(), 0.016f);
	TestEqual(TEXT("untraining moves it back"), Retail->SkillRows.IndexOfByKey(Skill), Index);
	TestEqual(TEXT("untraining keeps the scroll"), RowAt(Probe), Top);
	return true;
}

// #8333: the Summary page's middle box shows retail's how-to text (gmCGSummaryPage::SetHowToText): how to name the
// character, sample names for its heritage and gender, and the closing advice. It was blank.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcRetailCreationSummaryHowToTest,
	"Mattekar.UI.PreWorld.RetailCreatorSummaryHowTo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcRetailCreationSummaryHowToTest::RunTest(const FString&)
{
	if (&IAcOriginalViewUiAppearance::GetRetail().Get() == &IAcOriginalViewUiAppearance::GetDefault().Get())
	{
		AddWarning(TEXT("No player DATs: the hosted creator is unavailable"));
		return true;
	}
	using namespace AcPreWorldScreenTests;
	ExpectNoPlayerFocus(*this);
	FHudLayoutTestViewport Viewport;
	UAcPreWorldDomain* Domain = FAcUiModelTestAccess::MakePreWorldDomain();
	OpenCreation(*Domain->GetModel());
	Domain->NativeCreation = MakeShared<FAcPreWorldNativeCreation>();
	FAcUiModelTestAccess::SetPreWorldOperationSender(*Domain, [](uint32) { return true; });
	UAcRetailCreationScreen* Retail = CreateWidget<UAcRetailCreationScreen>(Viewport.World,
		UAcRetailCreationScreen::StaticClass());
	if (!TestTrue(TEXT("installed creator master opens"), Retail && Retail->Prepare(*Domain))) { return false; }
	ON_SCOPE_EXIT { Retail->RemoveFromParent(); };
	const TSharedRef<SVirtualWindow> Host = SNew(SVirtualWindow).Size(FVector2D(1280.0, 720.0));
	Host->SetContent(Retail->TakeWidget());
	ON_SCOPE_EXIT { Host->SetContent(SNullWidget::NullWidget); };
	Host->SlatePrepass(1.0f);
	Retail->SetPage(5);
	// The box's own scroll bar stands as retail's UpdateScrollbarSize places it: the up arrow at its top, the down arrow
	// at its bottom, the thumb between them. Every text box from the template holds a bar of the same id, and this one
	// was left as the template drew it (arrows the wrong way round, the thumb over the top arrow).
	AcCore::FUiPanelInspection Inspection;
	TestTrue(TEXT("the page can be inspected"), Retail->Window->InspectPanel(Inspection));
	const auto ChildOf = [&Inspection](size_t Parent, uint32 Id)
	{
		for (size_t Index = 0; Index < Inspection.Elements.size(); ++Index)
		{
			if (Inspection.Elements[Index].Parent == Parent && Inspection.Elements[Index].Id == Id)
			{
				return Index;
			}
		}
		return static_cast<size_t>(-1);
	};
	size_t Text = static_cast<size_t>(-1);
	for (size_t Index = 0; Index < Inspection.Elements.size(); ++Index)
	{
		if (Inspection.Elements[Index].Id == 0x10000404) { Text = Index; }
	}
	const size_t Bar = Text == static_cast<size_t>(-1) ? Text : ChildOf(Text, 0x100002E7);
	const size_t Up = Bar == static_cast<size_t>(-1) ? Bar : ChildOf(Bar, 0x10000071);
	const size_t Down = Bar == static_cast<size_t>(-1) ? Bar : ChildOf(Bar, 0x10000072);
	const size_t ThumbNode = Bar == static_cast<size_t>(-1) ? Bar : ChildOf(Bar, 1u);
	if (TestTrue(TEXT("the how-to box has its bar, arrows and thumb"), Up < Inspection.Elements.size() &&
		Down < Inspection.Elements.size() && ThumbNode < Inspection.Elements.size()))
	{
		const AcCore::FUiRect& BarBox = Inspection.Elements[Bar].Box;
		const AcCore::FUiRect& UpBox = Inspection.Elements[Up].Box;
		const AcCore::FUiRect& DownBox = Inspection.Elements[Down].Box;
		const AcCore::FUiRect& ThumbBox = Inspection.Elements[ThumbNode].Box;
		TestEqual(TEXT("the up arrow is at the bar's top"), UpBox.Top, BarBox.Top);
		TestEqual(TEXT("the down arrow is at the bar's bottom"), DownBox.Bottom, BarBox.Bottom);
		TestTrue(TEXT("the thumb is between them"), ThumbBox.Top >= UpBox.Bottom && ThumbBox.Bottom <= DownBox.Top);
	}
	// Read the box back as a reader would copy it: a selection from its first line to its last.
	FIntRect Box;
	if (!TestTrue(TEXT("the how-to box is shown"), Retail->Window->FindElementRect(0x10000404, Box))) { return false; }
	Retail->Window->SelectLogAt(0x10000404, Box.Min + FIntPoint(1, 1), false);
	Retail->Window->SelectLogAt(0x10000404, Box.Max - FIntPoint(2, 2), true);
	const FString HowTo = Retail->Window->GetLogSelectionText(0x10000404);
	const FString Expected = IAcOriginalViewUiAppearance::GetRetail()->FormatRetailText(0x23000002, "ID_CharGen_SummaryHowTo", {});
	AddInfo(FString::Printf(TEXT("expected start: %s"), *Expected));
	AddInfo(FString::Printf(TEXT("how-to: %s"), *HowTo));
	TestFalse(TEXT("the how-to text is in the string table"), Expected.IsEmpty());
	TestTrue(TEXT("the how-to box starts with it"), !Expected.IsEmpty() && HowTo.StartsWith(Expected.Left(20)));
	TestTrue(TEXT("and names an Aluvian man's sample names"), HowTo.Contains(
		IAcOriginalViewUiAppearance::GetRetail()->FormatRetailText(0x23000002, "ID_CharGen_AluMaleNames", {}).Left(10)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcRetailCreationChoiceTest,
	"Mattekar.UI.PreWorld.RetailCreatorCatalogChoices",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcRetailCreationChoiceTest::RunTest(const FString&)
{
	UAcPreWorldDomain* Domain = FAcUiModelTestAccess::MakePreWorldDomain();
	AcPreWorldScreenTests::OpenCreation(*Domain->GetModel());
	FAcPreWorldCreationCatalogState Catalog = Domain->GetModel()->GetCreationCatalog();
	Catalog.Options.Add(AcPreWorldScreenTests::MakeOption(AC_PREWORLD_CREATION_OPTION_TEMPLATE,
		1u, 1u, 0u, TEXT("Soldier")));
	const FAcPreWorldCreationStateState& State = Domain->GetModel()->GetCreationState();
	FAcPreWorldCreationDraft Draft;
	TestTrue(TEXT("a preset radio may pick an offered identity choice"),
		Draft.Choose(Catalog, State, EAcPreWorldCreationField::Template, 1) == EAcPreWorldDraftEdit::Applied);
	TestEqual(TEXT("the offered preset is immediately presented"), Draft.Present(State.Echo).template_index, 1);
	TestTrue(TEXT("an unoffered preset is refused"),
		Draft.Choose(Catalog, State, EAcPreWorldCreationField::Template, 999) == EAcPreWorldDraftEdit::Unchanged);
	return true;
}

#endif
