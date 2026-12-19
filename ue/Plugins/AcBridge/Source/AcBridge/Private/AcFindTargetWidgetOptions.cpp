// #8743: the Find Target window's Options tab (standards/windows/find_target.md "Options"), the same
// UAcFindTargetWidget members as AcFindTargetWidget.cpp, kept in a file of their own.

#include "AcFindTargetWidget.h"

#include "AcFindTargetDomain.h"
#include "AcFindTargetWidgetParts.h"
#include "AcTextStyle.h"
#include "Kit/AcUiButton.h"
#include "Kit/AcUiCheckBox.h"
#include "Kit/AcUiDropdown.h"
#include "Kit/AcUiKitHeading.h"
#include "Kit/AcUiKitStyle.h"
#include "Kit/AcUiSlider.h"
#include "Kit/AcUiWindowFrame.h"

#include "Blueprint/WidgetTree.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/WrapBox.h"
#include "Components/WrapBoxSlot.h"

#define LOCTEXT_NAMESPACE "MattekarFindTarget"

using AcFindTargetWidgetParts::AddStacked;
using AcFindTargetWidgetParts::MakeButton;
using AcFindTargetWidgetParts::MakeText;

static const FName GAcFindTargetWatchOption(TEXT("WatchOption"));
static const FName GAcFindTargetChatOption(TEXT("ChatOption"));
static const FName GAcFindTargetMarkOption(TEXT("MarkOption"));
static const FName GAcFindTargetSoundOption(TEXT("SoundOption"));
static const FName GAcFindTargetChooseSound(TEXT("ChooseSound"));
static const FName GAcFindTargetUseDefault(TEXT("UseDefault"));
static const FName GAcFindTargetTestSound(TEXT("TestSound"));
static constexpr float GAcFindTargetSliderWidth = 236.0f;
/** Chat Alert's drop-down (standards/windows/find_target.md: 188 wide). */
static constexpr float GAcFindTargetChatTabWidth = 188.0f;
/** Main Chat's key: no chat tab id starts with @ (AcLayoutProfileFormat::IsValidChatTabId). */
static const FName GAcFindTargetMainChatKey(TEXT("@MainChat"));
/** The sound buttons share the row, this far apart (standards/windows/find_target.md). */
static constexpr float GAcFindTargetSoundButtonGap = 12.0f;

static UAcUiCheckBox* MakeOptionCheck(UWidgetTree& Tree, const TCHAR* Name, const FText& Label, const FText& Tooltip,
	const FName Key)
{
	UAcUiCheckBox* Check = Tree.ConstructWidget<UAcUiCheckBox>(UAcUiCheckBox::StaticClass(), FName(Name));
	Check->SetLabel(Label);
	Check->SetToolTipText(Tooltip);
	FAcUiPayload Payload;
	Payload.Key = Key;
	Check->SetPayload(Payload);
	return Check;
}

// ACUI high contrast gives Text and AccentStrong the same RGB. Retain the role across theme switches.
static UTextBlock* MakeFindTargetSliderText(UWidgetTree& Tree, const TCHAR* Name, const FText& Text)
{
	UTextBlock* Block = MakeText(Tree, Name, Text, AcTextStyle::EAcTextRole::Body, false);
	AcTextStyle::RegisterTextColor(Block, AcTextStyle::EAcPaletteRole::Text);
	return Block;
}

/** A label over a slider and its value, as Detection Range and Alert Volume. */
static UHorizontalBox* MakeSliderRow(UWidgetTree& Tree, const TCHAR* RowName, const TCHAR* WidthName,
	UAcUiSlider& Slider, UTextBlock& Value)
{
	UHorizontalBox* Row = Tree.ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), FName(RowName));
	USizeBox* Width = Tree.ConstructWidget<USizeBox>(USizeBox::StaticClass(), FName(WidthName));
	Width->SetWidthOverride(GAcFindTargetSliderWidth);
	Width->AddChild(&Slider);
	if (UHorizontalBoxSlot* SliderSlot = Row->AddChildToHorizontalBox(Width))
	{
		SliderSlot->SetVerticalAlignment(VAlign_Center);
	}
	Value.SetAutoWrapText(false);
	if (UHorizontalBoxSlot* ValueSlot = Row->AddChildToHorizontalBox(&Value))
	{
		ValueSlot->SetPadding(FMargin(12.0f, 0.0f, 0.0f, 0.0f));
		ValueSlot->SetVerticalAlignment(VAlign_Center);
	}
	return Row;
}

