#include "Kit/AcUiSkinFrame.h"

#include "AcUiPresentation.h"
#include "AcUiSkin.h"
#include "AcUiTheme.h"

#include "Brushes/SlateRoundedBoxBrush.h"
#include "Layout/Geometry.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"

namespace AcUiSkinFramePrivate
{
	/**
	 * The skin's window art; Shadow, Grain, Cloud and the frame's parts are optional, the rest required. The frame's
	 * parts (both or neither) are frame_thin split by tools/interface_art/acui_kit.py: Rail, its gold legs and corner
	 * squares, and Shade, the dark line and soft shade inside them.
	 */
	struct FWindowArt
	{
		const AcUiSkin::FPiece* Frame = nullptr;
		const AcUiSkin::FPiece* FrameRail = nullptr;
		const AcUiSkin::FPiece* FrameShade = nullptr;
		const AcUiSkin::FPiece* TitleBar = nullptr;
		const AcUiSkin::FPiece* Shadow = nullptr;
		const AcUiSkin::FPiece* Stone = nullptr;
		const AcUiSkin::FPiece* Grain = nullptr;
		const AcUiSkin::FPiece* Cloud = nullptr;
	};

	static bool FindWindowArt(FWindowArt& OutArt)
	{
		OutArt.Frame = AcUiSkin::Find(TEXT("frame_thin"));
		OutArt.FrameRail = AcUiSkin::Find(TEXT("frame_thin_rail"));
		OutArt.FrameShade = AcUiSkin::Find(TEXT("frame_thin_shade"));
		if (!OutArt.FrameRail || !OutArt.FrameShade)
		{
			OutArt.FrameRail = nullptr;
			OutArt.FrameShade = nullptr;
		}
		OutArt.TitleBar = AcUiSkin::Find(TEXT("titlebar"));
		OutArt.Stone = AcUiSkin::Find(TEXT("tile_stone"));
		OutArt.Shadow = AcUiSkin::Find(TEXT("shadow_panel"));
		OutArt.Grain = AcUiSkin::Find(TEXT("tile_grain"));
		OutArt.Cloud = AcUiSkin::Find(TEXT("tile_cloud"));
		return OutArt.Frame && OutArt.TitleBar && OutArt.Stone;
	}

	/** A frame piece over Geometry's whole box, only inside FrameClips (local boxes) when there are any. */
	static void DrawFramePiece(const AcUiSkin::FPiece& Piece, const FGeometry& Geometry,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, ESlateDrawEffect Effect, const FLinearColor& Tint,
		TConstArrayView<FBox2D> FrameClips)
	{
		const FVector2f Size = FVector2f(Geometry.GetLocalSize());
		if (FrameClips.IsEmpty())
		{
			AcUiSkin::Draw(Piece, OutDrawElements, LayerId, Geometry, FVector2f::ZeroVector, Size, Effect, Tint);
			return;
		}
		for (const FBox2D& Clip : FrameClips)
		{
			const FVector2D ClipSize = Clip.GetSize();
			if (ClipSize.X <= 0.0 || ClipSize.Y <= 0.0)
			{
				continue;
			}
			OutDrawElements.PushClip(FSlateClippingZone(Geometry.ToPaintGeometry(FVector2f(ClipSize),
				FSlateLayoutTransform(FVector2f(Clip.Min)))));
			AcUiSkin::Draw(Piece, OutDrawElements, LayerId, Geometry, FVector2f::ZeroVector, Size, Effect, Tint);
			OutDrawElements.PopClip();
		}
	}

