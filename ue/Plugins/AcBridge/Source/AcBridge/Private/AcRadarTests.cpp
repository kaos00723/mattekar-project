#include "AcRadarSurface.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcRadarAcui.h"
#include "AcRadarRetailLayout.h"
#include "AcRadarRetailSurface.h"
#include "AcRadar.h"
#include "AcOriginalViewUiAppearance.h"
#include "AcTextStyle.h"
#include "AcUiModel.h"
#include "AcUiPresentation.h"
#include "AcUiTheme.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/World.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/IConsoleManager.h"
#include "Input/Events.h"
#include "Input/HittestGrid.h"
#include "InputCoreTypes.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/WidgetStyle.h"
#include "Types/PaintArgs.h"
#include "Widgets/SVirtualWindow.h"

namespace
{
	class FAcRadarButtonTestWindow final : public IAcOriginalViewRetailWindow
	{
	public:
		FAcRadarButtonTestWindow() { Brush.ImageSize = FVector2D(120.0, 138.0); }
		void SetMeterValue(uint32, float) override {}
		void SetText(uint32, const FString&) override {}
		void SetState(uint32, uint32) override {}
		void SetVisible(uint32, bool) override {}
		const FSlateBrush& GetBrush() override { return Brush; }
		bool FindElementRect(uint32 ElementId, FIntRect& OutRect) const override
		{
			if (ElementId != AcRadarRetail::LockButton)
			{
				return false;
			}
			OutRect = FIntRect(6, 6, 33, 33);
			return true;
		}
	private:
		FSlateBrush Brush;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcRadarRetailRepeatPressTest,
	"Mattekar.UI.Radar.OriginalView.FixedPositionRepeatPress",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcRadarRetailRepeatPressTest::RunTest(const FString&)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	UAcRadarWidget* Owner = NewObject<UAcRadarWidget>(World);
	UAcRadarRetailSurface* Surface = NewObject<UAcRadarRetailSurface>(World);
	Surface->Initialize();
	const TSharedRef<SWidget> Slate = Surface->TakeWidget();
	Surface->Bind(*Owner, MakeShared<FAcRadarButtonTestWindow>());
	Surface->Present(FAcUiRadarState{});
	Surface->SyncHostedLockButton(true);
	ON_SCOPE_EXIT { Surface->SyncHostedLockButton(false); };
	const FVector2D Size(120.0, 138.0);
	const TSharedRef<SVirtualWindow> Window = SNew(SVirtualWindow).Size(Size);
	Window->SetContent(Slate);
	Window->SlatePrepass(1.0f);
	FHittestGrid Grid;
	Grid.SetHittestArea(FVector2D::ZeroVector, Size);
	FSlateWindowElementList Elements(Window);
	const FPaintArgs Paint(nullptr, Grid, FVector2D::ZeroVector, FApp::GetCurrentTime(), FApp::GetDeltaTime());
	Window->Paint(Paint, FGeometry::MakeRoot(Size, FSlateLayoutTransform()), FSlateRect(FVector2D::ZeroVector, Size),
		Elements, 0, FWidgetStyle(), true);
	const FGeometry Geometry = Surface->GetCachedGeometry();
	if (!TestTrue(TEXT("The lock has a real laid-out hit area"),
		Surface->LockHandle->GetCachedGeometry().GetLocalSize().Equals(FVector2D(27.0, 27.0))))
	{
		return false;
	}
	const FVector2D Point = Surface->LockHandle->GetCachedGeometry().LocalToAbsolute(FVector2D(10.0, 10.0));
	const FPointerEvent Down(0, Point, Point, {EKeys::LeftMouseButton}, EKeys::LeftMouseButton, 0.0f, FModifierKeysState());
	const FPointerEvent Up(0, Point, Point, {}, EKeys::LeftMouseButton, 0.0f, FModifierKeysState());
	TestTrue(TEXT("The ordinary press captures the lock button"),
		Slate->OnMouseButtonDown(Geometry, Down).GetMouseCaptor() == Slate && Surface->bLockPressed);
	TestTrue(TEXT("The ordinary release ends capture"), Slate->OnMouseButtonUp(Geometry, Up).ShouldReleaseMouse());
	TestFalse(TEXT("The first release clears the pending lock press"), Surface->bLockPressed);
	TestTrue(TEXT("The second stationary press arms the same lock and captures"),
		Slate->OnMouseButtonDoubleClick(Geometry, Down).GetMouseCaptor() == Slate && Surface->bLockPressed);
	TestTrue(TEXT("The second release ends capture"), Slate->OnMouseButtonUp(Geometry, Up).ShouldReleaseMouse());
	TestFalse(TEXT("The second release clears the pending lock press"), Surface->bLockPressed);
	Slate->OnMouseButtonDoubleClick(Geometry, Down);
	Slate->OnMouseCaptureLost(FCaptureLostEvent(0, 0));
	TestFalse(TEXT("Losing capture cancels a repeated press"), Surface->bLockPressed);
	TestFalse(TEXT("A later release cannot complete the canceled press"),
		Slate->OnMouseButtonUp(Geometry, Up).IsEventHandled());
	Slate->OnMouseButtonDown(Geometry, Down);
	const FVector2D Outside = Point + FVector2D(80.0, 80.0);
	const FPointerEvent OutsideUp(0, Outside, Outside, {}, EKeys::LeftMouseButton, 0.0f, FModifierKeysState());
	TestTrue(TEXT("Releasing outside still ends capture"),
		Slate->OnMouseButtonUp(Geometry, OutsideUp).ShouldReleaseMouse());
	TestFalse(TEXT("Releasing outside leaves no pending press"), Surface->bLockPressed);
	return true;
}

// #2565: the radar's hover label holds the hovered contact's name inside its plate, with the padding on
// every side, at every Text Scale and UI Scale, long names included, and the plate stays on the radar.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcRadarHoverLabelContainsNameTest,
	"Mattekar.UI.Radar.HoverLabelContainsName",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcRadarHoverLabelContainsNameTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	if (!FApp::CanEverRender() || !FSlateApplication::IsInitialized())
	{
		AddWarning(TEXT("Measuring the label requires a Slate renderer."));
		return true;
	}
	const TOptional<float> PriorScale = AcUiPresentation::GetTextScaleOverride();
	ON_SCOPE_EXIT { AcUiPresentation::SetTextScaleOverride(PriorScale); };
	const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	const FVector2f Surface(280.0f, 280.0f);
	const TCHAR* Names[] = {
		TEXT("Drudge"),
		TEXT("Nu Sha the Weaponsmith"),
		TEXT("Aun Tarahohn the Exalted Archmage of the Northern Wastes"),
	};
	for (const float TextScale : {1.0f, 1.5f})
	{
		AcUiPresentation::SetTextScaleOverride(TextScale);
		for (const float LayoutScale : {1.0f, 1.25f})
		{
			for (const TCHAR* Name : Names)
			{
				const FAcRadarHoverLabel Label = UAcRadarSurface::LayoutHoverLabel(Name, Surface, LayoutScale);
				// The text as Slate draws it at this layout scale, back in local units.
				const FVector2f Text = FVector2f(Measure->Measure(Label.Text, Label.Font, LayoutScale)) / LayoutScale;
				const FVector2f PlateMin = Label.PlatePosition;
				const FVector2f PlateMax = Label.PlatePosition + Label.PlateSize;
				const FVector2f TextMin = Label.TextPosition;
				const FVector2f TextMax = Label.TextPosition + Text;
				const FString Case = FString::Printf(TEXT("'%s' at Text Scale %.2f, layout %.2f: text %.1f..%.1f x %.1f..%.1f,")
					TEXT(" plate %.1f..%.1f x %.1f..%.1f"), Name, TextScale, LayoutScale, TextMin.X, TextMax.X, TextMin.Y,
					TextMax.Y, PlateMin.X, PlateMax.X, PlateMin.Y, PlateMax.Y);
				constexpr float Tolerance = 0.01f;
				TestTrue(TEXT("the plate holds the text and its padding: ") + Case,
					TextMin.X - PlateMin.X >= FAcRadarHoverLabel::PaddingX - Tolerance &&
					PlateMax.X - TextMax.X >= FAcRadarHoverLabel::PaddingX - Tolerance &&
					TextMin.Y - PlateMin.Y >= FAcRadarHoverLabel::PaddingY - Tolerance &&
					PlateMax.Y - TextMax.Y >= FAcRadarHoverLabel::PaddingY - Tolerance);
				TestTrue(TEXT("the plate stays on the radar, in its lower half: ") + Case,
					PlateMin.X >= 0.0f && PlateMax.X <= Surface.X && PlateMin.Y >= Surface.Y * 0.5f &&
					PlateMax.Y <= Surface.Y);
				if (FCString::Strlen(Name) < 30)
				{
					TestEqual(TEXT("a name that fits reads whole: ") + Case, Label.Text, FString(Name));
				}
				else
				{
					TestTrue(TEXT("a name too long for the radar ends in an ellipsis: ") + Case,
						Label.Text.EndsWith(TEXT("...")) && Label.Text.Len() > 10);
				}
			}
		}
	}
	return true;
}

