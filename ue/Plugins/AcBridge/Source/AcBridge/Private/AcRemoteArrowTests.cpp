#include "AcRemoteArrowDomain.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcCompassArrow.h"
#include "AcCompassNavigation.h"
#include "AcEditHudWidget.h"
#include "AcLayoutProfileStore.h"
#include "AcLocalSettingsScope.h"
#include "AcRadar.h"
#include "AcRadarAcui.h"
#include "AcRadarDomain.h"
#include "AcRemoteArrowWidget.h"
#include "AcUiHudZones.h"
#include "AcUiPanelRegistry.h"
#include "AcUiWindowManager.h"
#include "AcUiZBands.h"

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
	const FString Root = FPaths::Combine(FPaths::AutomationTransientDir(), TEXT("RemoteArrow"),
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

#endif