	/**
	 * The ground: the theme's panel colour (the player's ground colour at the window opacity), then the stone and grain
	 * tiles over it at that opacity (StoneShare of it for a HUD plate), as ACUI tints its tiles.
	 */
	static void PaintGround(const FWindowArt& Art, const FGeometry& Geometry, FSlateWindowElementList& OutDrawElements,
		int32 LayerId, ESlateDrawEffect Effect, const FLinearColor& Tint, float StoneShare)
	{
		const FLinearColor Panel = AcUiTheme::Get().Get(TEXT("color.panel"), AcUiPresentation::IsHighContrast());
		FSlateDrawElement::MakeBox(OutDrawElements, LayerId, Geometry.ToPaintGeometry(),
			FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")), Effect, Panel * Tint);
		const FLinearColor TileTint(Tint.R, Tint.G, Tint.B, Tint.A * Panel.A * StoneShare);
		for (const AcUiSkin::FPiece* Tile : {Art.Stone, Art.Grain})
		{
			if (Tile)
			{
				AcUiSkin::Draw(*Tile, OutDrawElements, LayerId, Geometry, FVector2f::ZeroVector,
					FVector2f(Geometry.GetLocalSize()), Effect, TileTint);
			}
		}
	}
}

namespace AcUiSkinFramePrivate
{
	/**
	 * ACUI's shading over a window's body (below the title), as its kit draws every window: a flat 45% black under a
	 * black vignette, dark under the title, clear through the upper middle and solid at the foot. The upper stops scale
	 * with the body's height up to a 500 unit body and then stay put; the lower ones always scale. Opacity: the
	 * player's window opacity.
	 */
	static void PaintBodyShade(const FGeometry& Geometry, FSlateWindowElementList& OutDrawElements, int32 LayerId,
		ESlateDrawEffect Effect, const FVector2f& Position, const FVector2f& Size, float Opacity)
	{
		static constexpr float FlatAlpha = 0x73 / 255.0f;
		static constexpr float CappedHeight = 500.0f;
		const FPaintGeometry Body = Geometry.ToPaintGeometry(Size, FSlateLayoutTransform(Position));
		const float Height = Size.Y;
		const float Capped = FMath::Min(Height, CappedHeight);
		// The flat black folds into the vignette (black over black composes as 1 - (1 - a)(1 - b), affine in the
		// vignette's alpha, so it stays exact between stops): one element.
		const auto Stop = [Opacity](float Y, uint8 Alpha)
		{
			const float Combined = 1.0f - (1.0f - FlatAlpha) * (1.0f - Alpha / 255.0f);
			return FSlateGradientStop(FVector2f(0.0f, Y), FLinearColor(0.0f, 0.0f, 0.0f, Combined * Opacity));
		};
		TArray<FSlateGradientStop> Stops;
		Stops.Add(Stop(0.0f, 0xF1));
		Stops.Add(Stop(0.116f * Capped, 0xC7));
		Stops.Add(Stop(0.34f * Capped, 0x00));
		Stops.Add(Stop(0.34f * Height, 0x00));
		Stops.Add(Stop(0.74f * Height, 0xE0));
		Stops.Add(Stop(0.96f * Height, 0xFF));
		Stops.Add(Stop(Height, 0xFF));
		FSlateDrawElement::MakeGradient(OutDrawElements, LayerId, Body, MoveTemp(Stops), Orient_Horizontal, Effect);
	}
	/**
	 * ACUI's thin border (standards/04_frames.md): a 1-unit dark outer edge (#000000D9) at Geometry's boundary and a
	 * 1-unit control.fieldEdge (#907854) line 1 unit inside it, outer corners rounded at 2 units. Each stroke sits on
	 * its own layer so Slate never merges them under the ground or over each other.
	 */
	static void DrawThinBorderEdges(const FGeometry& Geometry, FSlateWindowElementList& OutDrawElements, int32 LayerId,
		ESlateDrawEffect Effect, const FLinearColor& Tint, TConstArrayView<FBox2D> EdgeClips, int32& OutTopLayer)
	{
		static constexpr float CornerRadius = 2.0f;
		const bool bHighContrast = AcUiPresentation::IsHighContrast();
		const FLinearColor Line = AcUiTheme::Get().Get(TEXT("control.fieldEdge"), bHighContrast) * Tint;
		const FLinearColor DarkEdge = FLinearColor(0.0f, 0.0f, 0.0f, bHighContrast ? 1.0f : (0xD9 / 255.0f)) * Tint;
		const FVector2f Size = FVector2f(Geometry.GetLocalSize());
		const FVector2f InnerSize(FMath::Max(0.0f, Size.X - 2.0f), FMath::Max(0.0f, Size.Y - 2.0f));
		const FSlateRoundedBoxBrush EdgeBrush(FLinearColor::Transparent, CornerRadius, DarkEdge, 1.0f);
		const FSlateRoundedBoxBrush LineBrush(FLinearColor::Transparent, FMath::Max(0.0f, CornerRadius - 1.0f), Line, 1.0f);
		const auto DrawEdges = [&]()
		{
			// MakeBox uses InTint for the fill and OutlineSettings for the stroke, so outline-only draws pass Transparent.
			FSlateDrawElement::MakeBox(OutDrawElements, LayerId, Geometry.ToPaintGeometry(), &EdgeBrush, Effect,
				FLinearColor::Transparent);
			if (InnerSize.X > 0.0f && InnerSize.Y > 0.0f)
			{
				FSlateDrawElement::MakeBox(OutDrawElements, LayerId + 1,
					Geometry.ToPaintGeometry(InnerSize, FSlateLayoutTransform(FVector2f(1.0f, 1.0f))),
					&LineBrush, Effect, FLinearColor::Transparent);
			}
		};
		if (EdgeClips.IsEmpty())
		{
			DrawEdges();
		}
		// A docked guest leaves its seams to its host's line, as a window's frame does.
		for (const FBox2D& Clip : EdgeClips)
		{
			const FVector2D ClipSize = Clip.GetSize();
			if (ClipSize.X <= 0.0 || ClipSize.Y <= 0.0)
			{
				continue;
			}
			OutDrawElements.PushClip(FSlateClippingZone(Geometry.ToPaintGeometry(FVector2f(ClipSize),
				FSlateLayoutTransform(FVector2f(Clip.Min)))));
			DrawEdges();
			OutDrawElements.PopClip();
		}
		OutTopLayer = LayerId + 1;
	}
}

namespace AcUiSkinFrame
{
	bool IsShown()
	{
		AcUiSkinFramePrivate::FWindowArt Art;
		return AcUiSkinFramePrivate::FindWindowArt(Art);
	}

