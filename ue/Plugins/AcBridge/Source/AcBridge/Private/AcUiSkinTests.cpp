#include "AcUiSkin.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcUiPresentation.h"
#include "AcUiTheme.h"

#include "HAL/IConsoleManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

static const TCHAR* const GAcUiSkinTestJson = TEXT(R"({
	"schema": "mattekar.ui.skin", "version": 1, "name": "test",
	"assetRoot": "/Game/Test", "texturePrefix": "T_Test_", "texelsPerUnit": 1.6,
	"pieces": [
		{"name": "button_red", "family": "button_red", "state": "ready", "draw": "nine-slice", "size": [230, 90], "pad": 12, "margins": [32, 29, 32, 29]},
		{"name": "button_red_pressed", "family": "button_red", "state": "pressed", "draw": "nine-slice", "size": [230, 90], "pad": 12, "margins": [32, 29, 32, 29]},
		{"name": "gem_off", "family": "gem", "state": "off", "draw": "whole", "size": [106, 106], "pad": 14},
		{"name": "gem_on", "family": "gem", "state": "on", "draw": "whole", "size": [106, 106], "pad": 14},
		{"name": "frame_thin", "family": "frame_thin", "state": null, "draw": "nine-slice", "size": [358, 358], "pad": 8, "margins": [70, 70, 70, 70]},
		{"name": "edge", "draw": "tile-x", "display": [96, 5]},
		{"name": "broken", "draw": "sideways", "size": [1, 1]}
	]
})");

// #8689: a skin file parses into pieces found by family and state, a missing state falling back to its nearest kin and
// then the family's resting picture, and a missing family to nothing (so a caller keeps its own drawing).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcUiSkinResolveTest, "Mattekar.UI.Theme.Skin.Resolve",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcUiSkinResolveTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace AcUiSkin;
	FSkinSpec Skin;
	FString Error;
	AddExpectedError(TEXT("unknown draw"), EAutomationExpectedErrorFlags::Contains, 1);
	if (!TestTrue(TEXT("the document parses"), Parse(GAcUiSkinTestJson, Skin, Error)))
	{
		AddError(Error);
		return false;
	}
	TestEqual(TEXT("a piece with an unknown draw is skipped"), Skin.Pieces.Num(), 6);
	const auto NameOf = [&Skin](FName Family, FName State)
	{
		const FPieceSpec* Spec = Resolve(Skin, Family, State);
		return Spec ? Spec->Name.ToString() : FString(TEXT("<none>"));
	};
	TestEqual(TEXT("an exact state"), NameOf(TEXT("button_red"), TEXT("pressed")), FString(TEXT("button_red_pressed")));
	TestEqual(TEXT("held finds pressed"), NameOf(TEXT("button_red"), TEXT("held")), FString(TEXT("button_red_pressed")));
	TestEqual(TEXT("a missing hover rests on ready"), NameOf(TEXT("button_red"), TEXT("hover")), FString(TEXT("button_red")));
	TestEqual(TEXT("no state asks for the resting picture"), NameOf(TEXT("button_red"), NAME_None), FString(TEXT("button_red")));
	TestEqual(TEXT("a lit hover falls back to lit"), NameOf(TEXT("gem"), TEXT("on_hover")), FString(TEXT("gem_on")));
	TestEqual(TEXT("an unlit hover to unlit"), NameOf(TEXT("gem"), TEXT("off_held")), FString(TEXT("gem_off")));
	TestEqual(TEXT("a disabled lit picture to lit"), NameOf(TEXT("gem"), TEXT("disabled_on")), FString(TEXT("gem_on")));
	TestEqual(TEXT("a family's default is off when it has no ready"), NameOf(TEXT("gem"), TEXT("hover")), FString(TEXT("gem_off")));
	TestEqual(TEXT("a family without states takes any state"), NameOf(TEXT("frame_thin"), TEXT("hover")), FString(TEXT("frame_thin")));
	TestEqual(TEXT("a missing family is nothing"), NameOf(TEXT("tab"), TEXT("ready")), FString(TEXT("<none>")));

	FSkinSpec NotASkin;
	TestFalse(TEXT("another schema is refused"), Parse(TEXT(R"({"schema": "mattekar.ui.theme"})"), NotASkin, Error));
	return true;
}

