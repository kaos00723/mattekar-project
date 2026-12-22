// Per-tab content builders for UAcCharacterSheetWidget: the Attributes, Skills, Augmentations and Titles
// tabs. The Attributes tab's header and the stat footer are in AcCharacterSheetHeader.cpp; the Property
// tab's builder lives with the housing actions (AcCharacterSheetHousing.cpp); the shared row, section, state
// and footer helpers are in AcCharacterSheetContent.cpp. Shared helpers live in AcCharacterSheetInternal.h.

#include "AcCharacterSheet.h"
#include "AcCharacterSheetInternal.h"
#include "AcCharacterCantrips.h"
#include "AcCharacterDomain.h"
#include "AcCharacterTitleCatalog.h"
#include "AcLuminanceCatalog.h"
#include "AcTooltipWidget.h"
#include "AcTextStyle.h"
#include "AcUiClassicArt.h"
#include "AcUiTheme.h"
#include "Kit/AcUiListRow.h"

#include "Blueprint/WidgetTree.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"

THIRD_PARTY_INCLUDES_START
#include "ac_bridge_protocol.h"
THIRD_PARTY_INCLUDES_END

static FName AcquiredAugmentationSection(const FString& Category)
{
	return FName(*FString::Printf(
		TEXT("Augmentations.Acquired.%s"),
		Category.IsEmpty() ? TEXT("Other") : *Category));
}

static bool CharacterNameLess(const FString& Left, int32 LeftId,
	const FString& Right, int32 RightId)
{
	const int32 Compared = Left.Compare(Right, ESearchCase::IgnoreCase);
	return Compared == 0 ? LeftId < RightId : Compared < 0;
}

/** Where retail's Attributes page lists an attribute: Strength, Endurance, Coordination, Quickness, Focus, Self. */
static int32 RetailAttributeOrder(int32 AttributeId)
{
	switch (AttributeId)
	{
	case 1: return 0; // Strength
	case 2: return 1; // Endurance
	case 4: return 2; // Coordination
	case 3: return 3; // Quickness
	case 5: return 4; // Focus
	case 6: return 5; // Self
	default: return 6 + AttributeId;
	}
}

void UAcCharacterSheetWidget::BuildAttributes()
{
	// One list, as retail's: the six attributes, then the vitals a little apart. They never change in number,
	// so there is nothing to collapse.
	TArray<FAcCharacterStatValue> Primaries = Model->GetPrimaries();
	Primaries.StableSort([](const FAcCharacterStatValue& Left, const FAcCharacterStatValue& Right)
	{
		return RetailAttributeOrder(Left.Id) < RetailAttributeOrder(Right.Id);
	});
	for (const FAcCharacterStatValue& Value : Primaries)
	{
		AddStatRow(Content, Value);
	}
	bool bFirstVital = true;
	for (const FAcCharacterStatValue& Value : Model->GetVitals())
	{
		AddStatRow(Content, Value, bFirstVital && Primaries.Num() > 0 ? 10.0f : 0.0f);
		bFirstVital = false;
	}
}

