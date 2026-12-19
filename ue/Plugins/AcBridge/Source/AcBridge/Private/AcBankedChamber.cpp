#include "AcDarkChamber.h"

#include "AcEnvCellPatch.h"
#include "AcExcavatedChamberFit.h"
#include "AcExcavatedPassageMesh.h"
#include "AcNarrowPassage.h"
#include "ProceduralMeshComponent.h"

// The banked caves share a ten-metre grid, including mirrored split entrances,
// diagonal corners and paired ramps. Only classify surfaces the cell draws.
// In particular, the two halves of a door can have different finishes.
static bool IsBankedShape(uint32 Shape)
{
	const uint32 Family = Shape >> 16;
	return (Family >= 0x1EC && Family <= 0x1EF) ||
		(Family >= 0x276 && Family <= 0x277) ||
		(Family >= 0x27A && Family <= 0x286) ||
		(Family >= 0x288 && Family <= 0x299) || Family == 0x2AE ||
		(Family >= 0x41D && Family <= 0x422);
}

static bool HasBankFinish(const FAcEnvCell& Cell, bool bOchre)
{
	if (!IsBankedShape(Cell.ShapeKey) || Cell.Patches.IsEmpty()) { return false; }
	for (const FAcEnvCellPatch& Patch : Cell.Patches)
	{
		if (!Cell.Surfaces.IsValidIndex(Patch.Slot) || Patch.Outline.Num() < 3) { return false; }
		const uint32 Finish = Cell.Surfaces[Patch.Slot];
		if (bOchre)
		{
			if ((Finish < 0x08000246u || Finish > 0x0800024Au) && Finish != AcDarkChamber::OchreRoof) { return false; }
		}
		else if (Finish != AcDarkChamber::FloorSurface && Finish != 0x0800017Bu && Finish != 0x0800017Cu &&
			Finish != 0x0800018Au && Finish != 0x080003B8u && Finish != 0x080003B9u) { return false; }
	}
	return true;
}

bool AcDarkChamber::IsBankedRoomCandidate(const FAcEnvCell& Cell)
{
	return IsBankedShape(Cell.ShapeKey) && (Cell.Surfaces.Contains(FloorSurface) || Cell.Surfaces.Contains(OchreFloor));
}

static TArray<FVector> BankOutline(const FAcEnvCellPatch& Patch)
{
	const FVector Along = AcEnvCellPatch::Along(Patch.Normal);
	const FVector Up = FVector::CrossProduct(Patch.Normal, Along);
	TArray<FVector> Points;
	for (const FVector2D& UV : Patch.Outline)
	{
		Points.Add((Patch.Normal * Patch.Distance + Along * UV.X + Up * UV.Y) * FVector(100., -100., 100.));
	}
	return Points;
}

static bool IsBankDoor(const FAcEnvCell& Cell)
{
	const uint32 Shape = Cell.ShapeKey >> 16;
	return (Shape >= 0x1EC && Shape <= 0x1EF) || (Shape >= 0x288 && Shape <= 0x28B);
}

static bool IsBankRamp(const FAcEnvCell& Cell)
{
	return Cell.ShapeKey >= 0x041D0000u && Cell.ShapeKey <= 0x041F0000u;
}

// At a ramp one full-height polygon faces two independent returns.
// Their XY centres coincide, but each return spans only part of its height.
static bool HasBankReturn(const FAcEnvCell& Cell, uint16 Index, const FAcEnvCellPortal& Link, const FAcEnvCell& Other)
{
	if (AcChamberFit::Reciprocal(Other, Index, Link, Cell)) { return true; }
	if (!IsBankRamp(Cell) && !IsBankRamp(Other) && Cell.ShapeKey != 0x04200000 && Other.ShapeKey != 0x04200000)
	{
		return false;
	}
	const FVector Center = Cell.AcPos + Cell.AcRot.RotateVector((Link.Min + Link.Max) * .5);
	for (const FAcEnvCellPortal& Back : Other.Portals)
	{
		if (!Back.bHasBounds || Back.OtherCell != Index) { continue; }
		const FVector Return = Other.AcPos + Other.AcRot.RotateVector((Back.Min + Back.Max) * .5);
		const double Bottom = FMath::Max(Cell.AcPos.Z + Link.Min.Z, Other.AcPos.Z + Back.Min.Z);
		const double Top = FMath::Min(Cell.AcPos.Z + Link.Max.Z, Other.AcPos.Z + Back.Max.Z);
		if (FVector::DistSquared2D(Center, Return) < .0004 && Top - Bottom >= 2.99) { return true; }
	}
	return false;
}

