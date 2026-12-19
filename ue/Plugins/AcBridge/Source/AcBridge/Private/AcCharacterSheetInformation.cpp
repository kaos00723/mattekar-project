// The Character sheet's Information tab (#8755): retail's Character Information facts
// (Character, Resistances, Innate attributes, Masteries, Burden), read-only, built from the
// shared AcRetailCharacter::ReadInformation helper and styled with kit controls and theme tokens
// across Mattekar, Classic and ACUI.

#include "AcCharacterSheet.h"
#include "AcCharacterSheetInternal.h"
#include "AcCharacterDomain.h"
#include "AcTextStyle.h"
#include "AcUiInventoryModel.h"
#include "AcUiSkin.h"
#include "Kit/AcUiSkinBorder.h"
#include "Kit/AcUiSkinScrollBar.h"
#include "Kit/AcUiStateBlock.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"

static constexpr float GInfoRowHalfGap = 1.0f;
static constexpr float GInfoGroupGap = 14.0f;
static constexpr float GInfoHeadingBottomGap = 4.0f;
static constexpr float GInfoAlternatingShadeAlpha = 0.60f;

static FLinearColor InformationValueColor(EAcUiTone Tone, bool bAcui)
{
	switch (Tone)
	{
	case EAcUiTone::Muted: return AcTextStyle::TextMuted();
	case EAcUiTone::Warning: return AcTextStyle::Warning();
	case EAcUiTone::Negative: return AcTextStyle::Negative();
	case EAcUiTone::Positive: return AcTextStyle::Positive();
	case EAcUiTone::Normal:
	default:
		return bAcui ? AcTextStyle::Positive() : AcTextStyle::Text();
	}
}

static void AddInformationHeading(UWidgetTree& Tree, UVerticalBox& Parent, const FText& Title, bool bFirstGroup,
	bool bAcui)
{
	const float TopPadding = bFirstGroup ? (bAcui ? 6.0f : 2.0f) : GInfoGroupGap;
	const AcUiSkin::FPiece* Marker = bAcui ? AcUiSkin::Find(TEXT("heading_marker")) : nullptr;
	const AcUiSkin::FPiece* Line = bAcui ? AcUiSkin::Find(TEXT("heading_line")) : nullptr;
	if (Marker && Line)
	{
		UHorizontalBox* HeaderRow = Tree.ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		const FVector2D MarkerBox = Marker->GetBoxSize();
		USizeBox* MarkerSize = Tree.ConstructWidget<USizeBox>(USizeBox::StaticClass());
		MarkerSize->SetWidthOverride(static_cast<float>(FMath::Max(7.0, MarkerBox.X)));
		MarkerSize->SetHeightOverride(static_cast<float>(FMath::Max(16.0, MarkerBox.Y)));
		UAcUiSkinBorder* MarkerArt = Tree.ConstructWidget<UAcUiSkinBorder>(UAcUiSkinBorder::StaticClass());
		MarkerArt->SetSkinFamily(TEXT("heading_marker"));
		MarkerSize->AddChild(MarkerArt);
		if (UHorizontalBoxSlot* MarkerSlot = HeaderRow->AddChildToHorizontalBox(MarkerSize))
		{
			MarkerSlot->SetVerticalAlignment(VAlign_Center);
			MarkerSlot->SetPadding(FMargin(0.0f, 0.0f, 6.0f, 0.0f));
		}

		UTextBlock* TitleBlock = AcTextStyle::MakeText(&Tree, NAME_None, Title,
			AcTextStyle::EAcTextRole::Heading, AcTextStyle::EAcTextSurface::Hud);
		TitleBlock->SetColorAndOpacity(FSlateColor(AcTextStyle::Accent()));
		if (UHorizontalBoxSlot* TitleSlot = HeaderRow->AddChildToHorizontalBox(TitleBlock))
		{
			TitleSlot->SetVerticalAlignment(VAlign_Center);
		}

		USizeBox* LineSize = Tree.ConstructWidget<USizeBox>(USizeBox::StaticClass());
		LineSize->SetHeightOverride(FMath::Max(2.0f, static_cast<float>(Line->GetBoxSize().Y)));
		UAcUiSkinBorder* LineArt = Tree.ConstructWidget<UAcUiSkinBorder>(UAcUiSkinBorder::StaticClass());
		LineArt->SetSkinFamily(TEXT("heading_line"));
		LineSize->AddChild(LineArt);
		if (UHorizontalBoxSlot* LineSlot = HeaderRow->AddChildToHorizontalBox(LineSize))
		{
			LineSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			LineSlot->SetVerticalAlignment(VAlign_Center);
			LineSlot->SetPadding(FMargin(10.0f, 0.0f, 0.0f, 0.0f));
		}

		if (UVerticalBoxSlot* HeaderSlot = Parent.AddChildToVerticalBox(HeaderRow))
		{
			HeaderSlot->SetPadding(FMargin(8.0f, TopPadding, 8.0f, GInfoHeadingBottomGap));
		}
		return;
	}

	UTextBlock* Heading = AcCharacterSheetPrivate::MakeCharacterText(&Tree, NAME_None, Title, 12, AcTextStyle::Accent());
	if (UVerticalBoxSlot* HeadingSlot = Parent.AddChildToVerticalBox(Heading))
	{
		HeadingSlot->SetPadding(FMargin(4.0f, TopPadding, 4.0f, GInfoHeadingBottomGap));
	}
}

