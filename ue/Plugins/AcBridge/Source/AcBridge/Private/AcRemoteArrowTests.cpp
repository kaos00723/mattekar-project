#include "AcRemoteArrowDomain.h"
#include "AcTestScratch.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcCompassArrow.h"
#include "AcCompassNavigation.h"
#include "AcEditHudWidget.h"
#include "AcInputActionCatalog.h"
#include "AcLayoutProfileStore.h"
#include "AcLocalSettingsScope.h"
#include "AcRadar.h"
#include "AcRadarAcui.h"
#include "AcRadarDomain.h"
#include "AcRemoteArrowWidget.h"
#include "AcUiHudZones.h"
#include "AcUiPanelRegistry.h"
#include "AcUiPresentation.h"
#include "AcUiTheme.h"
#include "AcUiWindowManager.h"
#include "AcUiZBands.h"
#include "Kit/AcUiButton.h"
#include "Kit/AcUiContextMenu.h"
#include "Kit/AcUiTextField.h"

#include "Blueprint/WidgetTree.h"
#include "Components/PanelWidget.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"

#include "AcHudLayoutTestViewport.h"

// #8743: the Remote Arrow. The Radar's `remote_arrow` option (Hidden at first, kept per character in the layout
// profile), the Compass dropping its own arrow and distance while it is on, and the free-standing element drawing the
// same guidance at three times the size, shown only in world while the option is on.

struct FAcRemoteArrowTestAccess
{
	static void Bind(UAcRadarDomain& Domain, UAcRadarWidget* Radar, const AcCompassNavigation::FGuidance& Guidance)
	{
		Domain.RadarWidget = Radar;
		Domain.Guidance = Guidance;
	}
};

namespace AcRemoteArrowTests
{
	/** 339 m to the north-east of a character facing north: 45 deg right of straight ahead. */
	static AcCompassNavigation::FGuidance NorthEast()
	{
		AcCompassNavigation::FPlayerPlace Player;
		Player.bKnown = true;
		Player.bCoordinatesKnown = true;
		Player.NorthSouth = 42.0;
		Player.EastWest = 33.0;
		return AcCompassNavigation::Evaluate(Player, 0.0f, AcCompassNavigation::MakeOutdoor(43.0, 34.0));
	}