void UAcCharacterSheetWidget::BuildSkills()
{
	TArray<FAcCharacterSkillValue> Skills = Model->GetSkills();
	// A skill the client's skill table no longer has (the retired weapon skills, Awareness, Arms and Armor Repair, ...)
	// is not listed, as retail's own page leaves it out (AcRetailCharacterPages.cpp).
	Skills.RemoveAll([](const FAcCharacterSkillValue& Skill)
	{
		return (Skill.Flags & AC_CHARACTER_RECORD_UNAVAILABLE) != 0;
	});
	// #9101: retail lists each group by name.
	Skills.Sort([](const FAcCharacterSkillValue& Left, const FAcCharacterSkillValue& Right)
	{
		return CharacterNameLess(Left.Name, Left.Id, Right.Name, Right.Id);
	});

	// Retail's four headings over one list, none collapsing (#7636: "drop the collapsable headers"), every one shown
	// even when it has no skills, as retail's page shows them. #2418: every skill keeps its row and place; a search
	// hides those it leaves out, and a heading with none of its skills left.
	int32 TotalMatches = 0;
	bool bFirstHeading = true;
	auto BuildGroup = [&](const TCHAR* Key, const FText& Label, EAcCharacterAdvancementClass Class)
	{
		int32 Matches = 0;
		for (const FAcCharacterSkillValue& Skill : Skills)
		{
			Matches += Skill.GetListedClass() == Class && SkillMatchesSearch(Skill) ? 1 : 0;
		}
		TotalMatches += Matches;
		UWidget* Heading = PlacePageHeading(FName(*FString::Printf(TEXT("CharacterSkillHeading%s"), Key)), Label,
			FMargin(0.0f, bFirstHeading ? 2.0f : 12.0f, 0.0f, 3.0f));
		bFirstHeading = false;
		const ESlateVisibility HeadingVisibility = SkillSearchText.IsEmpty() || Matches > 0
			? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed;
		if (Heading->GetVisibility() != HeadingVisibility)
		{
			Heading->SetVisibility(HeadingVisibility);
		}
		for (const FAcCharacterSkillValue& Skill : Skills)
		{
			if (Skill.GetListedClass() == Class)
			{
				AddSkillRow(Content, Skill, SkillMatchesSearch(Skill));
			}
		}
	};
	BuildGroup(TEXT("Specialized"), NSLOCTEXT("MattekarCharacter", "SkillsSpecialized", "Specialized"),
		EAcCharacterAdvancementClass::Specialized);
	BuildGroup(TEXT("Trained"), NSLOCTEXT("MattekarCharacter", "SkillsTrained", "Trained"),
		EAcCharacterAdvancementClass::Trained);
	BuildGroup(TEXT("UsableUntrained"), NSLOCTEXT("MattekarCharacter", "SkillsUsableUntrained", "Usable Untrained"),
		EAcCharacterAdvancementClass::Untrained);
	BuildGroup(TEXT("UnusableUntrained"), NSLOCTEXT("MattekarCharacter", "SkillsUnusableUntrained", "Unusable Untrained"),
		EAcCharacterAdvancementClass::Unavailable);
	if (!SkillSearchText.IsEmpty() && TotalMatches == 0)
	{
		// The state says so and offers the way out.
		ShowState(EAcUiStateKind::Empty, NSLOCTEXT("MattekarCharacter", "NoSkillsMatch", "No skills match"),
			FText::GetEmpty(), NSLOCTEXT("MattekarCharacter", "ClearSearch", "Clear Search"));
	}
}

void UAcCharacterSheetWidget::BuildAugmentations()
{
	TArray<FAcCharacterAugmentationValue> Values = Model->GetAugmentations();
	Values.Sort([](
		const FAcCharacterAugmentationValue& Left,
		const FAcCharacterAugmentationValue& Right)
	{
		if (Left.bAcquired != Right.bAcquired)
		{
			return Left.bAcquired;
		}
		const int32 CategoryCompared =
			Left.Category.Compare(Right.Category, ESearchCase::IgnoreCase);
		if (CategoryCompared != 0)
		{
			return CategoryCompared < 0;
		}
		return CharacterNameLess(
			Left.Name, Left.CatalogId, Right.Name, Right.CatalogId);
	});

	TMap<FString, TArray<const FAcCharacterAugmentationValue*>> Acquired;
	TArray<const FAcCharacterAugmentationValue*> NotAcquired;
	for (const FAcCharacterAugmentationValue& Value : Values)
	{
		if (Value.bAcquired)
		{
			Acquired.FindOrAdd(
				Value.Category.IsEmpty() ? TEXT("Other") : Value.Category).Add(&Value);
		}
		else
		{
			NotAcquired.Add(&Value);
		}
	}
	TArray<FString> Categories;
	Acquired.GetKeys(Categories);
	Categories.Sort([](const FString& Left, const FString& Right)
	{
		return Left.Compare(Right, ESearchCase::IgnoreCase) < 0;
	});
	for (const FString& Category : Categories)
	{
		const FName Section = AcquiredAugmentationSection(Category);
		const TArray<const FAcCharacterAugmentationValue*>& Group =
			Acquired.FindChecked(Category);
		// The category as the catalogue names it (a runtime name: never recased).
		if (UVerticalBox* Rows = AddSection(Content, Section, FText::FromString(Category), Group.Num()))
		{
			for (const FAcCharacterAugmentationValue* Value : Group)
			{
				AddAugmentationRow(Rows, *Value);
			}
		}
	}
	if (UVerticalBox* Rows = AddSection(
		Content, AcCharacterSheetPrivate::SectionAugNotAcquired,
		NSLOCTEXT("MattekarCharacter", "SectionNotAcquired", "Not Acquired"), NotAcquired.Num()))
	{
		for (const FAcCharacterAugmentationValue* Value : NotAcquired)
		{
			AddAugmentationRow(Rows, *Value);
		}
	}
}

