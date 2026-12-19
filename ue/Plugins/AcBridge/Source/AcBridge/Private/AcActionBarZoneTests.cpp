#include "AcActionBar.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcActionBarDomain.h"
#include "AcHudLayoutTestViewport.h"
#include "AcUiHudZones.h"
#include "AcUiPresentation.h"
#include "AcUiTheme.h"
#include "AcUiWindowManager.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "UObject/Package.h"

// #8836: in combat stance the action bar's melee pane (119 units at Text Scale 1.0 since #8553's power readout) was
// taller than its 108-unit zone, so the jump meter's zone, stacked on that reserve, sat over the bar's frame. The zone
// now reserves the tallest stance at Text Scale 1.0 on every theme, and where a larger Text Scale grows the bar past it
// the jump meter's zone follows the bar's live top (FAcUiHudZoneOptions::ActionBarExtentAbove).

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcActionBarMeleeUnderJumpMeterTest,
	"Mattekar.UI.ActionBar.MeleePaneClearsJumpMeter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcActionBarMeleeUnderJumpMeterTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	if (!FApp::CanEverRender())
	{
		AddWarning(TEXT("No renderer: the painted bar is not measured"));
		return true;
	}
	const TOptional<float> PriorScale = AcUiPresentation::GetTextScaleOverride();
	const TOptional<EAcUiStyle> PriorStyle = AcUiPresentation::GetUiStyleOverride();
	ON_SCOPE_EXIT
	{
		AcUiPresentation::SetTextScaleOverride(PriorScale);
		AcUiPresentation::SetUiStyleOverride(PriorStyle);
	};
	UAcActionBarDomain* Domain = NewObject<UAcActionBarDomain>(GetTransientPackage());
	FAcUiActionBarState Snapshot;
	Snapshot.bValid = true;
	Snapshot.Presentation = EAcUiActionBarPresentation::Melee;
	Domain->TestActionBar = &Snapshot;
	FHudLayoutTestViewport Viewport;
	UAcUiWindowManager* Manager = NewObject<UAcUiWindowManager>();
	UAcActionBarWidget* Bar = CreateWidget<UAcActionBarWidget>(Viewport.World, UAcActionBarWidget::StaticClass());
	if (!TestNotNull(TEXT("an action bar"), Bar))
	{
		return false;
	}
	ON_SCOPE_EXIT { Bar->RemoveFromParent(); };
	Manager->Present(Bar);
	Bar->SetActionBarDomain(Domain);
	Bar->ApplyActionBar(Snapshot);
	Bar->SetActionBarVisible(true);
	const TPair<EAcUiStyle, const TCHAR*> Styles[] = {{EAcUiStyle::Mattekar, TEXT("Mattekar")},
		{EAcUiStyle::Classic, TEXT("Classic")}, {EAcUiStyle::Acui, TEXT("ACUI")}};
	for (const TPair<EAcUiStyle, const TCHAR*>& Style : Styles)
	{
		AcUiPresentation::SetUiStyleOverride(Style.Key);
		for (const float Scale : {1.0f, 1.5f})
		{
			AcUiPresentation::SetTextScaleOverride(Scale);
			for (const FIntPoint Size : {FIntPoint(1920, 1080), FIntPoint(1280, 720)})
			{
				const FString Case = FString::Printf(TEXT("%s, %dx%d at Text Scale %.1f"), Style.Value, Size.X, Size.Y, Scale);
				// A theme or Text Scale change restyles the bar; the game's next snapshot shows the pane again.
				Bar->ApplyActionBar(Snapshot);
				Bar->SetActionBarVisible(true);
				for (int32 Frame = 0; Frame < 3; ++Frame)
				{
					PaintHudLayoutTestViewport(Viewport, Size);
				}
				const FAcHudPanelLayoutFacts Facts = Bar->MeasureLayoutFacts();
				if (!TestTrue(FString::Printf(TEXT("%s: the melee pane is laid out (live rect %d, parent %.1f x %.1f)"), *Case,
					Facts.bHasLiveRect ? 1 : 0, Facts.LiveParentSize.X, Facts.LiveParentSize.Y), Facts.bHasLiveRect &&
					Facts.LiveParentSize.Equals(FVector2D(Size), 0.5)))
				{
					return false;
				}
				const FBox2D Frame = Facts.LiveRectLocal;
				FBox2D ActionZone(ForceInit);
				AcUiHudZones::FindReservedRect(TEXT("ActionBar"), FVector2D(Size), ActionZone);
				if (Scale == 1.0f)
				{
					TestTrue(FString::Printf(TEXT("%s: fits its zone's height (%.1f, zone %.1f)"), *Case, Frame.GetSize().Y,
						ActionZone.GetSize().Y), Frame.GetSize().Y <= ActionZone.GetSize().Y + 0.5);
				}
				FBox2D JumpZone(ForceInit);
				AcUiHudZones::FindReservedRect(TEXT("JumpBar"), FVector2D(Size), JumpZone, Manager->GetHudZoneOptions());
				TestTrue(FString::Printf(TEXT("%s: the jump meter's zone ends above the bar (zone ends %.1f, bar starts %.1f)"),
					*Case, JumpZone.Max.Y, Frame.Min.Y), JumpZone.Max.Y <= Frame.Min.Y + 0.01);
			}
		}
	}
	// Hidden (peace mode), the bar gives the room back.
	Bar->SetActionBarVisible(false);
	TestEqual(TEXT("hidden, the bar reaches nowhere above its zone"), Manager->GetHudZoneOptions().ActionBarExtentAbove, 0.0);
	return true;
}

#endif
