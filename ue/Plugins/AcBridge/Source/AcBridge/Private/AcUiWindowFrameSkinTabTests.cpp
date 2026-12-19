#include "AcUiPresentation.h"
#include "AcUiTheme.h"
#include "Kit/AcUiSkinFrame.h"
#include "Kit/AcUiTabStrip.h"
#include "Kit/AcUiWindowFrame.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/Button.h"
#include "HAL/IConsoleManager.h"
#include "Layout/ArrangedChildren.h"
#include "Layout/Children.h"
#include "Layout/Geometry.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "UObject/Package.h"

/** Target's geometry under Widget laid out in Geometry, found by arranging each level as Slate does; false if absent. */
static bool AcUiFindArrangedGeometry(const SWidget& Widget, const FGeometry& Geometry, const SWidget& Target,
	FGeometry& OutGeometry)
{
	if (&Widget == &Target)
	{
		OutGeometry = Geometry;
		return true;
	}
	FArrangedChildren Arranged(EVisibility::Visible);
	Widget.ArrangeChildren(Geometry, Arranged);
	for (int32 Index = 0; Index < Arranged.Num(); ++Index)
	{
		if (AcUiFindArrangedGeometry(Arranged[Index].Widget.Get(), Arranged[Index].Geometry, Target, OutGeometry))
		{
			return true;
		}
	}
	return false;
}

