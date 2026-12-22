#include "AcSettingsWidget.h"

#include "AcSettingsModel.h"
#include "AcSettingsWidgetHelpers.h"
#include "Blueprint/WidgetTree.h"
#include "Components/HorizontalBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Kit/AcUiCheckBox.h"
#include "MattekarSettingsSubsystem.h"

// #9170: Settings > Graphics' Let the Screen Turn Off row, under When Unfocused. Off by default (the game keeps the
// screen and the PC awake); on, only the PC. Machine scope, applied with Apply (AcScreenSleep.h).

void UAcSettingsWidget::AddLetScreenTurnOffRow()
{
	AcSettingsWidgetPrivate::AddVertical(SettingsRows, MakeToggleRow(TEXT("LetScreenTurnOff"),
		NSLOCTEXT("MattekarSettings", "LetScreenTurnOff", "Let the Screen Turn Off"),
		NSLOCTEXT("MattekarSettings", "LetScreenTurnOffDescription",
			"Your PC stays awake while the game runs, but the screen can turn off on its usual Windows timer."),
		LetScreenTurnOffCheckBox), FMargin(0.0f, 6.0f));
	if (LetScreenTurnOffCheckBox)
	{
		LetScreenTurnOffCheckBox->OnCheckStateChanged.AddUniqueDynamic(this,
			&UAcSettingsWidget::HandleLetScreenTurnOffChanged);
	}
}

void UAcSettingsWidget::RefreshLetScreenTurnOffRow(const FMattekarLocalSettingsValues& Draft,
	const FMattekarLocalSettingsValues& Committed)
{
	const bool bChanged = Draft.bLetScreenTurnOff != Committed.bLetScreenTurnOff;
	if (LetScreenTurnOffCheckBox)
	{
		LetScreenTurnOffCheckBox->SetIsChecked(Draft.bLetScreenTurnOff);
		AcSettingsWidgetPrivate::SetSettingsAccessibleText(LetScreenTurnOffCheckBox, FText::Format(
			NSLOCTEXT("MattekarSettings", "LetScreenTurnOffAccessible",
				"Let the Screen Turn Off, current {0}{1}, default off. Your PC stays awake while the game runs, but the screen can turn off on its usual Windows timer. Apply to commit."),
			AcSettingsWidgetPrivate::OnOffText(Draft.bLetScreenTurnOff),
			AcSettingsWidgetPrivate::ChangedText(bChanged, Presentation.bChangedMarkersSuppressed)));
	}
	SetToggleChanged(LetScreenTurnOffCheckBox, bChanged);
}

void UAcSettingsWidget::HandleLetScreenTurnOffChanged(bool bChecked)
{
	if (!Shell.bRefreshing && SettingsSubsystem)
	{
		SettingsSubsystem->SetDraftLetScreenTurnOff(bChecked);
	}
}
