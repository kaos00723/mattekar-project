#include "AcRemoteArrowDomain.h"

#include "AcBridgeSubsystem.h"
#include "AcFrameContext.h"
#include "AcRadarDomain.h"
#include "AcRemoteArrowWidget.h"
#include "AcUiWindowManager.h"
#include "Blueprint/UserWidget.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"

void UAcRemoteArrowDomain::Initialize(UAcBridgeSubsystem& Owner)
{
	Subsystem = &Owner;
}

void UAcRemoteArrowDomain::Deinitialize()
{
	TeardownWidget();
	Subsystem = nullptr;
}

void UAcRemoteArrowDomain::TickDomain(const FAcFrameContextV2& Ctx, float Dt)
{
	(void)Dt;
	const UAcRadarDomain* Radar = Subsystem ? Subsystem->GetDomain<UAcRadarDomain>() : nullptr;
	// Built the first time it is wanted, then kept: its Edit HUD place applies from its first paint.
	if (!Widget && Ctx.bInWorld && Radar && Radar->IsRemoteArrowOn())
	{
		EnsureWidget();
	}
	if (Widget)
	{
		Present(*Widget, Radar, Ctx.bInWorld);
	}
}

void UAcRemoteArrowDomain::Present(UAcRemoteArrowWidget& InWidget, const UAcRadarDomain* Radar, bool bInWorld)
{
	const bool bShown = bInWorld && Radar && Radar->IsRemoteArrowOn();
	const ESlateVisibility Wanted = bShown ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed;
	if (InWidget.GetVisibility() != Wanted)
	{
		InWidget.SetVisibility(Wanted);
	}
	InWidget.ShowGuidance(bShown ? &Radar->GetGuidance() : nullptr);
}

void UAcRemoteArrowDomain::OnBridgeLost()
{
	TeardownWidget();
}

void UAcRemoteArrowDomain::EnsureWidget()
{
	UWorld* World = Subsystem ? Subsystem->GetWorld() : nullptr;
	if (Widget || !World || !GEngine || !GEngine->GameViewport)
	{
		return;
	}
	Widget = CreateWidget<UAcRemoteArrowWidget>(World, UAcRemoteArrowWidget::StaticClass());
	if (Widget)
	{
		UAcUiWindowManager::PresentIn(Subsystem, Widget);
	}
}

void UAcRemoteArrowDomain::TeardownWidget()
{
	if (Widget)
	{
		Widget->RemoveFromParent();
		Widget = nullptr;
	}
}
