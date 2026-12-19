#include "AcDarkChamber.h"

#include "AcEnvCellProfile.h"
#include "AcWorldStreamerTypes.h"
#include "Math/Box.h"

namespace
{
struct FFlatBay
{
	const FAcEnvCell* Body = nullptr;
	TArray<const FAcEnvCell*> Layers;
	TArray<uint16> Indices;
	TArray<AcDarkChamber::FPanel> Banks;
	double Crown = 0.;
};
}

static const FAcEnvCellPortal* FlatOpening(const FAcEnvCell& Cell, double Height)
{
	return Cell.Portals.FindByPredicate([Height](const FAcEnvCellPortal& Portal)
	{
		return Portal.bHasBounds && Portal.Min.Equals(FVector(-5., -5., Height), .002) &&
			Portal.Max.Equals(FVector(5., 5., Height), .002);
	});
}

bool AcDarkChamber::IsFlatRoomCandidate(const FAcEnvCell& Cell)
{
	return (Cell.Surfaces.Contains(FloorSurface) || Cell.Surfaces.Contains(OchreFloor)) &&
		FlatOpening(Cell, 6.);
}

// Only full-width connections grow the footprint. Test the return in the
// neighbour's own frame, since opposite faces can use different rotations.
static bool MeasureFlatLayer(const FAcEnvCell& Cell, bool bOchre, double Height,
	TFunctionRef<const FAcEnvCell*(uint16)> FindCell, FFlatBay& Bay, TArray<const FAcEnvCell*>& Pending,
	TArray<const FAcEnvCell*>& UpperLinks)
{
	using namespace AcDarkChamber;
	const FVector Half(5., 5., 0.);
	const FVector Rise(0., 0., Height);
	const FVector Mirror(1., -1., 1.);
	const bool bFloor = Bay.Body == &Cell;
	const bool bRoof = Height < 6.;
	const uint32 Wall = bFloor ? (bOchre ? OchreWall : 0x0800017Bu) : (bOchre ? OchreUpperWall : 0x0800018Au);
	TArray<AcEnvCellProfile::FFace> Faces;
	TArray<FBox> Openings;
	FBox Bounds(ForceInit);
	if (bFloor)
	{
		Faces.Add({bOchre ? OchreFloor : FloorSurface, FVector::UpVector, 0., 100.});
		Bounds += FBox(-Half, Half);
	}
	else { Openings.Emplace(-Half, Half); }
	if (bRoof)
	{
		Faces.Add({bOchre ? OchreRoof : 0x0800017Cu, -FVector::UpVector, -Height, 100.});
		Bounds += FBox(Rise - Half, Rise + Half);
	}
	else { Openings.Emplace(Rise - Half, Rise + Half); }

	const FVector Axes[] = {FVector::XAxisVector, -FVector::XAxisVector, FVector::YAxisVector, -FVector::YAxisVector};
	for (const FVector& Axis : Axes)
	{
		if (!Height) { break; }
		const FVector Side = Axis * 5.;
		const FVector Span = Half - Side.GetAbs();
		const FAcEnvCellPortal* Link = Cell.Portals.FindByPredicate([&](const FAcEnvCellPortal& Portal)
		{
			return Portal.bHasBounds && FMath::IsNearlyZero(Portal.Min.Z, .002) &&
				FMath::IsNearlyEqual(FVector::DotProduct(Portal.Min, Axis), 5., .002) &&
				FMath::IsNearlyEqual(FVector::DotProduct(Portal.Max, Axis), 5., .002);
		});
		const FVector Direction = Cell.AcRot.RotateVector(Axis);
		if (!Direction.Equals(FVector(FMath::RoundToDouble(Direction.X), FMath::RoundToDouble(Direction.Y), 0.), .0001))
		{
			return false;
		}
		if (Link && Link->Min.Equals(Side - Span, .002) && Link->Max.Equals(Side + Span + Rise, .002))
		{
			const FAcEnvCell* Next = FindCell(Link->OtherCell);
			if (!Next || !Next->AcPos.Equals(Cell.AcPos + Direction * 10., .002) ||
				!Next->Portals.ContainsByPredicate([&](const FAcEnvCellPortal& Back)
				{
					return Back.bHasBounds && FindCell(Back.OtherCell) == &Cell &&
						FMath::IsNearlyEqual((Back.Max - Back.Min).SizeSquared(), 100. + Height * Height, .01) &&
						Next->AcRot.RotateVector(Back.Min + Back.Max).Equals(Rise - Direction * 10., .002);
				}))
			{
				return false;
			}
			Openings.Emplace(Link->Min, Link->Max);
			(bFloor ? Pending : UpperLinks).AddUnique(Next);
			continue;
		}
		Bounds += (Side - Span) * Mirror;
		Bounds += (Side + Span + Rise) * Mirror;
		const FVector Outward = Direction * Mirror;
		FPanel& Panel = Bay.Banks.AddDefaulted_GetRef();
		Panel.Base = Outward * 500. + FVector::UpVector * (600. * (Bay.Layers.Num() - 1));
		Panel.Normal = -Outward;
		Panel.Height = Height * 100.;
		double Area = Height * 10.;
		if (Link)
		{
			const double DoorHeight = Link->Max.Z;
			const double Width = (Link->Max - Link->Min).Size2D();
			if (FMath::IsNearlyEqual(DoorHeight, 3., .002) && FMath::IsNearlyEqual(Width, 10. / 3., .002)) { Area -= 10.; }
			else if (bFloor && FMath::IsNearlyEqual(DoorHeight, 5., .002) && FMath::IsNearlyEqual(Width, 6., .002)) { Area -= 25.; }
			else if (bFloor && FMath::IsNearlyEqual(DoorHeight, 3.75, .002) && FMath::IsNearlyEqual(Width, 16. / 3., .002)) { Area -= 17.84; }
			else { return false; }
			if (!((Link->Min + Link->Max) * .5).Equals(Side + FVector(0., 0., DoorHeight * .5), .002)) { return false; }
			Panel.bDoor = true;
			Panel.HalfWidth = Width * 50.;
			Panel.DoorHeight = DoorHeight * 100.;
			Openings.Emplace(Link->Min, Link->Max);
		}
		Faces.Add({Wall, -Axis, -5., Area});
	}
	// A completely open interior storey has six portals and no drawn faces.
	if (Faces.IsEmpty()) { return Cell.Patches.IsEmpty() && Cell.Portals.Num() == 6 && Openings.Num() == 6; }
	return AcEnvCellProfile::Matches(Cell, Faces, Bounds, Openings);
}

