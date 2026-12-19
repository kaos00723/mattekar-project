#include "AcDarkChamber.h"

#include "AcWorldStreamerTypes.h"

bool AcDarkChamber::IsShaftHallCenter(const FAcEnvCell& Cell)
{
	return Cell.ShapeKey == 0x00BD0000 && Cell.Surfaces.Num() >= 2 &&
		Cell.Surfaces[0] == FloorSurface && Cell.Surfaces[1] == 0x0800017Bu;
}

// The two end bays have opposite frames. The central bay looks straight
// up the open shaft. Keep its lining and everything above it independent.
bool AcDarkChamber::MeasureShaftHall(const FAcEnvCell& Cell,
	TFunctionRef<const FAcEnvCell*(uint16)> FindCell, FTile& OutTile)
{
	constexpr uint32 Left = 0x01970000;
	constexpr uint32 Right = 0x019B0000;
	constexpr uint32 Lid = 0x00CA0000;
	const auto Neighbor = [&](const FAcEnvCell& From, uint16 Polygon) -> const FAcEnvCell*
	{
		const FAcEnvCellPortal* Link = From.Portals.FindByPredicate(
			[Polygon](const FAcEnvCellPortal& Portal) { return Portal.PolygonId == Polygon; });
		return Link ? FindCell(Link->OtherCell) : nullptr;
	};
	const FAcEnvCell* Center = &Cell;
	if (!IsShaftHallCenter(Cell))
	{
		const FAcEnvCell* End = Cell.ShapeKey == Lid ? Neighbor(Cell, 0) : &Cell;
		if (!End || (End->ShapeKey != Left && End->ShapeKey != Right)) { return false; }
		Center = Neighbor(*End, 7);
		if (!Center || !IsShaftHallCenter(*Center)) { return false; }
	}
	const FAcEnvCell* Shaft = Neighbor(*Center, 6);
	if (!Shaft || Shaft->ShapeKey != 0x00640000 || Neighbor(*Shaft, 4) != Center ||
		!Shaft->AcPos.Equals(Center->AcPos + FVector(0., 0., 6.), .002)) { return false; }

	// X runs the length of the room, +Y faces both passage mouths.
	const FRotator Turn(0., -Center->AcRot.Rotator().Yaw - 90., 0.);
	const FTransform Room(Turn, FVector(Center->AcPos.X * 100., -Center->AcPos.Y * 100., 0.));
	const auto Frame = [&](const FAcEnvCell& Part)
	{
		const FVector Delta = Part.AcPos - Center->AcPos;
		return FTransform(FRotator(0., -Part.AcRot.Rotator().Yaw - Turn.Yaw, 0.),
			Room.InverseTransformVectorNoScale(Delta * FVector(100., -100., 100.)));
	};
	bool bMember = Center == &Cell;
	for (const int32 Side : {-1, 1})
	{
		const FAcEnvCell* End = Neighbor(*Center, Side < 0 ? 8 : 7);
		const FVector Base(Side * 1000., 0., 0.);
		if (!End || End->ShapeKey != (Side < 0 ? Left : Right) || Neighbor(*End, 7) != Center ||
			End->Surfaces.Num() < 2 || End->Surfaces[0] != 0x0800017Bu || End->Surfaces[1] != FloorSurface ||
			!Frame(*End).GetTranslation().Equals(Base, .2) ||
			!Frame(*End).TransformVectorNoScale(FVector::XAxisVector).Equals(FVector(0., Side, 0.), .001))
		{
			return false;
		}
		const FAcEnvCell* Roof = Neighbor(*End, 8);
		if (!Roof || Roof->ShapeKey != Lid || Roof->Portals.Num() != 1 || Neighbor(*Roof, 0) != End ||
			Roof->Surfaces.IsEmpty() || Roof->Surfaces[0] != 0x0800017Cu ||
			!Frame(*Roof).GetTranslation().Equals(Base + FVector(0., 0., 600.), .2)) { return false; }
		bMember |= End == &Cell || Roof == &Cell;
	}
	if (!bMember) { return false; }

	OutTile = FTile();
	OutTile.Gallery = EGallery::ShaftHall;
	OutTile.Frame = Frame(Cell);
	OutTile.PassageChart = Room;
	for (int32 Bay = -1; Bay <= 1; ++Bay)
	{
		const FVector Base(Bay * 1000., 0., 0.);
		OutTile.Panels.Add(FPanel{Base});
		OutTile.Panels.Add(FPanel{Base - FVector(0., 500., 0.), FVector::YAxisVector, 600.});
		OutTile.Panels.Add(FPanel{Base + FVector(0., 500., 0.), -FVector::YAxisVector, 600., Bay != 0, 300., 500.});
		if (Bay != 0)
		{
			OutTile.Panels.Add(FPanel{FVector(Bay * 1500., 0., 0.), FVector(-Bay, 0., 0.), 600.});
		}
	}
	FindWallCorners(OutTile, OutTile.Panels);
	return true;
}
