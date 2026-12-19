#pragma once

// The file-local character-sheet helpers shared across the split UAcCharacterSheetWidget
// translation units. UAcCharacterSheetWidget is declared once in the public header and
// implemented across several .cpp files (the widget core, the content helpers, the tab builders,
// the housing management actions, and the training/advancement actions); the accessible-text
// helper, the shared text-block factory, the row columns, the section naming and the
// config-section/section-name constants are read by more than one of those TUs, so they live here
// in namespace AcCharacterSheetPrivate rather than as file-local statics duplicated per TU. The
// module uses unity builds, so callers qualify them explicitly instead of a file-scope
// using-directive.

#include "CoreMinimal.h"
#include "AcCharacterSheet.h"
#include "AcTextStyle.h"
#include "Blueprint/WidgetTree.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/Widget.h"
#include "Kit/AcUiKitHeading.h"
#include "Kit/AcUiKitTypes.h"

namespace AcCharacterSheetPrivate
{
	/**
	 * v107 (#1926): a stat's effective value with each side of its enchantments, harmful first:
	 * "(-4,281) (+5) 724"; a side that is zero is left out, so with neither it is just "724".
	 */
	FText SplitEffectiveText(int32 EffectiveValue, int32 HelpfulBuff, int32 HarmfulBuff);
	/** That row's one tone: Positive with only helpful, Negative with only harmful, else Normal. */
	EAcUiTone SplitEffectiveTone(int32 HelpfulBuff, int32 HarmfulBuff);

	inline const TCHAR* const CharacterSheetConfigSection = TEXT("Mattekar.CharacterSheet");

	inline const FName SectionAugNotAcquired(TEXT("Augmentations.NotAcquired"));

	/** A row's key in the sheet's row pool and a page's shown rows: what it shows (#2418). */
	inline uint64 RowKey(EAcCharacterSheetRowKind Kind, int32 Id)
	{
		return (static_cast<uint64>(static_cast<uint8>(Kind)) << 32) | static_cast<uint64>(static_cast<uint32>(Id));
	}

	/** An augmentation's or a title's row (UAcUiListRow): the name, its detail (muted), and the value at the right. */
	enum ERowColumn : int32
	{
		RowName = 0,
		RowDetail = 1,
		RowValue = 2,
	};

	inline TArray<FAcUiListColumn> RowColumns()
	{
		TArray<FAcUiListColumn> Columns;
		Columns.SetNum(3);
		// The name takes what the window leaves (a long one ends in an ellipsis); the detail keeps its room beside the
		// value, growing with Text Scale, so a narrow window brings the columns together rather than cutting the detail.
		Columns[RowDetail].FixedWidth = 176.0f;
		Columns[RowValue].FixedWidth = 88.0f;
		Columns[RowValue].Align = HAlign_Right;
		Columns[RowValue].Kind = EAcUiCellKind::Number;
		return Columns;
	}

	/**
	 * An attribute's, vital's or skill's row, as retail's lists: its icon (the Remastered one, else retail's from the
	 * player's DATs), its name and its value. A buff shows in the value's tone; the base and the buffs are in its
	 * tooltip, and the footer says what raising it costs.
	 */
	enum EStatColumn : int32
	{
		StatIcon = 0,
		StatName = 1,
		StatValue = 2,
	};

	/** The icon column's width, the kit's list icon size. */
	inline constexpr float RowIconWidth = 24.0f;

	inline TArray<FAcUiListColumn> StatColumns()
	{
		TArray<FAcUiListColumn> Columns;
		Columns.SetNum(3);
		Columns[StatIcon].FixedWidth = RowIconWidth;
		Columns[StatIcon].Kind = EAcUiCellKind::Icon;
		// A vital's "98,999 / 98,999" in the widest body face (ACUI's Quattrocento) is cut at 96 (#8689).
		Columns[StatValue].FixedWidth = 128.0f;
		Columns[StatValue].Align = HAlign_Right;
		Columns[StatValue].Kind = EAcUiCellKind::Number;
		return Columns;
	}

