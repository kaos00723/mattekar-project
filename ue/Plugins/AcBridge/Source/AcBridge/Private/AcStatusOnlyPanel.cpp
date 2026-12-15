#include "AcStatusOnlyPanel.h"

#include "AcMapRetailLayout.h"
#include "AcTextStyle.h"
#include "AcUiPresentation.h"
#include "Kit/AcUiKitStyle.h"
#include "Layout/Margin.h"
#include "Math/UnrealMathUtility.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SGridPanel.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

static FProgressBarStyle MakeFlatBarStyle(const FSlateBrush& WhiteBrush, const FLinearColor& TrackColor,
	const FLinearColor& FillColor)
{
	FProgressBarStyle Style;
	Style.BackgroundImage = WhiteBrush;
	Style.BackgroundImage.TintColor = FSlateColor(TrackColor);
	Style.FillImage = WhiteBrush;
	Style.FillImage.TintColor = FSlateColor(FillColor);
	Style.MarqueeImage = WhiteBrush;
	Style.MarqueeImage.TintColor = FSlateColor(FillColor);
	return Style;
}

float FAcStatusOnlyPanelSnapshot::ComputeVitalFraction(int32 Current, int32 Max)
{
	if (Max <= 0)
	{
		return 0.0f;
	}
	return FMath::Clamp(static_cast<float>(Current) / static_cast<float>(Max), 0.0f, 1.0f);
}

FText FAcStatusOnlyPanelSnapshot::FormatVitalValue(bool bValid, int32 Current, int32 Max)
{
	if (!bValid || Max <= 0)
	{
		return NSLOCTEXT("AcStatusOnly", "VitalUnavailable", "-- / --");
	}
	return FText::Format(NSLOCTEXT("AcStatusOnly", "VitalRatio", "{0} / {1}"),
		FText::AsNumber(FMath::Max(0, Current)),
		FText::AsNumber(Max));
}

FText FAcStatusOnlyPanelSnapshot::FormatStance(EAcInputCombatModes Mode)
{
	switch (Mode)
	{
	case EAcInputCombatModes::Melee:
		return NSLOCTEXT("AcStatusOnly", "StanceMelee", "Melee");
	case EAcInputCombatModes::Missile:
		return NSLOCTEXT("AcStatusOnly", "StanceMissile", "Missile");
	case EAcInputCombatModes::Magic:
		return NSLOCTEXT("AcStatusOnly", "StanceMagic", "Magic");
	case EAcInputCombatModes::Peace:
	default:
		return NSLOCTEXT("AcStatusOnly", "StancePeace", "Peace");
	}
}

FText FAcStatusOnlyPanelSnapshot::FormatCharacterName() const
{
	const FString Trimmed = CharacterName.TrimStartAndEnd();
	return Trimmed.IsEmpty()
		? NSLOCTEXT("AcStatusOnly", "DefaultCharacterName", "Adventurer")
		: FText::FromString(Trimmed);
}

FText FAcStatusOnlyPanelSnapshot::FormatTarget() const
{
	if (!bHasTarget)
	{
		return NSLOCTEXT("AcStatusOnly", "NoTarget", "No target");
	}
	const FString DisplayName = TargetName.TrimStartAndEnd().IsEmpty()
		? NSLOCTEXT("AcStatusOnly", "UnknownTarget", "Selected target").ToString()
		: TargetName.TrimStartAndEnd();
	if (bTargetHealthValid)
	{
		const int32 Percent = FMath::Clamp(FMath::RoundToInt(TargetHealthFraction * 100.0f), 0, 100);
		return FText::Format(NSLOCTEXT("AcStatusOnly", "TargetWithHealth", "{0} ({1}%)"),
			FText::FromString(DisplayName),
			FText::AsNumber(Percent));
	}
	return FText::FromString(DisplayName);
}