	static FAcLocalAccountScope Writable(const TCHAR* Token)
	{
		FAcLocalAccountScope Scope;
		Scope.Token = Token;
		Scope.bWritable = true;
		return Scope;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcRemoteArrowRegistryTest,
	"Mattekar.UI.Radar.RemoteArrow.Registered",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcRemoteArrowRegistryTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	const FAcUiPanelDescriptor* Descriptor = AcUiPanels::FindDescriptor(TEXT("RemoteArrow"));
	if (!TestNotNull(TEXT("registered"), Descriptor))
	{
		return false;
	}
	TestTrue(TEXT("a read-only HUD element with no zone and no key"), Descriptor->Tier == EAcUiTier::Hud &&
		Descriptor->Control == EAcUiPanelControl::ReadOnly && Descriptor->DefaultZone == EAcUiZone::None &&
		Descriptor->ToggleAction.IsNone());
	TestEqual(TEXT("named for Edit HUD"), AcUiPanels::GetDisplayName(TEXT("RemoteArrow")).ToString(),
		FString(TEXT("Remote Arrow")));
	TestEqual(TEXT("its own HUD row, behind the windows"),
		UAcUiWindowManager::ResolvePanelZ(TEXT("RemoteArrow"), EAcUiPresentSource::FirstParty).Normal,
		AcUiZBands::HudZ(AcUiZBands::EHudRow::RemoteArrow));
	TestTrue(TEXT("every window draws over it"),
		UAcUiWindowManager::ResolvePanelZ(TEXT("RemoteArrow"), EAcUiPresentSource::FirstParty).Normal <
			AcUiZBands::WindowFirst);
	TestTrue(TEXT("a HUD zone places it by default (#8743)"),
		AcUiHudZones::GetZonedIds().Contains(FName(TEXT("RemoteArrow"))));
	// Edit HUD's toolbar plate sits under the zone, so the arrow's name bar is never under it while editing.
	for (const FVector2D& View : {FVector2D(1920.0, 1080.0), FVector2D(1281.3, 720.7), FVector2D(960.8, 720.6)})
	{
		FBox2D Zone(ForceInit);
		AcUiHudZones::FindReservedRect(TEXT("RemoteArrow"), View, Zone);
		TestTrue(FString::Printf(TEXT("%.0fx%.0f: the Edit HUD toolbar starts under it"), View.X, View.Y),
			UAcEditHudWidget::TopOffset >= Zone.Max.Y);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcRemoteArrowOptionTest,
	"Mattekar.UI.Radar.RemoteArrow.OptionMovesTheArrow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcRemoteArrowOptionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace AcRemoteArrowTests;
	FHudLayoutTestViewport Viewport;
	UAcRadarWidget* Radar = CreateWidget<UAcRadarWidget>(Viewport.World, UAcRadarWidget::StaticClass());
	UAcRemoteArrowWidget* Remote = CreateWidget<UAcRemoteArrowWidget>(Viewport.World, UAcRemoteArrowWidget::StaticClass());
	if (!TestNotNull(TEXT("the radar is created"), Radar) || !TestNotNull(TEXT("the Remote Arrow is created"), Remote))
	{
		return false;
	}
	Radar->TakeWidget();
	Remote->TakeWidget();
	UAcRadarDomain* Domain = NewObject<UAcRadarDomain>();
	FAcRemoteArrowTestAccess::Bind(*Domain, Radar, NorthEast());
	Radar->SetRadarDomain(Domain);

	TArray<FAcHudElementOption> Options;
	Radar->GetElementOptions(Options);
	TestTrue(TEXT("the Radar offers Remote Arrow, Hidden (the default) then Shown"), Options.Num() == 1 &&
		Options[0].Key == TEXT("remote_arrow") && Options[0].Caption.ToString() == TEXT("Remote Arrow") &&
		Options[0].Choices.Num() == 2 && Options[0].Choices[0].Value == TEXT("hidden") &&
		Options[0].Choices[0].Label.ToString() == TEXT("Hidden") && Options[0].Choices[1].Value == TEXT("shown"));
	TestFalse(TEXT("off at first"), Radar->IsRemoteArrowShown() || Domain->IsRemoteArrowOn());

	// Off: the Compass draws its own arrow and distance, and the Remote Arrow nothing.
	Radar->NativeTick(FGeometry(), 0.0f);
	const UAcCompassArrow* CompassArrow = Radar->GetDestinationArrowForDiagnostics();
	TestTrue(TEXT("off, the Compass shows its arrow"), CompassArrow && CompassArrow->IsArrowShown());
	TestEqual(TEXT("and its distance"), Radar->GetDistanceTextForDiagnostics(), FString(TEXT("339 m")));
	UAcRemoteArrowDomain::Present(*Remote, Domain, true);
	TestEqual(TEXT("off, the Remote Arrow is collapsed"), Remote->GetVisibility(), ESlateVisibility::Collapsed);

	// On, as Edit HUD records it: kept in the character's layout profile.
	const TCHAR* const Token = TEXT("v1-00000000000000a7");
	constexpr uint32 Gid = 0x50000043u;
	const FString Root = FPaths::Combine(AcTestScratch::Dir(), TEXT("RemoteArrow"),
		FGuid::NewGuid().ToString(EGuidFormats::Digits));
	ON_SCOPE_EXIT { IFileManager::Get().DeleteDirectory(*Root, false, true); };
	FAcLayoutProfileStore Store;
	Store.SetRoot(Root);
	Store.Activate(Writable(Token), Gid);
	TestTrue(TEXT("Shown recorded"), Store.SetPanelOption(TEXT("Radar"), TEXT("remote_arrow"), TEXT("shown"), 1.0));
	Radar->ApplyLayoutEntry(Store.Find(TEXT("Radar")));
	TestTrue(TEXT("the option reads on"), Radar->IsRemoteArrowShown() && Domain->IsRemoteArrowOn());

	Radar->NativeTick(FGeometry(), 0.0f);
	TestFalse(TEXT("on, the Compass draws no arrow"), CompassArrow && CompassArrow->IsArrowShown());
	TestTrue(TEXT("and no distance"), Radar->GetDistanceTextForDiagnostics().IsEmpty());

	UAcRemoteArrowDomain::Present(*Remote, Domain, true);
	TestEqual(TEXT("on, in world, the Remote Arrow shows"), Remote->GetVisibility(), ESlateVisibility::SelfHitTestInvisible);
	const UAcCompassArrow* Big = Remote->GetArrowForDiagnostics();
	const float CompassScale = UAcCompassArrow::GetCompassScale(AcRadarAcui::IsActive());
	TestTrue(TEXT("the same arrow, pointed 45 deg right"), Big && Big->IsArrowShown() && Big->IsArrowPointable() &&
		FMath::IsNearlyEqual(Big->GetBearingDegrees(), 45.0f, 1e-3f));
	TestTrue(TEXT("at three times the Compass's size"), Big && FMath::IsNearlyEqual(Big->GetArrowScale(), 3.0f * CompassScale));
	TestEqual(TEXT("with the distance under it"), Remote->GetDistanceTextForDiagnostics(), FString(TEXT("339 m")));

	// Where it cannot point: grey, no distance. With no destination: nothing.
	AcCompassNavigation::FGuidance Indoors = NorthEast();
	Indoors.bPointable = false;
	FAcRemoteArrowTestAccess::Bind(*Domain, Radar, Indoors);
	UAcRemoteArrowDomain::Present(*Remote, Domain, true);
	TestTrue(TEXT("not pointable: the grey arrow"), Big && Big->IsArrowShown() && !Big->IsArrowPointable());
	TestTrue(TEXT("and no distance"), Remote->GetDistanceTextForDiagnostics().IsEmpty());
	FAcRemoteArrowTestAccess::Bind(*Domain, Radar, AcCompassNavigation::FGuidance());
	UAcRemoteArrowDomain::Present(*Remote, Domain, true);
	TestFalse(TEXT("no destination: no arrow"), Big && Big->IsArrowShown());

	UAcRemoteArrowDomain::Present(*Remote, Domain, false);
	TestEqual(TEXT("out of world it hides"), Remote->GetVisibility(), ESlateVisibility::Collapsed);

	TestTrue(TEXT("written"), Store.Flush());
	{
		FAcLayoutProfileStore Reader;
		Reader.SetRoot(Root);
		Reader.Activate(Writable(Token), Gid);
		const FAcLayoutEntry* Read = Reader.Find(TEXT("Radar"));
		TestTrue(TEXT("read back on the Radar's entry"), Read && Read->FindOption(TEXT("remote_arrow")) == TEXT("shown"));
		Reader.Deactivate();
	}

	// Hidden again (the default, written as no member): the Compass has its arrow back.
	FAcRemoteArrowTestAccess::Bind(*Domain, Radar, NorthEast());
	Store.SetPanelOption(TEXT("Radar"), TEXT("remote_arrow"), FString(), 2.0);
	Radar->ApplyLayoutEntry(Store.Find(TEXT("Radar")));
	Radar->NativeTick(FGeometry(), 0.0f);
	TestTrue(TEXT("off again, the Compass shows its arrow"), CompassArrow && CompassArrow->IsArrowShown() &&
		Radar->GetDistanceTextForDiagnostics() == TEXT("339 m"));
	UAcRemoteArrowDomain::Present(*Remote, Domain, true);
	TestEqual(TEXT("and the Remote Arrow hides"), Remote->GetVisibility(), ESlateVisibility::Collapsed);
	Store.Deactivate();
	return true;
}

// Live: the frame was HitTestInvisible, which hid the Edit HUD name bar put inside it from Slate's hit test, so the
// element could not be moved. In Edit HUD every widget from the panel down to the name bar must let it take a press.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcRemoteArrowNameBarTakesPressTest,
	"Mattekar.UI.Radar.RemoteArrow.NameBarTakesPress",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcRemoteArrowNameBarTakesPressTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	IConsoleVariable* Unlocked = IConsoleManager::Get().FindConsoleVariable(TEXT("ac.HudLayoutUnlocked"));
	if (!TestNotNull(TEXT("the layout-mode override exists"), Unlocked))
	{
		return false;
	}
	const int32 PriorUnlocked = Unlocked->GetInt();
	const EConsoleVariableFlags SetBy = static_cast<EConsoleVariableFlags>(Unlocked->GetFlags() & ECVF_SetByMask);
	ON_SCOPE_EXIT { Unlocked->Set(PriorUnlocked, SetBy); };
	Unlocked->Set(1, SetBy);
	FHudLayoutTestViewport Viewport;
	UAcRemoteArrowWidget* Remote = CreateWidget<UAcRemoteArrowWidget>(Viewport.World, UAcRemoteArrowWidget::StaticClass());
	if (!TestNotNull(TEXT("the Remote Arrow is created"), Remote))
	{
		return false;
	}
	TSharedPtr<SWidget> Slate = Remote->TakeWidget();
	ON_SCOPE_EXIT
	{
		Remote->ReleaseSlateResources(true);
		Slate.Reset();
	};
	Remote->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	UAcHudPanel* Panel = Remote;
	Panel->NativeTick(FGeometry(), 0.0f);
	UWidget* Handle = Remote->WidgetTree->FindWidget(TEXT("HudDragHandle"));
	if (!TestNotNull(TEXT("Edit HUD gave it a name bar"), Handle))
	{
		return false;
	}
	TestTrue(TEXT("the name bar is shown in Edit HUD"), Handle->IsVisible());
	TestTrue(TEXT("the name bar itself takes a press"), Handle->GetVisibility() == ESlateVisibility::Visible);
	for (UWidget* Ancestor = Handle->GetParent(); Ancestor; Ancestor = Ancestor->GetParent())
	{
		TestTrue(*FString::Printf(TEXT("%s lets the name bar under it take a press"), *Ancestor->GetName()),
			Ancestor->GetVisibility() == ESlateVisibility::Visible ||
			Ancestor->GetVisibility() == ESlateVisibility::SelfHitTestInvisible);
	}
	TestTrue(TEXT("the panel itself does too"), Remote->GetVisibility() == ESlateVisibility::SelfHitTestInvisible);
	// The frame is a registered HUD pointer blocker; in Edit HUD it stays the element's (the world gets no press there),
	// in play it is the world's, so a click over the arrow still selects or moves (the cross-review's f1).
	TestFalse(TEXT("in Edit HUD the frame is the element's"), Remote->IsWorldRoomAt(FVector2D::ZeroVector));
	Unlocked->Set(0, SetBy);
	TestTrue(TEXT("in play the frame is the world's"), Remote->IsWorldRoomAt(FVector2D::ZeroVector));
	return true;
}

// The Compass's right-click menu, on every theme: Show or Hide Remote Arrow flips the option the ring gem and Edit HUD
// set, and Clear Destination is off, saying why, until a destination is set. Never offered in Edit HUD.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcRemoteArrowCompassMenuTest,
	"Mattekar.UI.Radar.RemoteArrow.CompassMenu",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcRemoteArrowCompassMenuTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace AcRemoteArrowTests;
	IConsoleVariable* Unlocked = IConsoleManager::Get().FindConsoleVariable(TEXT("ac.HudLayoutUnlocked"));
	if (!TestNotNull(TEXT("the layout-mode override exists"), Unlocked))
	{
		return false;
	}
	const int32 PriorUnlocked = Unlocked->GetInt();
	const EConsoleVariableFlags SetBy = static_cast<EConsoleVariableFlags>(Unlocked->GetFlags() & ECVF_SetByMask);
	ON_SCOPE_EXIT { Unlocked->Set(PriorUnlocked, SetBy); };
	Unlocked->Set(0, SetBy);