	/** #8746: a Cantrips page row: spell icon, cantrip/stat/skill name, strongest tier (with "(N)"), and source item. */
	enum ECantripColumn : int32
	{
		CantripIcon = 0,
		CantripName = 1,
		CantripLevel = 2,
		CantripSource = 3,
	};

	inline TArray<FAcUiListColumn> CantripColumns()
	{
		TArray<FAcUiListColumn> Columns;
		Columns.SetNum(4);
		Columns[CantripIcon].FixedWidth = RowIconWidth;
		Columns[CantripIcon].Kind = EAcUiCellKind::Icon;
		Columns[CantripName].FillWeight = 0.45f;
		Columns[CantripLevel].FixedWidth = 136.0f;
		Columns[CantripLevel].Align = HAlign_Left;
		Columns[CantripLevel].bEllipsis = false;
		Columns[CantripSource].FillWeight = 0.55f;
		return Columns;
	}

	/** Whether a row of this kind is a stat row (StatColumns). */
	inline bool IsStatRow(EAcCharacterSheetRowKind Kind)
	{
		return Kind == EAcCharacterSheetRowKind::Primary || Kind == EAcCharacterSheetRowKind::Vital ||
			Kind == EAcCharacterSheetRowKind::Skill;
	}

	/**
	 * A luminance aura row (#8747): right-aligned rank count ("5/5"), aura name, and muted one-line description.
	 * Column widths match gvbz's ACUI layout (count 10..76 inside list_box, name next, description starting at 300).
	 */
	enum ELuminanceColumn : int32
	{
		LuminanceCount = 0,
		LuminanceName = 1,
		LuminanceDescription = 2,
	};

	inline TArray<FAcUiListColumn> LuminanceColumns()
	{
		TArray<FAcUiListColumn> Columns;
		Columns.SetNum(3);
		Columns[LuminanceCount].FixedWidth = 66.0f;
		Columns[LuminanceCount].Align = HAlign_Right;
		Columns[LuminanceCount].Kind = EAcUiCellKind::Number;
		Columns[LuminanceName].FixedWidth = 208.0f;
		Columns[LuminanceName].Align = HAlign_Left;
		Columns[LuminanceDescription].Align = HAlign_Left;
		return Columns;
	}

	inline bool IsLuminanceRow(EAcCharacterSheetRowKind Kind)
	{
		return Kind == EAcCharacterSheetRowKind::LuminanceAura;
	}

	inline constexpr EAcCharacterSheetTab LastCharacterSheetTab = EAcCharacterSheetTab::Luminance;

	/**
	 * The tab strip's index for a tab. The sheet has no Summary tab (retail's own Attributes page carries the header
	 * Summary had): the strip starts at Attributes, and Summary shows as Attributes.
	 */
	inline int32 TabStripIndex(EAcCharacterSheetTab Tab)
	{
		return FMath::Max(static_cast<int32>(Tab) - 1, 0);
	}

	/** The tab at a strip index (TabStripIndex's inverse). */
	inline EAcCharacterSheetTab TabAtStripIndex(int32 Index)
	{
		return static_cast<EAcCharacterSheetTab>(FMath::Clamp(Index + 1, static_cast<int32>(EAcCharacterSheetTab::Attributes),
			static_cast<int32>(LastCharacterSheetTab)));
	}

	/** The tab the sheet shows for one asked for: Summary is shown as Attributes. */
	inline EAcCharacterSheetTab ShownTab(EAcCharacterSheetTab Tab)
	{
		return Tab == EAcCharacterSheetTab::Summary ? EAcCharacterSheetTab::Attributes : Tab;
	}

	/** A guest row's columns on the Property tab: the guest's name, and their access. */
	enum EGuestColumn : int32
	{
		GuestNameColumn = 0,
		GuestAccessColumn = 1,
	};

	/** What a guest row's payload stands for: its Id is the guest's object id. */
	inline const FName GuestKey(TEXT("Guest"));

