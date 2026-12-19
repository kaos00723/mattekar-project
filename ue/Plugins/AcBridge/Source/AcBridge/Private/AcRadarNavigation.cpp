// #8743: the radar's destination row (Enter Coordinates, the lower plate, the destination arrow, the distance) and its
// coordinates box. Split from AcRadar.cpp, which keeps the disc and the top plate.
#include "AcRadar.h"
#include "AcCompassArrow.h"
#include "AcCompassNavigation.h"
#include "AcRadarAcui.h"
#include "AcRadarDomain.h"
#include "AcRadarRetailLayout.h"
#include "AcTextStyle.h"
#include "AcUiClassicArt.h"
#include "AcUiHudZoneOptions.h"
#include "AcUiHudZones.h"
#include "AcUiModel.h"
#include "AcUiPresentation.h"
#include "AcUiTheme.h"
#include "AcUiWindowManager.h"
#include "Kit/AcUiButton.h"
#include "Kit/AcUiKitMetrics.h"
#include "Kit/AcUiKitTypes.h"
#include "Kit/AcUiTextField.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/SizeBoxSlot.h"
#include "Components/Spacer.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/SlateRenderer.h"
#include "HAL/PlatformApplicationMisc.h"
#include "HAL/PlatformTime.h"
#include "Input/Events.h"
#include "InputCoreTypes.h"

// The empty box's example, worded as one. SizeCoordinatesInput fits the box to it.
static FText CoordinatesPlaceholder()
{
	return NSLOCTEXT("MattekarRadar", "CoordinatesPlaceholder", "e.g. 42.1N, 33.6E");
}

bool UAcRadarWidget::DismissForEscape()
{
	// Only while the box holds the keyboard; otherwise Escape goes on to the windows and the System Menu.
	if (!bCoordinatesInputOpen || !CoordinatesInput ||
		(!CoordinatesInput->HasKeyboardFocus() && !CoordinatesInput->HasFocusedDescendants()))
	{
		return false;
	}
	CloseCoordinatesInput();
	return true;
}

void UAcRadarWidget::GetElementOptions(TArray<FAcHudElementOption>& OutOptions) const
{
	// #8743: the Remote Arrow's on/off (a later ring gem flips the same saved option); the default first.
	FAcHudElementOption& RemoteArrow = OutOptions.AddDefaulted_GetRef();
	RemoteArrow.Key = AcCompassNavigation::RemoteArrowOptionKey;
	RemoteArrow.Caption = NSLOCTEXT("MattekarRadar", "RemoteArrowCaption", "Remote Arrow");
	RemoteArrow.Choices.Add({AcCompassNavigation::RemoteArrowHidden, NSLOCTEXT("MattekarRadar", "RemoteArrowHidden", "Hidden")});
	RemoteArrow.Choices.Add({AcCompassNavigation::RemoteArrowShown, NSLOCTEXT("MattekarRadar", "RemoteArrowShown", "Shown")});
}

bool UAcRadarWidget::IsRemoteArrowShown() const
{
	return GetElementOptionChoice(AcCompassNavigation::RemoteArrowOptionKey) == 1;
}

void UAcRadarWidget::SetRadarDomain(UAcRadarDomain* InDomain)
{
	RadarDomain = InDomain;
}

const AcCompassNavigation::FGuidance* UAcRadarWidget::GetCompassGuidance() const
{
	const UAcRadarDomain* Domain = RadarDomain.Get();
	return Domain ? &Domain->GetGuidance() : nullptr;
}

const AcCompassLand::FLandView* UAcRadarWidget::GetCompassLand() const
{
	return RadarDomain.IsValid() ? &RadarDomain->GetCompassLand() : nullptr;
}

const AcCompassView::FView* UAcRadarWidget::GetCompassView() const
{
	return RadarDomain.IsValid() ? &RadarDomain->GetCompassView() : nullptr;
}

void UAcRadarWidget::StepCompassZoom(int32 Notches)
{
	if (RadarDomain.IsValid())
	{
		RadarDomain->StepCompassZoom(Notches);
	}
}

float UAcRadarWidget::GetRingDiameter() const
{
	const float Player = RadarDomain.IsValid() ? RadarDomain->GetCompassRing() : 0.0f;
	return Player > 0.0f ? Player : AcRadarAcui::RingDiameter();
}

bool UAcRadarWidget::CanResizeRing() const
{
	return !RetailWindow.IsValid() && !AcUiClassicArt::FindRadarArt() && AcRadarAcui::IsActive() && IsHudLayoutUnlocked();
}

void UAcRadarWidget::DiscardRingDiameter()
{
	if (RadarDomain.IsValid())
	{
		RadarDomain->DiscardCompassRing();
		RefreshCoordinatesChrome();
	}
}