FText FAcStatusOnlyPanelSnapshot::FormatLocation() const
{
	if (bInPortalSpace)
	{
		return NSLOCTEXT("AcStatusOnly", "LocationPortal", "In portal space");
	}
	if (bHasCoordinates)
	{
		return FText::FromString(AcMapRetail::FormatCoordinates(EastWest, NorthSouth));
	}
	return NSLOCTEXT("AcStatusOnly", "LocationInterior", "Interior");
}

FText FAcStatusOnlyPanelSnapshot::FormatLink() const
{
	if (!bLinkValid)
	{
		return NSLOCTEXT("AcStatusOnly", "LinkUnavailable", "Unavailable");
	}
	if (!bLinkConnected)
	{
		return NSLOCTEXT("AcStatusOnly", "LinkDisconnected", "Disconnected");
	}
	if (bLatencyValid)
	{
		return FText::Format(NSLOCTEXT("AcStatusOnly", "LinkConnectedLatency", "Connected ({0} ms)"),
			FText::AsNumber(FMath::Max(0, LatencyMs)));
	}
	return NSLOCTEXT("AcStatusOnly", "LinkConnected", "Connected");
}

FText FAcStatusOnlyPanelSnapshot::FormatVram() const
{
	if (!bVramValid || !FMath::IsFinite(VramUsedMb) || VramUsedMb < 0.0f)
	{
		return NSLOCTEXT("AcStatusOnly", "VramUnavailable", "Unavailable");
	}
	const int32 UsedRounded = FMath::Max(0, FMath::RoundToInt(VramUsedMb));
	if (FMath::IsFinite(VramBudgetMb) && VramBudgetMb > 0.0f)
	{
		const int32 BudgetRounded = FMath::Max(1, FMath::RoundToInt(VramBudgetMb));
		return FText::Format(NSLOCTEXT("AcStatusOnly", "VramUsedOfBudget", "{0} MB / {1} MB"),
			FText::AsNumber(UsedRounded),
			FText::AsNumber(BudgetRounded));
	}
	return FText::Format(NSLOCTEXT("AcStatusOnly", "VramUsedOnly", "{0} MB"),
		FText::AsNumber(UsedRounded));
}

FText FAcStatusOnlyPanelSnapshot::FormatRendererPhase() const
{
	return bRendererHibernated
		? NSLOCTEXT("AcStatusOnly", "PhasePaused", "3D rendering paused")
		: NSLOCTEXT("AcStatusOnly", "PhasePausing", "Pausing 3D rendering...");
}

FText FAcStatusOnlyPanelSnapshot::FormatHint() const
{
	return bManualMode
		? FText::GetEmpty()
		: NSLOCTEXT("AcStatusOnly", "FocusHint", "Focus this window to resume 3D rendering.");
}