// Fit from any layer. The reciprocal link provides the local index even
// during the light survey, which starts with only a cell reference.
static bool BankIndex(const FAcEnvCell& Cell, TFunctionRef<const FAcEnvCell*(uint16)> FindCell, uint16& OutIndex)
{
	for (const FAcEnvCellPortal& Link : Cell.Portals)
	{
		const FAcEnvCell* Next = FindCell(Link.OtherCell);
		if (!Next) { continue; }
		for (const FAcEnvCellPortal& Back : Next->Portals)
		{
			if (FindCell(Back.OtherCell) == &Cell)
			{
				OutIndex = Back.OtherCell;
				return true;
			}
		}
	}
	return false;
}

static bool ExistingBankFit(TConstArrayView<uint16> Indices, TFunctionRef<const FAcEnvCell*(uint16)> FindCell, bool bOchre)
{
	const auto Lookup = [&FindCell](uint32 Id) { return FindCell(static_cast<uint16>(Id)); };
	bool bEntry = false;
	bool bExit = false;
	bool bMiddle = false;
	for (const uint16 Index : Indices)
	{
		const FAcEnvCell& Cell = *FindCell(Index);
		bEntry |= Cell.ShapeKey == 0x01EC0000;
		bExit |= Cell.ShapeKey == 0x028B0001;
		bMiddle |= Cell.ShapeKey == 0x02800000;
		if (bOchre)
		{
			TMap<uint32, int32> Found;
			if (Cell.ShapeKey == 0x01EC0000 && AcChamberFit::HasOchreCorner(Cell) &&
				AcChamberFit::MeasureSmallChamber(Index, Lookup, Found)) { return true; }
			if (AcChamberFit::IsSideChamberCenter(Cell) && AcChamberFit::MeasureSideChamber(Index, Lookup, Found)) { return true; }
		}
	}
	// The fitted three-by-three has a corner entry and a side exit.
	// Its approach, matching ceiling and light slots stay together.
	return !bOchre && Indices.Num() == 20 && bMiddle && bEntry && bExit;
}

static FTransform BankFrame(const FAcEnvCell& Cell, const FAcEnvCell& Root)
{
	const FVector Axis = Root.AcRot.UnrotateVector(Cell.AcRot.RotateVector(FVector::XAxisVector));
	const FVector Offset = Root.AcRot.UnrotateVector(Cell.AcPos - Root.AcPos) * FVector(100., -100., 100.);
	const double Yaw = 90. * FMath::RoundToInt(FMath::Atan2(-Axis.Y, Axis.X) / UE_HALF_PI);
	return FTransform(FRotator(0., Yaw, 0.), Offset.GridSnap(10.));
}

// Store the toe of the bank as a segment. The flat walk on either side
// of a tile seam needs the same measure of its distance from the slope.
static void AddBankEdges(const FAcEnvCell& Cell, const FTransform& Frame, TArray<AcDarkChamber::FPanel>& Edges)
{
	for (const FAcEnvCellPatch& Patch : Cell.Patches)
	{
		if (Patch.Normal.Z < .1 || Patch.Normal.Z > .99) { continue; }
		const TArray<FVector> Points = BankOutline(Patch);
		for (int32 Index = 0; Index < Points.Num(); ++Index)
		{
			const FVector A = Points[Index];
			const FVector B = Points[(Index + 1) % Points.Num()];
			if (FMath::Abs(A.Z) > .1 || FMath::Abs(B.Z) > .1 || (B - A).Size() < 5.) { continue; }
			const FVector Along = Frame.TransformVectorNoScale(B - A);
			AcDarkChamber::FPanel& Edge = Edges.AddDefaulted_GetRef();
			Edge.Base = Frame.TransformPosition((A + B) * .5);
			Edge.Normal = FVector::CrossProduct(Along, FVector::UpVector).GetSafeNormal();
			Edge.HalfWidth = Along.Size() * .5;
		}
	}
}