void UAcCharacterSheetWidget::BuildTitles()
{
	if (TitleModel == nullptr)
	{
		return;
	}
	// #2418: the page's text blocks and rows are kept and placed again; the search hides the rows it leaves out.
	TArray<FAcTitleValue> Values = TitleModel->GetTitles();
	const auto IsUnnamed = [](int32 TitleId)
	{
		return TitleId > 0 && AcFindCharacterTitleName(static_cast<uint32>(TitleId)).IsEmpty();
	};
	// The session's DATs may name every title without the catalog.
	if (!TitleModel->HasStaticCatalog() && (IsUnnamed(TitleModel->GetCurrentTitleId()) ||
		Values.ContainsByPredicate([&IsUnnamed](const FAcTitleValue& Value) { return IsUnnamed(Value.Id); })))
	{
		PlacePageText(TEXT("CharacterTitlesNamesMissing"), NSLOCTEXT("MattekarCharacter", "TitleNamesMissing",
			"Title names couldn't be loaded, so titles show by number."), 11, AcTextStyle::Warning(),
			FMargin(0.0f, 0.0f, 0.0f, 8.0f))->SetAutoWrapText(true);
	}
	const FString CurrentName = TitleModel->GetCurrentTitleName();
	const auto ShowNoTitles = [this]()
	{
		ShowState(EAcUiStateKind::Empty, NSLOCTEXT("MattekarCharacter", "NoTitles", "No titles yet"),
			NSLOCTEXT("MattekarCharacter", "NoTitlesDetail", "Titles you earn appear here."));
	};
	if (Values.IsEmpty() && CurrentName.IsEmpty())
	{
		ShowNoTitles();
		return;
	}
	PlacePageHeading(TEXT("CharacterTitlesCurrentHeading"),
		NSLOCTEXT("MattekarCharacter", "CurrentTitleHeading", "Current Title"), FMargin(0.0f, 0.0f, 0.0f, 4.0f));
	PlacePageText(TEXT("CharacterTitlesCurrent"),
		CurrentName.IsEmpty() ? NSLOCTEXT("MattekarCharacter", "NoTitle", "No title") : FText::FromString(CurrentName),
		16, AcTextStyle::Info(), FMargin(0.0f, 3.0f, 0.0f, 4.0f));
	if (Values.IsEmpty())
	{
		// A server may display a title it doesn't list as earned.
		ShowNoTitles();
		return;
	}
	int32 MatchCount = 0;
	for (const FAcTitleValue& Value : Values)
	{
		MatchCount += TitleMatchesSearch(Value) ? 1 : 0;
	}
	PlacePageHeading(TEXT("CharacterTitlesEarnedHeading"),
		FText::Format(NSLOCTEXT("MattekarCharacter", "EarnedTitlesHeading", "Earned Titles ({0})"),
			FText::AsNumber(MatchCount)), FMargin(0.0f, 14.0f, 0.0f, 4.0f));
	for (const FAcTitleValue& Value : Values)
	{
		AddRow(Content, EAcCharacterSheetRowKind::Title, Value.Id,
			FText::FromString(Value.Name),
			FText::GetEmpty(),
			Value.bCurrent ? NSLOCTEXT("MattekarCharacter", "TitleCurrent", "Current") : FText::GetEmpty(),
			Value.bCurrent ? EAcUiTone::Positive : EAcUiTone::Normal, false, TitleMatchesSearch(Value));
	}
	if (MatchCount == 0)
	{
		// After the hidden rows, so clearing the search takes only the state out.
		ShowState(EAcUiStateKind::Empty, NSLOCTEXT("MattekarCharacter", "NoTitlesMatch", "No titles match"),
			FText::GetEmpty(), NSLOCTEXT("MattekarCharacter", "ClearSearch", "Clear Search"));
	}
}

