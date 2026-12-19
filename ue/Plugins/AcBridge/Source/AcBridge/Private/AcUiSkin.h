#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Layout/Margin.h"
#include "Math/Vector2D.h"
#include "Rendering/DrawElementTypes.h"
#include "Styling/SlateBrush.h"
#include "UObject/NameTypes.h"

class FSlateWindowElementList;
struct FGeometry;

/**
 * #8689: an interface skin -- the textured art an interface theme draws its window chrome and kit controls from,
 * described by Content/Mattekar/UI/Theme/skin.<name>.json and chosen by the theme documents' top-level "skin"
 * (FAcUiResolvedTheme::Skin: theme.classic.json's "classic", theme.acui.json's "acui"). Mattekar's own theme has
 * none and draws everything from tokens.
 *
 * A piece is found by family and state (ACUI's manifest vocabulary: "button_red" + "hover", "frame_thin" + none).
 * A piece may carry glow padding: its art overhangs its layout box by Pad units on every side, so a caller lays out
 * the box and Draw grows it by the pad; layout never changes. Every lookup is null when the skin, the piece or its
 * texture is missing, so a caller always keeps its own drawing as the fallback. Game thread only.
 */
namespace AcUiSkin
{
	/** How a piece draws in its box. */
	enum class EDraw : uint8
	{
		/** At its size (a gem, a check box); stretched only if the box differs. */
		Whole,
		/** A box: its margins keep their size while the middle stretches. */
		NineSlice,
		/** Repeated across and down at its size. */
		Tile,
		/** Repeated across only (a frame's top edge). */
		TileX,
		/** Repeated down only (a frame's side). */
		TileY,
	};

	/** A piece's texels in one of its skin's other texture sets (FSkinSpec::Sets). */
	struct FPieceSetSpec
	{
		/** Index into FSkinSpec::Sets. */
		int32 SetIndex = INDEX_NONE;
		FVector2D SizeTexels{FVector2D::ZeroVector};
		/** A nine-slice's fixed margins, in texels of that set's texture (pad included). */
		FMargin MarginTexels{0.0f};
	};

	/** One piece as its skin file describes it. */
	struct FPieceSpec
	{
		/** Its texture's name (the asset is <prefix><name>). */
		FName Name;
		FName Family;
		/** None for a piece with one picture. */
		FName State;
		EDraw Draw = EDraw::Whole;
		/** The size it draws at, in layout units, its pad included. */
		FVector2D Display{FVector2D::ZeroVector};
		/** A nine-slice's fixed margins, in texels of its texture (pad included). */
		FMargin MarginTexels{0.0f};
		/** Layout units its art overhangs its box by on every side. */
		float Pad = 0.0f;
		/** The same piece in the skin's other sets; its display size and pad stay the layout at every one. */
		TArray<FPieceSetSpec> Sets;
	};

	/** One of a skin's texture sets besides its base one: the same pieces at another density, in their own folder. */
	struct FSetSpec
	{
		double TexelsPerUnit = 1.0;
		FString AssetRoot;
	};

	/** A skin file, parsed. */
	struct FSkinSpec
	{
		FName Name;
		/** The folder its textures are in ("/Game/Mattekar/UI/AcuiKit") and their name prefix ("T_AcuiKit_"). */
		FString AssetRoot;
		FString TexturePrefix;
		/** Texels a layout unit: a piece's display size is its texel size over this, unless the file gives one. */
		double TexelsPerUnit = 1.0;
		/** Textures were imported with sRGB-premultiplied RGB, so Draw uses PreMultipliedAlpha blending. */
		bool bPremultipliedAlpha = false;
		/** Its other texture sets (ACUI's 80 to 140 beside the base 160): Draw picks one by screen scale. */
		TArray<FSetSpec> Sets;
		TArray<FPieceSpec> Pieces;
	};