	float GetFrameDepth()
	{
		const AcUiSkin::FPiece* Frame = AcUiSkin::Find(TEXT("frame_thin"));
		if (!Frame)
		{
			return FrameBand;
		}
		// The nine-slice's fixed edge less the glow pad outside the box.
		const FSlateBrush& Brush = Frame->Brush;
		const float Edge = FMath::Max(Brush.Margin.Left * Brush.ImageSize.X, Brush.Margin.Top * Brush.ImageSize.Y);
		return FMath::Max(FrameBand, Edge - Frame->Pad);
	}

	static bool CoversBandSpan(TConstArrayView<FBox2D> Clips, bool bHorizontal, float BandMin, float BandMax, float TotalSpan)
	{
		if (Clips.IsEmpty() || TotalSpan <= 0.0f)
		{
			return true;
		}
		float Covered = 0.0f;
		for (const FBox2D& Clip : Clips)
		{
			const float PerpMin = static_cast<float>(bHorizontal ? Clip.Min.Y : Clip.Min.X);
			const float PerpMax = static_cast<float>(bHorizontal ? Clip.Max.Y : Clip.Max.X);
			if (PerpMax <= BandMin || PerpMin >= BandMax)
			{
				continue;
			}
			const float AlongMin = FMath::Clamp(static_cast<float>(bHorizontal ? Clip.Min.X : Clip.Min.Y), 0.0f, TotalSpan);
			const float AlongMax = FMath::Clamp(static_cast<float>(bHorizontal ? Clip.Max.X : Clip.Max.Y), 0.0f, TotalSpan);
			if (AlongMax > AlongMin)
			{
				Covered += AlongMax - AlongMin;
			}
		}
		return Covered >= TotalSpan - 0.5f;
	}