FVector2D UAcRadarWidget::GetRingCentreShift(float FromDiameter, float ToDiameter) const
{
	if (GetPlacementOrigin() != EAcHudPlacementOrigin::Authored)
	{
		return FVector2D::ZeroVector;
	}
	// The panel is anchored by its top-right corner, as wide as the zone's 280 or the ring, the ring centred across it.
	const float ZoneWidth = 280.0f;
	const float Across = FMath::Max(ZoneWidth, ToDiameter) - FMath::Max(ZoneWidth, FromDiameter);
	return FVector2D(-0.5 * Across, 0.5 * (ToDiameter - FromDiameter));
}

void UAcRadarWidget::SetRingDiameter(float Diameter, bool bSave)
{
	if (!RadarDomain.IsValid())
	{
		return;
	}
	RadarDomain->SetCompassRing(Diameter, bSave);
	RefreshCoordinatesChrome();
}

void UAcRadarWidget::BuildNavigation(UVerticalBox& Stack, UVerticalBox& Plates)
{
	// Enter Coordinates: the theme's gem (ACUI's sym_enter_coordinates_sm) or a compact "+" left of the top plate.
	EnterCoordinatesFrame = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("RadarEnterCoordinatesFrame"));
	EnterCoordinatesFrame->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	USizeBox* ButtonBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("RadarEnterCoordinatesBox"));
	ButtonBox->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	EnterCoordinatesFrame->AddChild(ButtonBox);
	EnterCoordinatesButton = WidgetTree->ConstructWidget<UAcUiButton>(UAcUiButton::StaticClass(), TEXT("RadarEnterCoordinates"));
	EnterCoordinatesButton->SetRole(EAcUiButtonRole::Compact);
	EnterCoordinatesButton->SetLabel(FText::FromString(TEXT("+")));
	EnterCoordinatesButton->SetAccessibleLabel(NSLOCTEXT("MattekarRadar", "EnterCoordinates", "Enter Coordinates"));
	EnterCoordinatesButton->SetSkinSign(TEXT("sym_enter_coordinates_sm"));
	EnterCoordinatesButton->OnPayloadClicked().AddUObject(this, &UAcRadarWidget::HandleEnterCoordinatesClicked);
	ButtonBox->AddChild(EnterCoordinatesButton);
	if (UHorizontalBoxSlot* GemSlot = NavigationRow->AddChildToHorizontalBox(EnterCoordinatesFrame))
	{
		GemSlot->SetVerticalAlignment(VAlign_Top);
	}
	if (UHorizontalBoxSlot* PlatesSlot = NavigationRow->AddChildToHorizontalBox(&Plates))
	{
		PlatesSlot->SetVerticalAlignment(VAlign_Top);
	}

	// The lower plate: the destination's coordinates, drawn as the top plate is.
	DestinationPlateFrame = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("RadarDestinationPlateFrame"));
	DestinationPlateFrame->SetVisibility(ESlateVisibility::Collapsed);
	DestinationPlateOuter = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("RadarDestinationPlateOuter"));
	DestinationPlateOuter->SetBrush(FSlateNoResource());
	DestinationPlateOuter->SetPadding(FMargin(0.0f));
	DestinationPlateOuter->SetHorizontalAlignment(HAlign_Fill);
	DestinationPlateOuter->SetVerticalAlignment(VAlign_Fill);
	DestinationPlateOuter->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	DestinationPlateFrame->AddChild(DestinationPlateOuter);
	DestinationPlate = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("RadarDestinationPlate"));
	DestinationPlate->SetBrush(FSlateNoResource());
	DestinationPlate->SetPadding(FMargin(0.0f));
	DestinationPlate->SetHorizontalAlignment(HAlign_Center);
	DestinationPlate->SetVerticalAlignment(VAlign_Center);
	DestinationPlate->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	DestinationPlateOuter->SetContent(DestinationPlate);
	DestinationText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("RadarDestination"));
	DestinationText->SetJustification(ETextJustify::Center);
	AcTextStyle::RegisterText(DestinationText, AcTextStyle::EAcTextRole::Badge, AcTextStyle::EAcTextSurface::Hud, 11);
	DestinationPlate->SetContent(DestinationText);
	if (UVerticalBoxSlot* LowerSlot = Plates.AddChildToVerticalBox(DestinationPlateFrame))
	{
		LowerSlot->SetHorizontalAlignment(HAlign_Center);
	}

	// The coordinates box, in place of the lower plate while it is open.
	CoordinatesInputFrame = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("RadarCoordinatesInputFrame"));
	CoordinatesInputFrame->SetVisibility(ESlateVisibility::Collapsed);
	CoordinatesInput = WidgetTree->ConstructWidget<UAcUiTextField>(UAcUiTextField::StaticClass(), TEXT("RadarCoordinatesInput"));
	// An example, worded as one, so the empty box never reads as a destination already set.
	CoordinatesInput->SetPlaceholder(CoordinatesPlaceholder());
	CoordinatesInput->SetToolTipText(NSLOCTEXT("MattekarRadar", "CoordinatesInputTip",
		"Destination coordinates. Enter sets them; Enter with the box empty clears the destination; Escape closes."));
	// Opened over a destination's coordinates, all of them are selected, so typing replaces them.
	CoordinatesInput->SetSelectAllTextWhenFocused(true);
	// A refused entry keeps the keyboard and its text selected for the retry: a commit that cleared focus would
	// send a second, focus-lost commit, which closes the box. A set destination moves focus back itself.
	CoordinatesInput->SetClearKeyboardFocusOnCommit(false);
	CoordinatesInput->SetSelectAllTextOnCommit(true);
	CoordinatesInput->OnTextCommitted.AddDynamic(this, &UAcRadarWidget::HandleCoordinatesCommitted);
	CoordinatesInput->OnTextChanged.AddDynamic(this, &UAcRadarWidget::HandleCoordinatesTextChanged);
	CoordinatesInputFrame->AddChild(CoordinatesInput);
	if (UVerticalBoxSlot* InputSlot = Plates.AddChildToVerticalBox(CoordinatesInputFrame))
	{
		InputSlot->SetHorizontalAlignment(HAlign_Center);
	}
	// No height, the box's width: the column is that wide whether the box is open or not.
	PlatesWidthSpacer = WidgetTree->ConstructWidget<USpacer>(USpacer::StaticClass(), TEXT("RadarPlatesWidth"));
	Plates.AddChildToVerticalBox(PlatesWidthSpacer);

	// Right of the plates, the column the pin's mirrors: the destination arrow level with the top plate and, while the
	// box is open over a destination, the clear control level with the box. The column's width is fixed, so showing the
	// control never re-centres the row under the pin that opened the box.
	UVerticalBox* RightColumn = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("RadarNavigationRightColumn"));
	RightColumn->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	DestinationArrowFrame = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("RadarDestinationArrowFrame"));
	DestinationArrowFrame->SetVisibility(ESlateVisibility::HitTestInvisible);
	DestinationArrow = WidgetTree->ConstructWidget<UAcCompassArrow>(UAcCompassArrow::StaticClass(), TEXT("RadarDestinationArrow"));
	DestinationArrowFrame->AddChild(DestinationArrow);
	RightColumn->AddChildToVerticalBox(DestinationArrowFrame);
	// The clear control: a plated Compact kit button, as the pin is (it stands over the world, where a bare glyph is
	// lost), and like every kit control it takes no keyboard.
	ClearDestinationFrame = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("RadarClearDestinationFrame"));
	ClearDestinationFrame->SetVisibility(ESlateVisibility::Collapsed);
	ClearDestinationButton = WidgetTree->ConstructWidget<UAcUiButton>(UAcUiButton::StaticClass(), TEXT("RadarClearDestination"));
	ClearDestinationButton->SetRole(EAcUiButtonRole::Compact);
	ClearDestinationButton->SetLabel(FText::FromString(FString::Chr(static_cast<TCHAR>(0x00D7))));
	ClearDestinationButton->SetAccessibleLabel(NSLOCTEXT("MattekarRadar", "ClearDestination", "Clear Destination"));
	ClearDestinationButton->SetTooltip(NSLOCTEXT("MattekarRadar", "ClearDestinationTip", "Clear destination"), true);
	ClearDestinationButton->OnPayloadClicked().AddUObject(this, &UAcRadarWidget::HandleClearDestinationClicked);
	ClearDestinationFrame->AddChild(ClearDestinationButton);
	// At the column's foot: the column fills the row, whose foot is the open box's (it replaces the lower plate, and the
	// distance is under the row), so the control is level with the box at any Text Scale.
	if (UVerticalBoxSlot* ClearSlot = RightColumn->AddChildToVerticalBox(ClearDestinationFrame))
	{
		ClearSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		ClearSlot->SetHorizontalAlignment(HAlign_Center);
		ClearSlot->SetVerticalAlignment(VAlign_Bottom);
	}
	if (UHorizontalBoxSlot* ColumnSlot = NavigationRow->AddChildToHorizontalBox(RightColumn))
	{
		ColumnSlot->SetVerticalAlignment(VAlign_Fill);
	}

	// The distance, under the plates.
	DistanceText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("RadarDistance"));
	DistanceText->SetJustification(ETextJustify::Center);
	DistanceText->SetVisibility(ESlateVisibility::Collapsed);
	AcTextStyle::RegisterText(DistanceText, AcTextStyle::EAcTextRole::Caption, AcTextStyle::EAcTextSurface::Hud, 10);
	DistanceSlot = Stack.AddChildToVerticalBox(DistanceText);
	if (DistanceSlot)
	{
		DistanceSlot->SetHorizontalAlignment(HAlign_Center);
	}
	if (CoordinatesPlateOuter)
	{
		CoordinatesPlateOuter->OnMouseButtonDownEvent.BindUFunction(this, GET_FUNCTION_NAME_CHECKED(UAcRadarWidget,
			HandleCoordinatesPlatePressed));
	}
}