UWidget* UAcFindTargetWidget::BuildOptionsPage()
{
	UWidgetTree& Tree = *WidgetTree;
	UVerticalBox* Page = Tree.ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("FindTargetOptionsPage"));
	const auto AddHeading = [&Tree, Page](const TCHAR* Name, const FText& Label, float Above)
	{
		UHorizontalBox* Row = Tree.ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(),
			FName(*FString::Printf(TEXT("%sRow"), Name)));
		UTextBlock* Title = MakeText(Tree, Name, Label, AcTextStyle::EAcTextRole::Heading, false);
		if (UHorizontalBoxSlot* Slot = Row->AddChildToHorizontalBox(Title))
		{
			Slot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			Slot->SetVerticalAlignment(VAlign_Center);
		}
		AcUiKitHeading::Dress(Tree, *Row, *Title);
		AddStacked(*Page, Row, Above);
	};
	AddHeading(TEXT("FindTargetDetectionHeading"), LOCTEXT("DetectionHeading", "Detection"), 0.0f);
	WatchCheck = MakeOptionCheck(Tree, TEXT("FindTargetWatchFor"), LOCTEXT("WatchForTargets", "Watch for Targets"),
		LOCTEXT("WatchForTargetsTooltip", "Look for the names on the Watch List twice a second."),
		GAcFindTargetWatchOption);
	WatchCheck->OnPayloadCheckChanged().AddUObject(this, &UAcFindTargetWidget::HandleOptionChecked);
	AddStacked(*Page, WatchCheck, AcFindTargetWidgetParts::Gap);
	MarkCheck = MakeOptionCheck(Tree, TEXT("FindTargetMarkInWorld"),
		LOCTEXT("MarkTargetsInWorld", "Mark Targets in the World"),
		LOCTEXT("MarkTargetsInWorldTooltip", "A green diamond hangs over each of the nearest 16 targets."),
		GAcFindTargetMarkOption);
	MarkCheck->OnPayloadCheckChanged().AddUObject(this, &UAcFindTargetWidget::HandleOptionChecked);
	AddStacked(*Page, MarkCheck, AcFindTargetWidgetParts::Gap);

	AddStacked(*Page, MakeFindTargetSliderText(Tree, TEXT("FindTargetRangeLabel"),
		LOCTEXT("DetectionRange", "Detection Range")), 12.0f);
	RangeSlider = Tree.ConstructWidget<UAcUiSlider>(UAcUiSlider::StaticClass(), TEXT("FindTargetRange"));
	RangeSlider->SetMinValue(static_cast<float>(AcFindTarget::MinDetectionRange));
	RangeSlider->SetMaxValue(static_cast<float>(AcFindTarget::MaxDetectionRange));
	RangeSlider->SetStepSize(static_cast<float>(AcFindTarget::DetectionRangeStep));
	RangeSlider->MouseUsesStep = true;
	RangeSlider->SetToolTipText(LOCTEXT("RangeTooltip", "How far away a watched name is detected, 5 to 240 meters."));
	RangeSlider->OnValueChanged.AddUniqueDynamic(this, &UAcFindTargetWidget::HandleRangeChanged);
	RangeValue = MakeFindTargetSliderText(Tree, TEXT("FindTargetRangeValue"), FText::GetEmpty());
	AddStacked(*Page, MakeSliderRow(Tree, TEXT("FindTargetRangeRow"), TEXT("FindTargetRangeWidth"), *RangeSlider,
		*RangeValue), 4.0f);

	AddHeading(TEXT("FindTargetAlertsHeading"), LOCTEXT("AlertsHeading", "Alerts"), 20.0f);
	ChatAlertCheck = MakeOptionCheck(Tree, TEXT("FindTargetChatAlert"), LOCTEXT("ChatAlert", "Chat Alert"),
		LOCTEXT("ChatAlertNote", "A green line in Chat names each new target and how far away it is. Only you see it."),
		GAcFindTargetChatOption);
	ChatAlertCheck->OnPayloadCheckChanged().AddUObject(this, &UAcFindTargetWidget::HandleOptionChecked);
	// #8790: its chat tab, a drop-down ending at the content's right (standards/windows/find_target.md).
	UHorizontalBox* ChatRow = Tree.ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("FindTargetChatRow"));
	if (UHorizontalBoxSlot* CheckSlot = ChatRow->AddChildToHorizontalBox(ChatAlertCheck))
	{
		CheckSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		CheckSlot->SetVerticalAlignment(VAlign_Center);
	}
	USizeBox* ChatTabWidth = Tree.ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("FindTargetChatTabWidth"));
	ChatTabWidth->SetWidthOverride(GAcFindTargetChatTabWidth);
	ChatTabDropdown = Tree.ConstructWidget<UAcUiDropdown>(UAcUiDropdown::StaticClass(), TEXT("FindTargetChatTab"));
	ChatTabDropdown->SetAccessibleLabel(LOCTEXT("ChatTabLabel", "Alert Chat Tab"));
	ChatTabDropdown->OnDropdownKeyChanged().AddUObject(this, &UAcFindTargetWidget::HandleChatTabChanged);
	ChatTabWidth->AddChild(ChatTabDropdown);
	if (UHorizontalBoxSlot* TabSlot = ChatRow->AddChildToHorizontalBox(ChatTabWidth))
	{
		TabSlot->SetPadding(FMargin(12.0f, 0.0f, 0.0f, 0.0f));
		TabSlot->SetVerticalAlignment(VAlign_Center);
	}
	AddStacked(*Page, ChatRow, AcFindTargetWidgetParts::Gap);

	UHorizontalBox* SoundRow = Tree.ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("FindTargetSoundRow"));
	SoundAlertCheck = MakeOptionCheck(Tree, TEXT("FindTargetSoundAlert"), LOCTEXT("SoundAlert", "Sound Alert"),
		LOCTEXT("SoundAlertTooltip", "Play the sound once on each look that finds a new target."),
		GAcFindTargetSoundOption);
	SoundAlertCheck->OnPayloadCheckChanged().AddUObject(this, &UAcFindTargetWidget::HandleOptionChecked);
	if (UHorizontalBoxSlot* CheckSlot = SoundRow->AddChildToHorizontalBox(SoundAlertCheck))
	{
		CheckSlot->SetVerticalAlignment(VAlign_Center);
	}
	// The sound's name, in green at the right of Sound Alert.
	SoundNameText = MakeText(Tree, TEXT("FindTargetSoundName"), FText::GetEmpty(), AcTextStyle::EAcTextRole::Body, false);
	SoundNameText->SetAutoWrapText(false);
	SoundNameText->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis);
	SoundNameText->SetJustification(ETextJustify::Right);
	AcTextStyle::RegisterTextColor(SoundNameText, AcTextStyle::EAcPaletteRole::Positive);
	if (UHorizontalBoxSlot* NameSlot = SoundRow->AddChildToHorizontalBox(SoundNameText))
	{
		NameSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		NameSlot->SetPadding(FMargin(12.0f, 0.0f, 0.0f, 0.0f));
		NameSlot->SetVerticalAlignment(VAlign_Center);
		NameSlot->SetHorizontalAlignment(HAlign_Right);
	}
	AddStacked(*Page, SoundRow, 12.0f);

	UWrapBox* SoundButtons = Tree.ConstructWidget<UWrapBox>(UWrapBox::StaticClass(), TEXT("FindTargetSoundButtons"));
	SoundButtons->SetInnerSlotPadding(FVector2D(GAcFindTargetSoundButtonGap, AcFindTargetWidgetParts::Gap));
	SoundButtons->SetHorizontalAlignment(HAlign_Fill);
	ChooseSoundButton = MakeButton(Tree, TEXT("FindTargetChooseSound"), LOCTEXT("ChooseSound", "Choose Sound..."),
		EAcUiButtonRole::Secondary);
	UseDefaultButton = MakeButton(Tree, TEXT("FindTargetUseDefault"), LOCTEXT("UseDefault", "Use Default"),
		EAcUiButtonRole::Secondary);
	TestSoundButton = MakeButton(Tree, TEXT("FindTargetTestSound"), LOCTEXT("TestSound", "Test"),
		EAcUiButtonRole::Secondary);
	TestSoundButton->SetTooltip(LOCTEXT("TestSoundTooltip", "Play the sound at Alert Volume."), true);
	const TPair<UAcUiButton*, FName> Buttons[] = {{ChooseSoundButton.Get(), GAcFindTargetChooseSound},
		{UseDefaultButton.Get(), GAcFindTargetUseDefault}, {TestSoundButton.Get(), GAcFindTargetTestSound}};
	for (const TPair<UAcUiButton*, FName>& Entry : Buttons)
	{
		FAcUiPayload Payload;
		Payload.Key = Entry.Value;
		Entry.Key->SetPayload(Payload);
		Entry.Key->OnPayloadClicked().AddUObject(this, &UAcFindTargetWidget::HandleSoundButtonClicked);
		if (UWrapBoxSlot* ButtonSlot = SoundButtons->AddChildToWrapBox(Entry.Key))
		{
			ButtonSlot->SetVerticalAlignment(VAlign_Center);
		}
	}
	AddStacked(*Page, SoundButtons, AcFindTargetWidgetParts::Gap);

	AddStacked(*Page, MakeFindTargetSliderText(Tree, TEXT("FindTargetVolumeLabel"),
		LOCTEXT("AlertVolume", "Alert Volume")), 12.0f);
	VolumeSlider = Tree.ConstructWidget<UAcUiSlider>(UAcUiSlider::StaticClass(), TEXT("FindTargetVolume"));
	VolumeSlider->SetMinValue(0.0f);
	VolumeSlider->SetMaxValue(static_cast<float>(AcFindTarget::MaxAlertVolume));
	VolumeSlider->SetStepSize(static_cast<float>(AcFindTarget::AlertVolumeStep));
	VolumeSlider->MouseUsesStep = true;
	VolumeSlider->SetToolTipText(LOCTEXT("VolumeTooltip",
		"How loud the alert sound is, under the game's effects and master volumes."));
	VolumeSlider->OnValueChanged.AddUniqueDynamic(this, &UAcFindTargetWidget::HandleVolumeChanged);
	VolumeValue = MakeFindTargetSliderText(Tree, TEXT("FindTargetVolumeValue"), FText::GetEmpty());
	AddStacked(*Page, MakeSliderRow(Tree, TEXT("FindTargetVolumeRow"), TEXT("FindTargetVolumeWidth"), *VolumeSlider,
		*VolumeValue), 4.0f);
	OptionsScroll = Tree.ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("FindTargetOptionsScroll"));
	OptionsScroll->AddChild(Page);
	return OptionsScroll;
}

