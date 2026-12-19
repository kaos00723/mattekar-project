#include "AcRemoteArrowWidget.h"

#include "AcCompassArrow.h"
#include "AcCompassNavigation.h"
#include "AcRadarAcui.h"
#include "AcTextStyle.h"
#include "AcUiPresentation.h"
#include "AcUiTheme.h"

#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"

/** compass.md: the distance in bold 18 (design px; 3/4 pt each at 96 DPI) under ACUI; the HUD's badge face elsewhere. */
static constexpr float GAcRemoteArrowAcuiDistancePoints = 13.5f;
static constexpr int32 GAcRemoteArrowDistancePoints = 14;
/** The distance's dark edge, in layout units. */
static constexpr int32 GAcRemoteArrowDistanceEdge = 2;

UAcRemoteArrowWidget::UAcRemoteArrowWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	HudPanelId = TEXT("RemoteArrow");
}

void UAcRemoteArrowWidget::NativeConstruct()
{
	Super::NativeConstruct();
	// Nothing here takes the pointer: every press goes through to the world (Edit HUD's name bar moves it).
	SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	if (!PresentationRefreshHandle.IsValid())
	{
		PresentationRefreshHandle = AcTextStyle::OnPresentationRefresh().AddWeakLambda(this, [this]()
		{
			AppliedAcui.Reset();
			ApplyTheme();
		});
	}
	ApplyTheme();
}

void UAcRemoteArrowWidget::NativeDestruct()
{
	if (PresentationRefreshHandle.IsValid())
	{
		AcTextStyle::OnPresentationRefresh().Remove(PresentationRefreshHandle);
		PresentationRefreshHandle.Reset();
	}
	Super::NativeDestruct();
}

bool UAcRemoteArrowWidget::IsWorldRoomAt(const FVector2D& ScreenPosition) const
{
	(void)ScreenPosition;
	// In Edit HUD the frame and its name bar are the element's drag.
	return !IsHudLayoutUnlocked();
}

void UAcRemoteArrowWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	// The Classic radar art arriving or leaving changes the Compass's look without a theme reload.
	if (!AppliedAcui.IsSet() || AppliedAcui.GetValue() != AcRadarAcui::IsActive())
	{
		ApplyTheme();
	}
	Super::NativeTick(MyGeometry, InDeltaTime);
}

TSharedRef<SWidget> UAcRemoteArrowWidget::RebuildWidget()
{
	if (WidgetTree->RootWidget == nullptr)
	{
		UCanvasPanel* Canvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("RootCanvas"));
		Canvas->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		WidgetTree->RootWidget = Canvas;

		// One box as wide as the distance needs and as tall as the turning arrow and its line, whatever is drawn in it,
		// so Edit HUD has the same thing to move with or without a destination.
		Frame = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("RemoteArrowFrame"));
		Frame->SetWidthOverride(FrameWidth);
		// SelfHitTestInvisible, not HitTestInvisible: Edit HUD's name bar is put inside this frame and must take the
		// press that moves it; the arrow and its line below stay HitTestInvisible, so play clicks pass through.
		Frame->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		if (UCanvasPanelSlot* FrameSlot = Canvas->AddChildToCanvas(Frame))
		{
			// A point anchor top centre; its HUD zone (AcUiHudZones, under the top row) places it before its first paint.
			FrameSlot->SetAnchors(FAnchors(0.5f, 0.0f));
			FrameSlot->SetAlignment(FVector2D(0.5f, 0.0f));
			FrameSlot->SetPosition(FVector2D::ZeroVector);
			FrameSlot->SetAutoSize(true);
		}
		SetHudLayoutRoot(Frame);

		UVerticalBox* Stack = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("RemoteArrowStack"));
		Stack->SetVisibility(ESlateVisibility::HitTestInvisible);
		Frame->AddChild(Stack);

		ArrowBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("RemoteArrowBox"));
		if (UVerticalBoxSlot* ArrowSlot = Stack->AddChildToVerticalBox(ArrowBox))
		{
			ArrowSlot->SetHorizontalAlignment(HAlign_Center);
		}
		Arrow = WidgetTree->ConstructWidget<UAcCompassArrow>(UAcCompassArrow::StaticClass(), TEXT("RemoteArrow"));
		ArrowBox->AddChild(Arrow);

		// The distance, centred under the arrow; Hidden (its line kept) while none shows.
		DistanceText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("RemoteArrowDistance"));
		DistanceText->SetJustification(ETextJustify::Center);
		DistanceText->SetVisibility(ESlateVisibility::Hidden);
		if (UVerticalBoxSlot* DistanceSlot = Stack->AddChildToVerticalBox(DistanceText))
		{
			DistanceSlot->SetHorizontalAlignment(HAlign_Center);
		}
	}
	TSharedRef<SWidget> Built = Super::RebuildWidget();
	AppliedAcui.Reset();
	ApplyTheme();
	return Built;
}

