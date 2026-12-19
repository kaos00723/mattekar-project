#include "AcDarkChamber.h"

#include "AcWorldStreamerTypes.h"

namespace AcDarkChamber
{
static constexpr uint32 RavineWall = 0x0800018A;
static constexpr uint32 RavineRoof = 0x0800017C;

bool IsBridgeDeck(const FAcEnvCell& Cell)
{
	return Cell.Surfaces.Contains(FloorSurface) && Cell.Surfaces.Contains(RavineRoof) &&
		Cell.Patches.ContainsByPredicate([&Cell](const FAcEnvCellPatch& Patch)
		{
			return Patch.Normal.Z > .999 && FMath::IsNearlyEqual(Patch.Distance, 6., .002) &&
				Cell.Surfaces.IsValidIndex(Patch.Slot) && Cell.Surfaces[Patch.Slot] == FloorSurface;
		});
}

static bool IsRavineLid(const FAcEnvCell& Cell)
{
	return Cell.ShapeKey == 0x00CA0000 && Cell.Surfaces.Contains(RavineRoof) && Cell.Portals.Num() == 1;
}

static bool IsRavineDoor(const FAcEnvCellPortal& Portal)
{
	const FVector Span = Portal.Max - Portal.Min;
	return FMath::IsNearlyEqual(Span.Z, 3., .002) && FMath::IsNearlyEqual(Span.Size2D(), 10. / 3., .002);
}

// A bridge can be four co-located cells with different outlines. Keep their
// individual faces and share only the outer wall field across the stack.
static bool ReadRavineTile(const FAcEnvCell& Cell, int32 Level, const FTransform& Frame, TArray<FPanel>& Panels)
{
	const FVector Mirror(1., -1., 1.);
	const FVector Base = Frame.GetTranslation();
	bool bTread = false;
	for (const FAcEnvCellPatch& Patch : Cell.Patches)
	{
		if (!Cell.Surfaces.IsValidIndex(Patch.Slot) || Patch.Outline.Num() < 3) { return false; }
		const uint32 Surface = Cell.Surfaces[Patch.Slot];
		if (Level == 4)
		{
			if (Surface != RavineRoof || Patch.Normal.Z > -.999 || !FMath::IsNearlyZero(Patch.Distance, .002)) { return false; }
			continue;
		}
		if (Level == 0)
		{
			if (Surface == FloorSurface && Patch.Normal.Z > .999 &&
				(FMath::IsNearlyZero(Patch.Distance, .002) || FMath::IsNearlyEqual(Patch.Distance, 6., .002)))
			{
				bTread = true;
				continue;
			}
			if (Surface != 0x0800017B && Surface != RavineRoof) { return false; }
			// Only outer walls contribute to the shared room relief.
			if (!FMath::IsNearlyEqual(Patch.Distance, -5., .002)) { continue; }
		}
		else if (Surface != RavineWall || !FMath::IsNearlyEqual(Patch.Distance, -5., .002)) { return false; }
		if (FMath::Abs(Patch.Normal.Z) > .001) { return false; }
		const FVector Normal = Frame.TransformVectorNoScale(Patch.Normal * Mirror).GridSnap(1.);
		const FVector Centre = Base - Normal * 500.;
		if (Panels.ContainsByPredicate([&](const FPanel& Panel)
			{ return Panel.Base == Centre && Panel.Normal == Normal; })) { continue; }
		const bool bDoor = Cell.Portals.ContainsByPredicate([&](const FAcEnvCellPortal& Portal)
		{
			return IsRavineDoor(Portal) && ((Portal.Min + Portal.Max) * .5 + Patch.Normal * 5.).Size2D() < .01;
		});
		Panels.Add(FPanel{Centre, Normal, 600., bDoor});
	}
	return !Cell.Patches.IsEmpty() && (Level != 0 || bTread);
}

void MeasureRavine(uint32 Seed, TFunctionRef<const FAcEnvCell*(uint32)> FindCell, TMap<uint32, FTile>& OutTiles)
{
	const FAcEnvCell* Start = FindCell(Seed);
	if (!Start || (!IsBridgeDeck(*Start) && !IsRavineLid(*Start))) { return; }
	const FVector Origin = Start->AcPos - FVector(0., 0., IsRavineLid(*Start) ? 24. : 0.);
	TArray<uint32> Pending{Seed};
	TMap<uint32, FTile> Tiles;
	TMap<FIntPoint, uint32> Columns;
	TArray<FPanel> Panels;
	FVector Minimum = FVector::ZeroVector;
	bool bHasBridge = false;
	while (!Pending.IsEmpty())
	{
		const uint32 Id = Pending.Pop();
		if (Tiles.Contains(Id)) { continue; }
		const FAcEnvCell* Cell = FindCell(Id);
		if (!Cell) { return; }
		const FVector Delta = Cell->AcPos - Origin;
		const FIntPoint Key(FMath::RoundToInt(Delta.X / 10.), FMath::RoundToInt(-Delta.Y / 10.));
		const int32 Level = FMath::RoundToInt(Delta.Z / 6.);
		const FQuat Turn = FRotator(0., 90. * FMath::RoundToInt(Cell->AcRot.Rotator().Yaw / 90.), 0.).Quaternion();
		if (Level < 0 || Level > 4 || !Cell->AcRot.Equals(Turn, .0001) ||
			!Delta.Equals(FVector(Key.X * 10., Key.Y * -10., Level * 6.), .005)) { return; }
		if (Level == 4 && !IsRavineLid(*Cell)) { return; }
		uint32& Layers = Columns.FindOrAdd(Key);
		if (Level && (Layers & (1u << Level))) { return; }
		Layers |= 1u << Level;
		bHasBridge |= Level == 0 && IsBridgeDeck(*Cell);
		const FVector Base(Key.X * 1000., Key.Y * 1000., Level * 600.);
		Minimum = Minimum.ComponentMin(Base);
		FTile& Tile = Tiles.Add(Id);
		Tile.Frame = FTransform(Turn.Inverse(), Base);
		Tile.Gallery = EGallery::Ravine;
		if (!ReadRavineTile(*Cell, Level, Tile.Frame, Panels)) { return; }
		for (const FAcEnvCellPortal& Portal : Cell->Portals)
		{
			if (!Portal.bHasBounds) { return; }
			// Stop at side passages, but follow the full arch under a bridge.
			if (IsRavineDoor(Portal)) { continue; }
			const uint32 Next = (Seed & 0xffff0000u) | Portal.OtherCell;
			const FAcEnvCell* Other = FindCell(Next);
			if (!Other || !Other->Portals.ContainsByPredicate([Id](const FAcEnvCellPortal& Back)
				{ return Back.bHasBounds && Back.OtherCell == (Id & 0xffffu); })) { return; }
			Pending.Add(Next);
		}
	}
	if (!bHasBridge) { return; }
	for (const TPair<FIntPoint, uint32>& Column : Columns)
	{
		// A floor, three six-metre wall courses and a flat lid.
		if (Column.Value != 0x1fu) { return; }
	}
	for (TPair<uint32, FTile>& Pair : Tiles)
	{
		FTile& Tile = Pair.Value;
		const FVector Base = Tile.Frame.GetTranslation();
		Tile.Frame.AddToTranslation(-Minimum);
		for (const FPanel& Panel : Panels)
		{
			if ((Panel.Base - Base).SizeSquared2D() > 1700. * 1700.) { continue; }
			Tile.Panels.Add(Panel);
			Tile.Panels.Last().Base -= Minimum;
		}
		FindWallCorners(Tile, Tile.Panels);
	}
	OutTiles.Append(MoveTemp(Tiles));
}

// Alternate high cold seams with smaller wall pockets below them. Each
// checks for a retained fixture in its own course and the adjoining one.
const FTile* FChamberSurvey::FindRavineLight(const FAcEnvCell& Cell,
	TFunctionRef<const FAcEnvCell*(uint16)> FindCell, bool& bOutCeiling, TArray<uint16>& OutMembers)
{
	const bool bLid = IsRavineLid(Cell);
	if (!bLid && !Cell.Surfaces.Contains(RavineWall)) { return nullptr; }
	const auto Vertical = [](const FAcEnvCell& Part, double Height)
	{
		return Part.Portals.FindByPredicate([Height](const FAcEnvCellPortal& Portal)
		{
			return Portal.bHasBounds && FMath::IsNearlyEqual(Portal.Min.Z, Height, .002) &&
				FMath::IsNearlyEqual(Portal.Max.Z, Height, .002);
		});
	};
	const FAcEnvCellPortal* Link = Vertical(Cell, bLid ? 0. : 6.);
	const FAcEnvCell* Upper = Link ? FindCell(Link->OtherCell) : nullptr;
	if (!Upper || !Upper->Surfaces.Contains(RavineWall)) { return nullptr; }
	const FAcEnvCellPortal* Top = Vertical(*Upper, 6.);
	const FAcEnvCell* Lid = Top ? FindCell(Top->OtherCell) : nullptr;
	if (!Lid || !IsRavineLid(*Lid)) { return nullptr; }
	const FAcEnvCellPortal* Anchor = bLid ? Top : Vertical(*Upper, 0.);
	if (!Anchor || FindCell(Anchor->OtherCell) != &Cell) { return nullptr; }
	if (!RavineTiles.Contains(Top->OtherCell))
	{
		MeasureRavine(Top->OtherCell, [&](uint32 Id) { return FindCell(static_cast<uint16>(Id)); }, RavineTiles);
	}
	const FTile* Tile = RavineTiles.Find(Anchor->OtherCell);
	if (!Tile) { return nullptr; }
	const FVector Base = Tile->Frame.GetTranslation();
	const int32 Phase = FMath::RoundToInt((Base.X + Base.Y) / 1000.);
	if (bLid != ((Phase & 1) == 0)) { return nullptr; }
	bOutCeiling = bLid;
	OutMembers.Add(Anchor->OtherCell);
	OutMembers.Add(Link->OtherCell);
	return Tile;
}
}