void UAcFindTargetWidget::RefreshOptions()
{
	const AcFindTarget::FOptions& Options = Domain->GetOptions();
	WatchCheck->SetIsChecked(Options.bWatch);
	MarkCheck->SetIsChecked(Options.bMarkInWorld);
	ChatAlertCheck->SetIsChecked(Options.bChatAlert);
	RefreshChatTabChoices();
	SoundAlertCheck->SetIsChecked(Options.bSoundAlert);
	RangeSlider->SetValue(static_cast<float>(Options.DetectionRange));
	RangeValue->SetText(FText::FromString(AcFindTarget::FormatDistance(Options.DetectionRange)));
	VolumeSlider->SetValue(static_cast<float>(Options.AlertVolume));
	VolumeValue->SetText(FText::FromString(AcFindTarget::FormatPercent(Options.AlertVolume)));

	const bool bDefault = Options.SoundName.IsEmpty();
	SoundNameText->SetText(bDefault ? LOCTEXT("DefaultChime", "Default Chime") : FText::FromString(Options.SoundName));
	SoundNameText->SetToolTipText(bDefault || Domain->HasSoundLoaded() ? FText::FromString(Options.SoundName)
		: LOCTEXT("SoundGone", "This sound can no longer be read, so the alert plays nothing."));
	const bool bChoosing = Domain->IsChoosingSound();
	ChooseSoundButton->SetIsEnabled(!bChoosing);
	ChooseSoundButton->SetTooltip(bChoosing ? LOCTEXT("ChoosingSound", "The file dialog is open.")
		: LOCTEXT("ChooseSoundTooltip", "Choose a WAV file: 16-bit PCM, mono or stereo, up to 10 seconds."), false);
	UseDefaultButton->SetIsEnabled(!bDefault);
	UseDefaultButton->SetTooltip(bDefault ? LOCTEXT("DefaultInUse", "The default chime is in use.")
		: LOCTEXT("UseDefaultTooltip", "Go back to the default chime."), true);
	// The footer carries only the window's own messages: a refused sound file.
	const FText& Message = Domain->GetSoundMessage();
	WindowChrome->SetStatus(Message, Message.IsEmpty() ? EAcUiTone::Normal : EAcUiTone::Warning);
}