void UAcRemoteArrowWidget::ApplyTheme()
{
	if (!Arrow || !ArrowBox || !DistanceText)
	{
		return;
	}
	const bool bAcui = AcRadarAcui::IsActive();
	AppliedAcui = bAcui;
	const float Scale = UAcCompassArrow::GetCompassScale(bAcui) * UAcCompassArrow::RemoteArrowFactor;
	Arrow->SetArrowScale(Scale);
	const float Room = FMath::CeilToFloat(UAcCompassArrow::GetTurnRoom(Scale));
	ArrowBox->SetWidthOverride(Room);
	ArrowBox->SetHeightOverride(Room);

	const bool bHighContrast = AcUiPresentation::IsHighContrast();
	const FAcUiResolvedTheme& Theme = AcUiTheme::Get();
	FSlateFontInfo Font = bAcui ? AcRadarAcui::MakeBoldFont(GAcRemoteArrowAcuiDistancePoints)
		: AcTextStyle::Font(AcTextStyle::EAcTextRole::Badge, AcTextStyle::EAcTextSurface::Hud, GAcRemoteArrowDistancePoints);
	Font.OutlineSettings.OutlineSize = GAcRemoteArrowDistanceEdge;
	Font.OutlineSettings.OutlineColor = Theme.Get(TEXT("radar.remoteArrowDistanceEdge"), bHighContrast);
	DistanceText->SetFont(Font);
	DistanceText->SetColorAndOpacity(FSlateColor(Theme.Get(TEXT("radar.remoteArrowDistance"), bHighContrast)));
}

void UAcRemoteArrowWidget::ShowGuidance(const AcCompassNavigation::FGuidance* Guidance)
{
	// As the Compass's own arrow: none without a destination or before the character's place is known; grey and no
	// distance where it cannot point; it stays after arrival.
	const bool bHasDestination = Guidance && Guidance->bHasDestination;
	if (Arrow)
	{
		Arrow->SetArrow(bHasDestination && Guidance->bPlayerKnown, bHasDestination && Guidance->bPointable,
			bHasDestination ? Guidance->RelativeBearingDegrees : 0.0f);
	}
	const FString Distance = bHasDestination && Guidance->bPointable
		? AcCompassNavigation::FormatDistance(Guidance->DistanceMeters) : FString();
	if (DistanceText && Distance != LastDistance)
	{
		DistanceText->SetText(FText::FromString(Distance));
		DistanceText->SetVisibility(Distance.IsEmpty() ? ESlateVisibility::Hidden : ESlateVisibility::HitTestInvisible);
		LastDistance = Distance;
	}
}

FString UAcRemoteArrowWidget::GetDistanceTextForDiagnostics() const
{
	return DistanceText && DistanceText->GetVisibility() != ESlateVisibility::Hidden ? DistanceText->GetText().ToString()
		: FString();
}
