#include "AcStatusOnlyPanel.h"

#include "AcInventoryWidgetParts.h"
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
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SWrapBox.h"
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

FText FAcStatusOnlyPanelSnapshot::FormatBurden() const
{
	if (!bBurdenValid || BurdenCapacity <= 0)
	{
		return NSLOCTEXT("AcStatusOnly", "BurdenUnavailable", "Unavailable");
	}
	const AcInventoryWidgetParts::FBurden Burden = AcInventoryWidgetParts::DescribeBurden(BurdenCurrent, BurdenCapacity);
	return FText::Format(NSLOCTEXT("AcStatusOnly", "BurdenValue", "{0} / {1} ({2}%)"),
		FText::AsNumber(FMath::Max(0, BurdenCurrent)), FText::AsNumber(BurdenCapacity), FText::AsNumber(Burden.Percent));
}

FLinearColor FAcStatusOnlyPanelSnapshot::GetBurdenColor() const
{
	if (!bBurdenValid || BurdenCapacity <= 0)
	{
		return AcTextStyle::TextMuted();
	}
	const AcInventoryWidgetParts::FBurden Burden = AcInventoryWidgetParts::DescribeBurden(BurdenCurrent, BurdenCapacity);
	return Burden.bHeavilyEncumbered ? AcTextStyle::Negative()
		: Burden.bEncumbered ? AcTextStyle::Warning() : AcTextStyle::Text();
}

FText FAcStatusOnlyPanelSnapshot::FormatRendererPhase() const
{
	return bRendererHibernated
		? NSLOCTEXT("AcStatusOnly", "PhasePaused", "3D rendering paused")
		: NSLOCTEXT("AcStatusOnly", "PhasePausing", "Pausing 3D rendering...");
}


