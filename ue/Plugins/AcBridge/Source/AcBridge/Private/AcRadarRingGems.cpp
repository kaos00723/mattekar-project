#include "AcRadar.h"

#include "AcBridgeSubsystem.h"
#include "AcCompassNavigation.h"
#include "AcEditHudDomain.h"
#include "AcFindTargetDomain.h"
#include "AcRadarAcui.h"
#include "AcUiWindowManager.h"
#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/SizeBox.h"
#include "Kit/AcUiButton.h"

// #8743 (compass.md "Gems on the ring", guide "Gems"): ACUI's Remote Arrow, Lock Interface and Find Target gems ride
// the ring's band between W and N. They never turn with the disc. Lock Interface is Edit HUD's lock (as @lockui is):
// lit while the HUD is locked, a click enters Edit HUD or leaves it keeping its changes.

FVector2f AcRadarAcui::RingGemCentre(float Diameter, int32 Step)
{
	const FVector2f Size(Diameter, Diameter);
	const float Band = OuterRadius(Size) - 0.5f * RingBandWidth;
	// NW is 315 degrees clockwise from north; each step is RingGemSpacing along the band's middle.
	const float Degrees = 315.0f + FMath::RadiansToDegrees(RingGemSpacing / FMath::Max(Band, 1.0f)) * static_cast<float>(Step);
	return Size * 0.5f + TurnOffset(FVector2f(0.0f, -Band), Degrees);
}

static UAcBridgeSubsystem* FindBridge(const UWorld* World)
{
	return World ? World->GetSubsystem<UAcBridgeSubsystem>() : nullptr;
}

void UAcRadarWidget::BuildRingGems(UOverlay& SurfaceStack)
{
	RingGemsFrame = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("RadarRingGemsFrame"));
	RingGemsFrame->SetVisibility(ESlateVisibility::Collapsed);
	if (UOverlaySlot* FrameSlot = SurfaceStack.AddChildToOverlay(RingGemsFrame))
	{
		FrameSlot->SetHorizontalAlignment(HAlign_Center);
		FrameSlot->SetVerticalAlignment(VAlign_Top);
	}
	RingGems = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("RadarRingGems"));
	RingGems->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	RingGemsFrame->AddChild(RingGems);
	bLastFindTargetEnabled = true;
	struct FGemSpec
	{
		const TCHAR* Name;
		const TCHAR* Sign;
		FText Label;
		TObjectPtr<UAcUiButton>* Gem;
	};
	const FGemSpec Specs[] = {
		{ TEXT("RadarRemoteArrowGem"), TEXT("sym_remote_arrow_sm"),
			NSLOCTEXT("MattekarRadar", "RemoteArrowGem", "Remote Arrow"), &RemoteArrowGem },
		{ TEXT("RadarLockInterfaceGem"), TEXT("sym_lock_interface_sm"),
			NSLOCTEXT("MattekarRadar", "LockInterfaceGem", "Lock Interface"), &LockInterfaceGem },
		{ TEXT("RadarFindTargetGem"), TEXT("sym_find_target_sm"),
			NSLOCTEXT("MattekarRadar", "FindTargetGem", "Find Target"), &FindTargetGem },
	};
	for (const FGemSpec& Spec : Specs)
	{
		UAcUiButton* Gem = WidgetTree->ConstructWidget<UAcUiButton>(UAcUiButton::StaticClass(), Spec.Name);
		Gem->SetRole(EAcUiButtonRole::Compact);
		Gem->SetAccessibleLabel(Spec.Label);
		Gem->SetSkinSign(Spec.Sign);
		Gem->OnPayloadClicked().AddUObject(this, &UAcRadarWidget::HandleRingGemClicked);
		if (UCanvasPanelSlot* GemSlot = RingGems->AddChildToCanvas(Gem))
		{
			GemSlot->SetAutoSize(false);
			GemSlot->SetSize(FVector2D(AcRadarAcui::RingGemSize, AcRadarAcui::RingGemSize));
			GemSlot->SetAlignment(FVector2D(0.5, 0.5));
		}
		*Spec.Gem = Gem;
	}
}

void UAcRadarWidget::PlaceRingGems(float Diameter, bool bAcui)
{
	if (!RingGemsFrame)
	{
		return;
	}
	RingGemsFrame->SetVisibility(bAcui ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	RingGemsFrame->SetWidthOverride(Diameter);
	RingGemsFrame->SetHeightOverride(Diameter);
	const UAcUiButton* const Gems[] = { LockInterfaceGem, RemoteArrowGem, FindTargetGem };
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(Gems); ++Index)
	{
		if (UCanvasPanelSlot* GemSlot = Gems[Index] ? Cast<UCanvasPanelSlot>(Gems[Index]->Slot) : nullptr)
		{
			GemSlot->SetPosition(FVector2D(AcRadarAcui::RingGemCentre(Diameter, Index - 1)));
		}
	}
}

