// #8553: the Modern attack bar's power meter, readout and RECKLESS tag (UAcActionBarWidget members). The band rule
// is AcCombatBand's, shared with the Original View power bar.

#include "AcActionBar.h"
#include "AcActionBarDomain.h"
#include "AcAttackPowerMeter.h"
#include "AcBridgeSubsystem.h"
#include "AcCharacterDomain.h"
#include "AcCharacterModel.h"
#include "AcCombatBand.h"
#include "AcCombatPanelRetailLayout.h"
#include "AcTextStyle.h"
#include "AcUiTheme.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Kit/AcUiSkinBorder.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/Slider.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "HAL/PlatformTime.h"
#include "Styling/CoreStyle.h"

using AcTextStyle::EAcPaletteRole;

/** How long the tag stays bright after a hit the server called reckless. */
static constexpr double RecklessHitFlashSeconds = 0.6;

void UAcActionBarWidget::BuildCombatMeter(UOverlay& TrackOverlay)
{
	PowerMeter = WidgetTree->ConstructWidget<UAcAttackPowerMeter>(UAcAttackPowerMeter::StaticClass(),
		TEXT("PowerMeter"));
	PowerMeter->SetVisibility(ESlateVisibility::HitTestInvisible);
	if (UOverlaySlot* MeterSlot = TrackOverlay.AddChildToOverlay(PowerMeter))
	{
		MeterSlot->SetHorizontalAlignment(HAlign_Fill);
		MeterSlot->SetVerticalAlignment(VAlign_Fill);
	}
}

void UAcActionBarWidget::BuildCombatReadout(UVerticalBox& PowerColumn)
{
	UHorizontalBox* ReadoutRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(),
		TEXT("PowerReadoutRow"));
	if (UVerticalBoxSlot* RowSlot = PowerColumn.AddChildToVerticalBox(ReadoutRow))
	{
		RowSlot->SetHorizontalAlignment(HAlign_Fill);
		RowSlot->SetPadding(FMargin(0.0f, 3.0f, 0.0f, 0.0f));
	}
	PowerReadout = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("PowerReadout"));
	AcTextStyle::RegisterText(PowerReadout, AcTextStyle::EAcTextRole::Badge, AcTextStyle::EAcTextSurface::Hud, 9);
	AcTextStyle::RegisterTextColor(PowerReadout, EAcPaletteRole::Text, 1.0f);
	PowerReadout->SetVisibility(ESlateVisibility::HitTestInvisible);
	if (UHorizontalBoxSlot* ReadoutSlot = ReadoutRow->AddChildToHorizontalBox(PowerReadout))
	{
		ReadoutSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		ReadoutSlot->SetVerticalAlignment(VAlign_Center);
	}
	UAcUiSkinBorder* ChipBorder = WidgetTree->ConstructWidget<UAcUiSkinBorder>(UAcUiSkinBorder::StaticClass(), TEXT("RecklessChip"));
	ChipBorder->SetThinBorder(true);
	RecklessChip = ChipBorder;
	RecklessChip->SetBrush(*FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")));
	RecklessChip->SetPadding(FMargin(6.0f, 1.0f));
	RecklessChip->SetVisibility(ESlateVisibility::Hidden);
	RecklessChipText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("RecklessChipText"));
	RecklessChipText->SetText(NSLOCTEXT("MattekarActionBar", "RecklessTag", "RECKLESS"));
	AcTextStyle::RegisterText(RecklessChipText, AcTextStyle::EAcTextRole::Badge, AcTextStyle::EAcTextSurface::Hud, 8);
	RecklessChip->SetContent(RecklessChipText);
	if (UHorizontalBoxSlot* ChipSlot = ReadoutRow->AddChildToHorizontalBox(RecklessChip))
	{
		ChipSlot->SetVerticalAlignment(VAlign_Center);
		ChipSlot->SetPadding(FMargin(8.0f, 0.0f, 0.0f, 0.0f));
	}
}

