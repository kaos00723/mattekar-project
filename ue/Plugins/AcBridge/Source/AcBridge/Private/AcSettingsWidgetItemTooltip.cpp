#include "AcSettingsWidget.h"

#include "AcSettingsModel.h"
#include "AcSettingsWidgetHelpers.h"
#include "Blueprint/WidgetTree.h"
#include "Components/HorizontalBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Kit/AcUiCheckBox.h"
#include "MattekarSettingsSubsystem.h"

// Settings > Interface's item comparison row (the user's call of 2026-11-16: the item tooltip's "Compared with"
// section is too much for a new player, so it is off by default). Machine scope, applied with Apply, as the low-health
// warning's rows are.

using AcSettingsWidgetPrivate::AddVertical;
using AcSettingsWidgetPrivate::MakeBody;

void UAcSettingsWidget::AddItemTooltipComparisonRow()
{
	AddVertical(SettingsRows, MakeToggleRow(TEXT("ItemTooltipComparison"),
		NSLOCTEXT("MattekarSettings", "ItemTooltipComparison", "Item Comparisons"),
		NSLOCTEXT("MattekarSettings", "ItemTooltipComparisonDescription",
			"Item tooltips compare the item with what you are wearing in its place."),
		ItemTooltipComparisonCheckBox), FMargin(0.0f, 8.0f));
	ItemTooltipComparisonValue = MakeBody(WidgetTree, TEXT("ItemTooltipComparisonValue"), FText::GetEmpty());
	AddVertical(SettingsRows, ItemTooltipComparisonValue);
	if (ItemTooltipComparisonCheckBox)
	{
		ItemTooltipComparisonCheckBox->OnCheckStateChanged.AddUniqueDynamic(this,
			&UAcSettingsWidget::HandleItemTooltipComparisonChanged);
	}
}

void UAcSettingsWidget::AddExamineSpellDescriptionsRow()
{
	// #7751: where the target's Examine details put each spell's description. Its value refreshes with the other
	// choice rows (AcSettingsWidgetPresentationRows.cpp).
	AddVertical(SettingsRows, MakeChoiceRow(TEXT("ExamineSpellDescriptions"), TEXT("ExamineSpellDescriptions"),
		NSLOCTEXT("MattekarSettings", "ExamineSpellDescriptions", "Examine Spell Descriptions"),
		NSLOCTEXT("MattekarSettings", "ExamineSpellDescriptionsDescription",
			"Where the target's Examine details put each spell's description: together at the end, under each spell, or not at all.")),
		FMargin(0.0f, 8.0f));
}

void UAcSettingsWidget::AddExaminePreviewRow()
{
	// #8701 (a player's request): retail's examine panel shows the object turning in 3D. Experimental and off by default
	// (the user's call of 17 December) while a world light near a shown subject still tints it (#8728).
	AddVertical(SettingsRows, MakeToggleRow(TEXT("ExaminePreview"),
		NSLOCTEXT("MattekarSettings", "ExaminePreview", "Examine Preview"),
		NSLOCTEXT("MattekarSettings", "ExaminePreviewDescription",
			"The target's Examine details show the item, creature or player turning in 3D, or its icon when it can't be shown."),
		ExaminePreviewCheckBox), FMargin(0.0f, 8.0f));
	ExaminePreviewValue = MakeBody(WidgetTree, TEXT("ExaminePreviewValue"), FText::GetEmpty());
	AddVertical(SettingsRows, ExaminePreviewValue);
	if (ExaminePreviewCheckBox)
	{
		ExaminePreviewCheckBox->OnCheckStateChanged.AddUniqueDynamic(this, &UAcSettingsWidget::HandleExaminePreviewChanged);
	}
}