	bool PaintWindowGround(const FGeometry& Geometry, FSlateWindowElementList& OutDrawElements, int32 LayerId,
		ESlateDrawEffect Effect, const FLinearColor& Tint, float TitleHeight, bool bShadow,
		TConstArrayView<FBox2D> FrameClips, int32& OutTopLayer)
	{
		using namespace AcUiSkinFramePrivate;
		FWindowArt Art;
		if (!FindWindowArt(Art))
		{
			return false;
		}
		const FVector2f Size = FVector2f(Geometry.GetLocalSize());
		// The shadow first, its soft edge falling outside the window (its pad); the ground covers its middle.
		if (Art.Shadow && bShadow)
		{
			AcUiSkin::Draw(*Art.Shadow, OutDrawElements, LayerId, Geometry, FVector2f::ZeroVector, Size, Effect, Tint);
		}
		PaintGround(Art, Geometry, OutDrawElements, LayerId, Effect, Tint, 1.0f);
		// Each later step on a layer of its own: Slate merges like elements of one layer into its first batch, which would
		// put the body's shading (an untextured gradient, like the ground colour) under the tiles.
		int32 Layer = LayerId;
		// The cloud's soft dark clouding over the body below the title bar, at the ground's opacity. It runs to the
		// window's edges, under the frame, so a docked guest's bare seam side reads like the rest of its body.
		const float BodyTop = TitleHeight > 0.0f ? FrameBand + TitleHeight : 0.0f;
		const FVector2f BodySize(Size.X, Size.Y - BodyTop);
		if (BodySize.X > 0.0f && BodySize.Y > 0.0f)
		{
			const float Opacity = AcUiTheme::Get().Get(TEXT("color.panel"), AcUiPresentation::IsHighContrast()).A;
			if (Art.Cloud)
			{
				AcUiSkin::Draw(*Art.Cloud, OutDrawElements, ++Layer, Geometry, FVector2f(0.0f, BodyTop), BodySize, Effect,
					FLinearColor(Tint.R, Tint.G, Tint.B, Tint.A * Opacity));
			}
			PaintBodyShade(Geometry, OutDrawElements, ++Layer, Effect, FVector2f(0.0f, BodyTop), BodySize, Tint.A * Opacity);
		}
		// The frame's dark inner line and shade under the title bar and the content, so a rule running frame to frame
		// (the title bar's, a tab row's) meets the rail itself; the rail goes over everything in PaintWindowFrame.
		if (Art.FrameShade)
		{
			DrawFramePiece(*Art.FrameShade, Geometry, OutDrawElements, ++Layer, Effect, Tint, FrameClips);
		}
		if (TitleHeight > 0.0f)
		{
			// Extend the title bar to any edge whose frame band was clipped out for a docked seam, so no raw stone
			// strip shows along the seam; on undocked sides tuck it halfway under frame_thin's opaque band so its
			// bottom rule meets the frame's inner edge cleanly at every scale without a subpixel seam.
			const float TitleTop = CoversBandSpan(FrameClips, true, 0.0f, FrameBand, Size.X) ? FrameBand : 0.0f;
			const float TitleInset = FrameBand * 0.5f;
			const float TitleLeft = CoversBandSpan(FrameClips, false, 0.0f, FrameBand, Size.Y) ? TitleInset : 0.0f;
			const float TitleRight = CoversBandSpan(FrameClips, false, Size.X - FrameBand, Size.X, Size.Y)
				? Size.X - TitleInset : Size.X;
			const FVector2f TitlePosition(TitleLeft, TitleTop);
			const FVector2f TitleSize(FMath::Max(0.0f, TitleRight - TitleLeft), BodyTop - TitleTop);
			if (TitleSize.X > 0.0f && TitleSize.Y > 0.0f)
			{
				AcUiSkin::Draw(*Art.TitleBar, OutDrawElements, ++Layer, Geometry, TitlePosition, TitleSize, Effect, Tint);
			}
		}
		OutTopLayer = Layer;
		return true;
	}

	bool PaintWindowFrame(const FGeometry& Geometry, FSlateWindowElementList& OutDrawElements, int32 LayerId,
		ESlateDrawEffect Effect, const FLinearColor& Tint, TConstArrayView<FBox2D> FrameClips)
	{
		using namespace AcUiSkinFramePrivate;
		FWindowArt Art;
		if (!FindWindowArt(Art))
		{
			return false;
		}
		// The rail alone when the ground drew the frame's shade under the content; the whole frame otherwise.
		DrawFramePiece(Art.FrameRail ? *Art.FrameRail : *Art.Frame, Geometry, OutDrawElements, LayerId, Effect, Tint,
			FrameClips);
		return true;
	}