static void AddInformationRow(UWidgetTree& Tree, UVerticalBox& Parent, int32 RowIndex, const FText& Label,
	const FText& Value, EAcUiTone ValueTone, bool bAcui)
{
	UBorder* RowBorder = Tree.ConstructWidget<UBorder>(UBorder::StaticClass());
	if ((RowIndex % 2) == 1)
	{
		AcTextStyle::RegisterBrushColor(RowBorder, AcTextStyle::EAcPaletteRole::PanelInset, GInfoAlternatingShadeAlpha);
	}
	else
	{
		RowBorder->SetBrushColor(FLinearColor::Transparent);
	}
	RowBorder->SetPadding(bAcui ? FMargin(10.0f, 4.0f) : FMargin(8.0f, 3.0f));

	UHorizontalBox* Row = Tree.ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UTextBlock* LabelText = AcCharacterSheetPrivate::MakeCharacterText(&Tree, NAME_None, Label, 11,
		bAcui ? AcTextStyle::Text() : AcTextStyle::TextMuted());
	UTextBlock* ValueText = AcCharacterSheetPrivate::MakeCharacterText(&Tree, NAME_None, Value, 11,
		InformationValueColor(ValueTone, bAcui));
	ValueText->SetJustification(ETextJustify::Right);
	ValueText->SetAutoWrapText(true);

	if (UHorizontalBoxSlot* LabelSlot = Row->AddChildToHorizontalBox(LabelText))
	{
		LabelSlot->SetVerticalAlignment(VAlign_Center);
	}
	if (UHorizontalBoxSlot* ValueSlot = Row->AddChildToHorizontalBox(ValueText))
	{
		ValueSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		ValueSlot->SetHorizontalAlignment(HAlign_Fill);
		ValueSlot->SetVerticalAlignment(VAlign_Center);
		ValueSlot->SetPadding(FMargin(12.0f, 0.0f, 0.0f, 0.0f));
	}
	RowBorder->AddChild(Row);
	if (UVerticalBoxSlot* RowSlot = Parent.AddChildToVerticalBox(RowBorder))
	{
		RowSlot->SetPadding(FMargin(bAcui ? 6.0f : 0.0f, GInfoRowHalfGap));
	}
}

bool UAcCharacterSheetWidget::GetInformation(FAcCharacterInformation& OutInformation) const
{
	if (TestInformation.IsSet())
	{
		OutInformation = TestInformation.GetValue();
		return true;
	}
	return Domain != nullptr && Domain->GetCharacterInformation(OutInformation);
}

void UAcCharacterSheetWidget::UpdateInformationScrollFrame()
{
	if (ContentScroll != nullptr)
	{
		AcUiSkinScrollBar::SetListBoxOverride(*ContentScroll,
			ActiveTab == EAcCharacterSheetTab::Information && bInformationPopulated);
	}
}