void SAcStatusOnlyPanel::Construct(const FArguments& InArgs)
{
	bCompact = InArgs._Compact;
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
			.Text(NSLOCTEXT("AcStatusOnly", "RecentActivity", "Recent Activity"))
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
	AddDetailRow(*DetailsGrid, 2, NSLOCTEXT("AcStatusOnly", "Burden", "Burden"),
		BurdenLabelText, BurdenValueText);
	AddDetailRow(*DetailsGrid, 3, NSLOCTEXT("AcStatusOnly", "Location", "Location"),
		LocationLabelText, LocationValueText);
	AddDetailRow(*DetailsGrid, 4, NSLOCTEXT("AcStatusOnly", "Link", "Link"),
		LinkLabelText, LinkValueText);
	AddDetailRow(*DetailsGrid, 5, NSLOCTEXT("AcStatusOnly", "VideoMemory", "Video Memory"),
		VramLabelText, VramValueText);

	ChildSlot
	[
		SAssignNew(BackdropBorder, SBorder)
		.BorderImage(&SolidWhiteBrush)
		.HAlign(bCompact ? HAlign_Fill : HAlign_Center)
		.VAlign(bCompact ? VAlign_Fill : VAlign_Center)
		.Padding(FMargin(bCompact ? 0.0f : 24.0f))
		[
			SNew(SBox)
			.MinDesiredWidth(bCompact ? 0.0f : 460.0f)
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
								.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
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

						+ SVerticalBox::Slot()
						.FillHeight(1.0f)
						.Padding(FMargin(0.0f, 0.0f, 0.0f, 10.0f))
						[
							SNew(SScrollBox)
							+ SScrollBox::Slot()
							[
								SNew(SVerticalBox)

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

								// Spell components (#8700), collapsed while there are none to show
								+ SVerticalBox::Slot()
								.AutoHeight()
								.Padding(FMargin(0.0f, 0.0f, 0.0f, 12.0f))
								[
									BuildComponentsBlock()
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
							]
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						.HAlign(HAlign_Center)
						[
							SAssignNew(RestoreButton, SButton)
							.Tag(FName(TEXT("StatusOnlyRestore")))
							.IsFocusable(false)
							.ContentPadding(FMargin(22.0f, 6.0f))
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
	constexpr int32 LastDetailRow = 5;
	const float BottomPad = Row < LastDetailRow ? 4.0f : 0.0f;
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

TSharedRef<SWidget> SAcStatusOnlyPanel::BuildComponentsBlock()
{
	// Each count is a chip, its label muted and its number in the count's colour; the chips wrap under one another
	// when the window is narrow. They are pooled here and only rebound per snapshot.
	const auto MakeChipRow = [](TArray<FComponentChip>& OutChips, int32 Count) -> TSharedRef<SWidget>
	{
		TSharedRef<SWrapBox> Row = SNew(SWrapBox)
			.UseAllottedSize(true)
			.InnerSlotPadding(FVector2D(14.0f, 2.0f));
		OutChips.Reserve(Count);
		for (int32 Index = 0; Index < Count; ++Index)
		{
			FComponentChip& Chip = OutChips.AddDefaulted_GetRef();
			Row->AddSlot()
			[
				SAssignNew(Chip.Root, SHorizontalBox)
				.Visibility(EVisibility::Collapsed)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(FMargin(0.0f, 0.0f, 5.0f, 0.0f))
				[
					SAssignNew(Chip.Label, STextBlock)
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					SAssignNew(Chip.Count, STextBlock)
				]
			];
		}
		return Row;
	};

	TSharedRef<SGridPanel> Grid = SNew(SGridPanel)
		.FillColumn(1, 1.0f);
	Grid->AddSlot(0, 0)
		.VAlign(VAlign_Top)
		.Padding(FMargin(0.0f, 0.0f, 16.0f, 4.0f))
		[
			SAssignNew(TapersLabelText, STextBlock)
			.Text(NSLOCTEXT("AcStatusOnly", "Tapers", "Tapers"))
		];
	Grid->AddSlot(1, 0)
		.VAlign(VAlign_Top)
		.Padding(FMargin(0.0f, 0.0f, 0.0f, 4.0f))
		[
			SAssignNew(TapersChipRow, SBox)
			[
				MakeChipRow(TaperChips, FAcStatusOnlyComponentCounts::MaxTapers)
			]
		];
	Grid->AddSlot(0, 1)
		.VAlign(VAlign_Top)
		.Padding(FMargin(0.0f, 0.0f, 16.0f, 0.0f))
		[
			SAssignNew(ScarabsLabelText, STextBlock)
			.Text(NSLOCTEXT("AcStatusOnly", "Scarabs", "Scarabs"))
		];
	Grid->AddSlot(1, 1)
		.VAlign(VAlign_Top)
		[
			SAssignNew(ScarabsChipRow, SBox)
			[
				MakeChipRow(ScarabChips, FAcStatusOnlyComponentCounts::MaxScarabs)
			]
		];

	return SAssignNew(ComponentsBoxBorder, SBorder)
		.BorderImage(&SolidWhiteBrush)
		.Padding(FMargin(12.0f, 10.0f))
		.Visibility(EVisibility::Collapsed)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(FMargin(0.0f, 0.0f, 0.0f, 4.0f))
			[
				SAssignNew(ComponentsHeadingText, STextBlock)
				.Text(NSLOCTEXT("AcStatusOnly", "Components", "Components"))
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				Grid
			]
		];
}

FLinearColor SAcStatusOnlyPanel::ComponentLevelColor(EAcStatusOnlyComponentLevel Level)
{
	switch (Level)
	{
	case EAcStatusOnlyComponentLevel::Empty:
		return AcTextStyle::Negative();
	case EAcStatusOnlyComponentLevel::Low:
		return AcTextStyle::Warning();
	case EAcStatusOnlyComponentLevel::Plenty:
	default:
		return AcTextStyle::Text();
	}
}

void SAcStatusOnlyPanel::BindComponentChips(TArray<FComponentChip>& Chips,
	const TArray<FAcStatusOnlyComponentCount>& Counts)
{
	for (int32 Index = 0; Index < Chips.Num(); ++Index)
	{
		FComponentChip& Chip = Chips[Index];
		if (!Chip.Root || !Chip.Label || !Chip.Count)
		{
			continue;
		}
		if (!Counts.IsValidIndex(Index))
		{
			Chip.Root->SetVisibility(EVisibility::Collapsed);
			continue;
		}
		const FAcStatusOnlyComponentCount& Entry = Counts[Index];
		Chip.Label->SetText(Entry.Label);
		Chip.Count->SetText(FText::AsNumber(Entry.Count));
		Chip.Count->SetColorAndOpacity(ComponentLevelColor(Entry.Level));
		Chip.Root->SetVisibility(EVisibility::Visible);
	}
}

void SAcStatusOnlyPanel::ApplyComponentChipStyle(const FSlateFontInfo& LabelFont, const FSlateFontInfo& CountFont)
{
	for (TArray<FComponentChip>* Chips : {&TaperChips, &ScarabChips})
	{
		for (const FComponentChip& Chip : *Chips)
		{
			if (Chip.Label)
			{
				Chip.Label->SetFont(LabelFont);
				Chip.Label->SetColorAndOpacity(AcTextStyle::TextMuted());
			}
			if (Chip.Count)
			{
				Chip.Count->SetFont(CountFont);
			}
		}
	}
	// A theme change recolours the counts by their level, as the next snapshot would.
	BindComponentChips(TaperChips, LastSnapshot.Components.Tapers);
	BindComponentChips(ScarabChips, LastSnapshot.Components.Scarabs);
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
	if (ComponentsBoxBorder)
	{
		ComponentsBoxBorder->SetBorderBackgroundColor(PanelInset);
	}

	const FSlateFontInfo IdentityFont = AcTextStyle::Font(AcTextStyle::EAcTextRole::Identity,
		AcTextStyle::EAcTextSurface::Hud, bCompact ? 27 : 18);
	const FSlateFontInfo TitleFont = AcTextStyle::Font(AcTextStyle::EAcTextRole::WindowTitle,
		AcTextStyle::EAcTextSurface::Hud, bCompact ? 20 : 13);
	const FSlateFontInfo BodyFont = AcTextStyle::Font(AcTextStyle::EAcTextRole::Body,
		AcTextStyle::EAcTextSurface::Hud, bCompact ? 19 : 0);
	const FSlateFontInfo CaptionFont = AcTextStyle::Font(AcTextStyle::EAcTextRole::Caption,
		AcTextStyle::EAcTextSurface::Hud, bCompact ? 17 : 0);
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
		TargetLabelText, StanceLabelText, BurdenLabelText, LocationLabelText, LinkLabelText, VramLabelText,
		TapersLabelText, ScarabsLabelText,
		ActivityHeadingText, ActivityEmptyText, ComponentsHeadingText,
	};
	for (const TSharedPtr<STextBlock>& Label : MutedLabels)
	{
		if (Label)
		{
			Label->SetFont(Label == ActivityHeadingText || Label == ActivityEmptyText || Label == ComponentsHeadingText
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
	if (BurdenValueText)
	{
		BurdenValueText->SetFont(BodyFont);
		BurdenValueText->SetColorAndOpacity(LastSnapshot.GetBurdenColor());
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
	ApplyComponentChipStyle(BodyFont, BodyFont);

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
	if (BurdenValueText)
	{
		BurdenValueText->SetText(LastSnapshot.FormatBurden());
		BurdenValueText->SetColorAndOpacity(LastSnapshot.GetBurdenColor());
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

	const FAcStatusOnlyComponentCounts& Components = LastSnapshot.Components;
	BindComponentChips(TaperChips, Components.Tapers);
	BindComponentChips(ScarabChips, Components.Scarabs);
	if (TapersLabelText && TapersChipRow)
	{
		const EVisibility RowVisibility = Components.Tapers.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible;
		TapersLabelText->SetVisibility(RowVisibility);
		TapersChipRow->SetVisibility(RowVisibility);
	}
	if (ScarabsLabelText && ScarabsChipRow)
	{
		const EVisibility RowVisibility = Components.Scarabs.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible;
		ScarabsLabelText->SetVisibility(RowVisibility);
		ScarabsChipRow->SetVisibility(RowVisibility);
	}
	if (ComponentsBoxBorder)
	{
		ComponentsBoxBorder->SetVisibility(Components.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible);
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

FText SAcStatusOnlyPanel::GetBurdenText() const
{
	return BurdenValueText ? BurdenValueText->GetText() : FText::GetEmpty();
}

FLinearColor SAcStatusOnlyPanel::GetBurdenTextColor() const
{
	return BurdenValueText ? BurdenValueText->GetColorAndOpacity().GetSpecifiedColor() : FLinearColor::Transparent;
}

bool SAcStatusOnlyPanel::IsComponentsBlockShown() const
{
	return ComponentsBoxBorder && ComponentsBoxBorder->GetVisibility() != EVisibility::Collapsed;
}

FText SAcStatusOnlyPanel::GetComponentChipText(bool bScarab, int32 Index) const
{
	const TArray<FComponentChip>& Chips = bScarab ? ScarabChips : TaperChips;
	if (!Chips.IsValidIndex(Index) || !Chips[Index].Root || Chips[Index].Root->GetVisibility() == EVisibility::Collapsed)
	{
		return FText::GetEmpty();
	}
	return FText::Format(NSLOCTEXT("AcStatusOnly", "ComponentChip", "{0} {1}"),
		Chips[Index].Label->GetText(), Chips[Index].Count->GetText());
}

FLinearColor SAcStatusOnlyPanel::GetComponentChipCountColor(bool bScarab, int32 Index) const
{
	const TArray<FComponentChip>& Chips = bScarab ? ScarabChips : TaperChips;
	if (!Chips.IsValidIndex(Index) || !Chips[Index].Count)
	{
		return FLinearColor::Transparent;
	}
	return Chips[Index].Count->GetColorAndOpacity().GetSpecifiedColor();
}