void UAcActionBarWidget::ApplyCombatMeter(const FAcUiActionBarState& ActionBar)
{
	const double NowSeconds = FPlatformTime::Seconds();
	if (AcCombatBand::IsReleased(MeterCombat, ActionBar.Combat))
	{
		MeterFlashStartSeconds = NowSeconds;
	}
	MeterCombat = ActionBar.Combat;
	bMeterMelee = ActionBar.Presentation == EAcUiActionBarPresentation::Melee;
	RefreshCombatMeter(NowSeconds);
}

void UAcActionBarWidget::RefreshCombatMeter(double NowSeconds)
{
	UAcBridgeSubsystem* Bridge = ActionBarDomain != nullptr ? ActionBarDomain->GetBridgeSubsystem() : nullptr;
	const FCombatMeterPreview* Preview = CombatMeterPreview.GetPtrOrNull();
	const FAcUiCombatBarState& Combat = Preview ? Preview->Combat : MeterCombat;
	if (Preview)
	{
		MeterFlashStartSeconds = Preview->bReleaseFlash ? NowSeconds : -1.0;
		ChipFlashStartSeconds = Preview->bRecklessFlash ? NowSeconds : -1.0;
	}
	const bool bSkillShown = (Preview && Preview->bBand) ||
		(Bridge && AcCombatBand::IsSkillShown(*Bridge, Bridge->GetLastPublishedPlayerId()));
	const AcCombatBand::FView View = AcCombatBand::MakeView(Combat, bMeterMelee, bSkillShown,
		AcCombatBand::IsMissileBandOn());
	if (Preview && PowerSlider != nullptr && !FMath::IsNearlyEqual(PowerSlider->GetValue(), Combat.DesiredPower))
	{
		bApplyingCombatState = true;
		PowerSlider->SetValue(Combat.DesiredPower);
		bApplyingCombatState = false;
	}
	if (PowerMeter != nullptr)
	{
		FAcAttackPowerMeterState State;
		State.DesiredPower = Combat.DesiredPower;
		State.ChargePower = Combat.ChargePower;
		State.bShowCharge = View.bShowCharge;
		State.bShowBand = View.bShowBand;
		State.FlashStartSeconds = MeterFlashStartSeconds;
		if (PowerSlider != nullptr)
		{
			// The thumb's centre runs from half its width to the far end less half its width (USlider, no indent).
			State.EndInset = PowerSlider->GetWidgetStyle().NormalThumbImage.ImageSize.X * 0.5f;
		}
		PowerMeter->SetMeterState(State);
	}
	if (PowerReadout != nullptr)
	{
		const FText Readout = AcCombatBand::Readout(View.ShownPower, bMeterMelee);
		if (!PowerReadout->GetText().EqualTo(Readout))
		{
			PowerReadout->SetText(Readout);
		}
	}
	if (RecklessChip == nullptr || RecklessChipText == nullptr)
	{
		return;
	}
	if (View.Chip == AcCombatBand::EChip::Hidden)
	{
		RecklessChip->SetVisibility(ESlateVisibility::Hidden);
		return;
	}
	RecklessChip->SetVisibility(ESlateVisibility::Visible);
	const bool bAcui = AcUiTheme::GetStyle() == EAcUiStyle::Acui;
	RecklessChipText->SetText(bAcui
		? NSLOCTEXT("MattekarActionBar", "RecklessTagAcui", "Reckless")
		: NSLOCTEXT("MattekarActionBar", "RecklessTag", "RECKLESS"));
	const bool bFlashing = ChipFlashStartSeconds >= 0.0 && NowSeconds - ChipFlashStartSeconds >= 0.0 &&
		NowSeconds - ChipFlashStartSeconds < RecklessHitFlashSeconds;
	FLinearColor Plate;
	FLinearColor Ink;
	if (bFlashing)
	{
		Plate = AcTextStyle::Color(EAcPaletteRole::Negative, 1.0f);
		Ink = AcTextStyle::Color(EAcPaletteRole::PanelInset, 1.0f);
	}
	else if (View.Chip == AcCombatBand::EChip::Lit)
	{
		Plate = AcTextStyle::Color(EAcPaletteRole::PanelDanger, 1.0f);
		Ink = AcTextStyle::Color(EAcPaletteRole::Text, 1.0f);
	}
	else
	{
		Plate = AcTextStyle::Color(EAcPaletteRole::PanelInset, 1.0f);
		Ink = AcTextStyle::Color(EAcPaletteRole::TextMuted, 1.0f);
	}
	RecklessChip->SetBrushColor(Plate);
	RecklessChipText->SetColorAndOpacity(FSlateColor(Ink));
	// The skill's own words from the player's DATs, as the character sheet shows them; no server numbers. Kept once
	// they arrive; the plain line stands in until then.
	const FText PlainTip = NSLOCTEXT("MattekarActionBar", "RecklessTagTip",
		"Recklessness: an attack with the bar inside the band is reckless.");
	const FText ShownTip = RecklessChip->GetToolTipText();
	if (!ShownTip.IsEmpty() && !ShownTip.EqualTo(PlainTip))
	{
		return;
	}
	FText Tip = PlainTip;
	const UAcCharacterDomain* Character = Bridge ? Bridge->GetDomain<UAcCharacterDomain>() : nullptr;
	const UAcCharacterModel* Model = Character ? Character->GetModel() : nullptr;
	FAcCharacterSkillValue Skill;
	if (Model && Model->FindSkill(AcCombatPanelRetail::RecklessnessSkill, Skill) && !Skill.Description.IsEmpty())
	{
		Tip = FText::Format(NSLOCTEXT("MattekarActionBar", "RecklessTagTipWithSkill",
			"{0}: an attack with the bar inside the band is reckless.\n\n{1}"),
			FText::FromString(Skill.Name.IsEmpty() ? TEXT("Recklessness") : Skill.Name),
			FText::FromString(Skill.Description));
	}
	if (!ShownTip.EqualTo(Tip))
	{
		RecklessChip->SetToolTipText(Tip);
	}
}