static bool MeasureFlatBay(FFlatBay& Bay, bool bOchre, TFunctionRef<const FAcEnvCell*(uint16)> FindCell,
	TArray<const FAcEnvCell*>& Pending, TArray<const FAcEnvCell*>& UpperLinks)
{
	const FAcEnvCell* Layer = Bay.Body;
	while (Bay.Layers.Num() < 7)
	{
		Bay.Layers.Add(Layer);
		const FAcEnvCellPortal* Up = FlatOpening(*Layer, 6.);
		const bool bCap = !Up && Layer->Portals.Num() == 1 &&
			Layer->Patches.ContainsByPredicate([](const FAcEnvCellPatch& Patch)
			{
				return Patch.Normal.Z < -.99 && FMath::IsNearlyZero(Patch.Distance, .001);
			});
		const double Height = Up ? 6. : bCap ? 0. : 4.;
		if (!MeasureFlatLayer(*Layer, bOchre, Height, FindCell, Bay, Pending, UpperLinks)) { return false; }
		Bay.Crown += Height * 100.;
		if (!Up) { return true; }
		const FAcEnvCell* Above = FindCell(Up->OtherCell);
		if (!Above || !Above->AcPos.Equals(Layer->AcPos + FVector(0., 0., 6.), .002)) { return false; }
		const FAcEnvCellPortal* Back = FlatOpening(*Above, 0.);
		if (!Back || FindCell(Back->OtherCell) != Layer) { return false; }
		if (Bay.Indices.IsEmpty()) { Bay.Indices.Add(Back->OtherCell); }
		Bay.Indices.Add(Up->OtherCell);
		Layer = Above;
	}
	return false;
}