void UAcCharacterSheetWidget::BuildCantrips()
{
	CachedCantripReport = MakeShared<FAcCantripReport>(
		AcCharacterCantrips::BuildReport(Model, InventoryModel, MagicModel));
	LastCantripIconResidencyGeneration = Domain != nullptr ? Domain->GetSpellIconResidencyGeneration() : 0u;
	bool bFirstGroup = true;
	for (const FAcCantripGroupEntries& Group : CachedCantripReport->Groups)
	{
		if (Group.Rows.IsEmpty())
		{
			continue;
		}
		if (UVerticalBox* Rows = AddSection(Content, Group.SectionKey, Group.Title, -1, bFirstGroup ? 2.0f : 14.0f))
		{
			for (const FAcCantripRow& Row : Group.Rows)
			{
				AddCantripRow(Rows, Row);
			}
		}
		bFirstGroup = false;
	}
}

void UAcCharacterSheetWidget::AddCantripRow(UVerticalBox* Parent, const FAcCantripRow& Value)
{
	if (Parent == nullptr)
	{
		return;
	}
	using namespace AcCharacterSheetPrivate;
	UAcUiListRow* Row = AcquireRow(EAcCharacterSheetRowKind::Cantrip, Value.RowId);
	if (Row->GetColumns().Num() != CantripColumns().Num() ||
		!Row->GetCellText(CantripName).EqualTo(Value.Name) ||
		!Row->GetCellText(CantripLevel).EqualTo(Value.LevelText) ||
		!Row->GetCellText(CantripSource).EqualTo(Value.SourceText))
	{
		Row->SetColumns(CantripColumns());
		Row->SetCells({FText::GetEmpty(), Value.Name, Value.LevelText, Value.SourceText});
	}
	UTexture2D* Icon = Domain != nullptr && Value.IconDid != 0u ? Domain->ResolveSpellIcon(Value.IconDid) : nullptr;
	if (Icon == nullptr && Value.IconDid == 0u && Value.SkillId > 0)
	{
		Icon = AcUiClassicArt::FindSkillIcon(static_cast<uint32>(Value.SkillId), this);
	}
	Row->SetCellIcon(CantripIcon, Icon);
	Row->SetCellTone(CantripName, EAcUiTone::Normal);
	Row->SetCellTone(CantripLevel, Value.bActive ? EAcUiTone::Positive : EAcUiTone::Muted);
	Row->SetCellTone(CantripSource, EAcUiTone::Muted);
	Row->SetUnavailable(false);
	Row->SetSelected(false);
	if (Row->GetVisibility() != ESlateVisibility::Visible)
	{
		Row->SetVisibility(ESlateVisibility::Visible);
	}
	PlaceChild(*Parent, *Row, FMargin(0.0f, 1.0f, 0.0f, 1.0f));
	const int32 Tab = static_cast<int32>(ActiveTab);
	if (PageStates.IsValidIndex(Tab))
	{
		PageStates[Tab].ShownRows.Add(RowKey(EAcCharacterSheetRowKind::Cantrip, Value.RowId));
	}
}

void UAcCharacterSheetWidget::RefreshCantripIcons()
{
	if (!CachedCantripReport.IsValid() || Domain == nullptr)
	{
		return;
	}
	using namespace AcCharacterSheetPrivate;
	for (const FAcCantripGroupEntries& Group : CachedCantripReport->Groups)
	{
		for (const FAcCantripRow& Entry : Group.Rows)
		{
			if (Entry.IconDid == 0u)
			{
				continue;
			}
			if (const TObjectPtr<UAcUiListRow>* Row = RowPool.Find(RowKey(EAcCharacterSheetRowKind::Cantrip, Entry.RowId));
				Row != nullptr && *Row != nullptr)
			{
				if (UTexture2D* Icon = Domain->ResolveSpellIcon(Entry.IconDid))
				{
					(*Row)->SetCellIcon(CantripIcon, Icon);
				}
			}
		}
	}
}

static EAcUiTone LuminanceRankTone(int32 Rank, int32 MaximumRank)
{
	if (Rank <= 0)
	{
		return EAcUiTone::Muted;
	}
	if (Rank >= MaximumRank)
	{
		return EAcUiTone::Positive;
	}
	// ACUI uses yellow-gold (#E2C456) on color.warning; Mattekar (horn) and Classic (#e8c848) carry gold on color.accent.
	return AcUiTheme::GetStyle() == EAcUiStyle::Acui ? EAcUiTone::Warning : EAcUiTone::Accent;
}