void UAcRadarWidget::RefreshNavigationChrome(bool bAcui)
{
	// gvbz's compass.md under ACUI: a 28 gem 8 left of the 132x28 plates, the lower plate 3 under the top one, the
	// arrow 8 right of them, the distance 4 under them. Other themes keep their readout's line and a compact control.
	// A plated Compact control needs about 28 x 22 elsewhere: its role padding (6 a side) and the button slot's
	// (4, 2) leave the "+" no room in a smaller box, and it draws as an empty square.
	const float SideWidth = bAcui ? 42.0f : 32.0f;
	const float RowHeight = bAcui ? AcRadarAcui::PlateMinHeight : 22.0f;
	const float ControlWidth = 28.0f;
	const float ControlHeight = bAcui ? 28.0f : 22.0f;
	const bool bHighContrast = AcUiPresentation::IsHighContrast();
	const FAcUiResolvedTheme& Theme = AcUiTheme::Get();
	for (USizeBox* Side : {EnterCoordinatesFrame.Get(), DestinationArrowFrame.Get()})
	{
		if (Side)
		{
			Side->SetWidthOverride(SideWidth);
			Side->SetHeightOverride(RowHeight);
		}
	}
	if (USizeBox* ButtonBox = EnterCoordinatesButton ? Cast<USizeBox>(EnterCoordinatesButton->GetParent()) : nullptr)
	{
		ButtonBox->SetWidthOverride(ControlWidth);
		ButtonBox->SetHeightOverride(ControlHeight);
	}
	if (EnterCoordinatesFrame)
	{
		// The control sits at the plates' side of its room (ACUI: 8 from the top plate).
		if (USizeBoxSlot* Placement = Cast<USizeBoxSlot>(EnterCoordinatesFrame->GetContentSlot()))
		{
			Placement->SetHorizontalAlignment(HAlign_Right);
			Placement->SetVerticalAlignment(VAlign_Center);
			Placement->SetPadding(FMargin(0.0f, 0.0f, bAcui ? 8.0f : 4.0f, 0.0f));
		}
	}
	if (DestinationArrow)
	{
		DestinationArrow->SetArrowScale(UAcCompassArrow::GetCompassScale(bAcui));
	}
	if (DestinationArrowFrame)
	{
		if (USizeBoxSlot* Placement = Cast<USizeBoxSlot>(DestinationArrowFrame->GetContentSlot()))
		{
			Placement->SetHorizontalAlignment(HAlign_Center);
			Placement->SetVerticalAlignment(VAlign_Center);
		}
	}
	AcRadarAcui::ApplyCoordinatesChrome(bAcui, DestinationPlateFrame, DestinationPlateOuter, DestinationPlate,
		DestinationText, nullptr);
	if (!bAcui && DestinationPlate)
	{
		const AcUiClassicArt::FRadarArt* Classic = AcUiClassicArt::FindRadarArt();
		const FSlateBrush* Plate = Classic ? Classic->CoordinatesPlate : nullptr;
		DestinationPlate->SetBrush(Plate ? *Plate : FSlateBrush(FSlateNoResource()));
		DestinationPlate->SetPadding(Plate ? FMargin(14.0f, 3.0f) : FMargin(0.0f));
	}
	if (DestinationText)
	{
		DestinationText->SetColorAndOpacity(FSlateColor(Theme.Get(TEXT("radar.destinationText"), bHighContrast)));
	}
	if (UVerticalBoxSlot* LowerSlot = DestinationPlateFrame ? Cast<UVerticalBoxSlot>(DestinationPlateFrame->Slot) : nullptr)
	{
		LowerSlot->SetPadding(FMargin(0.0f, bAcui ? 3.0f : 1.0f, 0.0f, 0.0f));
	}
	bLastNavigationAcui = bAcui;
	SizeCoordinatesInput();
	if (DistanceText)
	{
		if (bAcui)
		{
			DistanceText->SetFont(AcRadarAcui::MakeBoldFont(AcRadarAcui::DistanceFontPoints));
		}
		else
		{
			DistanceText->SetFont(AcTextStyle::Font(AcTextStyle::EAcTextRole::Caption, AcTextStyle::EAcTextSurface::Hud, 10));
		}
		DistanceText->SetColorAndOpacity(FSlateColor(Theme.Get(TEXT("radar.distanceText"), bHighContrast)));
	}
	if (DistanceSlot)
	{
		DistanceSlot->SetPadding(FMargin(0.0f, bAcui ? 4.0f : 1.0f, 0.0f, 0.0f));
	}
	bLastArrived = false;
	LastDestinationText.Reset();
	LastDistanceText.Reset();
}