// A flat walk can have a different number of six-metre courses over each
// square. Never cross a mezzanine, a missing column or another finish.
bool AcDarkChamber::FChamberSurvey::MeasureFlatRoom(const FAcEnvCell& Cell,
	TFunctionRef<const FAcEnvCell*(uint16)> FindCell, FTile& OutTile)
{
	if (Cell.Patches.IsEmpty()) { return false; }
	// A reciprocal vertical link identifies this layer within the block.
	const FAcEnvCellPortal* Bottom = FlatOpening(Cell, 0.);
	const FAcEnvCellPortal* Link = Bottom ? Bottom : FlatOpening(Cell, 6.);
	const FAcEnvCell* OtherLayer = Link ? FindCell(Link->OtherCell) : nullptr;
	const FAcEnvCellPortal* Back = OtherLayer ? FlatOpening(*OtherLayer, Bottom ? 6. : 0.) : nullptr;
	if (!Back || FindCell(Back->OtherCell) != &Cell) { return false; }
	if (const FTile* Known = FlatTiles.Find(Back->OtherCell))
	{
		OutTile = *Known;
		return true;
	}
	const FAcEnvCell* Start = &Cell;
	while (const FAcEnvCellPortal* Down = FlatOpening(*Start, 0.))
	{
		const FAcEnvCell* Below = FindCell(Down->OtherCell);
		if (!Below || !Below->AcPos.Equals(Start->AcPos - FVector(0., 0., 6.), .002) ||
			Cell.AcPos.Z - Below->AcPos.Z > 36.01) { return false; }
		Start = Below;
	}
	if (!IsFlatRoomCandidate(*Start)) { return false; }
	const bool bOchre = Start->Surfaces.Contains(OchreFloor);
	TArray<const FAcEnvCell*> Pending{Start};
	TArray<const FAcEnvCell*> UpperLinks;
	TArray<FFlatBay> Bays;
	FBox Bounds(ForceInit);
	bool bWide = false;
	double Crown = 0.;
	for (int32 Index = 0; Index < Pending.Num(); ++Index)
	{
		FFlatBay& Bay = Bays.AddDefaulted_GetRef();
		Bay.Body = Pending[Index];
		if (!IsFlatRoomCandidate(*Bay.Body) || !FMath::IsNearlyEqual(Bay.Body->AcPos.Z, Start->AcPos.Z, .002) ||
			!MeasureFlatBay(Bay, bOchre, FindCell, Pending, UpperLinks) || Pending.Num() > 15) { return false; }
		if (!Index && !Bay.Layers.Contains(&Cell)) { return false; }
		Crown = FMath::Max(Crown, Bay.Crown);
		Bounds += Bay.Body->AcPos;
		bWide |= Bay.Banks.ContainsByPredicate([](const FPanel& Panel) { return Panel.bDoor && Panel.DoorHeight > 450.; });
	}
	for (const FAcEnvCell* Other : UpperLinks)
	{
		if (!Bays.ContainsByPredicate([Other](const FFlatBay& Bay) { return Bay.Layers.Contains(Other); })) { return false; }
	}
	// Keep the established low squares, jump shafts and dropped-centre
	// galleries with their existing owners and hand-tuned light seats.
	if ((Crown == 600. && (bOchre ? Bays.Num() == 4 : Bays.Num() > 8)) ||
		(bOchre && Bays.Num() == 1 && Crown == 1800. &&
			Bays[0].Banks.ContainsByPredicate([](const FPanel& Bank) { return Bank.bDoor && Bank.Base.Z > 0.; })) ||
		(bOchre && Bays.Num() == 9 && Crown == 1000. &&
			Bays.ContainsByPredicate([](const FFlatBay& Bay) { return Bay.Crown == 600.; }))) { return false; }
	Bays.Sort([](const FFlatBay& A, const FFlatBay& B)
	{
		return A.Body->AcPos.X == B.Body->AcPos.X ? A.Body->AcPos.Y < B.Body->AcPos.Y : A.Body->AcPos.X < B.Body->AcPos.X;
	});
	const FVector Scale(100., -100., 100.);
	const FVector Center = Bounds.GetCenter();
	OutTile = FTile();
	OutTile.Gallery = bOchre ? EGallery::OchreFlatRoom : EGallery::FlatRoom;
	OutTile.FlatCrown = Crown;
	if (bWide)
	{
		OutTile.bWideDoor = true;
		OutTile.PassageChart.SetTranslation(FVector(Center.X * 100., -Center.Y * 100., 0.));
	}
	for (const FFlatBay& Bay : Bays)
	{
		const FVector Base = (Bay.Body->AcPos - Center) * Scale;
		OutTile.Panels.Add(FPanel{Base});
		if (Bay.Crown < Crown) { OutTile.LowerLids.Add(Base + FVector::UpVector * Bay.Crown); }
		for (FPanel Bank : Bay.Banks)
		{
			Bank.Base += Base;
			OutTile.Panels.Add(Bank);
			if (bOchre && Bank.bDoor && !Bank.Base.Z) { OutTile.Exits.Add(Bank.Base); }
		}
	}
	// All courses in the same column share the corner survey. Measure the
	// connected group once per immutable block, including the light pass.
	for (const FFlatBay& Bay : Bays)
	{
		FTile Column = OutTile;
		Column.BayCrown = Bay.Crown;
		Column.Frame.SetTranslation((Bay.Body->AcPos - Center) * Scale);
		FindWallCorners(Column, Column.Panels);
		for (int32 Index = 0; Index < Bay.Layers.Num(); ++Index)
		{
			const FAcEnvCell& Layer = *Bay.Layers[Index];
			if (Layer.Patches.IsEmpty()) { continue; }
			Column.Frame = FTransform(FRotator(0., -Layer.AcRot.Rotator().Yaw, 0.), (Layer.AcPos - Center) * Scale);
			FlatTiles.Add(Bay.Indices[Index], Column);
		}
	}
	OutTile = FlatTiles.FindChecked(Back->OtherCell);
	return true;
}

