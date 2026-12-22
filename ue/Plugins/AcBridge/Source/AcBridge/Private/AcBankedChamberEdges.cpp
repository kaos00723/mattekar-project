#include "AcDarkChamber.h"

#include "AcEnvCellPatch.h"
#include "AcWorldStreamerTypes.h"
#include "ProceduralMeshComponent.h"

// A peak is split across four cells. Require all four quarters of the
// same 10 m wide, 3 m high diamond before changing any shared ridge.
void AcDarkChamber::FindBankOutcrops(TConstArrayView<uint16> Members,
	TFunctionRef<const FAcEnvCell*(uint16)> FindCell, TMap<uint16, FTile>& Tiles)
{
	struct FQuarter
	{
		uint16 CellId;
		int32 PatchIndex;
		int32 Quadrant;
	};
	TMap<FIntVector, TArray<FQuarter>> Peaks;
	for (const uint16 Id : Members)
	{
		const FAcEnvCell& Cell = *FindCell(Id);
		const FTile& Tile = Tiles.FindChecked(Id);
		for (int32 Index = 0; Index < Cell.Patches.Num(); ++Index)
		{
			const FAcEnvCellPatch& Patch = Cell.Patches[Index];
			if (Patch.Outline.Num() != 3 || !FMath::IsNearlyEqual(Patch.Normal.Z, .76249, .001) ||
				Cell.Surfaces[Patch.Slot] != (Tile.IsOchre() ? OchreFloor : FloorSurface))
			{
				continue;
			}
			TArray<FVector> Points = BankOutline(Patch);
			Points.Sort([](const FVector& A, const FVector& B) { return A.Z > B.Z; });
			const FVector Tip = Tile.Frame.TransformPosition(Points[0]);
			const FVector Peak = Tip.GridSnap(1.);
			if (!Tip.Equals(Peak, .1) || !FMath::IsNearlyEqual(Points[0].Z, 300., .1))
			{
				continue;
			}
			FVector First = Tile.Frame.TransformPosition(Points[1]) - Peak;
			FVector Second = Tile.Frame.TransformPosition(Points[2]) - Peak;
			if (FMath::Abs(First.X) < FMath::Abs(Second.X))
			{
				Swap(First, Second);
			}
			if (!First.Equals(FVector(FMath::Sign(First.X) * 500., 0., -300.), .1) ||
				!Second.Equals(FVector(0., FMath::Sign(Second.Y) * 500., -300.), .1) ||
				FMath::IsNearlyZero(First.X) || FMath::IsNearlyZero(Second.Y))
			{
				continue;
			}
			const int32 Quadrant = (First.X > 0. ? 1 : 0) + (Second.Y > 0. ? 2 : 0);
			Peaks.FindOrAdd(FIntVector(Peak)).Add({Id, Index, Quadrant});
		}
	}
	for (const TPair<FIntVector, TArray<FQuarter>>& Entry : Peaks)
	{
		if (Entry.Value.Num() != 4)
		{
			continue;
		}
		int32 Mask = 0;
		TArray<uint16, TInlineAllocator<4>> Cells;
		for (const FQuarter& Part : Entry.Value)
		{
			Mask |= 1 << Part.Quadrant;
			Cells.AddUnique(Part.CellId);
		}
		if (Mask != 15 || Cells.Num() != 4)
		{
			continue;
		}
		const FVector Peak(Entry.Key);
		const FVector Origin = FindCell(Members[0])->AcPos;
		const FVector2D Phase(Peak.X + 100. * Origin.X + .37 * Peak.Z, Peak.Y - 100. * Origin.Y + .53 * Peak.Z);
		for (const FQuarter& Part : Entry.Value)
		{
			Tiles.FindChecked(Part.CellId).Outcrops.Add({Part.PatchIndex, Peak, Phase});
		}
	}
}

// Evaluate in the common room frame, including samples for the shading
// normal. Different detail levels on adjacent faces share the same rim.
struct FBankRockSample
{
	double Height;
	double Grain;
};