	FHudLayoutTestViewport Viewport;
	UAcRadarWidget* Radar = CreateWidget<UAcRadarWidget>(Viewport.World, UAcRadarWidget::StaticClass());
	if (!TestNotNull(TEXT("the radar is created"), Radar))
	{
		return false;
	}
	Radar->TakeWidget();
	UAcRadarDomain* Domain = NewObject<UAcRadarDomain>();
	FAcRemoteArrowTestAccess::Bind(*Domain, Radar, AcCompassNavigation::FGuidance());
	Radar->SetRadarDomain(Domain);
	UAcUiContextMenu* Menu = Radar->GetCompassMenuForDiagnostics();
	if (!TestNotNull(TEXT("the Compass has its menu"), Menu))
	{
		return false;
	}
	ON_SCOPE_EXIT { Menu->Close(); };
	TestTrue(TEXT("named for ac_ui"), Radar->WidgetTree->FindWidget(TEXT("RadarCompassMenu")) == Menu);

	auto Choose = [this, Menu](int32 Index)
	{
		if (TestTrue(*FString::Printf(TEXT("entry %d is there"), Index), Menu->GetItems().IsValidIndex(Index)))
		{
			Menu->OnItemChosen().Broadcast(*Menu, Menu->GetItems()[Index].Payload);
		}
	};
	auto GemMatches = [Radar](bool bOn)
	{
		// The gem shows only under ACUI; where it shows, it is lit exactly while the option is on.
		Radar->NativeTick(FGeometry(), 0.0f);
		const UAcUiButton* Gem = Radar->GetRingGemForDiagnostics(0);
		return !Gem || !Gem->IsVisible() || Gem->IsToggled() == bOn;
	};