	/** Parse a skin document; false with the reason when it is not one. A piece it cannot read is skipped and logged. */
	bool Parse(const FString& Json, FSkinSpec& OutSkin, FString& OutError);

	/**
	 * The piece for Family in State: that exact piece, else the state's nearer kin (a hover falls back to ready, held
	 * to pressed and back, a lit "on_hover" to "on"), else the family's resting picture (no state, "ready", then
	 * "off"); null when the skin has no such family.
	 */
	const FPieceSpec* Resolve(const FSkinSpec& Skin, FName Family, FName State);

	/** A piece's picture at one density: its brush (at the piece's display size) and that density. */
	struct FPieceSet
	{
		FSlateBrush Brush;
		float TexelsPerUnit = 1.0f;
	};

	/** The picture a draw uses: one of a piece's sets (the brush lives in the piece). */
	struct FPickedSet
	{
		const FSlateBrush* Brush = nullptr;
		float TexelsPerUnit = 1.0f;
	};

	/** A resolved piece: a brush at its display size (pad included) and the room its art overhangs its box by. */
	struct FPiece
	{
		/**
		 * Slate draws a nine-slice's fixed edges and a tile's repeat at its texture's own pixel size, whatever the
		 * brush's image size, so the brush alone shows them TexelsPerUnit times too large: Draw scales them to the
		 * skin's density.
		 */
		FSlateBrush Brush;
		float Pad = 0.0f;
		float TexelsPerUnit = 1.0f;
		bool bPremultipliedAlpha = false;
		/**
		 * The same picture at the skin's other densities, the same display size and pad: Brush and TexelsPerUnit above
		 * are the base set's, which layout reads.
		 */
		TArray<FPieceSet, TInlineAllocator<4>> Sets;
		/** Its layout box at its own size: the display size less the pad on every side. */
		FVector2D GetBoxSize() const;
		/**
		 * The picture to draw at PixelsPerUnit screen pixels a layout unit: of the base set and Sets, the least dense at
		 * or above it, so it is only ever scaled down a little, else the densest. The base set when it has no others.
		 */
		FPickedSet PickSet(float PixelsPerUnit) const;
	};

	/** The brush a spec draws as in Skin: the margins as fractions of its display size at the skin's texel density. */
	void MakeBrush(const FSkinSpec& Skin, const FPieceSpec& Spec, FSlateBrush& OutBrush);

	/** The skin in effect: the ac.Ui.Skin console variable while set (a developer's switch), else the theme's. */
	FName GetActiveSkin();

	/** A piece of the skin in effect; null under a theme without one, or when the piece or its texture is missing. */
	const FPiece* Find(FName Family, FName State = NAME_None);

	/** A piece of a named skin, whatever theme is in effect (Classic's art asks its own skin this way). */
	const FPiece* FindIn(FName Skin, FName Family, FName State = NAME_None);

	/** True when the skin in effect has a piece for Family with that exact State (not a fallback state). */
	bool HasExactState(FName Family, FName State);

	/** The parsed skin file for Skin, or null when there is none (read once, then kept). */
	const FSkinSpec* FindSkin(FName Skin);

	/**
	 * Screen pixels a layout unit of Piece's texels cover when drawn over a box of Size in Geometry: the geometry's
	 * scale (UI scale and DPI), times the stretch of a whole picture drawn larger than its own box (one sized by text).
	 */
	float GetPixelsPerUnit(const FPiece& Piece, const FGeometry& Geometry, const FVector2f& Size);

	/**
	 * Draw Piece over the box at Position (local to Geometry) of Size, grown by its pad on every side, so a glow
	 * overhangs the box without moving it. The picture comes from the set matching the screen scale (PickSet,
	 * GetPixelsPerUnit); a nine-slice's edges and a tile's repeat keep their layout size at every set.
	 */
	void Draw(const FPiece& Piece, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FGeometry& Geometry,
		const FVector2f& Position, const FVector2f& Size, ESlateDrawEffect Effect, const FLinearColor& Tint);
}