static FBankRockSample SampleBankRock(const FVector2D& Point, const FVector2D& Phase)
{
	const FVector2D Field = Point + Phase;
	const double Fold = FMath::PerlinNoise2D(Field / 132.);
	const double Break = FMath::PerlinNoise2D(Field / 58.);
	const double Chips = FMath::PerlinNoise2D(Field / 27.);
	const double Radius = FMath::Abs(Point.X) + FMath::Abs(Point.Y);
	const double Retail = 300. - .6 * Radius;
	const double Shoulder = FMath::SmoothStep(0., 85., Radius);
	const double Width = FMath::Lerp(23., 39. + 8. * Fold, Shoulder);
	const auto RoundRidge = [Width](double Value)
	{
		return .5 * FMath::Square(FMath::Max(0., Width - FMath::Abs(Value))) / Width;
	};
	const double Worn = .6 * (RoundRidge(Point.X) + RoundRidge(Point.Y));

	// Two broken sets of joints cross the old triangle edges. The narrow
	// cuts cast into the stone colour as well as the surface profile.
	const double Strike = .018 * Field.X + .011 * Field.Y + 1.7 * Fold + .48 * Break;
	const double Dip = .009 * Field.X - .025 * Field.Y + 1.4 * Break + .55 * Chips;
	const double Split = FMath::Min(FMath::Abs(FMath::Sin(Strike)), FMath::Abs(FMath::Sin(Dip)) + .34 * Fold);
	const double Joint = 1. - FMath::SmoothStep(.02, .48, Split);
	const double Shelf = FMath::SmoothStep(-.24, .24, Break + .55 * Fold);
	const double Grain = FMath::Clamp(.65 + .36 * Shelf + .28 * Fold + .22 * Chips - .64 * Joint, .06, 1.);
	const double Face = 1. - FMath::SmoothStep(3., 12., Worn);
	const double Relief = 7. - Worn + Face * (9. * Fold + 9. * (Shelf - .5) + 4. * Chips - 8. * Joint);
	return {Retail + FMath::SmoothStep(0., 55., Retail) * FMath::Clamp(Relief, -7., 11.), Grain};
}

void AcDarkChamber::ShapeBankOutcrop(const FBankOutcrop& Rock, const FTransform& Frame,
	const FVector& Local, FProcMeshVertex& Vertex)
{
	const FVector Offset = Frame.TransformPosition(Local) - Rock.Peak;
	const FVector2D Point(Offset.X, Offset.Y);
	const FBankRockSample Sample = SampleBankRock(Point, Rock.Phase);
	const auto Difference = [&](const FVector2D& Step)
	{
		return SampleBankRock(Point - Step, Rock.Phase).Height - SampleBankRock(Point + Step, Rock.Phase).Height;
	};
	const FVector2D Across(7., 0.);
	const FVector2D Along(0., 7.);
	const FVector Slope(Difference(Across), Difference(Along), 14.);
	const double Toe = FMath::SmoothStep(0., 28., Local.Z);
	Vertex.Normal = Frame.InverseTransformVectorNoScale(
		FMath::Lerp(FVector::UpVector, Slope.GetSafeNormal(), Toe).GetSafeNormal());
	Vertex.Tangent = FProcMeshTangent(AcEnvCellPatch::Along(Vertex.Normal), false);
	if (Local.Z > .1)
	{
		const double Height = Sample.Height;
		Vertex.Position = FVector(Local.X, Local.Y, Height);
		Vertex.UV1.X = (Rock.Peak.Z - 300. + Height) / 100.;
		const double Gravel = 68. + 50. * FMath::PerlinNoise2D((Point + Rock.Phase) / 86.);
		Vertex.Color.A = FMath::RoundToInt(FMath::Lerp(double(Vertex.Color.A), 255. * Sample.Grain, Toe));
		Vertex.Color.G = FMath::RoundToInt(FMath::Lerp(112., 32., FMath::SmoothStep(0., Gravel, Height)));
	}
}

double AcDarkChamber::FTile::BankFootDistance(const FVector& Point) const
{
	double Distance = 300.;
	for (const AcDarkChamber::FPanel& Edge : Panels)
	{
		const FVector Delta = Point - Edge.Base;
		const FVector Tangent = FVector::CrossProduct(FVector::UpVector, Edge.Normal);
		const double Run = FMath::Clamp(FVector::DotProduct(Delta, Tangent), -Edge.HalfWidth, Edge.HalfWidth);
		Distance = FMath::Min(Distance, (Delta - Tangent * Run).Size());
	}
	return Distance;
}

