#pragma once

#include "Kit/AcUiKitSkin.h"
#include "Math/Vector2D.h"
#include "Templates/Tuple.h"
#include "UObject/NameTypes.h"

/**
 * #8689: a kit item slot drawn on an interface skin's slot pieces, as ACUI's guide (08_slots) lays one out: the slot
 * piece under everything (its picture overhangs the tile by its pad), the item's art inside its 2 px border, the marks,
 * then the text. Families and states are ACUI's manifest names.
 */
namespace AcUiSkinSlot
{
	extern const FName Empty;
	extern const FName Filled;
	extern const FName Equip;
	extern const FName Drop;
	extern const FName Selected;
	extern const FName Protected;

	/** The slot piece's border thickness at its 40-unit design size (ACUI guide/08_slots: 36x36 art inside a 40 slot). */
	inline constexpr float BorderWidth = 2.0f;
	/** A mark's distance in from the tile's edge (ACUI's mark_protected: 2). */
	inline constexpr float MarkInset = 2.0f;
	/** The count's shadow, below its text (ACUI's count style: black, 1 down). */
	inline constexpr float CountShadowOffset = 1.0f;

	/** The family a grid tile stands on: an equipment place's (filled or not), else empty or filled. */
	FName FamilyFor(bool bEmpty, bool bEquipPlace);

	/**
	 * The piece a tile of Family shows, as (family, state): slot_drop while a dragged item would land on it, else
	 * slot_selected while selected, else Family in Interaction's held, hover or ready. Pure.
	 */
	TPair<FName, FName> PieceFor(FName Family, bool bDrop, bool bSelected, AcUiKitSkin::EInteraction Interaction);

	/**
	 * The (Position, Size) passed to AcUiSkin::Draw so a Whole slot piece's box (GetBoxSize(), 40) aligns to
	 * [TileAt, TileAt + Tile] at any tile size, with its glow overhang scaling proportionally (68 centered on a 40
	 * slot, overhang 14). Pure.
	 */
	TPair<FVector2f, FVector2f> DrawBoxFor(const FVector2f& TileAt, float Tile, const AcUiSkin::FPiece& Piece);

	/**
	 * The effective art inset for a Tile-sized skinned slot: at least CallerArtInset, and at least the slot piece's
	 * 2 px border scaled with Tile / Piece.GetBoxSize() (2 in a 40 slot -> 36x36 art). Pure.
	 */
	float ArtInsetFor(float Tile, float CallerArtInset, const AcUiSkin::FPiece& Piece);

	/** The skin in effect dresses slots: every slot family's resting picture resolves. */
	bool IsShown();
}