void UAcRadarWidget::SizeCoordinatesInput()
{
	if (!CoordinatesInputFrame)
	{
		return;
	}
	const bool bAcui = bLastNavigationAcui;
	// The box always fits what it can show at the current UI and Text Scale, on every theme: as tall as a line of the
	// field's Body face and its padding above and below (a fixed height cut the descenders off, "e.g.", the comma), and
	// as wide as the widest of the example, the destination it opens holding and what is typed in it, with its padding.
	// Never under the theme's own size: ACUI's plates' 132 x 32, else 150 x 26.
	float Width = bAcui ? AcRadarAcui::PlateMinWidth : 150.0f;
	float Height = bAcui ? 32.0f : 26.0f;
	if (FSlateApplication::IsInitialized())
	{
		const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
		const FSlateFontInfo Font = AcTextStyle::Font(AcTextStyle::EAcTextRole::Body, AcTextStyle::EAcTextSurface::Hud);
		float TextWidth = static_cast<float>(Measure->Measure(CoordinatesPlaceholder(), Font).X);
		TextWidth = FMath::Max(TextWidth, static_cast<float>(Measure->Measure(DestinationEntryText(), Font).X));
		// What is typed counts only while the box is open: a closed box keeps its last text, which the next open replaces.
		if (CoordinatesInput && bCoordinatesInputOpen)
		{
			TextWidth = FMath::Max(TextWidth, static_cast<float>(Measure->Measure(CoordinatesInput->GetText(), Font).X));
		}
		// The caret's room past the last glyph.
		const float CaretRoom = 4.0f;
		Width = FMath::Max(Width, TextWidth + 2.0f * AcUiKitMetrics::FieldPaddingX + CaretRoom);
		Height = FMath::Max(Height,
			static_cast<float>(Measure->GetMaxCharacterHeight(Font)) + 2.0f * AcUiKitMetrics::FieldPaddingY);
	}
	CoordinatesInputFrame->SetWidthOverride(Width);
	CoordinatesInputFrame->SetHeightOverride(Height);
	if (UVerticalBoxSlot* InputSlot = Cast<UVerticalBoxSlot>(CoordinatesInputFrame->Slot))
	{
		InputSlot->SetPadding(FMargin(0.0f, bAcui ? 3.0f : 2.0f, 0.0f, 0.0f));
	}
	if (PlatesWidthSpacer)
	{
		PlatesWidthSpacer->SetSize(FVector2D(Width, 0.0));
	}
	// The clear control is as tall as the box and no wider than its side column (32, 42 under ACUI), so showing it
	// never widens the row; 28 is what a plated Compact control needs across.
	if (ClearDestinationFrame)
	{
		ClearDestinationFrame->SetWidthOverride(bAcui ? 32.0f : 28.0f);
		ClearDestinationFrame->SetHeightOverride(Height);
	}
}