void UAcFindTargetWidget::HandleOptionChecked(UAcUiCheckBox& CheckBox, const bool bChecked, const FAcUiPayload& Payload)
{
	(void)CheckBox;
	if (bRefreshing || !Domain)
	{
		return;
	}
	AcFindTarget::FOptions Options = Domain->GetOptions();
	if (Payload.Key == GAcFindTargetWatchOption)
	{
		Options.bWatch = bChecked;
	}
	else if (Payload.Key == GAcFindTargetChatOption)
	{
		Options.bChatAlert = bChecked;
	}
	else if (Payload.Key == GAcFindTargetMarkOption)
	{
		Options.bMarkInWorld = bChecked;
	}
	else if (Payload.Key == GAcFindTargetSoundOption)
	{
		Options.bSoundAlert = bChecked;
	}
	Domain->SetOptions(Options);
}

void UAcFindTargetWidget::RefreshChatTabChoices()
{
	// Main Chat (the Chat window's main tab), then each other tab by the player's name for it; a name two tabs share
	// is told apart by its place, as the dropdown's labels must differ.
	TArray<FAcUiDropdownOption> Choices;
	Choices.Add({GAcFindTargetMainChatKey, LOCTEXT("MainChat", "Main Chat")});
	TSet<FString> Used = {Choices[0].Label.ToString()};
	for (const AcFindTarget::FChatTabChoice& Tab : Domain->GetChatTabChoices())
	{
		FString Label = Tab.Name;
		for (int32 Suffix = 2; Used.Contains(Label); ++Suffix)
		{
			Label = FString::Printf(TEXT("%s (%d)"), *Tab.Name, Suffix);
		}
		Used.Add(Label);
		Choices.Add({FName(*Tab.TabId), FText::FromString(Label)});
	}
	ChatTabDropdown->SetOptions(Choices);
	// A saved tab that is gone shows as Main Chat, where its lines go; the choice is kept until the player makes another.
	const FString& Saved = Domain->GetOptions().ChatTabId;
	if (Saved.IsEmpty() || !ChatTabDropdown->SetSelectedKey(FName(*Saved)))
	{
		ChatTabDropdown->SetSelectedKey(GAcFindTargetMainChatKey);
	}
}

