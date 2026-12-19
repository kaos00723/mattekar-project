#include "AcUiSkin.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcUiPresentation.h"
#include "AcUiTheme.h"

#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "HAL/IConsoleManager.h"
#include "Layout/Geometry.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Rendering/DrawElements.h"
#include "RenderingThread.h"
#include "Slate/WidgetRenderer.h"
#include "Styling/CoreStyle.h"
#include "TextureResource.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SVirtualWindow.h"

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

namespace
{
	class SDarkSampleWidget final : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SDarkSampleWidget) {}
			SLATE_ARGUMENT(AcUiSkin::FPiece, SamplePiece)
			SLATE_ARGUMENT(ESlateDrawEffect, DrawEffect)
			SLATE_ARGUMENT(FLinearColor, Tint)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs)
		{
			SamplePiece = InArgs._SamplePiece;
			SampleEffect = InArgs._DrawEffect;
			SampleTint = InArgs._Tint;
		}

		FVector2D ComputeDesiredSize(float) const override
		{
			return FVector2D(16.0, 16.0);
		}

		int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&,
			FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle&, bool) const override
		{
			AcUiSkin::Draw(SamplePiece, OutDrawElements, LayerId, Geometry, FVector2f::ZeroVector,
				FVector2f(Geometry.GetLocalSize()), SampleEffect, SampleTint);
			return LayerId;
		}

	private:
		AcUiSkin::FPiece SamplePiece;
		ESlateDrawEffect SampleEffect = ESlateDrawEffect::None;
		FLinearColor SampleTint = FLinearColor::White;
	};
}