	bool PaintWindow(const FGeometry& Geometry, FSlateWindowElementList& OutDrawElements, int32 LayerId,
		ESlateDrawEffect Effect, const FLinearColor& Tint, float TitleHeight, bool bShadow,
		TConstArrayView<FBox2D> FrameClips, int32& OutTopLayer)
	{
		int32 Layer = LayerId;
		if (!PaintWindowGround(Geometry, OutDrawElements, LayerId, Effect, Tint, TitleHeight, bShadow, FrameClips, Layer))
		{
			return false;
		}
		++Layer;
		PaintWindowFrame(Geometry, OutDrawElements, Layer, Effect, Tint, FrameClips);
		OutTopLayer = Layer;
		return true;
	}

	bool PaintHudPlateGround(const FGeometry& Geometry, FSlateWindowElementList& OutDrawElements, int32 LayerId,
		ESlateDrawEffect Effect, const FLinearColor& Tint, int32& OutTopLayer)
	{
		using namespace AcUiSkinFramePrivate;
		FWindowArt Art;
		if (!FindWindowArt(Art))
		{
			return false;
		}
		// ACUI's HUD strips: the stone at a 75% shade.
		static constexpr float HudStoneShare = 0.75f;
		PaintGround(Art, Geometry, OutDrawElements, LayerId, Effect, Tint, HudStoneShare);
		OutTopLayer = LayerId;
		return true;
	}

	bool PaintThinBorderEdges(const FGeometry& Geometry, FSlateWindowElementList& OutDrawElements, int32 LayerId,
		ESlateDrawEffect Effect, const FLinearColor& Tint, TConstArrayView<FBox2D> EdgeClips, int32& OutTopLayer)
	{
		using namespace AcUiSkinFramePrivate;
		FWindowArt Art;
		if (!FindWindowArt(Art))
		{
			return false;
		}
		DrawThinBorderEdges(Geometry, OutDrawElements, LayerId, Effect, Tint, EdgeClips, OutTopLayer);
		return true;
	}

	bool PaintHudPlate(const FGeometry& Geometry, FSlateWindowElementList& OutDrawElements, int32 LayerId,
		ESlateDrawEffect Effect, const FLinearColor& Tint, TConstArrayView<FBox2D> EdgeClips, int32& OutTopLayer)
	{
		int32 GroundTop = LayerId;
		if (!PaintHudPlateGround(Geometry, OutDrawElements, LayerId, Effect, Tint, GroundTop))
		{
			return false;
		}
		return PaintThinBorderEdges(Geometry, OutDrawElements, GroundTop + 1, Effect, Tint, EdgeClips, OutTopLayer);
	}

	bool PaintThinBorder(const FGeometry& Geometry, FSlateWindowElementList& OutDrawElements, int32 LayerId,
		ESlateDrawEffect Effect, const FLinearColor& Tint, const FLinearColor& FillColor,
		TConstArrayView<FBox2D> EdgeClips, int32& OutTopLayer)
	{
		using namespace AcUiSkinFramePrivate;
		FWindowArt Art;
		if (!FindWindowArt(Art))
		{
			return false;
		}
		static constexpr float InnerRadius = 1.0f;
		const FVector2f Size = FVector2f(Geometry.GetLocalSize());
		const FVector2f InnerSize(FMath::Max(0.0f, Size.X - 2.0f), FMath::Max(0.0f, Size.Y - 2.0f));
		if (FillColor.A > 0.0f && InnerSize.X > 0.0f && InnerSize.Y > 0.0f)
		{
			const FSlateRoundedBoxBrush FillBrush(FLinearColor::White, InnerRadius);
			FSlateDrawElement::MakeBox(OutDrawElements, LayerId,
				Geometry.ToPaintGeometry(InnerSize, FSlateLayoutTransform(FVector2f(1.0f, 1.0f))),
				&FillBrush, Effect, FillColor * Tint);
		}
		DrawThinBorderEdges(Geometry, OutDrawElements, LayerId + 1, Effect, Tint, EdgeClips, OutTopLayer);
		return true;
	}
}