void UAcActionBarWidget::BindCombatHits()
{
	if (BoundModel != nullptr)
	{
		BoundModel->OnCombatHit.AddUniqueDynamic(this, &UAcActionBarWidget::HandleCombatHitForMeter);
	}
}

void UAcActionBarWidget::UnbindCombatHits()
{
	if (BoundModel != nullptr)
	{
		BoundModel->OnCombatHit.RemoveDynamic(this, &UAcActionBarWidget::HandleCombatHitForMeter);
	}
}

void UAcActionBarWidget::HandleCombatHitForMeter(const FAcUiCombatHit& Hit)
{
	// The server's own word, on our hit or the one we took: the tag flashes whether or not the bar sits in the band.
	if ((Hit.AttackConditions & AcCombatBand::RecklessHitCondition) != 0)
	{
		ChipFlashStartSeconds = FPlatformTime::Seconds();
	}
}

void UAcActionBarWidget::PreviewCombatMeterForTooling(const FCombatMeterPreview& Preview)
{
	CombatMeterPreview = Preview;
	RefreshCombatMeter(FPlatformTime::Seconds());
}

void UAcActionBarWidget::ClearCombatMeterPreview()
{
	if (!CombatMeterPreview.IsSet())
	{
		return;
	}
	CombatMeterPreview.Reset();
	MeterFlashStartSeconds = -1.0;
	ChipFlashStartSeconds = -1.0;
	if (PowerSlider != nullptr)
	{
		bApplyingCombatState = true;
		PowerSlider->SetValue(MeterCombat.DesiredPower);
		bApplyingCombatState = false;
	}
	RefreshCombatMeter(FPlatformTime::Seconds());
}