void UAcCharacterSheetWidget::BuildInformation()
{
	FAcCharacterInformation Info;
	if (!GetInformation(Info))
	{
		bInformationPopulated = false;
		ShowState(EAcUiStateKind::Unavailable,
			NSLOCTEXT("MattekarCharacter", "InformationUnavailable", "Character information isn't available yet"),
			NSLOCTEXT("MattekarCharacter", "InformationUnavailableDetail",
				"Character details appear once the game sends your character record."));
		return;
	}

	bInformationPopulated = true;
	LastInformationBurdenWeight = Info.BurdenWeight;
	LastInformationBurdenCapacity = Info.BurdenCapacity;

	const bool bAcui = AcUiSkin::Find(TEXT("heading_marker")) != nullptr &&
		AcUiSkin::Find(TEXT("heading_line")) != nullptr;
	const FText NoneText = NSLOCTEXT("MattekarCharacter", "InformationNone", "None");

	// Character
	AddInformationHeading(*WidgetTree, *Content,
		NSLOCTEXT("MattekarCharacter", "InformationGroupCharacter", "Character"), true, bAcui);
	int32 RowIndex = 0;
	if (Info.BirthDate.IsSet() && !Info.BirthDate->IsEmpty())
	{
		AddInformationRow(*WidgetTree, *Content, RowIndex++,
			NSLOCTEXT("MattekarCharacter", "InformationBorn", "Born"),
			FText::FromString(*Info.BirthDate), EAcUiTone::Normal, bAcui);
	}
	if (Info.TimePlayed.IsSet() && !Info.TimePlayed->IsEmpty())
	{
		AddInformationRow(*WidgetTree, *Content, RowIndex++,
			NSLOCTEXT("MattekarCharacter", "InformationTimePlayed", "Time Played"),
			FText::FromString(*Info.TimePlayed), EAcUiTone::Normal, bAcui);
	}
	AddInformationRow(*WidgetTree, *Content, RowIndex++,
		NSLOCTEXT("MattekarCharacter", "InformationDeaths", "Deaths"),
		FText::AsNumber(Info.Deaths), EAcUiTone::Normal, bAcui);
	AddInformationRow(*WidgetTree, *Content, RowIndex++,
		NSLOCTEXT("MattekarCharacter", "InformationEnlightenment", "Enlightenment Tiers"),
		FText::AsNumber(Info.EnlightenmentTiers), EAcUiTone::Normal, bAcui);
	AddInformationRow(*WidgetTree, *Content, RowIndex++,
		NSLOCTEXT("MattekarCharacter", "InformationChess", "Chess Rating"),
		FText::AsNumber(Info.ChessRating), EAcUiTone::Normal, bAcui);
	AddInformationRow(*WidgetTree, *Content, RowIndex++,
		NSLOCTEXT("MattekarCharacter", "InformationFishing", "Fishing Skill"),
		FText::AsNumber(Info.FishingSkill), EAcUiTone::Normal, bAcui);

	// Resistances
	AddInformationHeading(*WidgetTree, *Content,
		NSLOCTEXT("MattekarCharacter", "InformationGroupResistances", "Resistances"), false, bAcui);
	RowIndex = 0;
	AddInformationRow(*WidgetTree, *Content, RowIndex++,
		NSLOCTEXT("MattekarCharacter", "InformationResistanceRating", "Resistance Rating"),
		FText::FromString(Info.ResistanceRank.IsEmpty() ? NoneText.ToString() : Info.ResistanceRank),
		Info.ResistanceRank.IsEmpty() || Info.ResistanceRank == TEXT("None") ? EAcUiTone::Muted : EAcUiTone::Normal,
		bAcui);
	AddInformationRow(*WidgetTree, *Content, RowIndex++,
		NSLOCTEXT("MattekarCharacter", "InformationRegenerationRating", "Regeneration Rating"),
		FText::FromString(Info.RegenerationRank.IsEmpty() ? NoneText.ToString() : Info.RegenerationRank),
		Info.RegenerationRank.IsEmpty() || Info.RegenerationRank == TEXT("None") ? EAcUiTone::Muted : EAcUiTone::Normal,
		bAcui);

	// Innate attributes (retail display order: Strength, Endurance, Coordination, Quickness, Focus, Self)
	AddInformationHeading(*WidgetTree, *Content,
		NSLOCTEXT("MattekarCharacter", "InformationGroupInnateAttributes", "Innate Attributes"), false, bAcui);
	RowIndex = 0;
	AddInformationRow(*WidgetTree, *Content, RowIndex++,
		NSLOCTEXT("MattekarCharacter", "Strength", "Strength"),
		FText::AsNumber(Info.InnateStrength), EAcUiTone::Normal, bAcui);
	AddInformationRow(*WidgetTree, *Content, RowIndex++,
		NSLOCTEXT("MattekarCharacter", "Endurance", "Endurance"),
		FText::AsNumber(Info.InnateEndurance), EAcUiTone::Normal, bAcui);
	AddInformationRow(*WidgetTree, *Content, RowIndex++,
		NSLOCTEXT("MattekarCharacter", "Coordination", "Coordination"),
		FText::AsNumber(Info.InnateCoordination), EAcUiTone::Normal, bAcui);
	AddInformationRow(*WidgetTree, *Content, RowIndex++,
		NSLOCTEXT("MattekarCharacter", "Quickness", "Quickness"),
		FText::AsNumber(Info.InnateQuickness), EAcUiTone::Normal, bAcui);
	AddInformationRow(*WidgetTree, *Content, RowIndex++,
		NSLOCTEXT("MattekarCharacter", "Focus", "Focus"),
		FText::AsNumber(Info.InnateFocus), EAcUiTone::Normal, bAcui);
	AddInformationRow(*WidgetTree, *Content, RowIndex++,
		NSLOCTEXT("MattekarCharacter", "Self", "Self"),
		FText::AsNumber(Info.InnateSelf), EAcUiTone::Normal, bAcui);

	// Masteries
	AddInformationHeading(*WidgetTree, *Content,
		NSLOCTEXT("MattekarCharacter", "InformationGroupMasteries", "Masteries"), false, bAcui);
	RowIndex = 0;
	AddInformationRow(*WidgetTree, *Content, RowIndex++,
		NSLOCTEXT("MattekarCharacter", "InformationMasteryMelee", "Melee"),
		Info.MeleeMastery.IsEmpty() ? NoneText : FText::FromString(Info.MeleeMastery),
		Info.MeleeMastery.IsEmpty() ? EAcUiTone::Muted : EAcUiTone::Normal, bAcui);
	AddInformationRow(*WidgetTree, *Content, RowIndex++,
		NSLOCTEXT("MattekarCharacter", "InformationMasteryRanged", "Ranged"),
		Info.RangedMastery.IsEmpty() ? NoneText : FText::FromString(Info.RangedMastery),
		Info.RangedMastery.IsEmpty() ? EAcUiTone::Muted : EAcUiTone::Normal, bAcui);
	AddInformationRow(*WidgetTree, *Content, RowIndex++,
		NSLOCTEXT("MattekarCharacter", "InformationMasterySummoning", "Summoning"),
		Info.SummoningMastery.IsEmpty() ? NoneText : FText::FromString(Info.SummoningMastery),
		Info.SummoningMastery.IsEmpty() ? EAcUiTone::Muted : EAcUiTone::Normal, bAcui);

	// Burden
	AddInformationHeading(*WidgetTree, *Content,
		NSLOCTEXT("MattekarCharacter", "InformationGroupBurden", "Burden"), false, bAcui);
	RowIndex = 0;
	if (Info.BurdenCapacity > 0)
	{
		const int32 Percent = FMath::RoundToInt(100.0 * static_cast<double>(Info.BurdenWeight) / Info.BurdenCapacity);
		const bool bBurdened = Info.BurdenWeight > Info.BurdenCapacity;
		const bool bHeavy = Info.BurdenWeight >= Info.BurdenCapacity * 2;
		const EAcUiTone BurdenTone = bHeavy ? EAcUiTone::Negative : bBurdened ? EAcUiTone::Warning : EAcUiTone::Normal;
		AddInformationRow(*WidgetTree, *Content, RowIndex++,
			NSLOCTEXT("MattekarCharacter", "InformationBurdenLoad", "Current Load"),
			FText::Format(NSLOCTEXT("MattekarCharacter", "InformationBurdenLoadValue", "{0} / {1} ({2}%)"),
				FText::AsNumber(Info.BurdenWeight), FText::AsNumber(Info.BurdenCapacity), FText::AsNumber(Percent)),
			BurdenTone, bAcui);
		AddInformationRow(*WidgetTree, *Content, RowIndex++,
			NSLOCTEXT("MattekarCharacter", "InformationBurdenPenalty", "Burden Penalty"),
			bBurdened
				? FText::Format(NSLOCTEXT("MattekarCharacter", "InformationBurdenPenaltyValue", "{0}% ({1} over capacity)"),
					FText::AsNumber(Info.BurdenPenalty), FText::AsNumber(Info.BurdenWeight - Info.BurdenCapacity))
				: NoneText,
			bBurdened ? BurdenTone : EAcUiTone::Muted, bAcui);
	}
	else
	{
		AddInformationRow(*WidgetTree, *Content, RowIndex++,
			NSLOCTEXT("MattekarCharacter", "InformationBurdenLoad", "Current Load"),
			NSLOCTEXT("MattekarCharacter", "InformationUnknown", "Unknown"), EAcUiTone::Muted, bAcui);
	}
	AddInformationRow(*WidgetTree, *Content, RowIndex++,
		NSLOCTEXT("MattekarCharacter", "InformationBurdenAugmentations", "Burden Augmentations"),
		Info.BurdenAugmentations > 0
			? FText::Format(NSLOCTEXT("MattekarCharacter", "InformationBurdenAugmentationsValue", "{0} (+{1}% capacity)"),
				FText::AsNumber(Info.BurdenAugmentations), FText::AsNumber(20 * Info.BurdenAugmentations))
			: NoneText,
		Info.BurdenAugmentations > 0 ? EAcUiTone::Normal : EAcUiTone::Muted, bAcui);
}