bool AcDarkChamber::FChamberSurvey::MeasureBankedRoom(const FAcEnvCell& Cell,
	TFunctionRef<const FAcEnvCell*(uint16)> FindCell, FTile& OutTile)
{
	if (!IsBankedShape(Cell.ShapeKey)) { return false; }
	uint16 Index = 0;
	if (!BankIndex(Cell, FindCell, Index)) { return false; }
	if (const FTile* Known = BankedTiles.Find(Index))
	{
		OutTile = *Known;
		return true;
	}
	const bool bOchre = HasBankFinish(Cell, true);
	if (!bOchre && !HasBankFinish(Cell, false)) { return false; }
	TArray<uint16> Members{Index};
	bool bFloor = false;
	bool bRoof = false;
	for (int32 Next = 0; Next < Members.Num(); ++Next)
	{
		const FAcEnvCell& Part = *FindCell(Members[Next]);
		bFloor |= Part.Surfaces.Contains(bOchre ? OchreFloor : FloorSurface);
		bRoof |= Part.Surfaces.Contains(bOchre ? OchreRoof : 0x0800017Cu);
		for (const FAcEnvCellPortal& Link : Part.Portals)
		{
			const FAcEnvCell* Other = FindCell(Link.OtherCell);
			if (!Other || !Link.bHasBounds) { return false; }
			if (!HasBankFinish(*Other, bOchre))
			{
				// A corridor may meet both pieces of a mouth with one polygon.
				// A non-Earthen door lining stays native at that boundary.
				if (IsBankDoor(Part) && (!IsBankedShape(Other->ShapeKey) ||
					(Part.ShapeKey >> 16) == (Other->ShapeKey >> 16))) { continue; }
				return false;
			}
			if (!HasBankReturn(Part, Members[Next], Link, *Other)) { return false; }
			Members.AddUnique(Link.OtherCell);
			if (Members.Num() > 64) { return false; }
		}
	}
	if (!bFloor || !bRoof || ExistingBankFit(Members, FindCell, bOchre)) { return false; }

	Members.Sort();
	const FAcEnvCell& Root = *FindCell(Members[0]);
	TArray<FPanel> Edges;
	TArray<FVector> Doors;
	for (const uint16 Id : Members)
	{
		const FAcEnvCell& Part = *FindCell(Id);
		const FTransform Frame = BankFrame(Part, Root);
		if (!AcChamberFit::FitsConnectorFrame(Root, Frame, Part)) { return false; }
		AddBankEdges(Part, Frame, Edges);
		if (IsBankDoor(Part))
		{
			for (const FAcEnvCellPortal& Link : Part.Portals)
			{
				if (Members.Contains(Link.OtherCell)) { continue; }
				const FVector Center = (Link.Min + Link.Max) * FVector(50., -50., 0.);
				if (Center.Size2D() > 490.) { Doors.AddUnique(Frame.TransformPosition(Center).GridSnap(1.)); }
			}
		}
	}
	for (const uint16 Id : Members)
	{
		FTile& Tile = BankedTiles.Add(Id);
		Tile.Frame = BankFrame(*FindCell(Id), Root);
		Tile.Gallery = bOchre ? EGallery::OchreBankedRoom : EGallery::BankedRoom;
		const FVector Base = Tile.Frame.GetTranslation();
		for (const FPanel& Edge : Edges)
		{
			if (FVector::Dist2D(Base, Edge.Base) < 1020. + Edge.HalfWidth) { Tile.Panels.Add(Edge); }
		}
		for (const FVector& Door : Doors)
		{
			if (FVector::Dist2D(Base, Door) < 1550.) { Tile.Exits.Add(Door); }
		}
	}
	OutTile = BankedTiles.FindChecked(Index);
	return true;
}

static double BankHeight(const FAcEnvCell& Cell, const FVector& Local)
{
	if (IsBankRamp(Cell)) { return Local.Z + (Local.Y + 500.) * .6; }
	if (Cell.Surfaces.Contains(AcDarkChamber::OchreFloor) || Cell.Surfaces.Contains(AcDarkChamber::FloorSurface))
	{
		return Local.Z;
	}
	return 600.;
}

static double BankMouthDistance(const AcDarkChamber::FTile& Tile, const FVector& Point)
{
	double Distance = 800.;
	for (const FVector& Door : Tile.Exits)
	{
		const FVector Delta = Point - Door;
		const double Rise = FMath::Max(0., Delta.Z - 375.);
		Distance = FMath::Min(Distance, FMath::Max(Delta.Size2D() - 270., Rise));
	}
	return FMath::Max(0., Distance);
}

// Bend the entire volume, not individual faces. Both sides of a fold get
// precisely the same offset at the same point, including across turned tiles.
// The bank can be walked on. Leave the tread exact and keep the rise close.
static FVector BankRelief(const FVector& P, double Height, double Door)
{
	const double Along = P.X * .93 + P.Y * .62;
	const double Drift = FMath::PerlinNoise3D(P / 263.);
	const double Break = FMath::PerlinNoise3D(P / 87.);
	const double Strike = Along + 146. * Drift + 27. * Break;
	const double Rise = P.Z + 58. * Drift + 19. * Break;
	const double Fold = FMath::PerlinNoise2D(FVector2D(Strike / 171., Rise / 101.));
	const double Bed = FMath::Abs(FMath::PerlinNoise2D(FVector2D(Strike / 286., Rise / 48.)));
	const double Ground = .092 * FMath::SmoothStep(0., 300., Height);
	const double Shoulder = .908 * FMath::SmoothStep(301., 594., Height);
	const double Weight = (Ground + Shoulder) * FMath::SmoothStep(0., 183., Door);
	return Weight * FVector(31. * Fold + 21. * Break, 38. * Drift - 17. * Fold, 37. * Break + 48. * Drift - 12. * Bed);
}

