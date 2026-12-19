#include "AcCharacterSheet.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcCharacterSheetInternal.h"
#include "AcCharacterSheetTestAccess.h"
#include "AcRetailCharacterText.h"
#include "AcUiPresentation.h"
#include "AcUiSkin.h"
#include "AcUiTextCheck.h"
#include "AcUiTheme.h"
#include "Kit/AcUiSkinScrollBar.h"
#include "Kit/AcUiStateBlock.h"
#include "Kit/AcUiTabStrip.h"
#include "Kit/AcUiWindowFrame.h"

#include "Components/ScrollBox.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

static TArray<FString> CollectInformationRunTexts(const UAcCharacterSheetWidget& Sheet)
{
	TArray<FAcUiTextRun> Runs;
	bool bTruncated = false;
	if (const TSharedPtr<SWidget> Slate = Sheet.GetCachedWidget())
	{
		AcUiTextCheck::CollectSlateRuns(*Slate, FVector2D::ZeroVector, Runs, bTruncated);
	}
	TArray<FString> Texts;
	Texts.Reserve(Runs.Num());
	for (const FAcUiTextRun& Run : Runs)
	{
		Texts.Add(Run.Text);
	}
	return Texts;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcCharacterSheetInformationTabTest,
	"Mattekar.UI.CharacterSheet.InformationTab",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcCharacterSheetInformationTabTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace AcCharacterSheetTestData;
	using Access = FAcCharacterSheetWidgetTestAccess;

	// Shared data extraction and formatting (reused by Original View and the native Information tab).
	const AcCore::FPlayerDescriptionQualities KnownQualities = MakeInformationQualities();
	const FAcCharacterInformation Info = AcRetailCharacter::ReadInformation(KnownQualities, 1350, 1000);
	TestTrue(TEXT("birth date is formatted"), Info.BirthDate.IsSet() && !Info.BirthDate->IsEmpty());
	TestEqual(TEXT("birth date matches shared FormatBirthDate"), Info.BirthDate.Get(FString()),
		AcRetailCharacter::FormatBirthDate(1782668052));
	TestEqual(TEXT("time played matches shared FormatTimePlayed"), Info.TimePlayed.Get(FString()),
		FString(TEXT("3 days 4 hours 12 minutes 5 seconds")));
	TestEqual(TEXT("deaths"), Info.Deaths, 574);
	TestEqual(TEXT("enlightenment tiers"), Info.EnlightenmentTiers, 9);
	TestEqual(TEXT("resistance rank for Str 250 + End 220 = 470"), Info.ResistanceRank, FString(TEXT("Indomitable")));
	TestEqual(TEXT("regeneration rank for Str 250 + 2*End 220 = 690"), Info.RegenerationRank, FString(TEXT("Resilient")));
	TestEqual(TEXT("innate strength"), Info.InnateStrength, 100);
	TestEqual(TEXT("innate endurance"), Info.InnateEndurance, 90);
	TestEqual(TEXT("innate quickness (raw index 2)"), Info.InnateQuickness, 60);
	TestEqual(TEXT("innate coordination (raw index 3)"), Info.InnateCoordination, 75);
	TestEqual(TEXT("innate focus"), Info.InnateFocus, 80);
	TestEqual(TEXT("innate self"), Info.InnateSelf, 55);
	TestEqual(TEXT("chess rating"), Info.ChessRating, 1525);
	TestEqual(TEXT("fishing skill"), Info.FishingSkill, 42);
	TestEqual(TEXT("melee mastery"), Info.MeleeMastery, FString(TEXT("Swords")));
	TestEqual(TEXT("ranged/magic mastery"), Info.RangedMastery, FString(TEXT("Magical Spells")));
	TestEqual(TEXT("summoning mastery"), Info.SummoningMastery, FString(TEXT("Primalist")));
	TestEqual(TEXT("burden penalty at 135% load"), Info.BurdenPenalty, 40);
	TestEqual(TEXT("burden augmentations"), Info.BurdenAugmentations, 3);

	if (!FApp::CanEverRender())
	{
		AddWarning(TEXT("No renderer: painted Information tab assertions skipped"));
		return true;
	}

	FHudLayoutTestViewport Viewport;
	const FScopedTestPreferences Preferences;
	UAcCharacterDomain* Domain = FAcUiModelTestAccess::MakeCharacterDomain();
	UAcUiWindowManager* WindowManager = NewObject<UAcUiWindowManager>();
	UAcCharacterSheetWidget* Sheet = MakeSheet(*this, Viewport, *WindowManager, Domain, Preferences);
	if (Sheet == nullptr)
	{
		return false;
	}
	const TOptional<EAcUiStyle> PriorStyle = AcUiPresentation::GetUiStyleOverride();
	ON_SCOPE_EXIT
	{
		AcUiPresentation::SetUiStyleOverride(PriorStyle);
		Sheet->RemoveFromParent();
	};

	const auto Paint = [&Viewport]()
	{
		for (int32 Frame = 0; Frame < 3; ++Frame)
		{
			PaintHudLayoutTestViewport(Viewport, FIntPoint(1920, 1080));
		}
	};

	FillCharacter(*Domain->GetModel());
	Sheet->SetCharacterSheetOpen(true);
	Sheet->GetWindowFrame()->GetTabStrip()->SelectTab(
		AcCharacterSheetPrivate::TabStripIndex(EAcCharacterSheetTab::Information));
	Paint();

	// Without qualities, the Information tab shows a clean Unavailable state block and stays read-only.
	TestTrue(TEXT("without qualities, shows the unavailable state"),
		Access::State(*Sheet) != nullptr && Access::State(*Sheet)->GetKind() == EAcUiStateKind::Unavailable);
	TestFalse(TEXT("footer stays hidden on Information"), Access::IsFooterShown(*Sheet));
	TestFalse(TEXT("search box stays hidden on Information"), Access::Search(*Sheet)->IsVisible());

	// With known qualities (burdened at 135%), every fact and heading appears in the painted text runs
	// (collecting both the top of the scroll box and after scrolling to the bottom for Masteries and Burden).
	Access::SetInformationFromQualities(*Sheet, KnownQualities, 1350, 1000);
	Access::Scroll(*Sheet)->ScrollToStart();
	Paint();
	TArray<FString> Runs = CollectInformationRunTexts(*Sheet);
	Access::Scroll(*Sheet)->ScrollToEnd();
	Paint();
	Runs.Append(CollectInformationRunTexts(*Sheet));

	const auto ExpectRun = [&](const TCHAR* Label, const FString& Expected)
	{
		TestTrue(FString::Printf(TEXT("%s: '%s' appears on Information tab"), Label, *Expected),
			Runs.Contains(Expected));
	};
	ExpectRun(TEXT("Character heading"), TEXT("Character"));
	ExpectRun(TEXT("Resistances heading"), TEXT("Resistances"));
	ExpectRun(TEXT("Innate attributes heading"), TEXT("Innate Attributes"));
	ExpectRun(TEXT("Masteries heading"), TEXT("Masteries"));
	ExpectRun(TEXT("Burden heading"), TEXT("Burden"));
	ExpectRun(TEXT("birth date"), AcRetailCharacter::FormatBirthDate(1782668052));
	ExpectRun(TEXT("time played"), TEXT("3 days 4 hours 12 minutes 5 seconds"));
	ExpectRun(TEXT("deaths"), TEXT("574"));
	ExpectRun(TEXT("enlightenment tiers"), TEXT("9"));
	ExpectRun(TEXT("chess rating"), TEXT("1,525"));
	ExpectRun(TEXT("fishing skill"), TEXT("42"));
	ExpectRun(TEXT("resistance rating"), TEXT("Indomitable"));
	ExpectRun(TEXT("regeneration rating"), TEXT("Resilient"));
	ExpectRun(TEXT("melee mastery"), TEXT("Swords"));
	ExpectRun(TEXT("ranged/magic mastery"), TEXT("Magical Spells"));
	ExpectRun(TEXT("summoning mastery"), TEXT("Primalist"));
	ExpectRun(TEXT("burden load"), TEXT("1,350 / 1,000 (135%)"));
	ExpectRun(TEXT("burden penalty"), TEXT("40% (350 over capacity)"));
	ExpectRun(TEXT("burden augmentations"), TEXT("3 (+60% capacity)"));

	// Innate attributes appear in retail display order (Coordination before Quickness) with their own values.
	const int32 CoordLabel = Runs.IndexOfByKey(FString(TEXT("Coordination")));
	const int32 QuickLabel = Runs.IndexOfByKey(FString(TEXT("Quickness")));
	if (TestTrue(TEXT("Coordination appears before Quickness"), CoordLabel != INDEX_NONE && QuickLabel != INDEX_NONE &&
		CoordLabel < QuickLabel))
	{
		TestTrue(TEXT("Coordination pairs with its innate value 75"),
			Runs.IsValidIndex(CoordLabel + 1) && Runs[CoordLabel + 1] == TEXT("75"));
		TestTrue(TEXT("Quickness pairs with its innate value 60"),
			Runs.IsValidIndex(QuickLabel + 1) && Runs[QuickLabel + 1] == TEXT("60"));
	}

	// Default qualities (no birth/played, default chess 1400, no masteries, unburdened).
	AcCore::FPlayerDescriptionQualities EmptyQualities;
	Access::SetInformationFromQualities(*Sheet, EmptyQualities, 200, 1000);
	Access::Scroll(*Sheet)->ScrollToStart();
	Paint();
	TArray<FString> DefaultRuns = CollectInformationRunTexts(*Sheet);
	Access::Scroll(*Sheet)->ScrollToEnd();
	Paint();
	DefaultRuns.Append(CollectInformationRunTexts(*Sheet));
	TestTrue(TEXT("default chess rating 1,400 appears"), DefaultRuns.Contains(TEXT("1,400")));
	TestTrue(TEXT("unburdened load appears"), DefaultRuns.Contains(TEXT("200 / 1,000 (20%)")));
	TestTrue(TEXT("unset masteries/penalty/resist show None"), DefaultRuns.Contains(TEXT("None")));
	TestFalse(TEXT("absent birth date omits Born row"), DefaultRuns.Contains(TEXT("Born")));
	TestFalse(TEXT("absent time played omits Time played row"), DefaultRuns.Contains(TEXT("Time Played")));

	// Under ACUI, the read-only Information scroll box still receives list_box framing and clears it on Mattekar.
	Access::SetInformationFromQualities(*Sheet, KnownQualities, 450, 1000);
	AcUiPresentation::SetUiStyleOverride(EAcUiStyle::Acui);
	Paint();
	if (AcUiSkin::Find(TEXT("list_box")) != nullptr && AcUiSkinScrollBar::HasPieces(EAcUiScrollLook::Standard))
	{
		TestTrue(TEXT("ACUI frames Information scroll box in list_box"),
			AcUiSkinScrollBar::HasListBoxFrame(*Access::Scroll(*Sheet)));
		AcUiPresentation::SetUiStyleOverride(EAcUiStyle::Mattekar);
		Paint();
		TestFalse(TEXT("Mattekar clears list_box framing"),
			AcUiSkinScrollBar::HasListBoxFrame(*Access::Scroll(*Sheet)));
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
