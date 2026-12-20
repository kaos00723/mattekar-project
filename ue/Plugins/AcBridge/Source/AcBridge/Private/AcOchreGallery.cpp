#include "AcDarkChamber.h"

#include "AcEnvCellProfile.h"
#include "AcWorldStreamerTypes.h"

// The mesh starts in the open storey between the lower floor and the roof.
// A three-metre door leads out of the room, even when it opens onto air.
bool AcDarkChamber::IsGallerySeed(const FAcEnvCell& Cell)
{
	return Cell.Surfaces.Contains(OchreUpperWall) && !Cell.Surfaces.Contains(OchreRoof) &&
		!Cell.Surfaces.Contains(OchreFloor);
}

bool AcDarkChamber::IsLowEntrance(const FAcEnvCell& Cell)
{
	return (Cell.ShapeKey == 0x00700000 || Cell.ShapeKey == 0x007D0000) &&
		Cell.Surfaces.Contains(OchreFloor) && Cell.Surfaces.Contains(OchreWall);
}

static const FAcEnvCellPortal* GalleryLink(const FAcEnvCell& Cell, const FBox& Box)
{
	return Cell.Portals.FindByPredicate([&](const FAcEnvCellPortal& Link)
	{
		return Link.bHasBounds && Link.Min.Equals(Box.Min, .002) && Link.Max.Equals(Box.Max, .002);
	});
}