	inline TArray<FAcUiListColumn> GuestColumns()
	{
		TArray<FAcUiListColumn> Columns;
		Columns.SetNum(2);
		Columns[GuestAccessColumn].FixedWidth = 136.0f;
		return Columns;
	}

	/**
	 * A section's widget name from its persistence key, letters and digits only
	 * (Augmentations.NotAcquired: CharacterSectionAugmentationsNotAcquired).
	 */
	inline FString SectionWidgetName(FName Key)
	{
		FString Name = TEXT("CharacterSection");
		for (const TCHAR Character : Key.ToString())
		{
			if (FChar::IsAlnum(Character))
			{
				Name.AppendChar(Character);
			}
		}
		return Name;
	}

	inline UTextBlock* MakeCharacterText(
		UWidgetTree* Tree, FName Name, const FText& Text, int32 Size,
		const FLinearColor& Color = AcTextStyle::Text())
	{
		UTextBlock* Block = Tree->ConstructWidget<UTextBlock>(
			UTextBlock::StaticClass(), Name);
		Block->SetText(Text);
		Block->SetColorAndOpacity(FSlateColor(Color));
		AcTextStyle::RegisterText(Block, AcTextStyle::EAcTextRole::Body,
			AcTextStyle::EAcTextSurface::Hud, Size);
		return Block;
	}

	/**
	 * A property's map coordinates as retail's house panel shows them ("12.3N, 45.6E"), from its
	 * cell and its landblock-relative origin; empty for an apartment or an interior position.
	 */
	FString PropertyLocation(int32 HouseType, uint32 CellId, const FVector& OriginMeters);

	/** A label on the left and its value on the right, under Content (the Property lines). */
	inline UHorizontalBox* AddLabelValue(UWidgetTree& Tree, UVerticalBox& Content, const FText& Label,
		const FText& Value, const FLinearColor& ValueColor = AcTextStyle::Text())
	{
		UHorizontalBox* Row = Tree.ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		UTextBlock* LabelText = MakeCharacterText(&Tree, NAME_None, Label, 11, AcTextStyle::TextMuted());
		UTextBlock* ValueText = MakeCharacterText(&Tree, NAME_None, Value, 11, ValueColor);
		if (UHorizontalBoxSlot* LabelSlot = Row->AddChildToHorizontalBox(LabelText))
		{
			LabelSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		}
		Row->AddChildToHorizontalBox(ValueText);
		if (UVerticalBoxSlot* RowSlot = Content.AddChildToVerticalBox(Row))
		{
			RowSlot->SetPadding(FMargin(0.0f, 2.0f));
		}
		return Row;
	}

	/** A small heading over the lines under it, in Title Case. */
	inline void AddHeading(UWidgetTree& Tree, UVerticalBox& Content, const FText& Heading, float TopPadding = 14.0f)
	{
		if (AcUiKitHeading::IsSkinned())
		{
			// #8689: ACUI's group heading is its marker, title and line.
			UTextBlock* Title = nullptr;
			UHorizontalBox* Row = AcUiKitHeading::Make(Tree, NAME_None, Heading, Title);
			if (UVerticalBoxSlot* RowSlot = Content.AddChildToVerticalBox(Row))
			{
				RowSlot->SetPadding(FMargin(AcUiKitHeading::GInset, TopPadding, AcUiKitHeading::GInset, 4.0f));
			}
			return;
		}
		UTextBlock* Header = MakeCharacterText(&Tree, NAME_None, Heading, 12, AcTextStyle::Accent());
		if (UVerticalBoxSlot* HeaderSlot = Content.AddChildToVerticalBox(Header))
		{
			HeaderSlot->SetPadding(FMargin(0.0f, TopPadding, 0.0f, 4.0f));
		}
	}

	inline void SetCharacterAccessibleText(UWidget* Widget, const FText& Text)
	{
#if WITH_ACCESSIBILITY
		if (Widget != nullptr)
		{
			Widget->TakeWidget()->SetAccessibleBehavior(
				EAccessibleBehavior::Custom, TAttribute<FText>(Text));
		}
#else
		(void)Widget;
		(void)Text;
#endif
	}
}