	// Off, no destination: Show Remote Arrow, and Clear Destination off with its reason.
	Radar->OpenCompassMenu(FVector2D(100.0, 100.0));
	TestTrue(TEXT("it opens"), Menu->IsOpen());
	const TArray<FAcUiMenuItem>& Items = Menu->GetItems();
	TestTrue(TEXT("two entries: Show Remote Arrow, then Clear Destination"), Items.Num() == 2 &&
		Items[0].Label.ToString() == TEXT("Show Remote Arrow") && Items[0].bEnabled &&
		Items[1].Label.ToString() == TEXT("Clear Destination"));
	TestTrue(TEXT("with no destination, Clear Destination is off and says why"), Items.Num() == 2 && !Items[1].bEnabled &&
		Items[1].DisabledReason.ToString() == TEXT("No destination is set."));

	Choose(0);
	TestTrue(TEXT("Show Remote Arrow turns the option on"), Radar->IsRemoteArrowShown() && Domain->IsRemoteArrowOn());
	TestTrue(TEXT("the ring gem follows"), GemMatches(true));

	// On, with a destination: Hide Remote Arrow, and Clear Destination clears it.
	Domain->SetDestination(AcCompassNavigation::MakeOutdoor(43.0, 34.0));
	Radar->OpenCompassMenu(FVector2D(100.0, 100.0));
	TestTrue(TEXT("on, the entry reads Hide Remote Arrow"), Menu->GetItems().Num() == 2 &&
		Menu->GetItems()[0].Label.ToString() == TEXT("Hide Remote Arrow"));
	TestTrue(TEXT("with a destination, Clear Destination is on"), Menu->GetItems().Num() == 2 && Menu->GetItems()[1].bEnabled);
	Choose(1);
	TestFalse(TEXT("Clear Destination clears it"), Domain->GetDestination().IsSet());
	TestTrue(TEXT("and leaves the Remote Arrow as it was"), Radar->IsRemoteArrowShown());

