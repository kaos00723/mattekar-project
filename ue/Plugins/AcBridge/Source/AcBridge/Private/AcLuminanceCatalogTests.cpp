#include "AcLuminanceCatalog.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcCharacterSheet.h"
#include "AcCharacterSheetInternal.h"
#include "AcCharacterSheetTestAccess.h"
#include "AcCoreCharacterProjection.h"
#include "AcNativeCharacterData.h"
#include "AcUiPresentation.h"
#include "AcUiTheme.h"
#include "Kit/AcUiListRow.h"
#include "Kit/AcUiRichTooltip.h"
#include "Kit/AcUiSection.h"
#include "Kit/AcUiSkinScrollBar.h"
#include "Kit/AcUiTabStrip.h"
#include "Kit/AcUiWindowFrame.h"

#include "Blueprint/WidgetTree.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

// #8747: unit tests on fixtures for the aura-to-seer table, derived spent luminance,
// rival-seer disambiguation, native character projection, and the Character window's Luminance page.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcLuminanceCatalogTableTest,
	"Mattekar.UI.Luminance.Catalog",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcLuminanceCatalogTableTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	const TConstArrayView<FAcLuminanceSeerDefinition> Seers = AcLuminanceCatalog::GetSeers();
	const TConstArrayView<FAcLuminanceAuraDefinition> Auras = AcLuminanceCatalog::GetAuras();
	TestEqual(TEXT("five seers"), Seers.Num(), 5);
	TestEqual(TEXT("eighteen seer-aura rows"), Auras.Num(), 18);

	// Zero fixture: 0 / 19,000,000 (0%), every aura rank 0.
	const FAcLuminanceAuraProperties Empty;
	const FAcLuminanceSummary EmptySummary = AcLuminanceCatalog::Evaluate(Empty);
	TestEqual(TEXT("empty spent"), EmptySummary.SpentLuminance, static_cast<int64>(0));
	TestEqual(TEXT("maximum total"), EmptySummary.MaximumTotalLuminance, static_cast<int64>(19000000));
	TestEqual(TEXT("empty percent"), EmptySummary.SpentPercent, 0);
	TestFalse(TEXT("no rival seer identified when empty"), EmptySummary.ActiveRivalSeer.IsSet());
	TestEqual(TEXT("empty formatted header"), AcLuminanceCatalog::FormatSpentSummary(EmptySummary),
		FString(TEXT("0 / 19,000,000 (0%)")));

	// Partial fixture matching ACUI's luminance_filled sample:
	// Nalicana: Aetheric Vision 5, Glory 3, Temperance 0, Protection 2, Valor 5, Purity 1,
	// Mana Infusion 5, Mana Flow 0, Craftsman 4, World 6 (= 6,600,000) + Specialization 2 (= 750,000) = 7,350,000 (39%).
	FAcLuminanceAuraProperties Partial;
	Partial.SurgeChance = 5;
	Partial.CritDamage = 3;
	Partial.CritReduction = 0;
	Partial.DamageReduction = 2;
	Partial.DamageRating = 5;
	Partial.HealingRating = 1;
	Partial.ItemManaGain = 5;
	Partial.ItemManaUsage = 0;
	Partial.SkilledCraft = 4;
	Partial.AllSkills = 6;
	Partial.SkilledSpec = 2;
	const FAcLuminanceSummary PartialSummary = AcLuminanceCatalog::Evaluate(Partial);
	TestEqual(TEXT("partial spent derived once without double-counting Specialization"),
		PartialSummary.SpentLuminance, static_cast<int64>(7350000));
	TestEqual(TEXT("partial percent rounds to 39%"), PartialSummary.SpentPercent, 39);
	TestEqual(TEXT("partial formatted header"), AcLuminanceCatalog::FormatSpentSummary(PartialSummary),
		FString(TEXT("7,350,000 / 19,000,000 (39%)")));
	TestFalse(TEXT("Specialization alone is ambiguous between Ka'hiri and Shade of Lady Adja"),
		PartialSummary.ActiveRivalSeer.IsSet());
	// Row 10 (index 10, Id 11) is Ka'hiri Specialization; Row 12 (index 12, Id 13) is Adja Specialization.
	TestEqual(TEXT("Ka'hiri Specialization shows 2 when ambiguous"), PartialSummary.Ranks[10], 2);
	TestEqual(TEXT("Adja Specialization shows 2 when ambiguous"), PartialSummary.Ranks[12], 2);
	TestEqual(TEXT("Nalicana World shows 6"), PartialSummary.Ranks[9], 6);

	// Full Nalicana + Shade of Lady Adja (matching ACUI's luminance.png): 19,000,000 / 19,000,000 (100%).
	FAcLuminanceAuraProperties FullAdja;
	FullAdja.SurgeChance = 5;
	FullAdja.CritDamage = 5;
	FullAdja.CritReduction = 5;
	FullAdja.DamageReduction = 10;	// 5 Protection + 5 Invulnerability
	FullAdja.DamageRating = 5;		// 5 Valor
	FullAdja.HealingRating = 5;
	FullAdja.ItemManaGain = 5;
	FullAdja.ItemManaUsage = 5;
	FullAdja.SkilledCraft = 5;
	FullAdja.AllSkills = 10;
	FullAdja.SkilledSpec = 5;		// 5 Specialization
	const FAcLuminanceSummary AdjaSummary = AcLuminanceCatalog::Evaluate(FullAdja);
	TestEqual(TEXT("full Adja spent"), AdjaSummary.SpentLuminance, static_cast<int64>(19000000));
	TestEqual(TEXT("full Adja percent"), AdjaSummary.SpentPercent, 100);
	TestEqual(TEXT("full Adja formatted header"), AcLuminanceCatalog::FormatSpentSummary(AdjaSummary),
		FString(TEXT("19,000,000 / 19,000,000 (100%)")));
	TestTrue(TEXT("Adja identified uniquely"),
		AdjaSummary.ActiveRivalSeer.IsSet() && AdjaSummary.ActiveRivalSeer.GetValue() == EAcLuminanceSeer::ShadeOfLadyAdja);
	TestEqual(TEXT("Ka'hiri Specialization cleared when Adja is active"), AdjaSummary.Ranks[10], 0);
	TestEqual(TEXT("Adja Specialization shows 5"), AdjaSummary.Ranks[12], 5);
	TestEqual(TEXT("Adja Invulnerability shows 5"), AdjaSummary.Ranks[13], 5);
	TestEqual(TEXT("Lord Tyragar Invulnerability cleared when Adja is active"), AdjaSummary.Ranks[17], 0);

	// Liam of Gelid disambiguation (Retribution + Destruction).
	FAcLuminanceAuraProperties Liam;
	Liam.CritDamage = 7;		// 5 Glory + 2 Retribution
	Liam.DamageRating = 8;		// 5 Valor + 3 Destruction
	const FAcLuminanceSummary LiamSummary = AcLuminanceCatalog::Evaluate(Liam);
	TestTrue(TEXT("Liam identified uniquely"),
		LiamSummary.ActiveRivalSeer.IsSet() && LiamSummary.ActiveRivalSeer.GetValue() == EAcLuminanceSeer::LiamOfGelid);
	TestEqual(TEXT("Ka'hiri Destruction cleared when Liam is active"), LiamSummary.Ranks[11], 0);
	TestEqual(TEXT("Liam Retribution shows 2"), LiamSummary.Ranks[14], 2);
	TestEqual(TEXT("Liam Destruction shows 3"), LiamSummary.Ranks[15], 3);
	// 1,000,000 (Glory) + 1,000,000 (Valor) + 750,000 (Retribution 2) + 1,200,000 (Destruction 3) = 3,950,000.
	TestEqual(TEXT("Liam spent"), LiamSummary.SpentLuminance, static_cast<int64>(3950000));

	// Lord Tyragar disambiguation (Hardening alone uniquely identifies Tyragar).
	FAcLuminanceAuraProperties Tyragar;
	Tyragar.CritReduction = 6;	// 5 Temperance + 1 Hardening
	const FAcLuminanceSummary TyragarSummary = AcLuminanceCatalog::Evaluate(Tyragar);
	TestTrue(TEXT("Tyragar identified uniquely"),
		TyragarSummary.ActiveRivalSeer.IsSet() && TyragarSummary.ActiveRivalSeer.GetValue() == EAcLuminanceSeer::LordTyragar);
	TestEqual(TEXT("Tyragar Hardening shows 1"), TyragarSummary.Ranks[16], 1);

	// Negative / out-of-range values clamp cleanly; NextRankCost returns 0 at maximum.
	FAcLuminanceAuraProperties Extreme;
	Extreme.SurgeChance = -4;
	Extreme.AllSkills = 99;
	const FAcLuminanceSummary ExtremeSummary = AcLuminanceCatalog::Evaluate(Extreme);
	TestEqual(TEXT("negative rank clamps to 0"), ExtremeSummary.Ranks[0], 0);
	TestEqual(TEXT("over-max World clamps to 10"), ExtremeSummary.Ranks[9], 10);
	TestEqual(TEXT("World spent at max is 5,500,000"), ExtremeSummary.SpentLuminance, static_cast<int64>(5500000));
	const FAcLuminanceAuraDefinition* World = AcLuminanceCatalog::FindAuraById(10);
	if (TestNotNull(TEXT("World aura found by id"), World))
	{
		TestEqual(TEXT("World rank 1 cost"), AcLuminanceCatalog::NextRankCost(*World, 0), static_cast<int64>(100000));
		TestEqual(TEXT("World rank 10 cost"), AcLuminanceCatalog::NextRankCost(*World, 9), static_cast<int64>(1000000));
		TestEqual(TEXT("World next rank cost at max is 0"), AcLuminanceCatalog::NextRankCost(*World, 10), static_cast<int64>(0));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcLuminanceNativeProjectionTest,
	"Mattekar.UI.Luminance.NativeProjection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcLuminanceNativeProjectionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FAcNativeCharacterData Source{};
	Source.PlayerId = 0x50000001u;
	Source.Qualities.Attributes.WireMask = 0x1FF;
	for (int32 Index = 0; Index < 6; ++Index)
	{
		Source.Qualities.Attributes.Attributes[Index].InitialLevel = 60;
	}
	auto& Integers = Source.Qualities.Properties.Integers.Entries;
	Integers[25] = 275;
	Integers[333] = 8;
	Integers[334] = 5;
	Integers[335] = 7;
	Integers[336] = 4;
	Integers[338] = 5;
	Integers[339] = 3;
	Integers[340] = 2;
	Integers[342] = 1;
	Integers[343] = 4;
	Integers[344] = 0;
	Integers[365] = 6;
	auto& Longs = Source.Qualities.Properties.LongIntegers.Entries;
	Longs[6] = 420000;
	Longs[7] = 1000000;

	FAcCoreCharacterTables Tables{};
	for (size_t Index = 0; Index < Tables.Qualities.VitalFormulas.size(); ++Index)
	{
		Tables.Qualities.VitalFormulas[Index].Divisor = 1;
	}
	FAcCharacterSnapshotState Snapshot;
	FAcCharacterBuffSplitState Split;
	if (!TestTrue(TEXT("native character projects"),
		AcProjectNativeCharacter(Source, Tables, 1u, 2u, Snapshot, Split)))
	{
		return false;
	}
	TestEqual(TEXT("AvailableLuminance"), Snapshot.AvailableLuminance, static_cast<int64>(420000));
	TestEqual(TEXT("MaximumLuminance"), Snapshot.MaximumLuminance, static_cast<int64>(1000000));
	TestEqual(TEXT("DamageRating 333"), Snapshot.LuminanceAuras.DamageRating, 8);
	TestEqual(TEXT("DamageReduction 334"), Snapshot.LuminanceAuras.DamageReduction, 5);
	TestEqual(TEXT("CritDamage 335"), Snapshot.LuminanceAuras.CritDamage, 7);
	TestEqual(TEXT("CritReduction 336"), Snapshot.LuminanceAuras.CritReduction, 4);
	TestEqual(TEXT("SurgeChance 338"), Snapshot.LuminanceAuras.SurgeChance, 5);
	TestEqual(TEXT("ItemManaUsage 339"), Snapshot.LuminanceAuras.ItemManaUsage, 3);
	TestEqual(TEXT("ItemManaGain 340"), Snapshot.LuminanceAuras.ItemManaGain, 2);
	TestEqual(TEXT("HealingRating 342"), Snapshot.LuminanceAuras.HealingRating, 1);
	TestEqual(TEXT("SkilledCraft 343"), Snapshot.LuminanceAuras.SkilledCraft, 4);
	TestEqual(TEXT("SkilledSpec 344"), Snapshot.LuminanceAuras.SkilledSpec, 0);
	TestEqual(TEXT("AllSkills 365"), Snapshot.LuminanceAuras.AllSkills, 6);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcCharacterSheetLuminancePageTest,
	"Mattekar.UI.CharacterSheet.LuminancePage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcCharacterSheetLuminancePageTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace AcCharacterSheetTestData;
	using Access = FAcCharacterSheetWidgetTestAccess;
	if (!FApp::CanEverRender())
	{
		AddWarning(TEXT("No renderer: the painted Luminance page checks are skipped"));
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
	AcUiPresentation::SetUiStyleOverride(EAcUiStyle::Mattekar);
	ON_SCOPE_EXIT
	{
		AcUiPresentation::SetUiStyleOverride(PriorStyle);
		Sheet->RemoveFromParent();
	};
	UAcCharacterModel& Model = *Domain->GetModel();
	FillCharacter(Model);
	Sheet->SetCharacterSheetOpen(true);
	Sheet->GetWindowFrame()->GetTabStrip()->SelectTab(
		AcCharacterSheetPrivate::TabStripIndex(EAcCharacterSheetTab::Luminance));
	PaintHudLayoutTestViewport(Viewport, FIntPoint(1920, 1080));

	UTextBlock* SpentLabel = Cast<UTextBlock>(Sheet->WidgetTree->FindWidget(TEXT("CharacterLuminanceSpentLabel")));
	UTextBlock* SpentValue = Cast<UTextBlock>(Sheet->WidgetTree->FindWidget(TEXT("CharacterLuminanceSpentValue")));
	if (!TestTrue(TEXT("Luminance Spent row is built and visible"),
		SpentLabel != nullptr && SpentValue != nullptr && SpentValue->IsVisible()))
	{
		return false;
	}
	TestEqual(TEXT("spent label"), SpentLabel->GetText().ToString(), FString(TEXT("Luminance Spent")));
	TestEqual(TEXT("initial spent value"), SpentValue->GetText().ToString(), FString(TEXT("0 / 19,000,000 (0%)")));
	TestEqual(TEXT("all 18 aura rows shown"), Sheet->GetVisibleRowCount(), 18);

	// All five seer sections are present with no trailing count.
	for (const FAcLuminanceSeerDefinition& Seer : AcLuminanceCatalog::GetSeers())
	{
		const FString SectionName = AcCharacterSheetPrivate::SectionWidgetName(FName(Seer.SectionKey));
		UAcUiSection* Section = Cast<UAcUiSection>(Sheet->WidgetTree->FindWidget(FName(*SectionName)));
		TestTrue(FString::Printf(TEXT("seer section %s exists and matches heading"), *SectionName),
			Section != nullptr && Section->GetTitle().ToString() == Seer.Heading && Section->GetCount() == -1);
	}

	// Raise a few auras live and verify counts, tones, header total and rich tooltip update in place.
	FAcLuminanceAuraProperties Raised;
	Raised.SurgeChance = 5;		// Aetheric Vision 5/5 (full -> Positive)
	Raised.CritDamage = 3;		// Glory 3/5 (partial -> Accent on Mattekar/Classic, Warning on ACUI)
	Raised.AllSkills = 6;		// World 6/10 (partial)
	Raised.SkilledSpec = 5;		// Adja Specialization 5/5
	Raised.DamageReduction = 10;	// Protection 5/5 + Adja Invulnerability 5/5
	FAcUiModelTestAccess::SetLuminance(Model, 250000, 1000000, Raised);
	FillCharacter(Model);
	PaintHudLayoutTestViewport(Viewport, FIntPoint(1920, 1080));

	// 1,000,000 (Surge) + 450,000 (Glory 3) + 1,000,000 (Protection 5) + 2,100,000 (World 6) + 4,500,000 (Adja) = 9,050,000 (48%).
	TestEqual(TEXT("live updated spent header"), SpentValue->GetText().ToString(), FString(TEXT("9,050,000 / 19,000,000 (48%)")));
	UAcUiListRow* AethericVision = Cast<UAcUiListRow>(Sheet->WidgetTree->FindWidget(TEXT("CharacterLuminanceAuraRow1")));
	UAcUiListRow* Glory = Cast<UAcUiListRow>(Sheet->WidgetTree->FindWidget(TEXT("CharacterLuminanceAuraRow2")));
	UAcUiListRow* Temperance = Cast<UAcUiListRow>(Sheet->WidgetTree->FindWidget(TEXT("CharacterLuminanceAuraRow3")));
	UAcUiListRow* AdjaSpec = Cast<UAcUiListRow>(Sheet->WidgetTree->FindWidget(TEXT("CharacterLuminanceAuraRow13")));
	if (!TestTrue(TEXT("aura rows exist"), AethericVision && Glory && Temperance && AdjaSpec))
	{
		return false;
	}
	TestEqual(TEXT("Aetheric Vision count"), AethericVision->GetCellText(0).ToString(), FString(TEXT("5/5")));
	TestEqual(TEXT("Aetheric Vision tone is green"), AethericVision->GetCellTone(0), EAcUiTone::Positive);
	TestEqual(TEXT("Glory count"), Glory->GetCellText(0).ToString(), FString(TEXT("3/5")));
	TestEqual(TEXT("Glory tone is gold on Mattekar"), Glory->GetCellTone(0), EAcUiTone::Accent);
	TestEqual(TEXT("Temperance count"), Temperance->GetCellText(0).ToString(), FString(TEXT("0/5")));
	TestEqual(TEXT("Temperance tone is muted"), Temperance->GetCellTone(0), EAcUiTone::Muted);
	TestEqual(TEXT("Adja Specialization count"), AdjaSpec->GetCellText(0).ToString(), FString(TEXT("5/5")));

	// Rich tooltip reports seer, rank, spent and next rank cost.
	const FAcUiRichTooltipContent GloryTip = Access::RowTooltip(*Sheet, EAcCharacterSheetRowKind::LuminanceAura, 2);
	TestTrue(TEXT("Glory tooltip populated"), GloryTip.Lines.Num() >= 4);

	// Switching to ACUI keeps list_box framing and switches partial rank tone to ACUI's yellow-gold (color.warning #E2C456).
	AcUiPresentation::SetUiStyleOverride(EAcUiStyle::Acui);
	PaintHudLayoutTestViewport(Viewport, FIntPoint(1920, 1080));
	TestEqual(TEXT("Glory tone uses ACUI yellow-gold warning token"), Glory->GetCellTone(0), EAcUiTone::Warning);
	TestTrue(TEXT("ACUI frames the Luminance scroll box with list_box"),
		AcUiSkinScrollBar::HasListBoxFrame(*Access::Scroll(*Sheet)));

	// Switching to Classic restores gold Accent tone.
	AcUiPresentation::SetUiStyleOverride(EAcUiStyle::Classic);
	PaintHudLayoutTestViewport(Viewport, FIntPoint(1920, 1080));
	TestEqual(TEXT("Glory tone is gold on Classic"), Glory->GetCellTone(0), EAcUiTone::Accent);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