void AcDarkChamber::MeasureGallery(uint32 Seed, TFunctionRef<const FAcEnvCell*(uint32)> FindCell, TMap<uint32, FTile>& OutTiles)
{
	const FAcEnvCell* Start = FindCell(Seed);
	// A light survey can enter from any walkable corner. Distinguish
	// the low side rooms by their separate, single-portal lids.
	if (!Start || (!IsGallerySeed(*Start) && !Start->Surfaces.Contains(OchreFloor))) { return; }
	const FVector Half(5., 5., 0.);
	const FVector Mirror(1., -1., 1.);
	const FVector Storey(0., 0., 6.);
	const FAcEnvCellPortal* Above = GalleryLink(*Start, FBox(Storey - Half, Storey + Half));
	const FAcEnvCell* Lid = Above ? FindCell((Seed & 0xffff0000u) | Above->OtherCell) : nullptr;
	const bool bLow = Lid && Lid->Portals.Num() == 1 && Start->Surfaces.Contains(OchreFloor);
	// A shaft starts at the uninterrupted middle course. Its upper
	// doors open onto separate jumping platforms, never a floor.
	const bool bJump = Start->ShapeKey == 0x00640000 && Lid && Lid->ShapeKey == 0x005B0000;
	// A deep gallery can be measured from the wall below the rim or
	// from a light on the rim. Count both levels relative to the lid.
	const bool bBelowRim = Lid && Lid->ShapeKey == 0x006B0000 && IsGallerySeed(*Start);
	const int32 CapLevel = bJump || bBelowRim ? 2 : 1;
	const int32 RimLevel = CapLevel - 1;
	TArray<uint32> Voids;
	bool bLowerDoor = false;
	bool bRimDoor = false;
	bool bDeepProfile = true;
	int32 Doors = 0;
	TMap<uint32, FTile> Tiles;
	TArray<uint32> Pending{Seed};
	TMap<FIntVector, uint32> Grid;
	TArray<FPanel> Panels;
	FVector Minimum = FVector::ZeroVector;
	bool bHasBalcony = false;
	bool bHasShaft = false;
	while (!Pending.IsEmpty())
	{
		const uint32 Id = Pending.Pop();
		if (Tiles.Contains(Id)) { continue; }
		const FAcEnvCell* Cell = FindCell(Id);
		if (!Cell) { return; }
		const FVector Delta = Cell->AcPos - Start->AcPos;
		const FIntVector Key(FMath::RoundToInt(Delta.X / 10.), FMath::RoundToInt(Delta.Y / 10.), FMath::RoundToInt(Delta.Z / 6.));
		const FVector Origin(Key.X * 10., Key.Y * 10., Key.Z * 6.);
		const int32 Quarter = FMath::RoundToInt(Cell->AcRot.Rotator().Yaw / 90.);
		const FQuat Rotation = FRotator(0., Quarter * 90., 0.).Quaternion();
		if (bLow && (Key.Z < 0 || Tiles.Num() >= 8)) { return; }
		if (Grid.Contains(Key) || Key.Z < CapLevel - 3 || Key.Z > CapLevel || !Delta.Equals(Origin, .005) ||
			!Rotation.Equals(Cell->AcRot, .0001)) { return; }
		Grid.Add(Key, Id);
		const bool bCap = Key.Z == CapLevel;
		const bool bFloor = Cell->Surfaces.Contains(OchreFloor);
		if ((bCap && bFloor) || Cell->Surfaces.Contains(OchreRoof) != bCap) { return; }
		if (Key.Z == CapLevel - 3 && !bFloor) { return; }
		if (Key.Z == RimLevel - 1 && bFloor) { bDeepProfile = false; }
		bHasBalcony |= bFloor && Key.Z == RimLevel;
		bHasShaft |= !Key.Z && IsGallerySeed(*Cell);
		if (bLow && !bCap && (!bFloor || (Cell->ShapeKey != 0x00940000 && !IsLowEntrance(*Cell)))) { return; }
		if (bJump && (Key.X || Key.Y || bFloor != (Key.Z == -1) ||
			(bFloor && Cell->ShapeKey != 0x00590000 && Cell->ShapeKey != 0x00560000))) { return; }
		const FVector Rise = bCap ? FVector(0., 0., bLow || bJump ? 0. : 4.) : Storey;
		FTile& Tile = Tiles.Add(Id);
		Tile.Gallery = bJump ? EGallery::Shaft : bLow ? EGallery::Low : EGallery::Tiered;
		const FVector Base = (bLow ? Origin : Origin + Storey) * Mirror * 100.;
		Minimum = Minimum.ComponentMin(Base);
		Tile.Frame = FTransform(Rotation.Inverse(), Base);
		TArray<AcEnvCellProfile::FFace> Faces;
		TArray<FBox> Openings;
		FBox Bounds(EForceInit::ForceInit);
		const auto Connect = [&](const FBox& Box, bool bFollow = true)
		{
			const FAcEnvCellPortal* Link = GalleryLink(*Cell, Box);
			if (!Link) { return false; }
			const uint32 OtherId = (Seed & 0xffff0000u) | Link->OtherCell;
			const FAcEnvCell* Other = FindCell(OtherId);
			if (!Other || OtherId == Id) { return false; }
			const auto Across = [&](const FVector& Point)
			{
				return Other->AcRot.UnrotateVector(Cell->AcPos - Other->AcPos + Rotation.RotateVector(Point));
			};
			const FVector A = Across(Box.Min);
			const FVector B = Across(Box.Max);
			const FAcEnvCellPortal* Back = GalleryLink(*Other, FBox(A.ComponentMin(B), A.ComponentMax(B)));
			if (!Back || Back->OtherCell != (Id & 0xffffu)) { return false; }
			Openings.Add(Box);
			if (bFollow) { Pending.Add(OtherId); }
			return true;
		};
		if (bFloor)
		{
			Bounds += FBox(-Half, Half);
			Faces.Add({OchreFloor, FVector::UpVector, 0., 100.});
			Panels.Add(FPanel{Base, FVector::UpVector});
		}
		else if (!Connect(FBox(-Half, Half))) { return; }
		if (bCap)
		{
			Bounds += FBox(Rise - Half, Rise + Half);
			Faces.Add({OchreRoof, -FVector::UpVector, -Rise.Z, 100.});
			if (bLow || bJump)
			{
				if (Cell->Portals.Num() != 1 || !AcEnvCellProfile::Matches(*Cell, Faces, Bounds, Openings)) { return; }
				continue;
			}
		}
		else if (!Connect(FBox(Rise - Half, Rise + Half))) { return; }

		for (const FVector& Axis : {FVector::XAxisVector, -FVector::XAxisVector, FVector::YAxisVector, -FVector::YAxisVector})
		{
			const FVector Side = Axis * 5.;
			const FVector Span = Half - Side.GetAbs();
			const FBox Full(Side - Span, Side + Span + Rise);
			const FBox Door(Side - Span / 3., Side + Span / 3. + Storey * .5);
			const bool bOpen = !!GalleryLink(*Cell, Full);
			const bool bDoor = !!GalleryLink(*Cell, Door);
			const FVector Direction = Rotation.RotateVector(Axis) * Mirror;
			const FVector Outward(FMath::RoundToDouble(Direction.X), FMath::RoundToDouble(Direction.Y), 0.);
			const FVector Position = Base + Outward * 500.;
			if (bFloor && (bOpen || bDoor)) { Tile.Exits.Add(Position); }
			if (bOpen)
			{
				if (bJump || !Connect(Full)) { return; }
				continue;
			}
			if (bDoor)
			{
				if (bFloor && Key.Z == CapLevel - 3) { bLowerDoor = true; }
				else if (bFloor && Key.Z == RimLevel) { bRimDoor = true; }
				else { bDeepProfile = false; }
				if (bLow || bJump)
				{
					if ((bLow && !IsLowEntrance(*Cell)) || !Connect(Door, false)) { return; }
					++Doors;
				}
				else if (!Connect(Door, false))
				{
					// Older tiered rooms allow a doorway without a fitted return.
					bDeepProfile = false;
					Openings.Add(Door);
				}
			}
			Bounds += Full.Min * Mirror;
			Bounds += Full.Max * Mirror;
			Faces.Add({bFloor ? OchreWall : OchreUpperWall, -Axis, -5., 10. * Rise.Z - (bDoor ? 10. : 0.)});
			Panels.Add(FPanel{Position, -Outward, Rise.Z * 100., bDoor});
		}
		// Four corners, each joined to two others, form a closed 2x2 loop.
		if (bLow && Tile.Exits.Num() != (IsLowEntrance(*Cell) ? 3 : 2)) { return; }
		if (bJump && Cell->Portals.Num() != (bFloor ? 3 : Key.Z == 0 ? 2 : 4)) { return; }
		if (Openings.Num() != Cell->Portals.Num()) { return; }
		if (Faces.IsEmpty())
		{
			// Traverse all six reciprocal openings, but never draw over the drop.
			if (bLow || bJump || Cell->ShapeKey != 0x006B0000 || !Cell->Patches.IsEmpty() || Openings.Num() != 6) { return; }
			Voids.Add(Id);
		}
		else if (!AcEnvCellProfile::Matches(*Cell, Faces, Bounds, Openings)) { return; }
	}
	const bool bDeep = !Voids.IsEmpty();
	if (bDeep)
	{
		if (!bDeepProfile || !bLowerDoor || !bRimDoor) { return; }
		for (uint32 Id : Voids) { Tiles.Remove(Id); }
	}
	else if (bBelowRim || Minimum.Z < 0.) { return; }
	if (bJump)
	{
		if (Tiles.Num() != 4 || Doors != 4) { return; }
	}
	else if (bLow ? (Tiles.Num() != 8 || Doors != 1) : (!bHasBalcony || (!bDeep && !bHasShaft))) { return; }

	// The same edges must see the same rock, whichever floor or upper
	// gallery we entered first. Limit each tile to touching neighbours.
	for (TPair<uint32, FTile>& Pair : Tiles)
	{
		FTile& Tile = Pair.Value;
		if (bDeep)
		{
			Tile.Gallery = EGallery::Deep;
			// The shallow water is a separate placed plane, also used outside these rooms.
			const FAcEnvCell& Cell = *FindCell(Pair.Key);
			Tile.bFlooded = Cell.Statics.ContainsByPredicate([&Cell](const FAcScenePlacement& Placement)
			{
				return Placement.ModelId == 0x0100404C &&
					Placement.AcPos.Equals(Cell.AcPos + FVector(0., 0., .3), .01);
			});
		}
		const FVector Base = Tile.Frame.GetTranslation();
		Tile.Frame.AddToTranslation(-Minimum);
		for (FVector& Exit : Tile.Exits) { Exit -= Minimum; }
		for (const FPanel& Panel : Panels)
		{
			const FVector Gap = (Panel.Base - Base).GetAbs();
			if (Gap.X > 1501. || Gap.Y > 1501. || Gap.Z > 601.) { continue; }
			Tile.Panels.Add(Panel);
			Tile.Panels.Last().Base -= Minimum;
		}
		FindWallCorners(Tile, Tile.Panels);
	}
	if (bDeep)
	{
		// Only open water can throw light past the walk. Let it spread to
		// neighbouring roof panels, including the edge above the walkway.
		for (const TPair<FIntVector, uint32>& Pair : Grid)
		{
			if (Pair.Key.Z != CapLevel) { continue; }
			FTile& LidTile = Tiles.FindChecked(Pair.Value);
			for (int32 Y = -1; Y <= 1; ++Y)
			{
				for (int32 X = -1; X <= 1; ++X)
				{
					const FIntVector Column = Pair.Key + FIntVector(X, Y, -1);
					if (!Voids.Contains(Grid.FindRef(Column))) { continue; }
					const FTile* Bed = Tiles.Find(Grid.FindRef(Column - FIntVector(0, 0, 2)));
					if (Bed && Bed->bFlooded) { LidTile.ReflectedPools.Add(Bed->Frame.GetTranslation()); }
				}
			}
		}
	}
	OutTiles.Append(MoveTemp(Tiles));
}