void UAcRadarWidget::TickNavigation(bool bAcui, const FString& ShownCoordinates)
{
	const UAcRadarDomain* Domain = RadarDomain.Get();
	const AcCompassNavigation::FGuidance* Guidance = Domain ? &Domain->GetGuidance() : nullptr;
	const bool bHasDestination = Guidance && Guidance->bHasDestination;
	const AcCompassNavigation::FDestination* Destination = Domain ? &Domain->GetDestination() : nullptr;

	// The lower plate: the destination's coordinates as the top plate writes them in this theme.
	FString DestinationLine;
	if (bHasDestination && Destination)
	{
		if (Destination->Kind != AcCompassNavigation::EDestinationKind::Outdoor)
		{
			DestinationLine = TEXT("Dungeon");
		}
		else if (AcUiClassicArt::FindRadarArt())
		{
			DestinationLine = AcRadarRetail::FormatCoordinates(static_cast<float>(Destination->EastWest),
				static_cast<float>(Destination->NorthSouth));
		}
		else if (bAcui)
		{
			DestinationLine = AcRadarAcui::FormatCoordinates(true, static_cast<float>(Destination->EastWest),
				static_cast<float>(Destination->NorthSouth));
		}
		else
		{
			DestinationLine = AcCompassNavigation::FormatCoordinates(static_cast<float>(Destination->EastWest),
				static_cast<float>(Destination->NorthSouth));
		}
	}
	const bool bShowLowerPlate = bHasDestination && !bCoordinatesInputOpen;
	if (DestinationPlateFrame)
	{
		const ESlateVisibility Wanted = bShowLowerPlate ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed;
		if (DestinationPlateFrame->GetVisibility() != Wanted)
		{
			DestinationPlateFrame->SetVisibility(Wanted);
		}
	}
	if (DestinationText && DestinationLine != LastDestinationText)
	{
		DestinationText->SetText(FText::FromString(DestinationLine));
		LastDestinationText = DestinationLine;
	}
	// A new destination, to the precision the box opens holding (the plate's rounded line can stay the same): the box
	// fits it now, while it is closed, so opening it moves nothing.
	FString EntryText = DestinationEntryText();
	if (EntryText != LastSizedEntryText)
	{
		LastSizedEntryText = MoveTemp(EntryText);
		SizeCoordinatesInput();
	}
	if (CoordinatesInputFrame)
	{
		const ESlateVisibility Wanted = bCoordinatesInputOpen ? ESlateVisibility::Visible : ESlateVisibility::Collapsed;
		if (CoordinatesInputFrame->GetVisibility() != Wanted)
		{
			CoordinatesInputFrame->SetVisibility(Wanted);
		}
	}
	if (ClearDestinationFrame)
	{
		// Beside the open box only while there is a destination to clear.
		const ESlateVisibility Wanted = bCoordinatesInputOpen && Destination && Destination->IsSet()
			? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed;
		if (ClearDestinationFrame->GetVisibility() != Wanted)
		{
			ClearDestinationFrame->SetVisibility(Wanted);
		}
	}
	if (bRefocusCoordinatesInput && bCoordinatesInputOpen && CoordinatesInput)
	{
		bRefocusCoordinatesInput = false;
		// Focusing the box again while its text has the keyboard passes focus through the box, and the text's
		// focus loss commits (OnUserMovedFocus), which closes it.
		if (!CoordinatesInput->HasKeyboardFocus() && !CoordinatesInput->HasFocusedDescendants())
		{
			CoordinatesInput->SetKeyboardFocus();
		}
	}
	if (EnterCoordinatesButton && EnterCoordinatesButton->IsToggled() != bCoordinatesInputOpen)
	{
		EnterCoordinatesButton->SetToggled(bCoordinatesInputOpen);
	}

	// The arrow: none without a destination or before the character's place is known; grey where it cannot point.
	// While the Remote Arrow is on it carries the arrow and the distance, and the Compass shows neither.
	const bool bRemoteArrow = IsRemoteArrowShown();
	if (DestinationArrow)
	{
		DestinationArrow->SetArrow(!bRemoteArrow && bHasDestination && Guidance->bPlayerKnown,
			bHasDestination && Guidance->bPointable, bHasDestination ? Guidance->RelativeBearingDegrees : 0.0f);
	}
	const FString Distance = !bRemoteArrow && bHasDestination && Guidance->bPointable
		? AcCompassNavigation::FormatDistance(Guidance->DistanceMeters) : FString();
	if (DistanceText && Distance != LastDistanceText)
	{
		DistanceText->SetText(FText::FromString(Distance));
		DistanceText->SetVisibility(Distance.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
		LastDistanceText = Distance;
	}

	// Arrival (within 3 m): the top plate turns the destination's colour.
	const bool bArrived = bHasDestination && Guidance->bArrived && !ShownCoordinates.IsEmpty();
	if (CoordinatesText && bArrived != bLastArrived)
	{
		const bool bHighContrast = AcUiPresentation::IsHighContrast();
		CoordinatesText->SetColorAndOpacity(FSlateColor(bArrived
			? AcUiTheme::Get().Get(TEXT("radar.destinationText"), bHighContrast)
			: bAcui ? AcTextStyle::Text() : AcTextStyle::Accent()));
		bLastArrived = bArrived;
	}
	SyncRadarExtentBelow();
}

void UAcRadarWidget::SyncRadarExtentBelow(bool bWithdraw)
{
	UAcUiWindowManager* WindowManager = GetPresentingWindowManager();
	if (!WindowManager)
	{
		WindowManager = UAcUiWindowManager::Get(GetWorld());
	}
	if (!WindowManager)
	{
		return;
	}
	// The rows a destination adds under the reserved zone. Only while the radar sits at its own zone: moved, it no
	// longer stands over the Target's place. Hidden or torn down (bWithdraw), it gives the room back: a collapsed
	// widget does not tick, so the hide and the teardown call this themselves.
	double Extent = 0.0;
	double ExtentLeft = 0.0;
	// Edit HUD's Hide collapses the frame, not this widget, which keeps ticking.
	if (!bWithdraw && GetPlacementOrigin() == EAcHudPlacementOrigin::Authored &&
		GetVisibility() != ESlateVisibility::Collapsed && !IsElementCollapsed())
	{
		// The zone reserves the theme's ring; a larger one grows from the zone's top-right corner: down by as much,
		// and left once the panel is wider than the zone (RadarPanelFrame). The element's Size scales the whole panel
		// about that corner (AcHudPanelAppearance), so it grows the reach too (AcUiHudZones::GetRadarExtents).
		double GrowthBelow = 0.0;
		if (bLastCoordinatesAcui)
		{
			GrowthBelow += FMath::Max(0.0f, GetRingDiameter() - AcRadarAcui::RingDiameter());
		}
		for (UWidget* Row : {static_cast<UWidget*>(DestinationPlateFrame.Get()), static_cast<UWidget*>(CoordinatesInputFrame.Get()),
			static_cast<UWidget*>(DistanceText.Get())})
		{
			if (Row && Row->GetVisibility() != ESlateVisibility::Collapsed)
			{
				const UVerticalBoxSlot* RowSlot = Cast<UVerticalBoxSlot>(Row->Slot);
				GrowthBelow += Row->GetDesiredSize().Y + (RowSlot ? RowSlot->GetPadding().Top : 0.0f);
			}
		}
		const FVector2D Reach = AcUiHudZones::GetRadarExtents(RadarPanelFrame ? RadarPanelFrame->GetWidthOverride() : 0.0,
			GrowthBelow, GetAppliedElementScale());
		ExtentLeft = Reach.X;
		Extent = Reach.Y;
	}
	FAcUiHudZoneOptions Options = WindowManager->GetHudZoneOptions();
	if (Extent == LastRadarExtentBelow && ExtentLeft == LastRadarExtentLeft && Options.RadarExtentBelow == Extent &&
		Options.RadarExtentLeft == ExtentLeft)
	{
		return;
	}
	LastRadarExtentBelow = Extent;
	LastRadarExtentLeft = ExtentLeft;
	if (Options.RadarExtentBelow != Extent || Options.RadarExtentLeft != ExtentLeft)
	{
		Options.RadarExtentBelow = Extent;
		Options.RadarExtentLeft = ExtentLeft;
		WindowManager->SetHudZoneOptions(Options);
	}
}

FString UAcRadarWidget::DestinationEntryText() const
{
	const UAcRadarDomain* Domain = RadarDomain.Get();
	if (!Domain)
	{
		return FString();
	}
	const AcCompassNavigation::FDestination& Destination = Domain->GetDestination();
	return Destination.Kind == AcCompassNavigation::EDestinationKind::Outdoor
		? AcCompassNavigation::FormatEntryCoordinates(Destination.EastWest, Destination.NorthSouth)
		: FString();
}

void UAcRadarWidget::HandleCoordinatesTextChanged(const FText& Text)
{
	(void)Text;
	SizeCoordinatesInput();
}

void UAcRadarWidget::OpenCoordinatesInput()
{
	if (!CoordinatesInput || !RadarDomain.IsValid())
	{
		return;
	}
	bCoordinatesInputOpen = true;
	// The destination's coordinates when it has them (selected on focus, so typing replaces them and clearing them
	// then Enter removes it); a dungeon destination has none to show.
	CoordinatesInput->SetText(FText::FromString(DestinationEntryText()));
	SizeCoordinatesInput();
	if (CoordinatesInputFrame)
	{
		CoordinatesInputFrame->SetVisibility(ESlateVisibility::Visible);
	}
	CoordinatesInput->SetKeyboardFocus();
}

void UAcRadarWidget::CloseCoordinatesInput()
{
	if (!bCoordinatesInputOpen)
	{
		return;
	}
	bCoordinatesInputOpen = false;
	bRefocusCoordinatesInput = false;
	if (CoordinatesInputFrame)
	{
		CoordinatesInputFrame->SetVisibility(ESlateVisibility::Collapsed);
	}
	// The box's inner text holds the keyboard, not the box itself; Escape leaves it on the "+" control instead.
	if ((HasKeyboardFocus() || HasFocusedDescendants()) && FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().SetAllUserFocusToGameViewport();
	}
	// Back to the example and the destination alone, the width the next open starts at.
	SizeCoordinatesInput();
}

bool UAcRadarWidget::SubmitCoordinatesInput(const FString& Text)
{
	double NorthSouth = 0.0;
	double EastWest = 0.0;
	UAcRadarDomain* Domain = RadarDomain.Get();
	if (!Domain)
	{
		return false;
	}
	// The box emptied and Enter pressed: no destination.
	if (Text.TrimStartAndEnd().IsEmpty())
	{
		Domain->ClearDestination();
		CloseCoordinatesInput();
		return true;
	}
	if (!AcCompassNavigation::ParseCoordinates(Text, NorthSouth, EastWest))
	{
		return false;
	}
	Domain->SetDestination(AcCompassNavigation::MakeOutdoor(NorthSouth, EastWest));
	CloseCoordinatesInput();
	return true;
}

bool UAcRadarWidget::CopyShownCoordinates()
{
	// compass.md: copies the coordinates as shown; nothing while the plate reads "Dungeon" or is empty.
	if (LastCoordinatesText.IsEmpty() || LastCoordinatesText == TEXT("Dungeon") ||
		!LastCoordinatesVisibility.IsSet() || LastCoordinatesVisibility.GetValue() != ESlateVisibility::Visible)
	{
		return false;
	}
	FPlatformApplicationMisc::ClipboardCopy(*LastCoordinatesText);
	if (UAcUiModel* Model = GetUiModel())
	{
		Model->ShowLocalNotice(TEXT("Coordinates copied."));
	}
	return true;
}

FString UAcRadarWidget::GetCoordinatesInputTextForDiagnostics() const
{
	return CoordinatesInput ? CoordinatesInput->GetText().ToString() : FString();
}

void UAcRadarWidget::ToggleCoordinatesInput()
{
	// A press on the pin while the box is open may take the keyboard out of the box first, which closes it; that press's
	// click then only finishes the close. Closing never clears the destination: the clear control beside the box, an
	// empty Enter or the Compass's menu does.
	const bool bWasOpen = bCoordinatesInputOpen ||
		(CoordinatesInputClosedAt >= 0.0 && FPlatformTime::Seconds() - CoordinatesInputClosedAt < 0.5);
	CoordinatesInputClosedAt = -1.0;
	if (bWasOpen)
	{
		CloseCoordinatesInput();
		return;
	}
	OpenCoordinatesInput();
}

void UAcRadarWidget::HandleEnterCoordinatesClicked(UAcUiButton& Button, const FAcUiPayload& Payload)
{
	(void)Button;
	(void)Payload;
	ToggleCoordinatesInput();
}

void UAcRadarWidget::HandleClearDestinationClicked(UAcUiButton& Button, const FAcUiPayload& Payload)
{
	(void)Button;
	(void)Payload;
	if (UAcRadarDomain* Domain = RadarDomain.Get())
	{
		Domain->ClearDestination();
	}
	CloseCoordinatesInput();
	CoordinatesInputClosedAt = -1.0;
}

void UAcRadarWidget::HandleCoordinatesCommitted(const FText& Text, ETextCommit::Type CommitType)
{
	if (!bCoordinatesInputOpen)
	{
		return;
	}
	if (CommitType == ETextCommit::OnEnter)
	{
		if (!SubmitCoordinatesInput(Text.ToString()))
		{
			bRefocusCoordinatesInput = true; // refused: the box stays open with the keyboard in it
		}
		return;
	}
	// A press on the clear control beside the box: it acts on its click, and the box must still be there for that.
	if (CommitType == ETextCommit::OnUserMovedFocus && ClearDestinationButton && ClearDestinationButton->IsHovered())
	{
		return;
	}
	// Escape, or the keyboard went elsewhere: the box closes and nothing is set. Only a press on the pin marks the close,
	// so that press's click finishes it rather than reopening the box; a quick reopen after a click elsewhere opens.
	CloseCoordinatesInput();
	if (CommitType == ETextCommit::OnUserMovedFocus && EnterCoordinatesButton && EnterCoordinatesButton->IsHovered())
	{
		CoordinatesInputClosedAt = FPlatformTime::Seconds();
	}
}

FEventReply UAcRadarWidget::HandleCoordinatesPlatePressed(FGeometry MyGeometry, const FPointerEvent& MouseEvent)
{
	if (MouseEvent.GetEffectingButton() == EKeys::LeftMouseButton && CopyShownCoordinates())
	{
		return FEventReply(true);
	}
	if (MouseEvent.GetEffectingButton() == EKeys::RightMouseButton && !IsHudLayoutUnlocked())
	{
		OpenCompassMenu(MouseEvent.GetScreenSpacePosition());
		return FEventReply(true);
	}
	return FEventReply(false);
}