// Roll a little stone out over the drop. The tread itself stays level:
// only its last few centimetres curl down, and the wall provides the
// shoulder. The same curve and shading normal meet on both meshes.
void AcDarkChamber::FTile::RollBankLedge(const FVector& Point, const FVector& Host,
	FVector& OutOffset, FVector& OutNormal, double& OutEdge, double& OutCourse) const
{
	const FVector Face = Frame.TransformVectorNoScale(Host);
	for (const AcDarkChamber::FLedge& Ledge : Ledges)
	{
		const FVector Vertical = Ledge.bCeiling ? -FVector::UpVector : FVector::UpVector;
		const bool bFlat = FVector::DotProduct(Face, Vertical) > .999;
		if (!bFlat && FVector::DotProduct(Face, Ledge.Outward) < .999) { continue; }
		const FVector Delta = Point - Ledge.Center;
		const double Inset = -FVector::DotProduct(Delta, Ledge.Outward);
		const double Drop = -FVector::DotProduct(Delta, Vertical);
		if (Inset < -.1 || Drop < -.1 || Inset > 180. || Drop > 90. ||
			FMath::Abs(bFlat ? Drop : Inset) > .1) { continue; }
		const FVector Tangent = FVector::CrossProduct(Ledge.Outward, Vertical);
		const double Along = FVector::DotProduct(Delta, Tangent);
		const double End = Ledge.HalfWidth - FMath::Abs(Along);
		if (End < -.1) { continue; }
		const double Strength = FMath::SmoothStep(0., 65., End);
		const FVector Rim = Ledge.Center + Along * Tangent;
		const double Grain = FMath::PerlinNoise3D(Rim / 71.) + .43 * FMath::PerlinNoise3D(Rim / 24.);
		const double Width = FMath::Clamp(18. + 13. * Grain, 10., 28.);
		const double Radius = Ledge.bCeiling ? 1.6 * Width : Width;
		const double Distance = FMath::Max(0., bFlat ? Inset : Drop);
		const double Lip = 1. - FMath::SmoothStep(0., Radius * 1.5, Distance);
		const double Shoulder = 1. - FMath::SmoothStep(Radius, 90., Distance);
		const double Curl = Ledge.bCeiling ? .43 : .16;
		const FVector Round = Ledge.Outward * (bFlat ? Lip * .28 : Shoulder - Lip * .72) -
			Vertical * (Curl * Lip);
		OutOffset = FMath::Lerp(OutOffset, Radius * Round, Strength * Shoulder);
		const FVector Other = bFlat ? Ledge.Outward : Vertical;
		const FVector Bend = Frame.InverseTransformVectorNoScale((Face + Other * Lip).GetSafeNormal());
		// Taper the silhouette toward the corner, but keep the shared
		// ceiling normal until the last edge sample on both panels.
		const double NormalStrength = Ledge.bCeiling ? FMath::SmoothStep(0., 20., End) : Strength;
		OutNormal = FMath::Lerp(OutNormal, Bend, NormalStrength * Shoulder).GetSafeNormal();
		if (!Ledge.bCeiling)
		{
			OutEdge = FMath::Min(OutEdge, FMath::Max(0., Inset));
			OutCourse = bFlat ? 112. + .36 * OutEdge : 112. - 80. * FMath::SmoothStep(0., 2. * Radius, Drop);
		}
		return;
	}
}

// At a three-way turn every face must converge on the same normal.
// Vary the width along the stone without moving the retail tread.
double AcDarkChamber::FTile::BlendWalkFolds(const FVector& Point, FVector& OutNormal, double& OutEdge, bool bIncludeWalk) const
{
	FVector Sum = FVector::ZeroVector;
	double Strength = 0.;
	double Shoulder = 0.;
	for (const AcDarkChamber::FWalkFold& Fold : WalkFolds)
	{
		if (!bIncludeWalk && !Fold.bShoulder) { continue; }
		const FVector Closest = FMath::ClosestPointOnSegment(Point, Fold.Start, Fold.End);
		const double Distance = FVector::Dist(Point, Closest);
		if (Fold.bBankFoot) { OutEdge = FMath::Min(OutEdge, Distance); }
		if (Distance >= 126.) { continue; }
		const double Width = 87. + 39. * FMath::PerlinNoise3D(Closest / 103.);
		const double Weight = 1. - FMath::SmoothStep(0., Width, Distance);
		if (Fold.bShoulder) { Shoulder = FMath::Max(Shoulder, Weight); }
		Sum += Weight * Fold.Normal;
		Strength = FMath::Max(Strength, Weight);
	}
	if (Strength > 0.)
	{
		const FVector Turn = Frame.InverseTransformVectorNoScale(Sum.GetSafeNormal());
		OutNormal = FMath::Lerp(OutNormal, Turn, Strength).GetSafeNormal();
	}
	return Shoulder;
}