// #5142: retail's coordinates line under the radar.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcRadarRetailCoordinatesTest,
	"Mattekar.UI.Radar.OriginalView.RetailCoordinates",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcRadarRetailCoordinatesTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	TestEqual(TEXT("north and east"), AcRadarRetail::FormatCoordinates(33.6f, 42.1f), FString(TEXT("42.1N,33.6E")));
	TestEqual(TEXT("south and west"), AcRadarRetail::FormatCoordinates(-101.9f, -0.5f), FString(TEXT("0.5S,101.9W")));
	TestEqual(TEXT("exactly zero has no letter"), AcRadarRetail::FormatCoordinates(0.0f, 12.3f), FString(TEXT("12.3N,0.0")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcRadarBlackFogContactsTest,
	"Mattekar.UI.Radar.BlackFogContacts",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcRadarBlackFogContactsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FAcUiRadarState Radar;
	FAcUiRadarContact& Contact = Radar.Contacts.AddDefaulted_GetRef();
	Contact.ObjectIid = 0x80000002;
	const auto CheckVisible = [&]()
	{
		const TConstArrayView<FAcUiRadarContact> Visible = Radar.GetVisibleContacts();
		if (TestEqual(TEXT("Clear radar has one drawable and selectable contact"), Visible.Num(), 1))
		{
			TestEqual(TEXT("The visible blip keeps its object ID"), Visible[0].ObjectIid, Contact.ObjectIid);
		}
	};
	CheckVisible();
	Radar.bBlankBlips = true;
	TestTrue(TEXT("Black fog removes both drawable and selectable contacts"), Radar.GetVisibleContacts().IsEmpty());
	Radar.bBlankBlips = false;
	CheckVisible();
	return true;
}

// #8689: under gvbz's ACUI theme, the radar draws the vector Compass ring, graduations, green
// cardinal letters, gold arrow, and 132x28 coordinates plate from theme tokens; Mattekar and
// Classic stay off this path and restore their own chrome cleanly on theme switch.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcRadarAcuiCompassTest,
	"Mattekar.UI.Radar.Acui.CompassGeometryAndTokens",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcRadarAcuiCompassTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	IConsoleVariable* SkinVariable = IConsoleManager::Get().FindConsoleVariable(TEXT("ac.Ui.Skin"));
	IConsoleVariable* StyleVariable = IConsoleManager::Get().FindConsoleVariable(TEXT("ac.Ui.Style"));
	IConsoleVariable* AcuiVariable = IConsoleManager::Get().FindConsoleVariable(TEXT("ac.Ui.Acui"));
	const FString SkinBefore = SkinVariable ? SkinVariable->GetString() : FString();
	const int32 StyleBefore = StyleVariable ? StyleVariable->GetInt() : -1;
	const int32 AcuiBefore = AcuiVariable ? AcuiVariable->GetInt() : -1;
	const TOptional<EAcUiStyle> StyleOverrideBefore = AcUiPresentation::GetUiStyleOverride();
	const TOptional<float> TextScaleBefore = AcUiPresentation::GetTextScaleOverride();
	const TOptional<bool> HighContrastBefore = AcUiPresentation::GetHighContrastOverride();
	ON_SCOPE_EXIT
	{
		if (SkinVariable)
		{
			SkinVariable->Set(*SkinBefore, ECVF_SetByConsole);
		}
		if (StyleVariable)
		{
			StyleVariable->Set(StyleBefore, ECVF_SetByConsole);
		}
		if (AcuiVariable)
		{
			AcuiVariable->Set(AcuiBefore, ECVF_SetByConsole);
		}
		AcUiPresentation::SetUiStyleOverride(StyleOverrideBefore);
		AcUiPresentation::SetTextScaleOverride(TextScaleBefore);
		AcUiPresentation::SetHighContrastOverride(HighContrastBefore);
		AcUiTheme::Reload();
	};

	if (SkinVariable)
	{
		SkinVariable->Set(TEXT(""), ECVF_SetByConsole);
	}
	if (StyleVariable)
	{
		StyleVariable->Set(-1, ECVF_SetByConsole);
	}
	if (AcuiVariable)
	{
		AcuiVariable->Set(1, ECVF_SetByConsole);
	}
	AcUiPresentation::SetTextScaleOverride(1.0f);
	AcUiPresentation::SetHighContrastOverride(false);

	// Theme activation gate: ACUI only, never Mattekar or Classic.
	AcUiPresentation::SetUiStyleOverride(EAcUiStyle::Mattekar);
	AcUiTheme::Reload();
	TestFalse(TEXT("Mattekar does not activate ACUI compass"), AcRadarAcui::IsActive());

	AcUiPresentation::SetUiStyleOverride(EAcUiStyle::Classic);
	AcUiTheme::Reload();
	TestFalse(TEXT("Classic does not activate ACUI compass"), AcRadarAcui::IsActive());

	AcUiPresentation::SetUiStyleOverride(EAcUiStyle::Acui);
	AcUiTheme::Reload();
	TestTrue(TEXT("ACUI activates vector compass"), AcRadarAcui::IsActive());
	TestEqual(TEXT("ACUI's size.compassRing is the ring's first size"), AcRadarAcui::RingDiameter(),
		AcRadarAcui::RingDesiredSize, 0.01f);

	// Ring band, reserved HUD height (273 + 15 + 28 = 316), and warm translucent disc token.
	const FVector2f SurfaceSize(AcRadarAcui::RingDesiredSize, AcRadarAcui::RingDesiredSize);
	const float Outer = AcRadarAcui::OuterRadius(SurfaceSize);
	const float Inner = AcRadarAcui::InnerRadius(SurfaceSize);
	const float Contacts = AcRadarAcui::ContactRadius(SurfaceSize);
	TestEqual(TEXT("ring band width is 15"), Outer - Inner, 15.0f, 0.001f);
	TestTrue(TEXT("contacts stay inside the inner disc"), Contacts > 100.0f && Contacts < Inner);
	TestEqual(TEXT("ACUI stack matches 316 HUD reserve"),
		AcRadarAcui::RingDesiredSize + AcRadarAcui::PlateTopGap + AcRadarAcui::PlateMinHeight, 316.0f, 0.01f);
	const FLinearColor AcuiDisc = AcUiTheme::Get().Get(TEXT("radar.discFill"), false);
	const FLinearColor AcuiBackdrop = AcUiTheme::Get().Get(TEXT("color.backdrop"), false);
	TestEqual(TEXT("ACUI discFill matches active ground backdrop RGB"), AcuiDisc.ToFColor(true).WithAlpha(255),
		AcuiBackdrop.ToFColor(true).WithAlpha(255));
	TestEqual(TEXT("ACUI discFill matches Mattekar 0.92 translucency"), AcuiDisc.A, 0.92f, 0.01f);

	// Graduation distribution: 68 ticks total, none at N/E/S/W.
	int32 Count45 = 0;
	int32 Count15 = 0;
	int32 Count5 = 0;
	for (int32 Deg = 0; Deg < 360; ++Deg)
	{
		float Len = 0.0f;
		float Width = 0.0f;
		const bool bDrawn = AcRadarAcui::GetGraduationTick(Deg, Len, Width);
		if (Deg % 90 == 0 || Deg % 5 != 0)
		{
			TestFalse(FString::Printf(TEXT("no graduation at %d deg"), Deg), bDrawn);
		}
		else if (Deg % 90 == 45)
		{
			TestTrue(TEXT("intercardinal tick drawn"), bDrawn);
			TestEqual(TEXT("intercardinal length 8.0"), Len, 8.0f, 0.001f);
			TestEqual(TEXT("intercardinal width 1.8"), Width, 1.8f, 0.001f);
			++Count45;
		}
		else if (Deg % 15 == 0)
		{
			TestTrue(TEXT("15-deg tick drawn"), bDrawn);
			TestEqual(TEXT("15-deg length 5.5"), Len, 5.5f, 0.001f);
			TestEqual(TEXT("15-deg width 1.4"), Width, 1.4f, 0.001f);
			++Count15;
		}
		else
		{
			TestTrue(TEXT("5-deg tick drawn"), bDrawn);
			TestEqual(TEXT("5-deg length 3.2"), Len, 3.2f, 0.001f);
			TestEqual(TEXT("5-deg width 1.1"), Width, 1.1f, 0.001f);
			++Count5;
		}
	}
	TestEqual(TEXT("4 intercardinal graduations"), Count45, 4);
	TestEqual(TEXT("16 15-degree graduations"), Count15, 16);
	TestEqual(TEXT("48 5-degree graduations"), Count5, 48);

	// Coordinates formatting: two decimals outdoors, "Dungeon" indoors.
	TestEqual(TEXT("ACUI outdoors NE"), AcRadarAcui::FormatCoordinates(true, 33.6f, 42.1f), FString(TEXT("42.10N, 33.60E")));
	TestEqual(TEXT("ACUI outdoors SW"), AcRadarAcui::FormatCoordinates(true, -101.95f, -0.5f), FString(TEXT("0.50S, 101.95W")));
	TestEqual(TEXT("ACUI indoors"), AcRadarAcui::FormatCoordinates(false, 0.0f, 0.0f), FString(TEXT("Dungeon")));

	// Live widget chrome switches cleanly between ACUI and Mattekar.
	if (FApp::CanEverRender() && FSlateApplication::IsInitialized())
	{
		UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
		ON_SCOPE_EXIT { World->DestroyWorld(false); };
		UAcRadarWidget* Radar = NewObject<UAcRadarWidget>(World);
		Radar->Initialize();
		const TSharedRef<SWidget> Slate = Radar->TakeWidget();
		ON_SCOPE_EXIT { Radar->ReleaseSlateResources(true); };

		const USizeBox* SurfaceFrame = Cast<USizeBox>(Radar->WidgetTree->FindWidget(TEXT("RadarSurfaceFrame")));
		const USizeBox* PlateFrame = Cast<USizeBox>(Radar->WidgetTree->FindWidget(TEXT("RadarCoordinatesPlateFrame")));
		const UBorder* PlateInner = Cast<UBorder>(Radar->WidgetTree->FindWidget(TEXT("RadarCoordinatesPlate")));
		const UTextBlock* CoordText = Cast<UTextBlock>(Radar->WidgetTree->FindWidget(TEXT("RadarCoordinates")));
		// #8743: the plates stand in the navigation row; the gap above the plate is that row's slot.
		const UWidget* NavigationRow = Radar->WidgetTree->FindWidget(TEXT("RadarNavigationRow"));
		const UVerticalBoxSlot* CoordSlot = NavigationRow ? Cast<UVerticalBoxSlot>(NavigationRow->Slot) : nullptr;
		if (TestTrue(TEXT("coordinates plate widgets exist"),
			SurfaceFrame && PlateFrame && PlateInner && CoordText && CoordSlot))
		{
			TestEqual(TEXT("ACUI surface width 273"), SurfaceFrame->GetWidthOverride(), 273.0f, 0.01f);
			TestEqual(TEXT("ACUI surface height 273"), SurfaceFrame->GetHeightOverride(), 273.0f, 0.01f);
			TestEqual(TEXT("ACUI plate min width 132"), PlateFrame->GetMinDesiredWidth(), 132.0f, 0.01f);
			TestEqual(TEXT("ACUI plate min height 28"), PlateFrame->GetMinDesiredHeight(), 28.0f, 0.01f);
			TestEqual(TEXT("ACUI plate top gap 15"), CoordSlot->GetPadding().Top, 15.0f, 0.01f);
			TestEqual(TEXT("ACUI plate font bold"), CoordText->GetFont().TypefaceFontName, FName(TEXT("Bold")));
			TestEqual(TEXT("ACUI plate font 11.25pt (15px)"), CoordText->GetFont().Size, 11.25f, 0.01f);
			TestEqual(TEXT("ACUI plate text color #F9F9F3"),
				CoordText->GetColorAndOpacity().GetSpecifiedColor().ToFColor(true), FColor(0xF9, 0xF9, 0xF3));
			TestEqual(TEXT("ACUI plate fill #020203"),
				PlateInner->Background.TintColor.GetSpecifiedColor().ToFColor(true), FColor(0x02, 0x02, 0x03));
			TestEqual(TEXT("ACUI plate border thin_line #907854"),
				PlateInner->Background.OutlineSettings.Color.GetSpecifiedColor().ToFColor(true),
				FColor(0x90, 0x78, 0x54));

			// Switch back to Mattekar and verify exact restoration.
			AcUiPresentation::SetUiStyleOverride(EAcUiStyle::Mattekar);
			AcUiTheme::Reload();
			TestEqual(TEXT("Mattekar restores surface width 280"), SurfaceFrame->GetWidthOverride(), 280.0f, 0.01f);
			TestEqual(TEXT("Mattekar restores surface height 280"), SurfaceFrame->GetHeightOverride(), 280.0f, 0.01f);
			TestEqual(TEXT("Mattekar restores slot gap 5"), CoordSlot->GetPadding().Top, 5.0f, 0.01f);
			TestEqual(TEXT("Mattekar restores no plate brush"), PlateInner->Background.DrawAs.GetValue(),
				ESlateBrushDrawType::NoDrawType);
			TestEqual(TEXT("Mattekar restores accent text color"),
				CoordText->GetColorAndOpacity().GetSpecifiedColor().ToFColor(true),
				AcTextStyle::Accent().ToFColor(true));
		}

		// Paint the radar surface under ACUI to verify zero paint errors.
		AcUiPresentation::SetUiStyleOverride(EAcUiStyle::Acui);
		AcUiTheme::Reload();
		const FVector2D WindowSize(280.0, 324.0);
		const TSharedRef<SVirtualWindow> Window = SNew(SVirtualWindow).Size(WindowSize);
		Window->SetContent(Slate);
		Window->SlatePrepass(1.0f);
		FHittestGrid Grid;
		Grid.SetHittestArea(FVector2D::ZeroVector, WindowSize);
		FSlateWindowElementList Elements(Window);
		const FPaintArgs Paint(nullptr, Grid, FVector2D::ZeroVector, FApp::GetCurrentTime(), FApp::GetDeltaTime());
		Window->Paint(Paint, FGeometry::MakeRoot(WindowSize, FSlateLayoutTransform()),
			FSlateRect(FVector2D::ZeroVector, WindowSize), Elements, 0, FWidgetStyle(), true);
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