// #8689: a skin marked premultiplied draws with PreMultipliedAlpha, folds DisabledEffect into alpha + sRGB-scaled RGB
// so disabled pieces fade instead of adding, and leaves non-premultiplied skins (Classic) untouched.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcUiSkinPremultipliedDrawTest, "Mattekar.UI.Theme.Skin.PremultipliedDraw",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcUiSkinPremultipliedDrawTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace AcUiSkin;
	FSkinSpec StraightSpec;
	FSkinSpec PremulSpec;
	FString Error;
	AddExpectedError(TEXT("unknown draw"), EAutomationExpectedErrorFlags::Contains, 1);
	TestTrue(TEXT("straight skin parses"), Parse(GAcUiSkinTestJson, StraightSpec, Error));
	TestFalse(TEXT("premultiplied defaults to false"), StraightSpec.bPremultipliedAlpha);

	const FString PremulJson = TEXT(R"({
		"schema": "mattekar.ui.skin", "version": 1, "name": "premul_test",
		"assetRoot": "/Game/Test", "texturePrefix": "T_Test_", "texelsPerUnit": 1.6,
		"premultiplied": true,
		"pieces": [{"name": "check_on", "family": "check", "state": "on", "draw": "whole", "size": [70, 70], "pad": 12}]
	})");
	TestTrue(TEXT("premultiplied skin parses"), Parse(PremulJson, PremulSpec, Error));
	TestTrue(TEXT("premultiplied flag reads true"), PremulSpec.bPremultipliedAlpha);

	if (const FSkinSpec* AcuiSpec = FindSkin(TEXT("acui")))
	{
		TestTrue(TEXT("ACUI skin manifest enables premultiplied alpha"), AcuiSpec->bPremultipliedAlpha);
	}
	if (const FSkinSpec* ClassicSpec = FindSkin(TEXT("classic")))
	{
		TestFalse(TEXT("Classic skin manifest keeps straight alpha"), ClassicSpec->bPremultipliedAlpha);
	}

	if (!FApp::CanEverRender())
	{
		return true;
	}
	const TSharedRef<SVirtualWindow> Window = SNew(SVirtualWindow).Size(FVector2D(128.0, 128.0));
	const FGeometry Geometry = FGeometry::MakeRoot(FVector2D(128.0, 128.0), FSlateLayoutTransform(1.0f));
	FPiece Piece;
	Piece.Brush = *FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
	Piece.TexelsPerUnit = 1.6f;

	const auto CaptureDraw = [&](bool bPremul, ESlateDrawEffect Effect, const FLinearColor& Tint,
		ESlateDrawEffect& OutEffect, FLinearColor& OutTint) -> bool
	{
		Piece.bPremultipliedAlpha = bPremul;
		FSlateWindowElementList Elements(Window);
		Draw(Piece, Elements, 0, Geometry, FVector2f::ZeroVector, FVector2f(20.0f, 20.0f), Effect, Tint);
		const auto& Boxes = Elements.GetUncachedDrawElements().Get<static_cast<uint8>(EElementType::ET_Box)>();
		if (Boxes.Num() != 1)
		{
			return false;
		}
		OutEffect = Boxes[0].GetDrawEffects();
		OutTint = Boxes[0].GetTint();
		return true;
	};

	ESlateDrawEffect DrawEffect = ESlateDrawEffect::None;
	FLinearColor DrawTint = FLinearColor::White;
	TestTrue(TEXT("straight piece emits one box"),
		CaptureDraw(false, ESlateDrawEffect::DisabledEffect, FLinearColor::White, DrawEffect, DrawTint));
	TestFalse(TEXT("straight piece does not set PreMultipliedAlpha"),
		EnumHasAnyFlags(DrawEffect, ESlateDrawEffect::PreMultipliedAlpha));
	TestTrue(TEXT("straight piece keeps DisabledEffect"),
		EnumHasAnyFlags(DrawEffect, ESlateDrawEffect::DisabledEffect));
	TestEqual(TEXT("straight piece keeps tint alpha"), DrawTint.A, 1.0f, 0.001f);

	TestTrue(TEXT("premultiplied opaque piece emits one box"),
		CaptureDraw(true, ESlateDrawEffect::None, FLinearColor::White, DrawEffect, DrawTint));
	TestTrue(TEXT("premultiplied piece sets PreMultipliedAlpha"),
		EnumHasAnyFlags(DrawEffect, ESlateDrawEffect::PreMultipliedAlpha));
	TestTrue(TEXT("opaque white tint stays white"), DrawTint.Equals(FLinearColor::White, 0.001f));

	TestTrue(TEXT("premultiplied disabled emits one box"),
		CaptureDraw(true, ESlateDrawEffect::DisabledEffect, FLinearColor::White, DrawEffect, DrawTint));
	TestTrue(TEXT("premultiplied disabled keeps PreMultipliedAlpha"),
		EnumHasAnyFlags(DrawEffect, ESlateDrawEffect::PreMultipliedAlpha));
	TestFalse(TEXT("premultiplied disabled clears DisabledEffect"),
		EnumHasAnyFlags(DrawEffect, ESlateDrawEffect::DisabledEffect));
	TestEqual(TEXT("premultiplied disabled folds 0.45 into tint alpha"), DrawTint.A, 0.45f, 0.001f);
	const float ExpectedScale = FMath::Pow((0.45f + 0.099f) / 1.099f, 1.0f / 0.45f);
	TestEqual(TEXT("premultiplied disabled scales RGB by Rec.709-to-linear(0.45)"), DrawTint.R, ExpectedScale, 0.005f);

	// Alpha above 1.0 is clamped so premultiplied alpha never exceeds 1.0.
	TestTrue(TEXT("premultiplied alpha > 1 emits one box"),
		CaptureDraw(true, ESlateDrawEffect::None, FLinearColor(1.0f, 1.0f, 1.0f, 1.8f), DrawEffect, DrawTint));
	TestEqual(TEXT("premultiplied tint alpha is clamped to 1.0"), DrawTint.A, 1.0f, 0.001f);
	TestEqual(TEXT("premultiplied tint RGB stays unscaled at clamped 1.0"), DrawTint.R, 1.0f, 0.001f);

	// When NoGamma bypasses Slate's GammaCorrect, RGB scales linearly by alpha instead of sRGB-to-linear(alpha).
	TestTrue(TEXT("premultiplied NoGamma faded emits one box"),
		CaptureDraw(true, ESlateDrawEffect::NoGamma, FLinearColor(1.0f, 1.0f, 1.0f, 0.45f), DrawEffect, DrawTint));
	TestTrue(TEXT("NoGamma flag preserved alongside PreMultipliedAlpha"),
		EnumHasAllFlags(DrawEffect, ESlateDrawEffect::NoGamma | ESlateDrawEffect::PreMultipliedAlpha));
	TestEqual(TEXT("NoGamma scales RGB linearly by alpha"), DrawTint.R, 0.45f, 0.001f);

	// Rendered pixel check: dark colored opaque sample faded via DisabledEffect (0.45 opacity) over a dark ground.
	// Premultiplied draw must track the straight-alpha reference closely (no additive brightening, no crush to black).
	UTexture2D* DarkTex = UTexture2D::CreateTransient(4, 4, PF_B8G8R8A8);
	if (TestNotNull(TEXT("transient dark test texture created"), DarkTex))
	{
		DarkTex->SRGB = true;
		if (FTexturePlatformData* PlatformData = DarkTex->GetPlatformData(); PlatformData && PlatformData->Mips.Num() > 0)
		{
			FColor* MipData = static_cast<FColor*>(PlatformData->Mips[0].BulkData.Lock(LOCK_READ_WRITE));
			for (int32 Index = 0; Index < 16; ++Index)
			{
				MipData[Index] = FColor(72, 48, 24, 255);
			}
			PlatformData->Mips[0].BulkData.Unlock();
			DarkTex->UpdateResource();
			FlushRenderingCommands();
		}
		FPiece DarkPiece;
		DarkPiece.Brush.SetResourceObject(DarkTex);
		DarkPiece.Brush.ImageSize = FVector2D(4.0, 4.0);
		DarkPiece.Brush.DrawAs = ESlateBrushDrawType::Image;
		DarkPiece.TexelsPerUnit = 1.0f;

		const FLinearColor GroundColor = FLinearColor::FromSRGBColor(FColor(0x14, 0x0E, 0x0A, 0xFF));
		const auto RenderCenterPixel = [&](bool bPremul, ESlateDrawEffect Effect, const FLinearColor& Tint,
			FColor& OutPixel) -> bool
		{
			DarkPiece.bPremultipliedAlpha = bPremul;
			const TSharedRef<SWidget> Board = SNew(SBorder)
				.BorderImage(FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")))
				.BorderBackgroundColor(GroundColor)
				.Padding(0.0f)
				[
					SNew(SDarkSampleWidget)
					.SamplePiece(DarkPiece)
					.DrawEffect(Effect)
					.Tint(Tint)
				];
			FWidgetRenderer* Renderer = new FWidgetRenderer(true);
			ON_SCOPE_EXIT { BeginCleanup(Renderer); };
			UTextureRenderTarget2D* Target = FWidgetRenderer::CreateTargetFor(FVector2D(16.0, 16.0), TF_Bilinear, true);
			if (!Target)
			{
				return false;
			}
			ON_SCOPE_EXIT { Target->ReleaseResource(); };
			Renderer->DrawWidget(Target, Board, 1.0f, FVector2D(16.0, 16.0), 0.0f);
			FlushRenderingCommands();
			TArray<FColor> Pixels;
			FTextureRenderTargetResource* Resource = Target->GameThread_GetRenderTargetResource();
			if (!Resource || !Resource->ReadPixels(Pixels) || Pixels.Num() != 256)
			{
				return false;
			}
			OutPixel = Pixels[8 * 16 + 8];
			return true;
		};

		FColor StraightDisabled;
		FColor PremulDisabled;
		FColor PremulFaded;
		TestTrue(TEXT("render straight disabled dark sample"),
			RenderCenterPixel(false, ESlateDrawEffect::DisabledEffect, FLinearColor::White, StraightDisabled));
		TestTrue(TEXT("render premultiplied disabled dark sample"),
			RenderCenterPixel(true, ESlateDrawEffect::DisabledEffect, FLinearColor::White, PremulDisabled));
		TestTrue(TEXT("render premultiplied 0.45-tint dark sample"),
			RenderCenterPixel(true, ESlateDrawEffect::None, FLinearColor(1.0f, 1.0f, 1.0f, 0.45f), PremulFaded));
		TestEqual(TEXT("premultiplied DisabledEffect matches 0.45 tint R"), PremulDisabled.R, PremulFaded.R);
		TestEqual(TEXT("premultiplied DisabledEffect matches 0.45 tint G"), PremulDisabled.G, PremulFaded.G);
		TestEqual(TEXT("premultiplied DisabledEffect matches 0.45 tint B"), PremulDisabled.B, PremulFaded.B);
		const int32 MaxChannelDelta = FMath::Max3(
			FMath::Abs(static_cast<int32>(PremulDisabled.R) - static_cast<int32>(StraightDisabled.R)),
			FMath::Abs(static_cast<int32>(PremulDisabled.G) - static_cast<int32>(StraightDisabled.G)),
			FMath::Abs(static_cast<int32>(PremulDisabled.B) - static_cast<int32>(StraightDisabled.B)));
		TestTrue(FString::Printf(
			TEXT("premultiplied dark sample at 0.45 opacity stays close to straight reference (straight=%d,%d,%d premul=%d,%d,%d maxDelta=%d)"),
			StraightDisabled.R, StraightDisabled.G, StraightDisabled.B,
			PremulDisabled.R, PremulDisabled.G, PremulDisabled.B, MaxChannelDelta),
			MaxChannelDelta <= 12);
	}
	return true;
}

#endif
