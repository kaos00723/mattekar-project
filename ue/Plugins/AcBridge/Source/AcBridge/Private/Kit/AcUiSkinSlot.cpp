#include "Kit/AcUiSkinSlot.h"

#include "AcUiSkin.h"

namespace AcUiSkinSlot
{
	const FName Empty(TEXT("slot_empty"));
	const FName Filled(TEXT("slot_filled"));
	const FName Equip(TEXT("slot_equip"));
	const FName Drop(TEXT("slot_drop"));
	const FName Selected(TEXT("slot_selected"));
	const FName Protected(TEXT("mark_protected"));

	static float SlotScaleFor(float Tile, const AcUiSkin::FPiece& Piece)
	{
		const float Box = static_cast<float>(Piece.GetBoxSize().X);
		return Box > 0.0f ? Tile / Box : 1.0f;
	}

	FName FamilyFor(bool bEmpty, bool bEquipPlace)
	{
		return bEquipPlace ? Equip : bEmpty ? Empty : Filled;
	}

	TPair<FName, FName> PieceFor(FName Family, bool bDrop, bool bSelected, AcUiKitSkin::EInteraction Interaction)
	{
		if (bDrop)
		{
			return {Drop, NAME_None};
		}
		if (bSelected)
		{
			return {Selected, NAME_None};
		}
		return {Family, AcUiKitSkin::HeldState(Interaction)};
	}

	TPair<FVector2f, FVector2f> DrawBoxFor(const FVector2f& TileAt, float Tile, const AcUiSkin::FPiece& Piece)
	{
		const float Scale = SlotScaleFor(Tile, Piece);
		const float PadDelta = Piece.Pad * (Scale - 1.0f);
		return {
			TileAt - FVector2f(PadDelta, PadDelta),
			FVector2f(Tile + 2.0f * PadDelta, Tile + 2.0f * PadDelta),
		};
	}

	float ArtInsetFor(float Tile, float CallerArtInset, const AcUiSkin::FPiece& Piece)
	{
		const float SkinInset = FMath::Clamp(BorderWidth * SlotScaleFor(Tile, Piece), 0.0f, Tile * 0.25f);
		return FMath::Max(CallerArtInset, SkinInset);
	}

	bool IsShown()
	{
		for (const FName Family : {Empty, Filled, Equip, Drop, Selected})
		{
			if (!AcUiSkin::Find(Family))
			{
				return false;
			}
		}
		return true;
	}
}