// Space a wall vein away from existing placements on that bank. The slot
// resolver still checks the actual prop bounds and visible light sources.
static double BankPocketOffset(const FAcEnvCell& Cell, const AcDarkChamber::FPanel& Bank,
	const FVector& Base, const FVector& Strike, double Preferred)
{
	if (Bank.bDoor || Cell.Statics.IsEmpty()) { return Preferred; }
	const auto Clearance = [&](double Offset)
	{
		double Distance = 230.;
		const FVector Point = Bank.Base + Strike * Offset;
		for (const FAcScenePlacement& Static : Cell.Statics)
		{
			const FVector Placement = Base + (Static.AcPos - Cell.AcPos) * FVector(100., -100., 100.);
			Distance = FMath::Min(Distance, (Point - Placement).Size2D());
		}
		return Distance;
	};
	double Best = Clearance(Preferred);
	for (double Offset : {-282., 282.})
	{
		const double Score = Clearance(Offset);
		if (Score > Best)
		{
			Preferred = Offset;
			Best = Score;
		}
	}
	return Preferred;
}

// A high vault needs separate pools at walking height and overhead. In a
// column without a bank the low mineral is recessed into the actual tread.
static bool FitRaisedPocket(const FAcEnvCell& Cell, const AcDarkChamber::FTile& Tile, FTransform& OutMount,
	bool& bOutCeiling, TArray<uint16>& OutMembers)
{
	using namespace AcDarkChamber;
	const FVector Base = Tile.Frame.GetTranslation();
	const int32 Level = FMath::RoundToInt(Base.Z / 600.);
	const bool bRoof = Cell.Surfaces.Contains(Tile.IsOchre() ? OchreRoof : 0x0800017Cu);
	const bool bHigh = Tile.BayCrown > 1000.;
	const double Phase = Cell.AcPos.X * .413 + Cell.AcPos.Y * .227 + Cell.AcPos.Z * .31;
	const FPanel* Bank = nullptr;
	double Best = -1.e9;
	for (const FPanel& Panel : Tile.Panels)
	{
		if (!Panel.Height || !(Panel.Base + Panel.Normal * 500.).Equals(Base, .1)) { continue; }
		const double Score = FVector::DotProduct(Panel.Normal, Base) + 215. * FMath::Sin(Phase +
			Panel.Normal.X * 1.8 + Panel.Normal.Y * 3.2) - (Panel.bDoor ? 4000. : 0.);
		if (Score > Best) { Bank = &Panel; Best = Score; }
	}

	const double Grid = (Base.X - Base.Y) / 1000.;
	const bool bCrownSeat = (FMath::RoundToInt(Grid) & 1) == 0;
	const bool bCenter = Base.SizeSquared2D() < 1.;
	// In a sixteen-metre vault alternate high wall veins with overhead
	// ones. Only a real bank can carry the middle light. Both tiles
	// make the same choice, even along a step in the ceiling.
	const FVector Middle(Base.X, Base.Y, 600.);
	const bool bMiddleSeat = Tile.BayCrown == 1600. && !bCrownSeat &&
		Tile.Panels.ContainsByPredicate([&](const FPanel& Panel)
		{
			return Panel.Height && (Panel.Base + Panel.Normal * 500.).Equals(Middle, .1);
		});
	bOutCeiling = bRoof;
	if (!bHigh)
	{
		// Choose one of the two surfaces, even on the boundary of a
		// stepped ceiling. The pair shares a single retail-light minimum.
		if (bRoof != (bCenter || bCrownSeat)) { return false; }
	}
	else if (bRoof)
	{
		if (bMiddleSeat) { return false; }
	}
	else if (Level && !bMiddleSeat && ((Level & 1) || Tile.BayCrown - Base.Z < 900. || !Bank))
	{
		return false;
	}

	for (const FAcEnvCellPortal& Portal : Cell.Portals)
	{
		const bool bAbove = Portal.Min.Z > 5. && (!bMiddleSeat || Level > 0);
		if (bAbove || (bRoof && Portal.Max.Z < .01 && (!bHigh || (Level & 1))))
		{
			OutMembers.AddUnique(Portal.OtherCell);
		}
	}
	FVector Point = Base;
	FVector Strike(1., .82 * FMath::Cos(Phase * 2.), 0.);
	double Width = 1.74;
	double Roll = 0.;
	if (bRoof)
	{
		Point += FVector(156. * FMath::Cos(Phase), 178. * FMath::Sin(Phase), Tile.BayCrown - Base.Z);
		Width = Tile.BayCrown == 1600. ? 2.38 : bHigh ? 2.18 : 2.6;
		Roll = 90.;
	}
	else if (!Bank)
	{
		Point += FVector(222. * FMath::Cos(Phase), 228. * FMath::Sin(Phase), 0.);
		Width = 1.44;
		Roll = -90.;
	}
	else
	{
		Strike = FVector::CrossProduct(Bank->Normal, FVector::UpVector);
		const double Offset = Bank->bDoor ? (FMath::Sin(Phase) < 0. ? -1. : 1.) * (Bank->HalfWidth + 132.) :
			BankPocketOffset(Cell, *Bank, Base, Strike, 163. * FMath::Sin(Phase));
		const double Rise = (bMiddleSeat && Level ? 373. : 248.) + 48. * FMath::Cos(Phase);
		Point = Bank->Base + Strike * Offset + FVector::UpVector * Rise;
		if (Level) { Width = 1.2; }
	}
	const FVector Seat = bRoof || Bank ? Tile.LocalSeat(Point) : Tile.Frame.InverseTransformPosition(Point);
	FRotator Turn = Tile.Frame.InverseTransformVectorNoScale(Strike).Rotation();
	Turn.Roll = Roll;
	OutMount = FTransform(Turn, Seat, FVector(Width, 1., 1.));
	return true;
}