	Radar->OpenCompassMenu(FVector2D(100.0, 100.0));
	Choose(0);
	TestFalse(TEXT("Hide Remote Arrow turns it off again"), Radar->IsRemoteArrowShown() || Domain->IsRemoteArrowOn());
	TestTrue(TEXT("the ring gem follows"), GemMatches(false));

	// The gem's own path and the menu's are one: a toggle there reads back here.
	TestTrue(TEXT("the gem's toggle runs"), Radar->ToggleRemoteArrow());
	Radar->OpenCompassMenu(FVector2D(100.0, 100.0));
	TestTrue(TEXT("the menu reads the gem's change"), Menu->GetItems().Num() == 2 &&
		Menu->GetItems()[0].Label.ToString() == TEXT("Hide Remote Arrow"));

	// Edit HUD keeps its own element menu: entering it closes a Compass menu left open, and none opens while it lasts.
	Unlocked->Set(1, SetBy);
	Radar->NativeTick(FGeometry(), 0.0f);
	TestFalse(TEXT("entering Edit HUD closes an open Compass menu"), Menu->IsOpen());
	Radar->OpenCompassMenu(FVector2D(100.0, 100.0));
	TestFalse(TEXT("not in Edit HUD"), Menu->IsOpen());
	return true;
}

// The coordinates box: the pin only opens and closes it (closing never clears the destination); it opens holding the
// destination's coordinates; Enter on an emptied box clears the destination, while text that is not a pair keeps the box
// open; the clear control beside the open box shows only while there is a destination, and clears it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcCompassCoordinatesBoxTest,
	"Mattekar.UI.Radar.CoordinatesBox",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcCompassCoordinatesBoxTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FHudLayoutTestViewport Viewport;
	UAcRadarWidget* Radar = CreateWidget<UAcRadarWidget>(Viewport.World, UAcRadarWidget::StaticClass());
	if (!TestNotNull(TEXT("the radar is created"), Radar))
	{
		return false;
	}
	// Held, so the widget stays constructed (its last reference going runs NativeDestruct).
	TSharedPtr<SWidget> Slate = Radar->TakeWidget();
	ON_SCOPE_EXIT
	{
		Radar->ReleaseSlateResources(true);
		Slate.Reset();
	};
	UAcRadarDomain* Domain = NewObject<UAcRadarDomain>();
	FAcRemoteArrowTestAccess::Bind(*Domain, Radar, AcCompassNavigation::FGuidance());
	Radar->SetRadarDomain(Domain);
	ON_SCOPE_EXIT { Radar->CloseCoordinatesInput(); };
	const UAcUiButton* Clear = Radar->GetClearDestinationButtonForDiagnostics();
	if (!TestNotNull(TEXT("the clear control is built"), Clear))
	{
		return false;
	}
	// It stands outside the box, in the column right of the plates, so it must claim its presses from the world itself.
	TestTrue(TEXT("the clear control takes its presses from the world"), UAcHudPanel::IsHudPointerBlockerRegistered(Clear));
	auto ClearShown = [Radar, Clear]()
	{
		Radar->NativeTick(FGeometry(), 0.0f);
		for (const UWidget* Widget = Clear; Widget; Widget = Widget->GetParent())
		{
			if (Widget->GetVisibility() == ESlateVisibility::Collapsed || Widget->GetVisibility() == ESlateVisibility::Hidden)
			{
				return false;
			}
			if (Widget == Radar->GetRootWidget())
			{
				break;
			}
		}
		return true;
	};

	// No destination: the box opens empty, under an example, with no clear control.
	Radar->ToggleCoordinatesInput();
	TestTrue(TEXT("the pin opens the box"), Radar->IsCoordinatesInputOpen());
	TestTrue(TEXT("empty with no destination"), Radar->GetCoordinatesInputTextForDiagnostics().IsEmpty());
	TestFalse(TEXT("no clear control with nothing to clear"), ClearShown());
	TestFalse(TEXT("text that is not a pair is refused"), Radar->SubmitCoordinatesInput(TEXT("Holtburg")));
	TestTrue(TEXT("and the box stays open"), Radar->IsCoordinatesInputOpen());
	TestTrue(TEXT("a pair sets the destination"), Radar->SubmitCoordinatesInput(TEXT("42.125N, 33.6E")));
	TestTrue(TEXT("and closes the box"), !Radar->IsCoordinatesInputOpen() && Domain->GetDestination().IsSet());

	// With a destination: the box opens holding it, exactly; the clear control shows; the pin closes without clearing.
	Radar->ToggleCoordinatesInput();
	TestEqual(TEXT("the box opens holding the destination, as precise as it was set"),
		Radar->GetCoordinatesInputTextForDiagnostics(), FString(TEXT("42.125N, 33.6E")));
	TestTrue(TEXT("the clear control shows beside it"), ClearShown());
	Radar->ToggleCoordinatesInput();
	TestFalse(TEXT("the pin closes the box"), Radar->IsCoordinatesInputOpen());
	TestTrue(TEXT("closing keeps the destination"), Domain->GetDestination().IsSet());
	TestFalse(TEXT("the clear control goes with the box"), ClearShown());

	// Enter on an emptied box clears it.
	Radar->ToggleCoordinatesInput();
	TestTrue(TEXT("an empty Enter is taken"), Radar->SubmitCoordinatesInput(TEXT("  ")));
	TestFalse(TEXT("and clears the destination"), Domain->GetDestination().IsSet());
	TestFalse(TEXT("and closes the box"), Radar->IsCoordinatesInputOpen());

	// The clear control clears it too.
	Domain->SetDestination(AcCompassNavigation::MakeOutdoor(10.0, -20.5));
	Radar->ToggleCoordinatesInput();
	TestEqual(TEXT("south and west read back"), Radar->GetCoordinatesInputTextForDiagnostics(),
		FString(TEXT("10.0N, 20.5W")));
	TestTrue(TEXT("the clear control shows"), ClearShown());
	UAcUiButton* ClearButton = Radar->GetClearDestinationButtonForDiagnostics();
	ClearButton->OnPayloadClicked().Broadcast(*ClearButton, FAcUiPayload());
	TestFalse(TEXT("the clear control clears the destination"), Domain->GetDestination().IsSet());
	TestFalse(TEXT("and closes the box"), Radar->IsCoordinatesInputOpen());

	// A click elsewhere closes the box; the pin pressed right after reopens it (only a press on the pin itself, which
	// took the keyboard out of the box, is the click that finishes a close).
	UAcUiTextField* Field = Cast<UAcUiTextField>(Radar->WidgetTree->FindWidget(TEXT("RadarCoordinatesInput")));
	if (TestNotNull(TEXT("the box's field is built"), Field))
	{
		Radar->ToggleCoordinatesInput();
		Field->OnTextCommitted.Broadcast(FText::GetEmpty(), ETextCommit::OnUserMovedFocus);
		TestFalse(TEXT("focus going elsewhere closes the box"), Radar->IsCoordinatesInputOpen());
		Radar->ToggleCoordinatesInput();
		TestTrue(TEXT("and the pin reopens it at once"), Radar->IsCoordinatesInputOpen());
	}
	return true;
}