void UAcCharacterSheetWidget::BuildLuminanceBar(UVerticalBox* Root)
{
	LuminanceBar = WidgetTree->ConstructWidget<UHorizontalBox>(
		UHorizontalBox::StaticClass(), TEXT("CharacterLuminanceBar"));
	LuminanceBar->SetVisibility(ESlateVisibility::Collapsed);
	LuminanceSpentLabel = AcCharacterSheetPrivate::MakeCharacterText(WidgetTree, TEXT("CharacterLuminanceSpentLabel"),
		NSLOCTEXT("MattekarCharacter", "LuminanceSpentLabel", "Luminance Spent"), 0, AcTextStyle::Text());
	LuminanceSpentValue = AcCharacterSheetPrivate::MakeCharacterText(WidgetTree, TEXT("CharacterLuminanceSpentValue"),
		FText::GetEmpty(), 0, AcTextStyle::Positive());
	if (UHorizontalBoxSlot* LabelSlot = LuminanceBar->AddChildToHorizontalBox(LuminanceSpentLabel))
	{
		LabelSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		LabelSlot->SetVerticalAlignment(VAlign_Center);
	}
	if (UHorizontalBoxSlot* ValueSlot = LuminanceBar->AddChildToHorizontalBox(LuminanceSpentValue))
	{
		ValueSlot->SetVerticalAlignment(VAlign_Center);
	}
	if (UVerticalBoxSlot* BarSlot = Root->AddChildToVerticalBox(LuminanceBar))
	{
		BarSlot->SetPadding(FMargin(0.0f, 4.0f, 0.0f, 12.0f));
	}
}

void UAcCharacterSheetWidget::RefreshLuminanceBar()
{
	if (!LuminanceBar || !LuminanceSpentLabel || !LuminanceSpentValue)
	{
		return;
	}
	const bool bReady = Model != nullptr && Model->IsValid() && Model->IsComplete();
	const bool bShow = bReady && ActiveTab == EAcCharacterSheetTab::Luminance;
	const ESlateVisibility BarVisibility = bShow ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed;
	if (LuminanceBar->GetVisibility() != BarVisibility)
	{
		LuminanceBar->SetVisibility(BarVisibility);
	}
	LuminanceSpentLabel->SetColorAndOpacity(FSlateColor(AcTextStyle::Text()));
	LuminanceSpentValue->SetColorAndOpacity(FSlateColor(AcTextStyle::Positive()));
	if (!bShow)
	{
		return;
	}
	const FAcLuminanceSummary Summary = AcLuminanceCatalog::Evaluate(Model->GetLuminanceAuras());
	const FText SummaryText = FText::FromString(AcLuminanceCatalog::FormatSpentSummary(Summary));
	if (!LuminanceSpentValue->GetText().EqualTo(SummaryText))
	{
		LuminanceSpentValue->SetText(SummaryText);
	}
}

void UAcCharacterSheetWidget::AddLuminanceRow(
	UVerticalBox* Parent, const FAcLuminanceAuraDefinition& Aura, int32 Rank)
{
	const FText CountText = FText::FromString(FString::Printf(TEXT("%d/%d"), Rank, Aura.MaximumRank));
	AddRow(
		Parent,
		EAcCharacterSheetRowKind::LuminanceAura,
		Aura.Id,
		FText::FromString(Aura.Name),
		FText::FromString(Aura.Description),
		CountText,
		LuminanceRankTone(Rank, Aura.MaximumRank));
}

void UAcCharacterSheetWidget::BuildLuminance()
{
	RefreshLuminanceBar();
	const FAcLuminanceSummary Summary = AcLuminanceCatalog::Evaluate(Model->GetLuminanceAuras());
	const TConstArrayView<FAcLuminanceAuraDefinition> Auras = AcLuminanceCatalog::GetAuras();
	bool bFirstSeer = true;
	for (const FAcLuminanceSeerDefinition& Seer : AcLuminanceCatalog::GetSeers())
	{
		const float TopPadding = bFirstSeer ? 4.0f : 14.0f;
		bFirstSeer = false;
		if (UVerticalBox* Rows = AddSection(Content, FName(Seer.SectionKey), FText::FromString(Seer.Heading), -1, TopPadding))
		{
			for (int32 Index = 0; Index < Auras.Num(); ++Index)
			{
				if (Auras[Index].Seer == Seer.Seer)
				{
					const int32 Rank = Summary.Ranks.IsValidIndex(Index) ? Summary.Ranks[Index] : 0;
					AddLuminanceRow(Rows, Auras[Index], Rank);
				}
			}
		}
	}
}