bool AcDarkChamber::FitFlatPocket(const FAcEnvCell& Cell, const AcDarkChamber::FTile& Tile, FTransform& OutMount,
	bool& bOutCeiling, TArray<uint16>& OutMembers)
{
	using namespace AcDarkChamber;
	if (Tile.BayCrown > 600.) { return FitRaisedPocket(Cell, Tile, OutMount, bOutCeiling, OutMembers); }
	// One candidate per ten-metre bay. Prefer a bank facing the entrance
	// and use the ceiling to carry light over a crossing or the center.
	FVector Base = Tile.Frame.GetTranslation();
	const bool bLid = Base.Z > 500.;
	Base.Z = 0.;
	const FPanel* Bank = nullptr;
	double Score = -1.e9;
	int32 Bays = 0;
	for (const FPanel& Panel : Tile.Panels)
	{
		if (!Panel.Height) { ++Bays; continue; }
		if (Panel.bDoor || !(Panel.Base + Panel.Normal * 500.).Equals(Base, .1)) { continue; }
		double Weight = FVector::DotProduct(Base, Panel.Normal);
		for (const FPanel& Other : Tile.Panels)
		{
			if (Other.bDoor && (Other.Base + Other.Normal * 500.).Equals(Base, .1))
			{
				Weight -= 2000. * FVector::DotProduct(Panel.Normal, Other.Normal);
			}
		}
		if (Weight > Score) { Bank = &Panel; Score = Weight; }
	}
	const double Phase = Cell.AcPos.X * .413 + Cell.AcPos.Y * .227;
	const int32 Course = FMath::RoundToInt((Base.X - Base.Y) / 1000.);
	// Either light in a pair may stand down for a small retail pool.
	// Pull the surviving seat toward the join so it carries into both bays.
	const bool bPair = Bays == 2;
	bOutCeiling = !Bank || (Base.SizeSquared2D() > 1. && (Course & 1) == 0) ||
		(bPair && FMath::Abs(FVector::DotProduct(Base, Bank->Normal)) > 1.);
	if (bOutCeiling != bLid) { return false; }
	FVector Point = Base + FVector(101. * FMath::Cos(Phase), 118. * FMath::Sin(Phase), 600.);
	FVector Strike(1., .76 * FMath::Cos(Phase * 2.), 0.);
	if (bLid)
	{
		if (bPair) { Point -= Base * .58; }
		OutMembers.Add(Cell.Portals[0].OtherCell);
	}
	else
	{
		Strike = FVector::CrossProduct(Bank->Normal, FVector::UpVector);
		const double Offset = 139. * FMath::Sin(Phase);
		const double Along = Tile.IsOchre() ? BankPocketOffset(Cell, *Bank, Base, Strike, Offset) : Offset;
		Point = Bank->Base + Strike * Along + FVector::UpVector * (236. + 48. * FMath::Cos(Phase));
		if (bPair) { Point -= Strike * (.64 * FVector::DotProduct(Point, Strike)); }
		for (const FAcEnvCellPortal& Portal : Cell.Portals)
		{
			if (Portal.Min.Z > 5.) { OutMembers.Add(Portal.OtherCell); }
		}
	}
	const FVector Seat = Tile.LocalSeat(Point);
	FRotator Turn = Tile.Frame.InverseTransformVectorNoScale(Strike).Rotation();
	if (bLid) { Turn.Roll = 90.; }
	OutMount = FTransform(Turn, Seat, FVector(bLid ? 2.60 : 1.72, 1., 1.));
	return true;
}