void UAcSettingsWidget::RefreshExaminePreviewRow(const FMattekarLocalSettingsValues& Draft,
	const FMattekarLocalSettingsValues& Committed)
{
	using AcSettingsWidgetPrivate::OnOffText;
	using AcSettingsWidgetPrivate::SetSettingsAccessibleText;
	const bool bChanged = Draft.bExaminePreview != Committed.bExaminePreview;
	if (ExaminePreviewCheckBox)
	{
		ExaminePreviewCheckBox->SetIsChecked(Draft.bExaminePreview);
		SetSettingsAccessibleText(ExaminePreviewCheckBox, FText::Format(
			NSLOCTEXT("MattekarSettings", "ExaminePreviewAccessible",
				"Examine Preview, current {0}{1}, default off. The target's Examine details show the object turning in 3D. Apply to commit."),
			OnOffText(Draft.bExaminePreview),
			AcSettingsWidgetPrivate::ChangedText(bChanged, Presentation.bChangedMarkersSuppressed)));
	}
	SetRowValue(ExaminePreviewValue, OnOffText(Draft.bExaminePreview), bChanged);
}

void UAcSettingsWidget::HandleExaminePreviewChanged(bool bChecked)
{
	if (!Shell.bRefreshing && SettingsSubsystem) { SettingsSubsystem->SetDraftExaminePreview(bChecked); }
}

void UAcSettingsWidget::AddColorItemsByCantripRow()
{
	// #8221 (the user's calls of 15 December): an experimental option, off by default.
	AddVertical(SettingsRows, MakeToggleRow(TEXT("ColorItemsByCantrip"),
		NSLOCTEXT("MattekarSettings", "ColorItemsByCantrip", "Color Items by Cantrip"),
		NSLOCTEXT("MattekarSettings", "ColorItemsByCantripDescription",
			"Items glow by their best cantrip: green Minor, teal Moderate, blue Major, purple Epic, orange Legendary. A dashed edge marks a magic item not yet examined; open containers are examined for you."),
		ColorItemsByCantripCheckBox), FMargin(0.0f, 8.0f));
	ColorItemsByCantripValue = MakeBody(WidgetTree, TEXT("ColorItemsByCantripValue"), FText::GetEmpty());
	AddVertical(SettingsRows, ColorItemsByCantripValue);
	if (ColorItemsByCantripCheckBox)
	{
		ColorItemsByCantripCheckBox->OnCheckStateChanged.AddUniqueDynamic(this,
			&UAcSettingsWidget::HandleColorItemsByCantripChanged);
	}
}

void UAcSettingsWidget::RefreshColorItemsByCantripRow(const FMattekarLocalSettingsValues& Draft,
	const FMattekarLocalSettingsValues& Committed)
{
	using AcSettingsWidgetPrivate::OnOffText;
	using AcSettingsWidgetPrivate::SetSettingsAccessibleText;
	const bool bChanged = Draft.bColorItemsByCantrip != Committed.bColorItemsByCantrip;
	if (ColorItemsByCantripCheckBox)
	{
		ColorItemsByCantripCheckBox->SetIsChecked(Draft.bColorItemsByCantrip);
		SetSettingsAccessibleText(ColorItemsByCantripCheckBox, FText::Format(
			NSLOCTEXT("MattekarSettings", "ColorItemsByCantripAccessible",
				"Color Items by Cantrip, current {0}{1}, default off. Items glow in their best cantrip's color. Apply to commit."),
			OnOffText(Draft.bColorItemsByCantrip),
			AcSettingsWidgetPrivate::ChangedText(bChanged, Presentation.bChangedMarkersSuppressed)));
	}
	SetRowValue(ColorItemsByCantripValue, OnOffText(Draft.bColorItemsByCantrip), bChanged);
}

void UAcSettingsWidget::HandleColorItemsByCantripChanged(bool bChecked)
{
	if (!Shell.bRefreshing && SettingsSubsystem) { SettingsSubsystem->SetDraftColorItemsByCantrip(bChecked); }
}