// The coordinates box on every theme at Text Scale 1.5 always fits what it shows: as tall as its text needs (a fixed
// height cut the descenders off) and as wide as the example, a long destination or what is typed (a fixed width
// ellipsized or scrolled them); and opening it over a destination, clear control and all, leaves the row's width
// alone, so the pin that opened it stays where it was.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcCompassCoordinatesBoxFitsTest,
	"Mattekar.UI.Radar.CoordinatesBoxFits",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcCompassCoordinatesBoxFitsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	IConsoleVariable* Forced = IConsoleManager::Get().FindConsoleVariable(TEXT("ac.Ui.Style"));
	const int32 ForcedBefore = Forced ? Forced->GetInt() : -1;
	const TOptional<EAcUiStyle> StyleBefore = AcUiPresentation::GetUiStyleOverride();
	const TOptional<float> TextScaleBefore = AcUiPresentation::GetTextScaleOverride();
	if (Forced)
	{
		Forced->Set(-1, ECVF_SetByConsole);
	}
	ON_SCOPE_EXIT
	{
		if (Forced)
		{
			Forced->Set(ForcedBefore, ECVF_SetByConsole);
		}
		AcUiPresentation::SetTextScaleOverride(TextScaleBefore);
		AcUiPresentation::SetUiStyleOverride(StyleBefore);
	};
	FHudLayoutTestViewport Viewport;
	for (const EAcUiStyle Style : {EAcUiStyle::Mattekar, EAcUiStyle::Classic, EAcUiStyle::Acui})
	{
		const FString Theme = Style == EAcUiStyle::Mattekar ? TEXT("Mattekar")
			: Style == EAcUiStyle::Classic ? TEXT("Classic") : TEXT("ACUI");
		AcUiPresentation::SetUiStyleOverride(Style);
		AcUiPresentation::SetTextScaleOverride(1.5f);
		UAcRadarWidget* Radar = CreateWidget<UAcRadarWidget>(Viewport.World, UAcRadarWidget::StaticClass());
		if (!TestNotNull(TEXT("the radar is created"), Radar))
		{
			return false;
		}
		TSharedPtr<SWidget> Slate = Radar->TakeWidget();
		ON_SCOPE_EXIT
		{
			Radar->CloseCoordinatesInput();
			Radar->ReleaseSlateResources(true);
			Slate.Reset();
		};
		UAcRadarDomain* Domain = NewObject<UAcRadarDomain>();
		FAcRemoteArrowTestAccess::Bind(*Domain, Radar, AcCompassNavigation::FGuidance());
		Radar->SetRadarDomain(Domain);
		UWidget* Pin = Radar->WidgetTree->FindWidget(TEXT("RadarEnterCoordinatesFrame"));
		UWidget* Frame = Radar->WidgetTree->FindWidget(TEXT("RadarCoordinatesInputFrame"));
		UWidget* Field = Radar->WidgetTree->FindWidget(TEXT("RadarCoordinatesInput"));
		UWidget* Row = Pin ? Pin->GetParent() : nullptr;
		if (!TestNotNull(*FString::Printf(TEXT("%s: the navigation row is built"), *Theme), Row) || !Frame || !Field)
		{
			return false;
		}
		const auto RowWidth = [Radar, Slate, Row]()
		{
			Radar->NativeTick(FGeometry(), 0.0f);
			Slate->SlatePrepass(1.0f);
			return Row->GetDesiredSize().X;
		};

		TestTrue(*FString::Printf(TEXT("%s: a destination is set"), *Theme), Radar->SubmitCoordinatesInput(TEXT("42.1N, 33.6E")));
		const float ClosedWidth = RowWidth();
		Radar->ToggleCoordinatesInput();
		TestTrue(*FString::Printf(TEXT("%s: the pin opens the box"), *Theme), Radar->IsCoordinatesInputOpen());
		const float OpenWidth = RowWidth();
		TestTrue(*FString::Printf(TEXT("%s: the row and the box were measured"), *Theme),
			ClosedWidth > 100.0f && Field->GetDesiredSize().Y > 20.0f);
		TestEqual(*FString::Printf(TEXT("%s: opening the box keeps the row's width"), *Theme), OpenWidth, ClosedWidth, 0.01f);
		const auto Fits = [this, &Theme, &RowWidth, Field, Frame](const TCHAR* What)
		{
			RowWidth();
			const FVector2D Needs = Field->GetDesiredSize();
			const FVector2D Has = Frame->GetDesiredSize();
			TestTrue(*FString::Printf(TEXT("%s: %s fits the box (needs %.1f x %.1f, has %.1f x %.1f)"), *Theme, What,
				Needs.X, Needs.Y, Has.X, Has.Y), Needs.X <= Has.X + 0.01f && Needs.Y <= Has.Y + 0.01f);
		};
		Fits(TEXT("the destination"));
		Radar->CloseCoordinatesInput();

		// A destination whose plate reads the same but which the box holds to more places: fitted while closed.
		Domain->SetDestination(AcCompassNavigation::MakeOutdoor(42.100001, 33.600001));
		const float PreciseClosedWidth = RowWidth();
		Radar->ToggleCoordinatesInput();
		TestEqual(*FString::Printf(TEXT("%s: opening over a finer destination keeps the row's width"), *Theme),
			static_cast<float>(RowWidth()), PreciseClosedWidth, 0.01f);
		Fits(TEXT("a finer destination"));
		Radar->CloseCoordinatesInput();

		// The longest destination the box opens holding: six decimals each way.
		TestTrue(*FString::Printf(TEXT("%s: a long destination is set"), *Theme),
			Radar->SubmitCoordinatesInput(TEXT("42.123456N, 101.654321W")));
		const float LongClosedWidth = RowWidth();
		Radar->ToggleCoordinatesInput();
		TestEqual(*FString::Printf(TEXT("%s: opening over a long destination keeps the row's width"), *Theme),
			static_cast<float>(RowWidth()), LongClosedWidth, 0.01f);
		Fits(TEXT("a long destination"));

		// Cleared from beside the box: the closed row goes back to the example's width, so reopening it moves nothing.
		UAcUiButton* ClearButton = Radar->GetClearDestinationButtonForDiagnostics();
		if (TestNotNull(*FString::Printf(TEXT("%s: the clear control is built"), *Theme), ClearButton))
		{
			ClearButton->OnPayloadClicked().Broadcast(*ClearButton, FAcUiPayload());
		}
		TestFalse(*FString::Printf(TEXT("%s: the clear control closes the box"), *Theme), Radar->IsCoordinatesInputOpen());
		const float ClearedClosedWidth = RowWidth();
		Radar->ToggleCoordinatesInput();
		TestEqual(*FString::Printf(TEXT("%s: reopening after a clear keeps the row's width"), *Theme),
			static_cast<float>(RowWidth()), ClearedClosedWidth, 0.01f);
		Fits(TEXT("the example"));
	}
	return true;
}

// Settings > Controls lists Toggle Remote Arrow, a rebindable interface key, unbound until the player binds it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcRemoteArrowKeyTest,
	"Mattekar.UI.Radar.RemoteArrow.ToggleKey",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcRemoteArrowKeyTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	const FName Action(TEXT("ui.remote_arrow_toggle"));
	const FAcInputActionDefinition* Definition = AcInputActionCatalog::Find(Action);
	TestTrue(TEXT("a rebindable interface action"), Definition && Definition->bRebindable &&
		Definition->Context == EAcInputContext::Ui && Definition->Category == EAcInputCategory::Interface);
	TestTrue(TEXT("named Toggle Remote Arrow"), Definition && Definition->DisplayName.ToString() == TEXT("Toggle Remote Arrow"));
	FAcInputBindingSet Bindings;
	Bindings.ResetToDefaults();
	TestFalse(TEXT("unbound by default"), Bindings.Entries.ContainsByPredicate([Action](const FAcInputBindingEntry& Entry)
	{
		return Entry.ActionId == Action && Entry.Chord.IsValid();
	}));
	return true;
}

#endif