// #8689: under ACUI a window's tab rows start at the frame's inside edge, as gvbz's main menu window does: the first tab
// of every row (two rows here, as Character's) meets the frame with no bare strip and no second gold line between them,
// and the row reaches the right frame too, so tab_line runs frame to frame. Mattekar keeps its 10-unit inset.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcUiSkinTabRowMeetsFrameTest, "Mattekar.UI.Kit.Skin.TabRowMeetsFrame",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcUiSkinTabRowMeetsFrameTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	IConsoleVariable* SkinVariable = IConsoleManager::Get().FindConsoleVariable(TEXT("ac.Ui.Skin"));
	IConsoleVariable* Forced = IConsoleManager::Get().FindConsoleVariable(TEXT("ac.Ui.Style"));
	IConsoleVariable* AcuiEnabled = IConsoleManager::Get().FindConsoleVariable(TEXT("ac.Ui.Acui"));
	if (!TestNotNull(TEXT("the skin switch exists"), SkinVariable))
	{
		return false;
	}
	const FString SkinBefore = SkinVariable->GetString();
	const TOptional<EAcUiStyle> OverrideBefore = AcUiPresentation::GetUiStyleOverride();
	const int32 ForcedBefore = Forced ? Forced->GetInt() : -1;
	const int32 AcuiBefore = AcuiEnabled ? AcuiEnabled->GetInt() : -1;
	// Each switch's set-by priority too: restoring a value through the console would leave it console-set.
	const EConsoleVariableFlags SkinFlagsBefore = SkinVariable->GetFlags();
	const EConsoleVariableFlags ForcedFlagsBefore = Forced ? Forced->GetFlags() : ECVF_Default;
	const EConsoleVariableFlags AcuiFlagsBefore = AcuiEnabled ? AcuiEnabled->GetFlags() : ECVF_Default;
	if (Forced)
	{
		Forced->Set(-1, ECVF_SetByConsole);
	}
	if (AcuiEnabled)
	{
		AcuiEnabled->Set(1, ECVF_SetByConsole);
	}
	ON_SCOPE_EXIT
	{
		if (Forced)
		{
			Forced->Set(ForcedBefore, ECVF_SetByConsole);
			Forced->SetFlags(ForcedFlagsBefore);
		}
		if (AcuiEnabled)
		{
			AcuiEnabled->Set(AcuiBefore, ECVF_SetByConsole);
			AcuiEnabled->SetFlags(AcuiFlagsBefore);
		}
		SkinVariable->Set(*SkinBefore, ECVF_SetByConsole);
		SkinVariable->SetFlags(SkinFlagsBefore);
		AcUiPresentation::SetUiStyleOverride(OverrideBefore);
		AcUiTheme::Reload();
	};
	SkinVariable->Set(TEXT(""), ECVF_SetByConsole);

	constexpr double WindowWidth = 560.0;
	constexpr double WindowHeight = 400.0;
	// Each row's first tab's left (one entry a row) and the tab row's right edge, in the frame's space.
	// Seams: the docked edges a guest leaves to its host's frame (no seam line drawn), or none.
	const auto MeasureRows = [this](EAcUiStyle Style, int32 Selected, TArray<double>& OutRowLefts, double& OutRight,
		TConstArrayView<FAcUiFrameSeam> Seams)
	{
		AcUiPresentation::SetUiStyleOverride(Style);
		AcUiTheme::Reload();
		UAcUiWindowFrame* Frame = NewObject<UAcUiWindowFrame>(GetTransientPackage(),
			MakeUniqueObjectName(GetTransientPackage(), UAcUiWindowFrame::StaticClass(), TEXT("TabRowFrame")));
		Frame->SetTitle(FText::FromString(TEXT("Character")));
		const TSharedRef<SWidget> Root = Frame->TakeWidget();
		Frame->SetDockedEdges(Seams, Seams.IsEmpty());
		ON_SCOPE_EXIT { Frame->ReleaseSlateResources(true); };
		UAcUiTabStrip* Strip = Frame->GetTabStrip();
		if (!TestNotNull(TEXT("the frame has its tab strip"), Strip))
		{
			return;
		}
		Strip->SetLabels({FText::FromString(TEXT("Attributes")), FText::FromString(TEXT("Skills")),
			FText::FromString(TEXT("Augmentations")), FText::FromString(TEXT("Titles")),
			FText::FromString(TEXT("Property")), FText::FromString(TEXT("Information")),
			FText::FromString(TEXT("Cantrips")), FText::FromString(TEXT("Luminance"))});
		Strip->SetSelectedIndex(Selected);
		Strip->SynchronizeProperties();
		Frame->SynchronizeProperties();
		const FGeometry RootGeometry = FGeometry::MakeRoot(FVector2D(WindowWidth, WindowHeight), FSlateLayoutTransform());
		// The tab row lays out against the width it was given last frame: tick it at its width, then lay out again.
		const TSharedRef<SWidget> StripWidget = Strip->TakeWidget();
		FChildren* StripChildren = StripWidget->GetChildren();
		if (!TestTrue(TEXT("the strip holds its tab row"), StripChildren && StripChildren->Num() > 0))
		{
			return;
		}
		const TSharedRef<SWidget> Row = StripChildren->GetChildAt(0);
		for (int32 Pass = 0; Pass < 3; ++Pass)
		{
			Root->SlatePrepass(1.0f);
			FGeometry PassRowGeometry;
			if (AcUiFindArrangedGeometry(Root.Get(), RootGeometry, Row.Get(), PassRowGeometry))
			{
				Row->Tick(PassRowGeometry, 0.0, 0.0f);
			}
		}
		Root->SlatePrepass(1.0f);
		FGeometry RowGeometry;
		if (!TestTrue(TEXT("the tab row is laid out in the frame"),
			AcUiFindArrangedGeometry(Root.Get(), RootGeometry, Row.Get(), RowGeometry)))
		{
			return;
		}
		OutRight = RootGeometry.AbsoluteToLocal(RowGeometry.GetAbsolutePosition()).X + RowGeometry.GetLocalSize().X;
		OutRowLefts.Reset();
		double LastTop = -1.0;
		for (int32 Index = 0; Index < Strip->GetTabCount(); ++Index)
		{
			const UButton* Tab = Strip->GetTabButton(Index);
			if (!Tab || !Tab->GetCachedWidget().IsValid())
			{
				continue;
			}
			FGeometry TabGeometry;
			if (!AcUiFindArrangedGeometry(Root.Get(), RootGeometry, *Tab->GetCachedWidget(), TabGeometry))
			{
				continue;
			}
			const FVector2D TopLeft = RootGeometry.AbsoluteToLocal(TabGeometry.GetAbsolutePosition());
			if (TopLeft.Y > LastTop + 1.0)
			{
				OutRowLefts.Add(TopLeft.X);
				LastTop = TopLeft.Y;
			}
		}
	};

	TArray<double> RowLefts;
	double Right = 0.0;
	MeasureRows(EAcUiStyle::Mattekar, 0, RowLefts, Right, {});
	if (TestTrue(TEXT("Mattekar lays the tabs out"), RowLefts.Num() > 0))
	{
		TestEqual(TEXT("Mattekar keeps its 10-unit tab inset"), RowLefts[0], 10.0, 0.01);
	}

	AcUiPresentation::SetUiStyleOverride(EAcUiStyle::Acui);
	AcUiTheme::Reload();
	if (!AcUiSkinFrame::IsShown())
	{
		AddWarning(TEXT("ACUI's kit is not imported here: the tab row's frame checks are skipped"));
		return true;
	}
	// The first tab selected (it opens onto the page) and a first tab not selected, on both rows.
	for (const int32 Selected : {0, 6, 3})
	{
		MeasureRows(EAcUiStyle::Acui, Selected, RowLefts, Right, {});
		if (!TestEqual(FString::Printf(TEXT("ACUI (tab %d selected) wraps Character's tabs onto two rows"), Selected),
			RowLefts.Num(), 2))
		{
			continue;
		}
		for (int32 Row = 0; Row < RowLefts.Num(); ++Row)
		{
			TestEqual(FString::Printf(TEXT("ACUI (tab %d selected): row %d's first tab meets the frame's inside edge"),
				Selected, Row), RowLefts[Row], static_cast<double>(AcUiSkinFrame::FrameBand), 0.01);
		}
		TestEqual(FString::Printf(TEXT("ACUI (tab %d selected): the row and its tab_line reach the right frame's inside edge"),
			Selected), Right, WindowWidth - AcUiSkinFrame::FrameBand, 0.01);
	}

	// A guest docked to the left of its host (AcUiWindowManagerDockingRuntime) has a Right seam and no frame there (its
	// host's frame stands at the seam): its rows run to that edge, and the framed left side keeps the inset.
	FAcUiFrameSeam RightSeam;
	RightSeam.Side = EAcUiFrameSide::Right;
	RightSeam.From = 0.0f;
	RightSeam.To = static_cast<float>(WindowHeight);
	MeasureRows(EAcUiStyle::Acui, 0, RowLefts, Right, {RightSeam});
	if (TestEqual(TEXT("ACUI guest: two rows"), RowLefts.Num(), 2))
	{
		for (int32 Row = 0; Row < RowLefts.Num(); ++Row)
		{
			TestEqual(FString::Printf(TEXT("ACUI guest: row %d's first tab meets the framed left side's inside edge"), Row),
				RowLefts[Row], static_cast<double>(AcUiSkinFrame::FrameBand), 0.01);
		}
		TestEqual(TEXT("ACUI guest: the row reaches the seam edge"), Right, static_cast<double>(WindowWidth), 0.01);
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