// #8689: a piece's brush draws at its texels over the skin's density, its nine-slice margins as fractions of that, and
// its glow padding overhangs its box: the box is the display size less the pad on every side.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcUiSkinBrushTest, "Mattekar.UI.Theme.Skin.Brush",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcUiSkinBrushTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace AcUiSkin;
	FSkinSpec Skin;
	FString Error;
	AddExpectedError(TEXT("unknown draw"), EAutomationExpectedErrorFlags::Contains, 1);
	if (!Parse(GAcUiSkinTestJson, Skin, Error))
	{
		AddError(Error);
		return false;
	}
	FPiece Frame;
	MakeBrush(Skin, *Resolve(Skin, TEXT("frame_thin"), NAME_None), Frame.Brush);
	Frame.Pad = Resolve(Skin, TEXT("frame_thin"), NAME_None)->Pad;
	TestEqual(TEXT("a nine-slice draws as a box"), Frame.Brush.DrawAs.GetValue(), ESlateBrushDrawType::Box);
	TestTrue(TEXT("at its texels over the density"), Frame.Brush.ImageSize.Equals(FVector2D(358.0 / 1.6, 358.0 / 1.6)));
	TestTrue(TEXT("its margins a fraction of its texels"), FMath::IsNearlyEqual(Frame.Brush.Margin.Left, 70.0f / 358.0f));
	TestTrue(TEXT("its box is less the pad each side"), Frame.GetBoxSize().Equals(FVector2D(358.0 / 1.6 - 16.0, 358.0 / 1.6 - 16.0)));
	FSlateBrush Edge;
	MakeBrush(Skin, *Resolve(Skin, TEXT("edge"), NAME_None), Edge);
	TestEqual(TEXT("a tile-x repeats across"), Edge.Tiling.GetValue(), ESlateBrushTileType::Horizontal);
	TestTrue(TEXT("at the display size the file gives"), Edge.ImageSize.Equals(FVector2D(96.0, 5.0)));
	return true;
}

// #8689: the skin follows the theme: Mattekar's has none, so nothing is found and the kit draws; Classic's names its own,
// and the developer switch (ac.Ui.Skin) puts ACUI's art under any theme. ACUI's frame piece carries its glow padding.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcUiSkinActiveTest, "Mattekar.UI.Theme.Skin.Active",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcUiSkinActiveTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	IConsoleVariable* SkinVariable = IConsoleManager::Get().FindConsoleVariable(TEXT("ac.Ui.Skin"));
	if (!TestNotNull(TEXT("the skin switch exists"), SkinVariable))
	{
		return false;
	}
	const FString SkinBefore = SkinVariable->GetString();
	const TOptional<EAcUiStyle> OverrideBefore = AcUiPresentation::GetUiStyleOverride();
	ON_SCOPE_EXIT
	{
		SkinVariable->Set(*SkinBefore, ECVF_SetByConsole);
		AcUiPresentation::SetUiStyleOverride(OverrideBefore);
		AcUiTheme::Reload();
	};
	SkinVariable->Set(TEXT(""), ECVF_SetByConsole);
	AcUiPresentation::SetUiStyleOverride(EAcUiStyle::Mattekar);
	AcUiTheme::Reload();
	TestTrue(TEXT("Mattekar's theme has no skin"), AcUiSkin::GetActiveSkin().IsNone());
	TestNull(TEXT("so nothing is found"), AcUiSkin::Find(TEXT("frame_thin")));

	AcUiPresentation::SetUiStyleOverride(EAcUiStyle::Classic);
	AcUiTheme::Reload();
	TestEqual(TEXT("Classic's theme names its skin"), AcUiSkin::GetActiveSkin(), FName(TEXT("classic")));
	TestNull(TEXT("a skin without the family finds nothing"), AcUiSkin::Find(TEXT("frame_thin")));
	TestNull(TEXT("an unknown skin finds nothing"), AcUiSkin::FindIn(TEXT("no_such_skin"), TEXT("frame_thin")));

	if (IConsoleVariable* AcuiSwitch = IConsoleManager::Get().FindConsoleVariable(TEXT("ac.Ui.Acui")))
	{
		const int32 SwitchBefore = AcuiSwitch->GetInt();
		AcuiSwitch->Set(1, ECVF_SetByConsole);
		AcUiPresentation::SetUiStyleOverride(EAcUiStyle::Acui);
		AcUiTheme::Reload();
		TestEqual(TEXT("ACUI's theme names its skin"), AcUiSkin::GetActiveSkin(), FName(TEXT("acui")));
		AcuiSwitch->Set(SwitchBefore, ECVF_SetByConsole);
		AcUiPresentation::SetUiStyleOverride(EAcUiStyle::Classic);
		AcUiTheme::Reload();
	}
	else
	{
		AddError(TEXT("the ACUI switch (ac.Ui.Acui) exists"));
	}

	SkinVariable->Set(TEXT("acui"), ECVF_SetByConsole);
	TestEqual(TEXT("the switch wins over the theme"), AcUiSkin::GetActiveSkin(), FName(TEXT("acui")));
	const AcUiSkin::FPiece* Frame = AcUiSkin::Find(TEXT("frame_thin"));
	if (!Frame)
	{
		AddWarning(TEXT("ACUI's kit is not imported here: its piece checks are skipped"));
		return true;
	}
	TestEqual(TEXT("ACUI's frame overhangs its box by its glow padding"), Frame->Pad, 8.0f);
	TestNotNull(TEXT("a state ACUI lacks rests on its ready picture"), AcUiSkin::Find(TEXT("button_red_low"), TEXT("disabled")));
	SkinVariable->Set(TEXT("none"), ECVF_SetByConsole);
	TestTrue(TEXT("none turns the skin off"), AcUiSkin::GetActiveSkin().IsNone());
	return true;
}

#endif