void UAcRadarWidget::TickRingGems()
{
	if (!RingGemsFrame || RingGemsFrame->GetVisibility() == ESlateVisibility::Collapsed)
	{
		return;
	}
	const UWorld* World = GetWorld();
	const UAcBridgeSubsystem* Bridge = FindBridge(World);
	const UAcFindTargetDomain* FindTarget = Bridge ? Bridge->GetDomain<UAcFindTargetDomain>() : nullptr;
	const bool bRemoteArrow = IsRemoteArrowShown();
	const bool bLocked = !UAcEditHudDomain::IsEditingIn(World);
	const bool bFindTargetEnabled = FindTarget && FindTarget->IsEnabled();
	const bool bFindTargetOpen = bFindTargetEnabled && FindTarget->IsWindowOpen();
	if (RemoteArrowGem && RemoteArrowGem->IsToggled() != bRemoteArrow)
	{
		RemoteArrowGem->SetToggled(bRemoteArrow);
	}
	if (LockInterfaceGem && LockInterfaceGem->IsToggled() != bLocked)
	{
		LockInterfaceGem->SetToggled(bLocked);
	}
	if (FindTargetGem && FindTargetGem->IsToggled() != bFindTargetOpen)
	{
		FindTargetGem->SetToggled(bFindTargetOpen);
	}
	// guide "Gems": with Enable Find Target off, its gem is drawn not available.
	if (FindTargetGem && bFindTargetEnabled != bLastFindTargetEnabled)
	{
		bLastFindTargetEnabled = bFindTargetEnabled;
		FindTargetGem->SetIsEnabled(bFindTargetEnabled);
		if (bFindTargetEnabled)
		{
			FindTargetGem->SetTooltip(FText::GetEmpty(), true);
			FindTargetGem->SetAccessibleLabel(NSLOCTEXT("MattekarRadar", "FindTargetGem", "Find Target"));
		}
		else
		{
			FindTargetGem->SetTooltip(NSLOCTEXT("MattekarRadar", "FindTargetGemOff",
				"Find Target is off. Turn on Enable Find Target in Settings, Interface."), true);
		}
	}
}

void UAcRadarWidget::HandleRingGemClicked(UAcUiButton& Button, const FAcUiPayload& Payload)
{
	UAcBridgeSubsystem* Bridge = FindBridge(GetWorld());
	if (&Button == RemoteArrowGem)
	{
		ToggleRemoteArrow();
	}
	else if (&Button == LockInterfaceGem)
	{
		if (UAcEditHudDomain* EditHud = Bridge ? Bridge->GetDomain<UAcEditHudDomain>() : nullptr)
		{
			EditHud->Toggle();
		}
	}
	else if (&Button == FindTargetGem)
	{
		if (UAcFindTargetDomain* FindTarget = Bridge ? Bridge->GetDomain<UAcFindTargetDomain>() : nullptr)
		{
			if (FindTarget->IsWindowOpen())
			{
				FindTarget->CloseWindow();
			}
			else
			{
				FindTarget->OpenWindow();
			}
		}
	}
	TickRingGems();
}

bool UAcRadarWidget::ToggleRemoteArrow()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}
	const int32 Choice = IsRemoteArrowShown() ? 0 : 1;
	// Edit HUD holds its own changes to an element until Done or Cancel.
	if (UAcEditHudDomain* EditHud = UAcEditHudDomain::FindEditing(World))
	{
		return EditHud->SetElementOption(GetHudPanelId(), AcCompassNavigation::RemoteArrowOptionKey, Choice);
	}
	const FString Value = Choice == 0 ? FString() : FString(AcCompassNavigation::RemoteArrowShown);
	if (UAcUiWindowManager* WindowManager = UAcUiWindowManager::Get(World))
	{
		WindowManager->RecordPanelOption(GetHudPanelId(), AcCompassNavigation::RemoteArrowOptionKey, Value);
	}
	SetElementOptionForSession(AcCompassNavigation::RemoteArrowOptionKey, Value);
	return true;
}

UAcUiButton* UAcRadarWidget::GetRingGemForDiagnostics(int32 Index) const
{
	UAcUiButton* const Gems[] = { RemoteArrowGem, LockInterfaceGem, FindTargetGem };
	return Index >= 0 && Index < UE_ARRAY_COUNT(Gems) ? Gems[Index] : nullptr;
}
