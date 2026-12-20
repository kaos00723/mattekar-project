#include "AcDarkChamber.h"

#include "AcWorldStreamerTypes.h"

namespace AcDarkChamber
{
bool IsMineSeed(const FAcEnvCell& Cell)
{
	return Cell.ShapeKey == 0x016E0000 && (Cell.Surfaces.Contains(OchreFloor) || Cell.Surfaces.Contains(FloorSurface));
}

struct FMineColumn
{
	uint32 Floor = 0;
	uint32 Cap = 0;
};

struct FMineRun
{
	TMap<FIntPoint, FMineColumn> Grid;
	FVector Start = FVector::ZeroVector;
	FVector Origin = FVector::ZeroVector;
	bool bDark = false;
	bool bFolded = false;

	FIntPoint KeyAt(const FVector& Position) const
	{
		const FVector Delta = Position - Start;
		return FIntPoint(FMath::RoundToInt(Delta.X / 10.), FMath::RoundToInt(Delta.Y / 10.));
	}
};

static FQuat MineTurn(const FAcEnvCell& Cell)
{
	const int32 Quarter = FMath::RoundToInt(Cell.AcRot.Rotator().Yaw / 90.);
	return FRotator(0., Quarter * 90., 0.).Quaternion();
}

static bool MineFinish(const FAcEnvCell& Cell, bool bDark, bool bCap)
{
	const uint32 Floor = bDark ? FloorSurface : OchreFloor;
	const uint32 Roof = bDark ? 0x0800017Cu : OchreRoof;
	const uint32 Wall = bDark ? (bCap ? 0x0800018Au : 0x0800017Bu) : (bCap ? OchreUpperWall : OchreWall);
	bool bHorizontal = false;
	for (const FAcEnvCellPatch& Patch : Cell.Patches)
	{
		if (!Cell.Surfaces.IsValidIndex(Patch.Slot) || Patch.Outline.Num() < 3) { return false; }
		const bool bPlane = bCap ? Patch.Normal.Z < -.99 : Patch.Normal.Z > .99;
		const bool bFold = bCap && Cell.ShapeKey == 0x016D0000;
		if (!bFold && !bPlane && !FMath::IsNearlyZero(Patch.Normal.Z, .001)) { return false; }
		if (Cell.Surfaces[Patch.Slot] != (bFold || bPlane ? (bCap ? Roof : Floor) : Wall)) { return false; }
		if (bPlane && !bCap && !FMath::IsNearlyZero(Patch.Distance, .002)) { return false; }
		bHorizontal |= bPlane;
	}
	return bHorizontal && Cell.AcRot.Equals(MineTurn(Cell), .0001);
}

static bool MineReturn(const FAcEnvCell& Cell, uint32 Id, const FAcEnvCellPortal& Portal, const FAcEnvCell& Other)
{
	const auto Across = [&](const FVector& P)
	{
		return Other.AcRot.UnrotateVector(Cell.AcPos - Other.AcPos + Cell.AcRot.RotateVector(P));
	};
	const FVector A = Across(Portal.Min);
	const FVector B = Across(Portal.Max);
	return Other.Portals.ContainsByPredicate([&](const FAcEnvCellPortal& Back)
	{
		return Back.bHasBounds && Back.OtherCell == (Id & 0xffffu) &&
			Back.Min.Equals(A.ComponentMin(B), .003) && Back.Max.Equals(A.ComponentMax(B), .003);
	});
}

// Follow only full-height, full-width openings. Each walkable bay owns
// its own lid, including the half-bay where the ceiling folds up along
// the diagonal. Neither a shared flat lid nor a doorway can seed a mine.
static bool ReadMine(uint32 Seed, TFunctionRef<const FAcEnvCell*(uint32)> FindCell,
	FMineRun& OutRun)
{
	const FAcEnvCell* Start = FindCell(Seed);
	if (!Start) { return false; }
	OutRun.Start = Start->AcPos;
	OutRun.bDark = Start->Surfaces.Contains(FloorSurface);
	TArray<uint32> Pending{Seed};
	FBox Bounds(ForceInit);
	while (!Pending.IsEmpty())
	{
		const uint32 Id = Pending.Pop(EAllowShrinking::No);
		const FAcEnvCell* Cell = FindCell(Id);
		if (!Cell) { return false; }
		const FVector Delta = Cell->AcPos - Start->AcPos;
		const FIntPoint Key = OutRun.KeyAt(Cell->AcPos);
		if (!Delta.Equals(FVector(Key.X * 10., Key.Y * 10., 0.), .005)) { return false; }
		if (const FMineColumn* Seen = OutRun.Grid.Find(Key))
		{
			if (Seen->Floor != Id) { return false; }
			continue;
		}
		if (!MineFinish(*Cell, OutRun.bDark, false)) { return false; }
		uint32 Cap = 0;
		for (const FAcEnvCellPortal& Portal : Cell->Portals)
		{
			if (!Portal.bHasBounds) { return false; }
			const FVector Size = Portal.Max - Portal.Min;
			const uint32 Next = (Seed & 0xffff0000u) | Portal.OtherCell;
			const FAcEnvCell* Other = FindCell(Next);
			if (!Other || Next == Id || !MineReturn(*Cell, Id, Portal, *Other)) { return false; }
			if (Size.Equals(FVector(10., 10., 0.), .002))
			{
				if (Cap || !Portal.Min.Equals(FVector(-5., -5., 6.), .002) ||
					!(Other->AcPos - Cell->AcPos).Equals(FVector(0., 0., 6.), .005) ||
					!MineFinish(*Other, OutRun.bDark, true)) { return false; }
				const bool bFold = Other->ShapeKey == 0x016D0000;
				const bool bDiagonal = bFold || Other->ShapeKey == 0x016F0000;
				if (bDiagonal != IsMineSeed(*Cell) || (bDiagonal && !Other->AcRot.Equals(Cell->AcRot, .0001))) { return false; }
				OutRun.bFolded |= bFold;
				Cap = Next;
			}
			else if (FMath::IsNearlyEqual(Size.Z, 6., .002) && FMath::IsNearlyEqual(Size.Size2D(), 10., .002))
			{
				Pending.Add(Next);
			}
			else if (Size.Z < 2.99 || Size.Z > 5.01 || Size.Size2D() > 6.01 || !FMath::IsNearlyZero(Portal.Min.Z, .002))
			{
				return false;
			}
		}
		if (!Cap) { return false; }
		OutRun.Grid.Add(Key, FMineColumn{Id, Cap});
		Bounds += Cell->AcPos;
	}
	// Use a common local origin for both the rock and the light mounts.
	// Large landblock coordinates lose detail in the material UVs.
	OutRun.Origin = Bounds.GetCenter();
	return true;
}

const FMineRun* FChamberSurvey::FindRun(uint16 Floor, TFunctionRef<const FAcEnvCell*(uint32)> FindCell)
{
	if (const TSharedPtr<const FMineRun>* Seen = RunsByFloor.Find(Floor)) { return Seen->Get(); }
	// Only index complete runs. Missing links may arrive later in a streamed block.
	FMineRun Run;
	if (!ReadMine(Floor, FindCell, Run)) { return nullptr; }
	TSharedPtr<const FMineRun> Shared = MakeShared<FMineRun>(MoveTemp(Run));
	for (const TPair<FIntPoint, FMineColumn>& Pair : Shared->Grid)
	{
		RunsByFloor.Add(static_cast<uint16>(Pair.Value.Floor), Shared);
	}
	return Shared.Get();
}

static FTransform MineFrame(const FAcEnvCell& Cell, const FVector& Origin)
{
	return FTransform(MineTurn(Cell).Inverse(), ((Cell.AcPos - Origin) * FVector(100., -100., 100.)).GridSnap(1.));
}

static void MinePanels(const FAcEnvCell& Cell, const FVector& Origin, bool bCap, TArray<FPanel>& Panels)
{
	const FTransform Frame = MineFrame(Cell, Origin);
	const FVector Mirror(1., -1., 1.);
	const FVector Base = Frame.GetTranslation();
	if (!bCap) { Panels.Add(FPanel{Base, FVector::UpVector}); }
	else if (Cell.ShapeKey == 0x016D0000) { return; } // The folded edge continues the bank below.
	const int32 First = Panels.Num();
	for (const FAcEnvCellPatch& Patch : Cell.Patches)
	{
		if (!FMath::IsNearlyZero(Patch.Normal.Z, .001)) { continue; }
		const FVector Normal = Frame.TransformVectorNoScale(Patch.Normal * Mirror).GetSafeNormal();
		bool bSeen = false;
		for (int32 Index = First; Index < Panels.Num(); ++Index)
		{
			if (Panels[Index].Normal.Equals(Normal, .001)) { bSeen = true; break; }
		}
		if (bSeen) { continue; }
		const FVector Position = Base + Normal * (Patch.Distance * 100.);
		FPanel Panel{Position, Normal, bCap ? 400. : 600.};
		for (const FAcEnvCellPortal& Portal : Cell.Portals)
		{
			const FVector Size = Portal.Max - Portal.Min;
			if (Size.Z < .01 || Size.Z >= 5.99) { continue; }
			const FVector Center = (Portal.Min + Portal.Max) * FVector(.5, .5, 0.);
			if (!(Center - Patch.Normal * Patch.Distance).IsNearlyZero(.002)) { continue; }
			Panel.bDoor = true;
			Panel.HalfWidth = Size.Size2D() * 50.;
			Panel.DoorHeight = Size.Z * 100.;
			break;
		}
		Panels.Add(Panel);
	}
}

// One world-aligned field spans the whole run. Only the surrounding
// eight bays can touch this tile, even in a several-hundred-cell mine.
static FTile MineTile(const FIntPoint& Key, const FMineRun& Run, TFunctionRef<const FAcEnvCell*(uint32)> FindCell)
{
	FTile Tile;
	Tile.Gallery = Run.bDark ? EGallery::DarkMine : EGallery::OchreMine;
	const FAcEnvCell& Floor = *FindCell(Run.Grid.FindChecked(Key).Floor);
	Tile.Frame = MineFrame(Floor, Run.Origin);
	for (int32 Y = -1; Y <= 1; ++Y)
	{
		for (int32 X = -1; X <= 1; ++X)
		{
			const FMineColumn* Column = Run.Grid.Find(Key + FIntPoint(X, Y));
			if (!Column) { continue; }
			MinePanels(*FindCell(Column->Floor), Run.Origin, false, Tile.Panels);
			MinePanels(*FindCell(Column->Cap), Run.Origin, true, Tile.Panels);
		}
	}
	FindWallCorners(Tile, Tile.Panels);
	if (!Run.bDark)
	{
		for (const FAcEnvCellPortal& Portal : Floor.Portals)
		{
			if (Portal.Max.Z - Portal.Min.Z < .01) { continue; }
			const FVector Center = (Portal.Min + Portal.Max) * FVector(50., -50., 0.);
			Tile.Exits.Add(Tile.Frame.TransformPosition(Center));
		}
	}
	return Tile;
}

void MeasureMine(uint32 Seed, TFunctionRef<const FAcEnvCell*(uint32)> FindCell, TMap<uint32, FTile>& OutTiles)
{
	FMineRun Run;
	if (!ReadMine(Seed, FindCell, Run) || !Run.bFolded) { return; }
	for (const TPair<FIntPoint, FMineColumn>& Pair : Run.Grid)
	{
		FTile Tile = MineTile(Pair.Key, Run, FindCell);
		OutTiles.Add(Pair.Value.Floor, Tile);
		Tile.Frame = MineFrame(*FindCell(Pair.Value.Cap), Run.Origin);
		Tile.Exits.Reset();
		OutTiles.Add(Pair.Value.Cap, MoveTemp(Tile));
	}
}

// Warm cuts lead around diagonal bends. Cooler seams over open bays
// break up the long runs. Count retail lights in both halves of the bay.
bool FindMineSeat(const FAcEnvCell& Cell, TFunctionRef<const FAcEnvCell*(uint16)> FindCell,
	FTile& OutTile, FVector& OutPoint, FVector& OutStrike, bool& bOutCeiling, TArray<uint16>& OutMembers,
	FChamberSurvey* Survey)
{
	const bool bLower = Cell.Surfaces.Contains(OchreFloor) || Cell.Surfaces.Contains(FloorSurface);
	if (!bLower && !Cell.Surfaces.Contains(OchreRoof) && !Cell.Surfaces.Contains(0x0800017Cu)) { return false; }
	const FAcEnvCellPortal* Link = Cell.Portals.FindByPredicate([](const FAcEnvCellPortal& Portal)
	{
		return Portal.bHasBounds && (Portal.Max - Portal.Min).Equals(FVector(10., 10., 0.), .002);
	});
	if (!Link) { return false; }
	const FAcEnvCell* Other = FindCell(Link->OtherCell);
	if (!Other) { return false; }
	const FAcEnvCell& Floor = bLower ? Cell : *Other;
	const FAcEnvCell& Cap = bLower ? *Other : Cell;
	const bool bBank = IsMineSeed(Floor);
	const bool bRaised = Cap.Patches.ContainsByPredicate([](const FAcEnvCellPatch& Patch)
	{
		return Patch.Normal.Z < -.99 && FMath::IsNearlyEqual(Patch.Distance, -4., .002);
	});
	if (!bBank && !bRaised && Cap.ShapeKey != 0x00CA0000) { return false; }
	const int32 X = FMath::RoundToInt(Floor.AcPos.X / 10.);
	const int32 Y = FMath::RoundToInt(Floor.AcPos.Y / 10.);
	const uint32 Phase = HashCombineFast(GetTypeHash(X), GetTypeHash(Y));
	// Every bay has a seat. Offset alternating seams onto intact banks
	// to rake the walk between ceiling pools. Never seat one in a gate.
	const bool bSide = !bBank && ((X + Y) & 1) == 0;
	if (bBank && !bLower) { return false; }
	if (!bBank && bLower && !bSide) { return false; }
	const FAcEnvCellPortal* Back = Other->Portals.FindByPredicate([&](const FAcEnvCellPortal& Portal)
	{
		return FindCell(Portal.OtherCell) == &Cell;
	});
	if (!Back) { return false; }
	const uint16 Seed = bLower ? Back->OtherCell : Link->OtherCell;
	const auto Find = [&](uint32 Id) { return FindCell(static_cast<uint16>(Id)); };
	FChamberSurvey Local;
	const FMineRun* Run = (Survey ? *Survey : Local).FindRun(Seed, Find);
	if (!Run || !Run->bFolded) { return false; }
	const FMineColumn* Column = Run->Grid.Find(Run->KeyAt(Floor.AcPos));
	if (!Column || Find(Column->Cap) != &Cap) { return false; }
	OutTile = MineTile(Run->KeyAt(Floor.AcPos), *Run, Find);
	const FVector Base = OutTile.Frame.GetTranslation();
	const FPanel* Side = bSide ? OutTile.Panels.FindByPredicate([&](const FPanel& Panel)
	{
		return Panel.Height && !Panel.bDoor && (Panel.Base + Panel.Normal * 500.).Equals(Base, .1);
	}) : nullptr;
	if (bLower != (bBank || Side)) { return false; }
	const double Along = 154. * FMath::Sin(Floor.AcPos.X * .387 + Floor.AcPos.Y * .243);
	if (bBank)
	{
		const FVector Normal = OutTile.Frame.TransformVectorNoScale(FVector(1., 1., 0.).GetSafeNormal());
		const FVector Strike = FVector::CrossProduct(Normal, FVector::UpVector);
		OutStrike = OutTile.Frame.InverseTransformVectorNoScale(Strike);
		OutPoint = OutTile.Frame.GetTranslation() + Along * Strike + FVector::UpVector * (218. + 39. * ((Phase >> 1) & 3));
	}
	else if (Side)
	{
		const FVector Strike = FVector::CrossProduct(Side->Normal, FVector::UpVector);
		OutStrike = OutTile.Frame.InverseTransformVectorNoScale(Strike);
		OutPoint = Side->Base + Along * Strike + FVector::UpVector * (165. + 34. * ((Phase >> 2) & 3));
	}
	else
	{
		OutTile.Frame = MineFrame(Cell, Run->Origin);
		OutPoint = OutTile.Frame.GetTranslation() + FVector(Along, (Phase & 2) ? 112. : -78., bRaised ? 400. : 0.);
		OutStrike = FRotator(0., Phase % 180, 0.).Vector();
	}
	bOutCeiling = !bLower;
	OutMembers.Add(Back->OtherCell);
	OutMembers.Add(Link->OtherCell);
	return true;
}
}
