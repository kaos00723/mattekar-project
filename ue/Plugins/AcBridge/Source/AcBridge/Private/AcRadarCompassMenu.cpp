// The Compass's right-click menu (every theme): the Remote Arrow's on/off and Clear Destination, so a player can turn
// the Remote Arrow off without Edit HUD. It flips the same saved option as ACUI's ring gem, the Toggle Remote Arrow key
// and Edit HUD's Radar menu (ToggleRemoteArrow), so all four stay in step.
#include "AcRadar.h"

#include "AcRadarDomain.h"
#include "Kit/AcUiContextMenu.h"
#include "Kit/AcUiKitTypes.h"

#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"

#define LOCTEXT_NAMESPACE "MattekarRadar"

static const FName GAcCompassMenuRemoteArrowKey(TEXT("RemoteArrow"));
static const FName GAcCompassMenuClearDestinationKey(TEXT("ClearDestination"));

void UAcRadarWidget::BuildCompassMenu(UCanvasPanel& Canvas)
{
	CompassMenu = WidgetTree->ConstructWidget<UAcUiContextMenu>(UAcUiContextMenu::StaticClass(), TEXT("RadarCompassMenu"));
	CompassMenu->OnItemChosen().AddUObject(this, &UAcRadarWidget::HandleCompassMenuChosen);
	if (UCanvasPanelSlot* MenuSlot = Canvas.AddChildToCanvas(CompassMenu))
	{
		MenuSlot->SetAutoSize(false);
		MenuSlot->SetSize(FVector2D::ZeroVector);
	}
}

void UAcRadarWidget::OpenCompassMenu(const FVector2D& ScreenPosition)
{
	if (!CompassMenu || RetailWindow.IsValid() || IsHudLayoutUnlocked())
	{
		return;
	}
	FAcUiMenuItem RemoteArrow;
	RemoteArrow.Label = IsRemoteArrowShown() ? LOCTEXT("CompassMenuHideRemoteArrow", "Hide Remote Arrow")
		: LOCTEXT("CompassMenuShowRemoteArrow", "Show Remote Arrow");
	RemoteArrow.Payload.Key = GAcCompassMenuRemoteArrowKey;

	FAcUiMenuItem Clear;
	Clear.Label = LOCTEXT("CompassMenuClearDestination", "Clear Destination");
	Clear.Payload.Key = GAcCompassMenuClearDestinationKey;
	const UAcRadarDomain* Domain = RadarDomain.Get();
	Clear.bEnabled = Domain && Domain->GetDestination().IsSet();
	if (!Clear.bEnabled)
	{
		Clear.DisabledReason = LOCTEXT("CompassMenuNoDestination", "No destination is set.");
	}
	CompassMenu->SetItems({RemoteArrow, Clear});
	CompassMenu->OpenAt(ScreenPosition);
}

void UAcRadarWidget::CloseCompassMenuOffCompass()
{
	// The menu acts on the native Compass only: a switch to the retail radar or into Edit HUD closes one left open.
	if (CompassMenu && CompassMenu->IsOpen() && (RetailWindow.IsValid() || IsHudLayoutUnlocked()))
	{
		CompassMenu->Close();
	}
}

void UAcRadarWidget::HandleCompassMenuChosen(UAcUiContextMenu& Menu, const FAcUiPayload& Payload)
{
	Menu.Close();
	if (Payload.Key == GAcCompassMenuRemoteArrowKey)
	{
		ToggleRemoteArrow();
		TickRingGems();
	}
	else if (Payload.Key == GAcCompassMenuClearDestinationKey)
	{
		if (UAcRadarDomain* Domain = RadarDomain.Get())
		{
			Domain->ClearDestination();
		}
	}
}

#undef LOCTEXT_NAMESPACE