void UAcSettingsWidget::AddRecklessnessOnMissileRow()
{
	// #8553 (the user's call of 15 December): retail draws the band in melee only; ACE applies Recklessness to missile
	// attacks too, so this experimental option, off by default, draws it there as well.
	AddVertical(SettingsRows, MakeToggleRow(TEXT("RecklessnessOnMissile"),
		NSLOCTEXT("MattekarSettings", "RecklessnessOnMissile", "Show Recklessness on Missile"),
		NSLOCTEXT("MattekarSettings", "RecklessnessOnMissileDescription",
			"Draw the Recklessness band on the attack bar in missile combat too. The original game shows it for melee only; whether it counts for missile attacks depends on the server."),
		RecklessnessOnMissileCheckBox), FMargin(0.0f, 8.0f));
	RecklessnessOnMissileValue = MakeBody(WidgetTree, TEXT("RecklessnessOnMissileValue"), FText::GetEmpty());
	AddVertical(SettingsRows, RecklessnessOnMissileValue);
	if (RecklessnessOnMissileCheckBox)
	{
		RecklessnessOnMissileCheckBox->OnCheckStateChanged.AddUniqueDynamic(this,
			&UAcSettingsWidget::HandleRecklessnessOnMissileChanged);
	}
}

void UAcSettingsWidget::RefreshRecklessnessOnMissileRow(const FMattekarLocalSettingsValues& Draft,
	const FMattekarLocalSettingsValues& Committed)
{
	using AcSettingsWidgetPrivate::OnOffText;
	using AcSettingsWidgetPrivate::SetSettingsAccessibleText;
	const bool bChanged = Draft.bRecklessnessOnMissile != Committed.bRecklessnessOnMissile;
	if (RecklessnessOnMissileCheckBox)
	{
		RecklessnessOnMissileCheckBox->SetIsChecked(Draft.bRecklessnessOnMissile);
		SetSettingsAccessibleText(RecklessnessOnMissileCheckBox, FText::Format(
			NSLOCTEXT("MattekarSettings", "RecklessnessOnMissileAccessible",
				"Show Recklessness on Missile, current {0}{1}, default off. Draws the Recklessness band in missile combat too. Apply to commit."),
			OnOffText(Draft.bRecklessnessOnMissile),
			AcSettingsWidgetPrivate::ChangedText(bChanged, Presentation.bChangedMarkersSuppressed)));
	}
	SetRowValue(RecklessnessOnMissileValue, OnOffText(Draft.bRecklessnessOnMissile), bChanged);
}

void UAcSettingsWidget::HandleRecklessnessOnMissileChanged(bool bChecked)
{
	if (!Shell.bRefreshing && SettingsSubsystem) { SettingsSubsystem->SetDraftRecklessnessOnMissile(bChecked); }
}

void UAcSettingsWidget::ClearItemTooltipComparisonRowWidgets()
{
	ItemTooltipComparisonCheckBox = nullptr;
	ItemTooltipComparisonValue = nullptr;
	ExaminePreviewCheckBox = nullptr;
	ExaminePreviewValue = nullptr;
	ColorItemsByCantripCheckBox = nullptr;
	ColorItemsByCantripValue = nullptr;
	RecklessnessOnMissileCheckBox = nullptr;
	RecklessnessOnMissileValue = nullptr;
}

void UAcSettingsWidget::RefreshItemTooltipComparisonRow(const FMattekarLocalSettingsValues& Draft,
	const FMattekarLocalSettingsValues& Committed)
{
	using AcSettingsWidgetPrivate::OnOffText;
	using AcSettingsWidgetPrivate::SetSettingsAccessibleText;
	const bool bChanged = Draft.bItemTooltipComparison != Committed.bItemTooltipComparison;
	if (ItemTooltipComparisonCheckBox)
	{
		ItemTooltipComparisonCheckBox->SetIsChecked(Draft.bItemTooltipComparison);
		SetSettingsAccessibleText(ItemTooltipComparisonCheckBox, FText::Format(
			NSLOCTEXT("MattekarSettings", "ItemTooltipComparisonAccessible",
				"Item Comparisons, current {0}{1}, default off. Item tooltips compare the item with what you are wearing in its place. Apply to commit."),
			OnOffText(Draft.bItemTooltipComparison),
			AcSettingsWidgetPrivate::ChangedText(bChanged, Presentation.bChangedMarkersSuppressed)));
	}
	SetRowValue(ItemTooltipComparisonValue, OnOffText(Draft.bItemTooltipComparison), bChanged);
}

void UAcSettingsWidget::HandleItemTooltipComparisonChanged(bool bChecked)
{
	if (!Shell.bRefreshing && SettingsSubsystem) { SettingsSubsystem->SetDraftItemTooltipComparison(bChecked); }
}