static double BankFootDistance(const AcDarkChamber::FTile& Tile, const FVector& Point)
{
	double Distance = 300.;
	for (const AcDarkChamber::FPanel& Edge : Tile.Panels)
	{
		const FVector Delta = Point - Edge.Base;
		const FVector Tangent = FVector::CrossProduct(FVector::UpVector, Edge.Normal);
		const double Run = FMath::Clamp(FVector::DotProduct(Delta, Tangent), -Edge.HalfWidth, Edge.HalfWidth);
		Distance = FMath::Min(Distance, (Delta - Tangent * Run).Size());
	}
	return Distance;
}

static FProcMeshVertex BankVertex(const FAcEnvCell& Cell, const AcDarkChamber::FTile& Tile, const FVector& Local,
	const FVector& Host)
{
	const FTransform& Frame = Tile.Frame;
	const FVector P = Frame.TransformPosition(Local);
	const double Height = BankHeight(Cell, Local);
	const double Door = BankMouthDistance(Tile, P);
	const FVector Offset = BankRelief(P, Height, Door);
	FVector Normal = Host;
	if (Height > 1.)
	{
		const auto Bent = [&](const FVector& Axis)
		{
			const FVector Step = Frame.TransformVectorNoScale(Axis) * 8.;
			const FVector Ahead = BankRelief(P + Step, Height, Door);
			const FVector Behind = BankRelief(P - Step, Height, Door);
			return Axis + Frame.InverseTransformVectorNoScale(Ahead - Behind) / 16.;
		};
		const FVector Along = AcEnvCellPatch::Along(Host);
		const FVector Up = FVector::CrossProduct(Host, Along);
		Normal = FVector::CrossProduct(Bent(Along), Bent(Up)).GetSafeNormal();
	}
	const bool bWalk = Host.Z > .5 && Height < 1.;
	const bool bRamp = IsBankRamp(Cell);
	const double Edge = bRamp ? 180. : BankFootDistance(Tile, P);
	const double Course = bWalk ? 112. + .36 * Edge : 112. - 80. * FMath::SmoothStep(0., 46., Height);
	const double Route = bRamp ? 30. : 174. - 126. * FMath::SmoothStep(0., 280., Edge);
	FProcMeshVertex Vertex;
	Vertex.Position = Local + Frame.InverseTransformVectorNoScale(Offset);
	Vertex.Normal = Normal;
	Vertex.Tangent = FProcMeshTangent(AcEnvCellPatch::Along(Normal), false);
	Vertex.Color = FColor(FMath::Abs(Host.Z) < .5 ? 255 : 0, FMath::RoundToInt(Course),
		Tile.IsOchre() ? FMath::RoundToInt(Route) : 255, FMath::RoundToInt(255. * AcDarkChamber::BankGrain(P, Height)));
	Vertex.UV0 = FVector2D(.92388 * P.X - .38268 * P.Y, .38268 * P.X + .92388 * P.Y) / 100.;
	Vertex.UV1 = FVector2D(P.Z / 100., FMath::Min(300., Door) / 100.);
	return Vertex;
}

TArray<FProcMeshSection> AcDarkChamber::BuildBankedRoom(const FAcEnvCell& Cell, const FTile& Tile,
	TConstArrayView<FTransform> Openings)
{
	TArray<FVector> Rim;
	for (const FTransform& Chart : Openings) { AcNarrowPassage::AppendChamberRim(Chart, Rim); }
	TArray<FProcMeshSection> Levels;
	Levels.SetNum(3);
	for (const FAcEnvCellPatch& Patch : Cell.Patches)
	{
		const FVector Normal = Patch.Normal * FVector(1., -1., 1.);
		const double Spacing = Normal.Z > .99 ? 46. : Normal.Z > .5 ? 29. : 22.;
		AcExcavatedPassageMesh::AddChamberPanel(Levels, BankOutline(Patch), Spacing, 21.,
			[&](const FVector& Local) { return BankVertex(Cell, Tile, Local, Normal); }, Rim);
	}
	return Levels;
}

