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
	const int32 CapLevel = bJump ? 2 : 1;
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
		if (Grid.Contains(Key) || Key.Z < -1 || Key.Z > CapLevel || !Delta.Equals(Origin, .005) ||
			!Rotation.Equals(Cell->AcRot, .0001)) { return; }
		Grid.Add(Key, Id);
		const bool bCap = Key.Z == CapLevel;
		const bool bFloor = Cell->Surfaces.Contains(OchreFloor);
		if ((bCap && bFloor) || (Key.Z == -1 && !bFloor) || Cell->Surfaces.Contains(OchreRoof) != bCap) { return; }
		bHasBalcony |= bFloor && !Key.Z;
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
				if (bLow || bJump)
				{
					if ((bLow && !IsLowEntrance(*Cell)) || !Connect(Door, false)) { return; }
					++Doors;
				}
				else { Openings.Add(Door); }
			}
			Bounds += Full.Min * Mirror;
			Bounds += Full.Max * Mirror;
			Faces.Add({bFloor ? OchreWall : OchreUpperWall, -Axis, -5., 10. * Rise.Z - (bDoor ? 10. : 0.)});
			Panels.Add(FPanel{Position, -Outward, Rise.Z * 100., bDoor});
		}
		// Four corners, each joined to two others, form a closed 2x2 loop.
		if (bLow && Tile.Exits.Num() != (IsLowEntrance(*Cell) ? 3 : 2)) { return; }
		if (bJump && Cell->Portals.Num() != (bFloor ? 3 : Key.Z == 0 ? 2 : 4)) { return; }
		if (Openings.Num() != Cell->Portals.Num() || !AcEnvCellProfile::Matches(*Cell, Faces, Bounds, Openings)) { return; }
	}
	if (bJump)
	{
		if (Tiles.Num() != 4 || Doors != 4) { return; }
	}
	else if (bLow ? (Tiles.Num() != 8 || Doors != 1) : (!bHasBalcony || !bHasShaft)) { return; }

	// The same edges must see the same rock, whichever floor or upper
	// gallery we entered first. Limit each tile to touching neighbours.
	for (TPair<uint32, FTile>& Pair : Tiles)
	{
		FTile& Tile = Pair.Value;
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
	OutTiles.Append(MoveTemp(Tiles));
}
