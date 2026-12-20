#include "AcDarkChamber.h"

#include "AcAuthoredPropPolicy.h"
#include "AcDungeonGeneration.h"
#include "AcEnvCellPatch.h"
#include "AcWallTorchComponent.h"

// A wall can have several faces on the same plane beside an opening.
// Check the projected pivot against the actual convex face, in AC metres.
static bool OnMountingFace(const FAcEnvCellPatch& Patch, const FVector& Pivot)
{
	const FVector Along = AcEnvCellPatch::Along(Patch.Normal);
	const FVector Up = FVector::CrossProduct(Patch.Normal, Along);
	const FVector2D Point(FVector::DotProduct(Pivot, Along), FVector::DotProduct(Pivot, Up));
	bool bPositive = false;
	bool bNegative = false;
	for (int32 Index = 0; Index < Patch.Outline.Num(); ++Index)
	{
		const FVector2D& Start = Patch.Outline[Index];
		const FVector2D Edge = Patch.Outline[(Index + 1) % Patch.Outline.Num()] - Start;
		const double Side = FVector2D::CrossProduct(Edge, Point - Start);
		bPositive |= Side > .0001;
		bNegative |= Side < -.0001;
	}
	return bPositive != bNegative;
}

void AcDarkChamber::FitWallFixtures(const AcDungeonGeneration::FBlockSnapshot& Block, TMap<uint32, FTile>& Tiles)
{
	const FVector Mirror(1., -1., 1.);
	for (const TPair<uint32, FAcEnvCell>& Pair : Block.Cells)
	{
		const FAcEnvCell& Cell = Pair.Value;
		if (Cell.Statics.IsEmpty() || !Tiles.Contains(Pair.Key)) { continue; }
		for (const FAcScenePlacement& Static : Cell.Statics)
		{
			if (Static.Scale <= 0.f || (!UAcWallTorchComponent::IsWallTorchSetup(Static.ModelId) &&
				AcAuthoredProp::Role(Static.ModelId) != AcAuthoredProp::ERole::WallLantern)) { continue; }
			const FVector Pivot = Cell.AcRot.UnrotateVector(Static.AcPos - Cell.AcPos);
			double Nearest = .4 * Static.Scale;
			const FAcEnvCellPatch* Wall = nullptr;
			for (const FAcEnvCellPatch& Patch : Cell.Patches)
			{
				if (FMath::Abs(Patch.Normal.Z) > .001) { continue; }
				const double Gap = FVector::DotProduct(Pivot, Patch.Normal) - Patch.Distance;
				if (Gap < -.01 || Gap > Nearest || !OnMountingFace(Patch, Pivot)) { continue; }
				Nearest = Gap;
				Wall = &Patch;
			}
			if (!Wall) { continue; }
			const FVector Normal = Cell.AcRot.RotateVector(Wall->Normal);
			const FVector Plate = Static.AcPos - Normal * Nearest;
			// Share the falloff across an open cell edge, never through a
			// partition. Each tile can have its own rotated chamber frame.
			TArray<uint32, TInlineAllocator<4>> Pending{Pair.Key};
			for (int32 Index = 0; Index < Pending.Num(); ++Index)
			{
				const uint32 Id = Pending[Index];
				FTile* Tile = Tiles.Find(Id);
				if (!Tile || Tile->IsBankedRoom()) { continue; }
				const FAcEnvCell& Part = *Block.Find(Id);
				const FVector Local = Part.AcRot.UnrotateVector(Plate - Part.AcPos);
				Tile->WallFixtures.Add(FWallFixture{
					Tile->Frame.TransformPosition(Local * Mirror * 100.),
					Tile->Frame.TransformVectorNoScale(Part.AcRot.UnrotateVector(Normal) * Mirror), Static.Scale});
				for (const FAcEnvCellPortal& Link : Part.Portals)
				{
					if (!Link.bHasBounds || Link.OtherCell == 0xffff) { continue; }
					const FBox Bounds(Link.Min, Link.Max);
					if (Bounds.ComputeSquaredDistanceToPoint(Local) <= FMath::Square(1.8 * Static.Scale + .08))
					{
						Pending.AddUnique((Id & 0xffff0000u) | Link.OtherCell);
					}
				}
			}
		}
	}
}