// One light per column, anchored on a real face. Include the opposite
// layer and both halves of the throat in the retail fixture check.
static const FAcEnvCellPatch* BankSeat(const FAcEnvCell& Cell, bool bCeiling, FVector& OutCenter)
{
	const FAcEnvCellPatch* Best = nullptr;
	double BestArea = 0.;
	for (const FAcEnvCellPatch& Patch : Cell.Patches)
	{
		if (bCeiling ? Patch.Normal.Z > -.99 : FMath::Abs(Patch.Normal.Z) > .01) { continue; }
		const TArray<FVector> Points = BankOutline(Patch);
		FVector Center = FVector::ZeroVector;
		double Area = 0.;
		for (int32 I = 0; I < Points.Num(); ++I)
		{
			Center += Points[I];
			Area += FVector::CrossProduct(Points[I] - Points[0], Points[(I + 1) % Points.Num()] - Points[0]).Size();
		}
		Center /= Points.Num();
		if (Area > BestArea && (bCeiling || (Area > 130000. && Center.Z >= 325.)))
		{
			BestArea = Area;
			Best = &Patch;
			OutCenter = Center;
		}
	}
	return Best;
}

bool AcDarkChamber::FitBankedPocket(const FAcEnvCell& Cell, const FTile& Tile,
	TFunctionRef<const FAcEnvCell*(uint16)> FindCell, FTransform& OutMount, bool& bOutCeiling, TArray<uint16>& OutMembers)
{
	const FAcEnvCell* Body = nullptr;
	const FAcEnvCell* Cap = nullptr;
	TArray<uint16, TInlineAllocator<6>> Column;
	uint16 Index = 0;
	if (!BankIndex(Cell, FindCell, Index)) { return false; }
	Column.Add(Index);
	for (int32 I = 0; I < Column.Num(); ++I)
	{
		const FAcEnvCell& Layer = *FindCell(Column[I]);
		if (Layer.Surfaces.Contains(Tile.IsOchre() ? OchreRoof : 0x0800017Cu)) { Cap = &Layer; }
		if (Layer.Portals.Num() > 2 && Layer.Surfaces.Contains(Tile.IsOchre() ? OchreFloor : FloorSurface)) { Body = &Layer; }
		for (const FAcEnvCellPortal& Link : Layer.Portals)
		{
			const FAcEnvCell* Other = FindCell(Link.OtherCell);
			if (Other && FVector::DistSquared2D(Other->AcPos, Cell.AcPos) < .0001 && HasBankFinish(*Other, Tile.IsOchre()))
			{
				Column.AddUnique(Link.OtherCell);
			}
		}
	}
	if (!Body || !Cap || (&Cell != Body && &Cell != Cap)) { return false; }
	const double Phase = Body->AcPos.X * .243 + Body->AcPos.Y * .568;
	const bool bTall = Cap->AcPos.Z - Body->AcPos.Z > 10.;
	FVector Seat = FVector::ZeroVector;
	const FAcEnvCellPatch* Wall = BankSeat(*Body, false, Seat);
	// In deep wells keep a separate grazing light below the crown.
	const bool bBoth = bTall && Wall;
	const bool bOverhead = !Wall || (!bBoth && FMath::Sin(Phase) > .41);
	bOutCeiling = &Cell == Cap;
	if (!bBoth && bOutCeiling != bOverhead) { return false; }
	const FAcEnvCellPatch* Face = bOutCeiling ? BankSeat(Cell, true, Seat) : Wall;
	if (!Face) { return false; }
	FRotator Turn = FRotator::ZeroRotator;
	double Width = 1.73;
	if (bOutCeiling)
	{
		Turn = FRotator(0., 65. * FMath::Cos(Phase), 90.);
		Width = bTall || IsBankRamp(*Body) ? 2.62 : 2.36;
	}
	else
	{
		const FVector Inward = Face->Normal * FVector(1., -1., 1.);
		Turn = FVector::CrossProduct(Inward, FVector::UpVector).Rotation();
		Seat.Z += 31. * FMath::Sin(Phase);
	}
	for (const uint16 Id : Column)
	{
		if (Id == Index || (bBoth && (FindCell(Id) == Body || FindCell(Id) == Cap))) { continue; }
		OutMembers.Add(Id);
	}
	const FVector Point = Tile.Frame.TransformPosition(Seat);
	const FVector Offset = BankRelief(Point, BankHeight(Cell, Seat), BankMouthDistance(Tile, Point));
	OutMount = FTransform(Turn, Seat + Tile.Frame.InverseTransformVectorNoScale(Offset), FVector(Width, 1., 1.));
	return true;
}