void SAcStatusOnlyPanel::Construct(const FArguments& InArgs)
{
	if (const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")))
	{
		SolidWhiteBrush = *WhiteBrush;
	}
	else
	{
		SolidWhiteBrush.DrawAs = ESlateBrushDrawType::Box;
	}

	HealthBarStyle = MakeFlatBarStyle(SolidWhiteBrush, AcTextStyle::PanelInset(), AcTextStyle::VitalHealth());
	StaminaBarStyle = MakeFlatBarStyle(SolidWhiteBrush, AcTextStyle::PanelInset(), AcTextStyle::VitalStamina());
	ManaBarStyle = MakeFlatBarStyle(SolidWhiteBrush, AcTextStyle::PanelInset(), AcTextStyle::VitalMana());

	TSharedRef<SVerticalBox> ActivityList = SNew(SVerticalBox);
	ActivityList->AddSlot()
		.AutoHeight()
		.Padding(FMargin(0.0f, 0.0f, 0.0f, 4.0f))
		[
			SAssignNew(ActivityHeadingText, STextBlock)
			.Text(NSLOCTEXT("AcStatusOnly", "RecentActivity", "Recent activity"))
		];
	ActivityList->AddSlot()
		.AutoHeight()
		[
			SAssignNew(ActivityEmptyText, STextBlock)
			.Text(NSLOCTEXT("AcStatusOnly", "NoRecentMessages", "No recent messages."))
		];

	ActivityLineTexts.Reserve(FAcStatusOnlyPanelSnapshot::MaxRecentChatLines);
	for (int32 LineIndex = 0; LineIndex < FAcStatusOnlyPanelSnapshot::MaxRecentChatLines; ++LineIndex)
	{
		TSharedPtr<STextBlock> LineText;
		ActivityList->AddSlot()
			.AutoHeight()
			.Padding(FMargin(0.0f, 2.0f, 0.0f, 0.0f))
			[
				SAssignNew(LineText, STextBlock)
				.AutoWrapText(true)
				.Visibility(EVisibility::Collapsed)
			];
		ActivityLineTexts.Add(LineText);
	}

	TSharedRef<SGridPanel> VitalsGrid = SNew(SGridPanel)
		.FillColumn(1, 1.0f);
	AddVitalRow(*VitalsGrid, 0, NSLOCTEXT("AcStatusOnly", "Health", "Health"),
		HealthLabelText, HealthBar, HealthBarStyle, HealthValueText);
	AddVitalRow(*VitalsGrid, 1, NSLOCTEXT("AcStatusOnly", "Stamina", "Stamina"),
		StaminaLabelText, StaminaBar, StaminaBarStyle, StaminaValueText);
	AddVitalRow(*VitalsGrid, 2, NSLOCTEXT("AcStatusOnly", "Mana", "Mana"),
		ManaLabelText, ManaBar, ManaBarStyle, ManaValueText);

	TSharedRef<SGridPanel> DetailsGrid = SNew(SGridPanel)
		.FillColumn(1, 1.0f);
	AddDetailRow(*DetailsGrid, 0, NSLOCTEXT("AcStatusOnly", "Target", "Target"),
		TargetLabelText, TargetValueText);
	AddDetailRow(*DetailsGrid, 1, NSLOCTEXT("AcStatusOnly", "Stance", "Stance"),
		StanceLabelText, StanceValueText);
	AddDetailRow(*DetailsGrid, 2, NSLOCTEXT("AcStatusOnly", "Location", "Location"),
		LocationLabelText, LocationValueText);
	AddDetailRow(*DetailsGrid, 3, NSLOCTEXT("AcStatusOnly", "Link", "Link"),
		LinkLabelText, LinkValueText);
	AddDetailRow(*DetailsGrid, 4, NSLOCTEXT("AcStatusOnly", "VideoMemory", "Video memory"),
		VramLabelText, VramValueText);

	ChildSlot
	[
		SAssignNew(BackdropBorder, SBorder)
		.BorderImage(&SolidWhiteBrush)
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		.Padding(FMargin(24.0f))
		[
			SNew(SBox)
			.MinDesiredWidth(460.0f)
			.MaxDesiredWidth(640.0f)
			[
				SAssignNew(CardOutlineBorder, SBorder)
				.BorderImage(&SolidWhiteBrush)
				.Padding(FMargin(1.0f))
				[
					SAssignNew(CardFillBorder, SBorder)
					.BorderImage(&SolidWhiteBrush)
					.Padding(FMargin(18.0f, 16.0f))
					[
						SNew(SVerticalBox)

						// Header: character name and Status Only mode badge
						+ SVerticalBox::Slot()
						.AutoHeight()
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot()
							.FillWidth(1.0f)
							.VAlign(VAlign_Bottom)
							[
								SAssignNew(CharacterNameText, STextBlock)
								.Text(LastSnapshot.FormatCharacterName())
							]
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.VAlign(VAlign_Bottom)
							.Padding(FMargin(12.0f, 0.0f, 0.0f, 0.0f))
							[
								SAssignNew(ModeBadgeText, STextBlock)
								.Text(NSLOCTEXT("AcStatusOnly", "ModeTitle", "Status Only"))
							]
						]

						// Subtitle: renderer state
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(FMargin(0.0f, 3.0f, 0.0f, 10.0f))
						[
							SAssignNew(PhaseText, STextBlock)
							.Text(LastSnapshot.FormatRendererPhase())
						]

						// Accent rule
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(FMargin(0.0f, 0.0f, 0.0f, 12.0f))
						[
							SNew(SBox)
							.HeightOverride(1.0f)
							[
								SAssignNew(HeaderRuleBorder, SBorder)
								.BorderImage(&SolidWhiteBrush)
							]
						]

						// Vitals bars
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(FMargin(0.0f, 0.0f, 0.0f, 12.0f))
						[
							VitalsGrid
						]

						// Compact status grid
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(FMargin(0.0f, 0.0f, 0.0f, 12.0f))
						[
							SAssignNew(DetailsBoxBorder, SBorder)
							.BorderImage(&SolidWhiteBrush)
							.Padding(FMargin(12.0f, 10.0f))
							[
								DetailsGrid
							]
						]

						// Recent chat / VTank activity
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(FMargin(0.0f, 0.0f, 0.0f, 12.0f))
						[
							SAssignNew(ActivityBoxBorder, SBorder)
							.BorderImage(&SolidWhiteBrush)
							.Padding(FMargin(12.0f, 10.0f))
							[
								ActivityList
							]
						]

						// Resume hint
						+ SVerticalBox::Slot()
						.AutoHeight()
						.HAlign(HAlign_Center)
						.Padding(FMargin(0.0f, 0.0f, 0.0f, 6.0f))
						[
							SAssignNew(HintText, STextBlock)
							.Justification(ETextJustify::Center)
							.AutoWrapText(true)
							.Text(LastSnapshot.FormatHint())
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						.HAlign(HAlign_Center)
						[
							SAssignNew(RestoreButton, SButton)
							.Tag(FName(TEXT("StatusOnlyRestore")))
							.IsFocusable(false)
							.OnClicked_Lambda([OnRestore = InArgs._OnRestore]()
							{
								OnRestore.ExecuteIfBound();
								return FReply::Handled();
							})
							[
								SAssignNew(RestoreButtonLabel, STextBlock)
								.Text(NSLOCTEXT("AcStatusOnly", "Restore", "Restore"))
								.ColorAndOpacity(FSlateColor::UseForeground())
							]
						]
					]
				]
			]
		]
	];

	PresentationRefreshHandle = AcTextStyle::OnPresentationRefresh().AddSP(
		this, &SAcStatusOnlyPanel::RefreshTheme);
	RefreshTheme();
	UpdateSnapshot(LastSnapshot);
}

SAcStatusOnlyPanel::~SAcStatusOnlyPanel()
{
	if (PresentationRefreshHandle.IsValid())
	{
		AcTextStyle::OnPresentationRefresh().Remove(PresentationRefreshHandle);
		PresentationRefreshHandle.Reset();
	}
}

void SAcStatusOnlyPanel::AddVitalRow(SGridPanel& Grid, int32 Row, const FText& Label,
	TSharedPtr<STextBlock>& OutLabel, TSharedPtr<SProgressBar>& OutBar, FProgressBarStyle& InOutStyle,
	TSharedPtr<STextBlock>& OutValue)
{
	const float BottomPad = Row < 2 ? 6.0f : 0.0f;
	Grid.AddSlot(0, Row)
		.VAlign(VAlign_Center)
		.Padding(FMargin(0.0f, 0.0f, 10.0f, BottomPad))
		[
			SAssignNew(OutLabel, STextBlock)
			.Text(Label)
		];
	Grid.AddSlot(1, Row)
		.VAlign(VAlign_Center)
		.Padding(FMargin(0.0f, 0.0f, 10.0f, BottomPad))
		[
			SNew(SBox)
			.MinDesiredWidth(160.0f)
			.HeightOverride(10.0f)
			[
				SAssignNew(OutBar, SProgressBar)
				.Style(&InOutStyle)
				.Percent(0.0f)
			]
		];
	Grid.AddSlot(2, Row)
		.HAlign(HAlign_Right)
		.VAlign(VAlign_Center)
		.Padding(FMargin(0.0f, 0.0f, 0.0f, BottomPad))
		[
			SAssignNew(OutValue, STextBlock)
			.Justification(ETextJustify::Right)
		];
}

void SAcStatusOnlyPanel::AddDetailRow(SGridPanel& Grid, int32 Row, const FText& Label,
	TSharedPtr<STextBlock>& OutLabel, TSharedPtr<STextBlock>& OutValue)
{
	const float BottomPad = Row < 4 ? 4.0f : 0.0f;
	Grid.AddSlot(0, Row)
		.VAlign(VAlign_Top)
		.Padding(FMargin(0.0f, 0.0f, 16.0f, BottomPad))
		[
			SAssignNew(OutLabel, STextBlock)
			.Text(Label)
		];
	Grid.AddSlot(1, Row)
		.VAlign(VAlign_Top)
		.Padding(FMargin(0.0f, 0.0f, 0.0f, BottomPad))
		[
			SAssignNew(OutValue, STextBlock)
			.AutoWrapText(true)
		];
}

void SAcStatusOnlyPanel::RefreshTheme()
{
	const FLinearColor Backdrop = AcTextStyle::Backdrop();
	const FLinearColor Panel = AcTextStyle::Panel();
	const FLinearColor PanelInset = AcTextStyle::PanelInset();
	const FLinearColor Accent = AcTextStyle::Accent();
	const FLinearColor Text = AcTextStyle::Text();
	const FLinearColor TextMuted = AcTextStyle::TextMuted();
	constexpr EAcUiButtonRole RestoreRole = EAcUiButtonRole::Primary;
	RestoreButtonStyle = AcUiKitStyle::MakeButtonStyle(
		AcUiKitStyle::ResolveButton(RestoreRole, AcUiPresentation::IsHighContrast()), RestoreRole);
	RestoreButton->SetButtonStyle(&RestoreButtonStyle);

	if (BackdropBorder)
	{
		BackdropBorder->SetBorderBackgroundColor(Backdrop);
	}
	if (CardOutlineBorder)
	{
		CardOutlineBorder->SetBorderBackgroundColor(AcTextStyle::Color(AcTextStyle::EAcPaletteRole::Accent, 0.70f));
	}
	if (CardFillBorder)
	{
		CardFillBorder->SetBorderBackgroundColor(Panel);
	}
	if (HeaderRuleBorder)
	{
		HeaderRuleBorder->SetBorderBackgroundColor(AcTextStyle::Color(AcTextStyle::EAcPaletteRole::Accent, 0.35f));
	}
	if (DetailsBoxBorder)
	{
		DetailsBoxBorder->SetBorderBackgroundColor(PanelInset);
	}
	if (ActivityBoxBorder)
	{
		ActivityBoxBorder->SetBorderBackgroundColor(PanelInset);
	}

	const FSlateFontInfo IdentityFont = AcTextStyle::Font(AcTextStyle::EAcTextRole::Identity,
		AcTextStyle::EAcTextSurface::Hud, 18);
	const FSlateFontInfo TitleFont = AcTextStyle::Font(AcTextStyle::EAcTextRole::WindowTitle,
		AcTextStyle::EAcTextSurface::Hud, 13);
	const FSlateFontInfo BodyFont = AcTextStyle::Font(AcTextStyle::EAcTextRole::Body,
		AcTextStyle::EAcTextSurface::Hud);
	const FSlateFontInfo CaptionFont = AcTextStyle::Font(AcTextStyle::EAcTextRole::Caption,
		AcTextStyle::EAcTextSurface::Hud);
	RestoreButtonLabel->SetFont(BodyFont);

	if (CharacterNameText)
	{
		CharacterNameText->SetFont(IdentityFont);
		CharacterNameText->SetColorAndOpacity(Text);
	}
	if (ModeBadgeText)
	{
		ModeBadgeText->SetFont(TitleFont);
		ModeBadgeText->SetColorAndOpacity(Accent);
	}
	if (PhaseText)
	{
		PhaseText->SetFont(CaptionFont);
		PhaseText->SetColorAndOpacity(TextMuted);
	}

	const TSharedPtr<STextBlock> MutedLabels[] = {
		HealthLabelText, StaminaLabelText, ManaLabelText,
		TargetLabelText, StanceLabelText, LocationLabelText, LinkLabelText, VramLabelText,
		ActivityHeadingText, ActivityEmptyText, HintText,
	};
	for (const TSharedPtr<STextBlock>& Label : MutedLabels)
	{
		if (Label)
		{
			Label->SetFont(Label == ActivityHeadingText || Label == ActivityEmptyText || Label == HintText
				? CaptionFont : BodyFont);
			Label->SetColorAndOpacity(TextMuted);
		}
	}

	const TSharedPtr<STextBlock> BodyValues[] = {
		HealthValueText, StaminaValueText, ManaValueText,
		StanceValueText, LocationValueText, VramValueText,
	};
	for (const TSharedPtr<STextBlock>& Value : BodyValues)
	{
		if (Value)
		{
			Value->SetFont(BodyFont);
			Value->SetColorAndOpacity(Text);
		}
	}
	if (TargetValueText)
	{
		TargetValueText->SetFont(BodyFont);
		TargetValueText->SetColorAndOpacity(LastSnapshot.bHasTarget ? Text : TextMuted);
	}
	if (LinkValueText)
	{
		LinkValueText->SetFont(BodyFont);
		const FLinearColor LinkColor = !LastSnapshot.bLinkValid ? TextMuted
			: LastSnapshot.bLinkConnected ? AcTextStyle::Positive() : AcTextStyle::Negative();
		LinkValueText->SetColorAndOpacity(LinkColor);
	}
	for (const TSharedPtr<STextBlock>& Line : ActivityLineTexts)
	{
		if (Line)
		{
			Line->SetFont(CaptionFont);
		}
	}

	HealthBarStyle = MakeFlatBarStyle(SolidWhiteBrush, PanelInset, AcTextStyle::VitalHealth());
	StaminaBarStyle = MakeFlatBarStyle(SolidWhiteBrush, PanelInset, AcTextStyle::VitalStamina());
	ManaBarStyle = MakeFlatBarStyle(SolidWhiteBrush, PanelInset, AcTextStyle::VitalMana());
	if (HealthBar)
	{
		HealthBar->SetStyle(&HealthBarStyle);
	}
	if (StaminaBar)
	{
		StaminaBar->SetStyle(&StaminaBarStyle);
	}
	if (ManaBar)
	{
		ManaBar->SetStyle(&ManaBarStyle);
	}
}

void SAcStatusOnlyPanel::UpdateSnapshot(const FAcStatusOnlyPanelSnapshot& InSnapshot)
{
	LastSnapshot = InSnapshot;

	if (CharacterNameText)
	{
		CharacterNameText->SetText(LastSnapshot.FormatCharacterName());
	}
	if (PhaseText)
	{
		PhaseText->SetText(LastSnapshot.FormatRendererPhase());
	}
	if (HealthBar)
	{
		HealthBar->SetPercent(LastSnapshot.bVitalsValid
			? FAcStatusOnlyPanelSnapshot::ComputeVitalFraction(LastSnapshot.HealthCurrent, LastSnapshot.HealthMax)
			: 0.0f);
	}
	if (StaminaBar)
	{
		StaminaBar->SetPercent(LastSnapshot.bVitalsValid
			? FAcStatusOnlyPanelSnapshot::ComputeVitalFraction(LastSnapshot.StaminaCurrent, LastSnapshot.StaminaMax)
			: 0.0f);
	}
	if (ManaBar)
	{
		ManaBar->SetPercent(LastSnapshot.bVitalsValid
			? FAcStatusOnlyPanelSnapshot::ComputeVitalFraction(LastSnapshot.ManaCurrent, LastSnapshot.ManaMax)
			: 0.0f);
	}
	if (HealthValueText)
	{
		HealthValueText->SetText(FAcStatusOnlyPanelSnapshot::FormatVitalValue(
			LastSnapshot.bVitalsValid, LastSnapshot.HealthCurrent, LastSnapshot.HealthMax));
	}
	if (StaminaValueText)
	{
		StaminaValueText->SetText(FAcStatusOnlyPanelSnapshot::FormatVitalValue(
			LastSnapshot.bVitalsValid, LastSnapshot.StaminaCurrent, LastSnapshot.StaminaMax));
	}
	if (ManaValueText)
	{
		ManaValueText->SetText(FAcStatusOnlyPanelSnapshot::FormatVitalValue(
			LastSnapshot.bVitalsValid, LastSnapshot.ManaCurrent, LastSnapshot.ManaMax));
	}
	if (TargetValueText)
	{
		TargetValueText->SetText(LastSnapshot.FormatTarget());
		TargetValueText->SetColorAndOpacity(LastSnapshot.bHasTarget ? AcTextStyle::Text() : AcTextStyle::TextMuted());
	}
	if (StanceValueText)
	{
		StanceValueText->SetText(FAcStatusOnlyPanelSnapshot::FormatStance(LastSnapshot.CombatMode));
	}
	if (LocationValueText)
	{
		LocationValueText->SetText(LastSnapshot.FormatLocation());
	}
	if (LinkValueText)
	{
		LinkValueText->SetText(LastSnapshot.FormatLink());
		const FLinearColor LinkColor = !LastSnapshot.bLinkValid ? AcTextStyle::TextMuted()
			: LastSnapshot.bLinkConnected ? AcTextStyle::Positive() : AcTextStyle::Negative();
		LinkValueText->SetColorAndOpacity(LinkColor);
	}
	if (VramValueText)
	{
		VramValueText->SetText(LastSnapshot.FormatVram());
	}

	const int32 ShownCount = FMath::Min(LastSnapshot.RecentChat.Num(), ActivityLineTexts.Num());
	if (ActivityEmptyText)
	{
		ActivityEmptyText->SetVisibility(ShownCount > 0 ? EVisibility::Collapsed : EVisibility::Visible);
	}
	for (int32 LineIndex = 0; LineIndex < ActivityLineTexts.Num(); ++LineIndex)
	{
		const TSharedPtr<STextBlock>& LineWidget = ActivityLineTexts[LineIndex];
		if (!LineWidget)
		{
			continue;
		}
		if (LineIndex < ShownCount)
		{
			LineWidget->SetText(FText::FromString(LastSnapshot.RecentChat[LineIndex].Text));
			LineWidget->SetColorAndOpacity(LastSnapshot.RecentChat[LineIndex].Color);
			LineWidget->SetVisibility(EVisibility::Visible);
		}
		else
		{
			LineWidget->SetText(FText::GetEmpty());
			LineWidget->SetVisibility(EVisibility::Collapsed);
		}
	}

	if (HintText)
	{
		HintText->SetText(LastSnapshot.FormatHint());
		HintText->SetVisibility(LastSnapshot.bManualMode ? EVisibility::Collapsed : EVisibility::HitTestInvisible);
	}
}

FText SAcStatusOnlyPanel::GetCharacterNameText() const
{
	return CharacterNameText ? CharacterNameText->GetText() : FText::GetEmpty();
}

FText SAcStatusOnlyPanel::GetTargetText() const
{
	return TargetValueText ? TargetValueText->GetText() : FText::GetEmpty();
}

FText SAcStatusOnlyPanel::GetLocationText() const
{
	return LocationValueText ? LocationValueText->GetText() : FText::GetEmpty();
}

FText SAcStatusOnlyPanel::GetLinkText() const
{
	return LinkValueText ? LinkValueText->GetText() : FText::GetEmpty();
}

FText SAcStatusOnlyPanel::GetVramText() const
{
	return VramValueText ? VramValueText->GetText() : FText::GetEmpty();
}

FText SAcStatusOnlyPanel::GetHintText() const
{
	return HintText ? HintText->GetText() : FText::GetEmpty();
}