void UAcFindTargetWidget::HandleChatTabChanged(UAcUiDropdown& Dropdown, const FName Key)
{
	(void)Dropdown;
	if (bRefreshing || !Domain)
	{
		return;
	}
	AcFindTarget::FOptions Options = Domain->GetOptions();
	Options.ChatTabId.Reset();
	// The tab's own id, not the key's spelling (an FName keeps the case it was first made with).
	for (const AcFindTarget::FChatTabChoice& Tab : Domain->GetChatTabChoices())
	{
		if (Key != GAcFindTargetMainChatKey && FName(*Tab.TabId) == Key)
		{
			Options.ChatTabId = Tab.TabId;
			break;
		}
	}
	Domain->SetOptions(Options);
}

void UAcFindTargetWidget::HandleRangeChanged(const float Value)
{
	if (bRefreshing || !Domain)
	{
		return;
	}
	AcFindTarget::FOptions Options = Domain->GetOptions();
	Options.DetectionRange = AcFindTarget::ClampDetectionRange(FMath::RoundToInt32(Value));
	if (RangeValue)
	{
		RangeValue->SetText(FText::FromString(AcFindTarget::FormatDistance(Options.DetectionRange)));
	}
	Domain->SetOptions(Options);
}

void UAcFindTargetWidget::HandleVolumeChanged(const float Value)
{
	if (bRefreshing || !Domain)
	{
		return;
	}
	AcFindTarget::FOptions Options = Domain->GetOptions();
	Options.AlertVolume = AcFindTarget::ClampAlertVolume(FMath::RoundToInt32(Value));
	if (VolumeValue)
	{
		VolumeValue->SetText(FText::FromString(AcFindTarget::FormatPercent(Options.AlertVolume)));
	}
	Domain->SetOptions(Options);
}

void UAcFindTargetWidget::HandleSoundButtonClicked(UAcUiButton& Button, const FAcUiPayload& Payload)
{
	(void)Button;
	if (!Domain)
	{
		return;
	}
	if (Payload.Key == GAcFindTargetChooseSound)
	{
		Domain->ChooseSound();
	}
	else if (Payload.Key == GAcFindTargetUseDefault)
	{
		Domain->UseDefaultSound();
	}
	else if (Payload.Key == GAcFindTargetTestSound)
	{
		Domain->TestSound();
	}
}

#undef LOCTEXT_NAMESPACE