// Center a seam over each long straight bank. A doorway splits the
// usable seats, but still counts towards the length of the walk.
static void SelectDeepRimLights(const TMap<uint32, AcDarkChamber::FTile>& Tiles, TSet<uint32>& OutLights)
{
	using namespace AcDarkChamber;
	TMap<FIntPoint, uint32> Banks;
	TMap<FIntPoint, uint32> Walk;
	for (const TPair<uint32, FTile>& Pair : Tiles)
	{
		const FTile& Tile = Pair.Value;
		const FVector Base = Tile.Frame.GetTranslation();
		const FIntPoint Position(FMath::RoundToInt(Base.X / 1000.), FMath::RoundToInt(Base.Y / 1000.));
		if (Base.Z == 1200.) { Walk.Add(Position, Pair.Key); }
		if (Base.Z != 1800.) { continue; }
		const FVector Below = Base - FVector::UpVector * 600.;
		int32 Walls = 0;
		bool bDoor = false;
		for (const FPanel& Panel : Tile.Panels)
		{
			if (Panel.Height && (Panel.Base + Panel.Normal * 500.).Equals(Below, .01))
			{
				++Walls;
				bDoor |= Panel.bDoor;
			}
		}
		if (Walls == 2 && !bDoor) { OutLights.Add(Pair.Key); }
		if (Walls == 1)
		{
			Banks.Add(Position, bDoor ? 0u : Pair.Key);
		}
	}
	for (const TPair<FIntPoint, uint32>& Pair : Banks)
	{
		for (const FIntPoint Step : {FIntPoint(1, 0), FIntPoint(0, 1)})
		{
			if (Banks.Contains(Pair.Key - Step)) { continue; }
			TArray<uint32, TInlineAllocator<8>> Run;
			for (FIntPoint Key = Pair.Key; Banks.Contains(Key); Key += Step) { Run.Add(Banks.FindChecked(Key)); }
			if (Run.Num() < 4) { continue; }
			int32 Best = INDEX_NONE;
			for (int32 Index = 0; Index < Run.Num(); ++Index)
			{
				if (Run[Index] && (Best == INDEX_NONE ||
					FMath::Abs(Index * 2 + 1 - Run.Num()) < FMath::Abs(Best * 2 + 1 - Run.Num())))
				{
					Best = Index;
				}
			}
			if (Best == INDEX_NONE) { continue; }
			OutLights.Add(Run[Best]);
			// Both the high corner veins and the ten-metre lid barely
			// reach the tread. Rake even a single intervening solid bay.
			for (const int32 End : {-1, Run.Num()})
			{
				if (FMath::Abs(End - Best) < 2) { continue; }
				const int32 Seat = End + (Best - End) / 2;
				if (Run[Seat])
				{
					if (const uint32* Id = Walk.Find(Pair.Key + Step * Seat)) { OutLights.Add(*Id); }
				}
				// A door can push the lid seam off centre. If the midpoint
				// rake still leaves 20 m to the turn, catch the approach
				// from above instead of repeating the wall vein beside it.
				if (FMath::Abs(End - Seat) >= 2)
				{
					const int32 Approach = End < 0 ? 0 : Run.Num() - 1;
					if (Run[Approach]) { OutLights.Add(Run[Approach]); }
				}
			}
		}
	}
}

const AcDarkChamber::FTile* AcDarkChamber::FChamberSurvey::FindGalleryLight(uint16 Anchor, uint16 Seed,
	TFunctionRef<const FAcEnvCell*(uint32)> FindCell)
{
	if (!GalleryTiles.Contains(Anchor))
	{
		TMap<uint32, FTile> Room;
		MeasureGallery(Seed, FindCell, Room);
		const FTile* Tile = Room.Find(Anchor);
		if (!Tile) { return nullptr; }
		if (Tile->Gallery == EGallery::Deep) { SelectDeepRimLights(Room, DeepRimLights); }
		GalleryTiles.Append(MoveTemp(Room));
	}
	const FTile& Tile = GalleryTiles.FindChecked(Anchor);
	if (Tile.Gallery == EGallery::Deep && Tile.Frame.GetTranslation().Z >= 1200. && !DeepRimLights.Contains(Anchor))
	{
		return nullptr;
	}
	return &Tile;
}
