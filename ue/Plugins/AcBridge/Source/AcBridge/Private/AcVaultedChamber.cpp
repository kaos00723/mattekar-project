#include "AcVaultedChamber.h"

#include "AcEnvCellPatch.h"
#include "AcExcavatedPassageMesh.h"
#include "AcNarrowPassage.h"
#include "AcWorldStreamerTypes.h"
#include "Math/RandomStream.h"
#include "ProceduralMeshComponent.h"

static constexpr double VaultHalfDoor = 500. / 3.;
static const FVector VaultSides[] = {FVector::ForwardVector, FVector::RightVector, -FVector::ForwardVector, -FVector::RightVector};

uint8 AcVaultedChamber::DoorBit(const FVector& Position)
{
	return FMath::Abs(Position.X) > FMath::Abs(Position.Y) ? (Position.X > 0. ? 1 : 4) : (Position.Y > 0. ? 2 : 8);
}

bool AcVaultedChamber::IsCandidate(const FAcEnvCell& Cell)
{
	// These shells also occur in masonry, ice and hive sets. A shared
	// ceiling alone cannot identify a room.
	const uint32 Shape = Cell.ShapeKey >> 16;
	return Shape >= 0x101 && Shape <= 0x105 && !(Cell.ShapeKey & 0xffff) &&
		(Cell.Surfaces.Contains(0x080004E7u) || Cell.Surfaces.Contains(0x0800017Du));
}

static bool HasVaultFinish(const FAcEnvCell& Cell, bool bOchre)
{
	const uint32 Floor = bOchre ? 0x08000246u : 0x0800017Au;
	const uint32 Roof = bOchre ? 0x08000245u : 0x0800017Cu;
	const uint32 Wall = bOchre ? 0x080004E7u : 0x0800017Du;
	const uint32 Part = Cell.ShapeKey & 0xffff;
	uint32 Drawn = 0;
	for (const FAcEnvCellPatch& Patch : Cell.Patches)
	{
		if (!Cell.Surfaces.IsValidIndex(Patch.Slot) || Patch.Slot > 8 || Patch.Outline.Num() < 3) { return false; }
		const uint32 Expected = Patch.Slot == 3 ? Floor : (Patch.Slot == 2 || Patch.Slot == 8) ? Wall : Roof;
		if (Cell.Surfaces[Patch.Slot] != Expected) { return false; }
		Drawn |= 1u << Patch.Slot;
	}
	// Base draws slots 0..3, cap 5..7 and returns 2,3,8.
	return Drawn == (Part == 0 ? 0x0fu : Part == 1 ? 0xe0u : 0x10cu);
}

bool AcVaultedChamber::Measure(const FAcEnvCell& Cell, TFunctionRef<const FAcEnvCell*(uint16)> FindCell, FRoom& OutRoom)
{
	if (!IsCandidate(Cell)) { return false; }
	FRoom Room;
	Room.bOchre = Cell.Surfaces.Contains(0x080004E7u);
	if (!HasVaultFinish(Cell, Room.bOchre)) { return false; }
	constexpr int32 DoorCounts[] = {3, 4, 1, 2, 2};
	const int32 Count = DoorCounts[(Cell.ShapeKey >> 16) - 0x101];
	if (Cell.Portals.Num() != Count + 1) { return false; }

	uint32 Parts = 0;
	for (const FAcEnvCellPortal& Link : Cell.Portals)
	{
		const FAcEnvCell* Piece = FindCell(Link.OtherCell);
		if (!Piece || !Link.bHasBounds || !Cell.AcPos.Equals(Piece->AcPos, .002) ||
			!Cell.AcRot.Equals(Piece->AcRot, .001) || !HasVaultFinish(*Piece, Room.bOchre)) { return false; }
		const uint32 Part = Piece->ShapeKey - Cell.ShapeKey;
		if (!Part || Part > static_cast<uint32>(Count + 1) || (Parts & (1u << Part))) { return false; }
		Parts |= 1u << Part;
		if (!Piece->Portals.ContainsByPredicate([&](const FAcEnvCellPortal& Back)
		{
			return Back.bHasBounds && Back.Min.Equals(Link.Min, .002) && Back.Max.Equals(Link.Max, .002) &&
				FindCell(Back.OtherCell) == &Cell;
		})) { return false; }
		if (Part == 1)
		{
			if (Piece->Portals.Num() != 1 || !FMath::IsNearlyEqual(Link.Min.Z, 3., .01) ||
				!FMath::IsNearlyEqual(Link.Max.Z, 3., .01)) { return false; }
			Room.Variant = Link.OtherCell & 3u;
		}
		else
		{
			const FVector Size = Link.Max - Link.Min;
			const FVector Position = (Link.Min + Link.Max) * FVector(50., -50., 0.);
			const uint8 Bit = DoorBit(Position);
			if (Piece->Portals.Num() < 2 || (Room.Doors & Bit) ||
				!FMath::IsNearlyEqual(Position.Size2D(), 450., .1) || !FMath::IsNearlyEqual(Size.Size2D(), 10. / 3., .002) ||
				!FMath::IsNearlyZero(Link.Min.Z, .002) || !FMath::IsNearlyEqual(Link.Max.Z, 3., .002)) { return false; }
			Room.Doors |= Bit;
		}
		Room.Members.Add(Link.OtherCell);
	}
	OutRoom = MoveTemp(Room);
	return true;
}

// Evaluate the same field on every member, including the ledge where
// retail splits the ceiling. Distances and positions are in centimetres.
namespace
{
struct FVaultSample
{
	FVector Offset = FVector::ZeroVector;
	double Track = 1000.;
	double Door = 1000.;
	double Rib = 0.;
};
}

static FVaultSample VaultSample(const FVector& P, const AcVaultedChamber::FRoom& Room)
{
	FVaultSample Result;
	FVector Out = FVector::ZeroVector;
	for (int32 Index = 0; Index < 4; ++Index)
	{
		if (!(Room.Doors & (1 << Index))) { continue; }
		const FVector Axis = VaultSides[Index];
		const double Along = FVector::DotProduct(Axis, P);
		Result.Track = FMath::Min(Result.Track, (P - Axis * FMath::Max(0., Along)).Size2D());
		const double Across = FMath::Abs(Axis.X * P.Y - Axis.Y * P.X);
		const double Distance = FMath::Max3(500. - Along, Across - VaultHalfDoor, P.Z - 300.);
		if (Distance < Result.Door)
		{
			Result.Door = Distance;
			Out = Axis;
		}
	}
	const double Radius = FMath::Max(FMath::Abs(P.X), FMath::Abs(P.Y));
	const double Weight = FMath::SmoothStep(-108., 108., FMath::Abs(P.X) - FMath::Abs(P.Y));
	const FVector Inward(-FMath::Sign(P.X) * Weight, -FMath::Sign(P.Y) * (1. - Weight), 0.);
	const double Seed = Room.Variant * 4.31;
	const double Along = P.X + .83 * P.Y;
	const double Fold = FMath::PerlinNoise2D(FVector2D(Along / 188. + Seed, P.Z / 146.));
	const double Chip = FMath::PerlinNoise2D(FVector2D(Along / 53., P.Z / 61. - Seed));
	const double Joint = FMath::Abs(FMath::Sin(Along / 63. + .0024 * P.Z + 1.1 * Fold + .21 * Chip + Seed));
	const double Seam = FMath::Abs(FMath::Sin((P.Z + 43. * Fold + 9. * Chip + Along * .13) / 46.));
	Result.Rib = FMath::SmoothStep(.02, .85, FMath::Lerp(Joint, Seam, FMath::SmoothStep(155., 345., P.Z)));
	const double Shoulder = FMath::SmoothStep(202., 316., P.Z);
	const double Crown = FMath::SmoothStep(365., 547., P.Z);
	const double Corner = FMath::SmoothStep(318., 454., FMath::Min(FMath::Abs(P.X), FMath::Abs(P.Y)));
	const double Rock = (Result.Rib - .8) * (17. + 16. * Shoulder) + 9. * Fold + 7. * Chip;
	const double Curl = Shoulder * (21. + 24. * Corner + 16. * Fold) + 10. * Corner;
	// A shallow bank breaks the hard floor line. The walking surface stays
	// level, with both panels taking the same horizontal offset at the foot.
	const double Skirt = FMath::SmoothStep(365., 450., Radius) * FMath::SmoothStep(56., 188., Result.Door) *
		(1. - FMath::SmoothStep(0., 48., P.Z)) * (10. + 5. * Fold + 5. * Chip);
	const double Lip = FMath::SmoothStep(343., 456., Radius);
	const double Fault = FMath::PerlinNoise2D(FVector2D(P.X / 185. + Seed, P.Y / 156.));
	const double Shelf = FMath::Abs(FMath::Sin((P.X * .61 - P.Y + 87. * Fault) / 57.));
	const double Roof = 11. + 24. * Shelf + 34. * Fault + 9. * Chip + 20. * FMath::SmoothStep(90., 267., Radius);
	Result.Offset = Inward * (Skirt + (Rock + Curl) * FMath::SmoothStep(0., 56., P.Z) * FMath::SmoothStep(135., 345., Radius)) +
		FVector::UpVector * (Shoulder * ((.48 - Lip) * 53. + 21. * Fold + 8. * Chip) * (1. - Crown) - Crown * Roof);

	// The chamber end of every return flares out, including returns to
	// native neighbours. Only the far lip depends on the adjoining hall.
	const FVector Right(Out.Y, -Out.X, 0.);
	const double Across = FVector::DotProduct(Right, P);
	const double Depth = FVector::DotProduct(Out, P) - 450.;
	const double Reveal = 1. - FMath::SmoothStep(0., 95., FMath::Max3(-Depth, FMath::Abs(Across) - VaultHalfDoor, P.Z - 300.));
	if (Reveal > 0.)
	{
		const FVector Point(Across, 0., P.Z);
		FVector Cut = AcNarrowPassage::ChamberOffset(Point);
		if (Depth > 0.)
		{
			const uint8 Bit = AcVaultedChamber::DoorBit(Out);
			FVector End = (Room.Joined & Bit) ?
				AcNarrowPassage::JoinedOffset(Point) : FVector::ZeroVector;
			if (Room.Flared & Bit)
			{
				// The opposite jamb's horizontal axis points back across ours.
				const FVector Mirror(-1., 1., 1.);
				End = AcNarrowPassage::ChamberOffset(Point * Mirror) * Mirror;
			}
			Cut = FMath::Lerp(Cut, End, FMath::SmoothStep(0., 50., Depth));
		}
		Result.Offset = FMath::Lerp(Result.Offset, Right * Cut.X + FVector::UpVector * Cut.Z, Reveal);
	}
	return Result;
}

// Keep the crystal seated in the vault as the fracture pattern changes.
// An offset from the centre leaves the far side in shadow.
FTransform AcVaultedChamber::Pocket(const FRoom& Room)
{
	const FRotator Turn(0., Room.Variant * 90., 0.);
	const FVector Point = Turn.RotateVector(FVector(146., 76., 550.));
	return FTransform(FRotator(0., Turn.Yaw + 32., 90.), Point + VaultSample(Point, Room).Offset, FVector(1.85, 1., 1.));
}

static FProcMeshVertex VaultVertex(const FVector& P, const FVector& Host, const AcVaultedChamber::FRoom& Room)
{
	const FVaultSample Sample = VaultSample(P, Room);
	const FVector Along = AcEnvCellPatch::Along(Host);
	const FVector Up = FVector::CrossProduct(Host, Along);
	const auto Bent = [&](const FVector& Axis)
	{
		return Axis + (VaultSample(P + Axis * 4., Room).Offset - VaultSample(P - Axis * 4., Room).Offset) / 8.;
	};
	FProcMeshVertex Vertex;
	Vertex.Position = P + Sample.Offset;
	Vertex.Normal = Host.Z > .99 ? Host : FVector::CrossProduct(Bent(Along), Bent(Up)).GetSafeNormal();
	Vertex.Tangent = FProcMeshTangent(AcEnvCellPatch::Along(Vertex.Normal), false);
	const double Radius = FMath::Max(FMath::Abs(P.X), FMath::Abs(P.Y));
	const double Toe = FMath::SmoothStep(301., 450., Radius) * FMath::SmoothStep(0., 123., Sample.Door) *
		(1. - FMath::SmoothStep(9., 85., P.Z));
	if (Room.bOchre)
	{
		// The floor wash projects from above. A sheer jamb has no horizontal
		// run over which to spread it, so let the bank rock reach the ground.
		const double Wash = Host.Z > .99 ? 1. : 0.;
		const double Shale = .66 + .38 * FMath::PerlinNoise2D(FVector2D(P.X / 157., P.Y / 135.)) - .54 * Toe;
		Vertex.Color = FColor(FMath::RoundToInt(255. * FMath::Clamp(Shale, 0., 1.)), FMath::RoundToInt(255. * Wash),
			FMath::RoundToInt(255. * Wash), FMath::RoundToInt(255. * Sample.Rib));
		Vertex.UV0 = FVector2D(Sample.Track, P.Z) / 100.;
		Vertex.UV1 = FVector2D(0., -Toe * (Host.Z > .99 ? 1. : .23));
	}
	else
	{
		// The deep joint contrast of the large cavern reads as black
		// bands at this scale. Keep the crests and let grain break up the lows.
		const double Grain = FMath::PerlinNoise2D(FVector2D((P.X + P.Y) / 67., P.Z / 52.));
		const double Relief = FMath::Clamp(.51 + .38 * Sample.Rib + .17 * Grain, .34, 1.);
		Vertex.Color = FColor(FMath::Abs(Host.Z) < .1 ? 255 : 0, 0, 255, FMath::RoundToInt(255. * Relief));
		Vertex.UV0 = FVector2D(P.X, P.Y) / 100.;
		Vertex.UV1 = FVector2D(P.Z, Sample.Door) / 100.;
	}
	return Vertex;
}

// Scatter only on the broad square caps. A clipped end or split opening
// still needs its measured seat. Sample in room space so a turned cell
// or a second light survey cannot change the direction of the fracture.
void AcVaultedChamber::FitCapVein(const FTransform& Frame, FVector& OutSeat, FVector& OutStrike, double& OutScale)
{
	const FIntVector Center(Frame.GetTranslation());
	FRandomStream Stream(static_cast<int32>(GetTypeHash(Center)));
	const double Angle = Stream.FRand() * UE_TWO_PI;
	const FVector Direction(FMath::Cos(Angle), FMath::Sin(Angle), 0.);
	OutScale = .54 + .5 * Stream.FRand();

	// Keep the long arm inside the panel. The mineral runs farther
	// forward than back from its light, leaving more room crosswise.
	const FVector Across(-Direction.Y, Direction.X, 0.);
	const FVector Margin = Direction.GetAbs() * 235. + Across.GetAbs() * 112.;
	const double X = (2. * Stream.FRand() - 1.) * (444. - Margin.X);
	const double Y = (2. * Stream.FRand() - 1.) * (444. - Margin.Y);
	const FVector Seat = (FVector(X, Y, 0.) - Direction * 74.) * OutScale;
	OutSeat = Frame.InverseTransformVectorNoScale(Seat);
	OutStrike = Frame.InverseTransformVectorNoScale(Direction);
}

static void AppendInnerRim(const FTransform& Chart, TArray<FVector>& OutPoints)
{
	AcNarrowPassage::AppendChamberRim(Chart, OutPoints, true);
	// The ledge runs past the jamb in a single polygon. Sample its
	// overhang at the same intervals as the wall that meets it.
	const int32 Steps = FMath::RoundToInt((450. - VaultHalfDoor) / 16.);
	for (const double Side : {-1., 1.})
	{
		for (int32 Step = 1; Step < Steps; ++Step)
		{
			const double X = FMath::Lerp(VaultHalfDoor, 450., static_cast<double>(Step) / Steps);
			const FVector Foot = Chart.InverseTransformPosition(FVector(Side * X, 0., 0.));
			OutPoints.Add(Foot);
			OutPoints.Add(Foot + FVector::UpVector * 300.);
		}
	}
}

static bool IsShaftDoor(const FAcEnvCellPortal& Portal)
{
	if (!Portal.bHasBounds) { return false; }
	const FVector Center = (Portal.Min + Portal.Max) * .5;
	return FMath::IsNearlyEqual(Center.Size2D(), 4.5, .001) &&
		FMath::IsNearlyEqual((Portal.Max - Portal.Min).Size2D(), 10. / 3., .002) &&
		FMath::IsNearlyZero(Portal.Min.Z, .002) && FMath::IsNearlyEqual(Portal.Max.Z, 3., .002);
}

bool AcVaultedChamber::IsShaftLid(const FAcEnvCell& Cell)
{
	return Cell.ShapeKey == 0x05850001 || Cell.ShapeKey == 0x058C0001 || Cell.ShapeKey == 0x058F0001;
}

FVector AcVaultedChamber::ShaftWallDirection(const FAcEnvCell& Cell)
{
	if (Cell.ShapeKey == 0x05850000)
	{
		// No entrance on an intermediate ring. Stagger its pair of veins
		// around the well instead of stacking them on the same wall.
		FRandomStream Stream(static_cast<int32>(GetTypeHash(FIntVector(Cell.AcPos))));
		return FVector::ForwardVector.RotateAngleAxis(Stream.FRand() * 360., FVector::UpVector);
	}
	// The passage spills onto the near walk. Graze the far turn from
	// below its overhang, favouring one side to break a symmetric tie.
	if (Cell.ShapeKey == 0x058C0000)
	{
		if (const FAcEnvCellPortal* Door = Cell.Portals.FindByPredicate(IsShaftDoor))
		{
			const FVector Across = (Door->Min + Door->Max) * FVector(-1., 1., 0.);
			return Across.GetSafeNormal().RotateAngleAxis(18., FVector::UpVector);
		}
	}
	return FVector::ZeroVector;
}

// The shaft base and each short return describe the same inner opening.
// Derive its frame on both pieces, independently of the passage at the far end.
void AcVaultedChamber::FShaftProfile::Fit(const FAcEnvCell& Cell, TArray<FVector>& OutRim)
{
	const uint32 Family = Cell.ShapeKey >> 16;
	// The faceted wells have the same inset doorway as the square shafts.
	// Use the portal on both pieces since the flanking walls turn away.
	bFacetedWell = Family == 0x61C || Family == 0x61D;
	if (!bFacetedWell && Family != 0x585 && Family != 0x586 && Family != 0x58C && Family != 0x58F) { return; }
	for (const FAcEnvCellPortal& Portal : Cell.Portals)
	{
		if ((Family == 0x585 || Family == 0x586) && Portal.bHasBounds &&
			FMath::IsNearlyEqual(Portal.Min.Z, 5.5, .001) && FMath::IsNearlyEqual(Portal.Max.Z, 5.5, .001))
		{
			Throat = FBox(FVector(Portal.Min.X, -Portal.Max.Y, Portal.Min.Z) * 100.,
				FVector(Portal.Max.X, -Portal.Min.Y, Portal.Max.Z) * 100.);
			// The slope has two halves meeting on the axis. Split the collar's
			// single long edge there too, even on the slightly asymmetric bays.
			for (int32 Axis = 0; Axis < 2; ++Axis)
			{
				for (const FVector& Corner : {Throat.Min, Throat.Max})
				{
					FVector Point = Corner;
					Point[Axis] = 0.;
					OutRim.Add(Point);
					for (const double End : {Throat.Min[Axis], Throat.Max[Axis]})
					{
						const int32 Count = FMath::Max(1, FMath::RoundToInt(FMath::Abs(End) / 21.));
						for (int32 Step = 1; Step < Count; ++Step)
						{
							Point[Axis] = End * Step / Count;
							OutRim.Add(Point);
						}
					}
				}
			}
		}
		if (!IsShaftDoor(Portal)) { continue; }
		const FVector Center = (Portal.Min + Portal.Max) * FVector(50., -50., 0.);
		const FRotator Turn(0., 90. - Center.Rotation().Yaw, 0.);
		const FTransform& Chart = Doors.Emplace_GetRef(Turn, FVector(0., -450., 0.));
		AppendInnerRim(Chart, OutRim);
	}
}

static void RollShaftDoor(const FTransform& Chart, const FVector& Local, bool bFacetedWell,
	FVector& OutPosition, FVector& OutNormal)
{
	const FVector Point = Chart.TransformPosition(Local);
	const double Outside = FMath::Max3(-Point.Y, FMath::Abs(Point.X) - VaultHalfDoor, Point.Z - 300.);
	if (Outside >= 76. || Point.Y >= 50. || Point.Z <= 0.) { return; }
	// Complement the passage arch's fade through the 50 cm return.
	// The floor and the outer ring stay on their existing samples.
	const double Through = 1. - FMath::SmoothStep(0., 50., Point.Y);
	const double Reach = Through * (1. - FMath::SmoothStep(0., 76., Outside));
	const double Toe = FMath::SmoothStep(0., 54., Point.Z);
	const double Side = FMath::Clamp(Point.X / VaultHalfDoor, -1., 1.);
	const double Chip = FMath::PerlinNoise3D(Local / 54.);
	FVector Cut = AcNarrowPassage::ChamberOffset(Point);
	const double Crown = FMath::SmoothStep(172., 300., Point.Z);
	const double Flare = Toe * (1. - Crown);
	Cut.X += Flare * (Side * (10. + 6. * Chip) - .38 * Cut.X);
	Cut.Y = Toe * (11. + 6. * Chip) * (1. - FMath::SmoothStep(0., 40., Outside));
	if (bFacetedWell)
	{
		// Stone projection follows triangle planes. Ease the actual turn
		// between the angled wall and straight jamb to a common tangent.
		// A quadratic round adds a quarter of the sum of the two outward
		// edge directions at its centre, fading to zero with zero slope.
		const double Distance = FVector2D(FMath::Abs(Point.X) - VaultHalfDoor, Point.Y).Size();
		constexpr double Radius = 28.;
		const double Round = .25 * Radius * FMath::Square(FMath::Max(0., 1. - Distance / Radius));
		const FVector AlongWall(.879 * Side, -.477, 0.);
		Cut += (AlongWall + FVector::YAxisVector) * (Round * Flare);
	}
	OutPosition += Chart.InverseTransformVectorNoScale(Cut) * Reach;
	const FVector Bevel(-Side, -.83 * FMath::Abs(Side), -Crown);
	const double Roll = Toe * Through * (1. - FMath::SmoothStep(0., 49., Outside));
	const FVector Target = Chart.InverseTransformVectorNoScale(Bevel.GetSafeNormal());
	OutNormal = FMath::Lerp(OutNormal, Target, Roll).GetSafeNormal();
}

void AcVaultedChamber::FShaftProfile::Shape(const FTransform& Frame, const FVector& Local, FVector& OutPosition,
	FVector& OutNormal, FVector& OutProjection) const
{
	for (const FTransform& Chart : Doors)
	{
		RollShaftDoor(Chart, Local, bFacetedWell, OutPosition, OutNormal);
	}
	const FVector P = OutProjection;
	if (CourseBounds.IsValid)
	{
		// Unfold the upright strip into the ceiling chart. It begins on
		// the exact underside UVs and carries on up the slope without
		// projecting a flat chart straight up a vertical face.
		const FVector Delta = Local - CourseBounds.GetCenter();
		const FVector Extent = CourseBounds.GetExtent();
		const FVector Radial(Delta.X / Extent.X, Delta.Y / Extent.Y, 0.);
		const double Rise = FMath::Clamp(Local.Z - CourseBounds.Min.Z, 0., 2. * Extent.Z);
		OutProjection -= Frame.TransformVectorNoScale(Radial * (.78 * Rise));

		// Soften the change of pitch. Both faces use the same point
		// field even on the diagonal joints at the four corners.
		const double Distance = FMath::Abs(Local.Z - CourseBounds.Max.Z);
		const double Rock = FMath::PerlinNoise3D(P / 87.);
		const double Bend = 1. - FMath::SmoothStep(0., 1.6 * Extent.Z, Distance);
		const FVector Inward = -(Radial * Radial * Radial * Radial * Radial).GetSafeNormal();
		OutPosition += Inward * ((10. + 12. * Rock) * Bend);
		const FVector Shoulder = (Inward - .34 * FVector::UpVector).GetSafeNormal();
		OutNormal = FMath::Lerp(OutNormal, Shoulder, Bend).GetSafeNormal();
	}
	if (!Throat.IsValid) { return; }
	const FVector Delta = Local - Throat.GetCenter();
	if (Delta.Z < -65.) { return; }
	const FVector Extent = Throat.GetExtent();
	const FVector Radial(Delta.X / Extent.X, Delta.Y / Extent.Y, 0.);
	// Carry the slope's stone up the vertical collar, with a nonzero
	// texture run above the joint even though the opening stops tapering.
	const double Rise = FMath::Max(0., Delta.Z);
	const FVector Unfolded = P - Frame.TransformVectorNoScale(Radial * (47. + .88 * Rise));
	OutProjection = FMath::Lerp(OutProjection, Unfolded, FMath::SmoothStep(-65., 0., Delta.Z));

	// The walk's rolled shoulder extends farther than this short collar.
	// Meet the pitch on a common contour and leave the walking rim alone.
	const double Blend = 1. - FMath::SmoothStep(0., Delta.Z > 0. ? 42. : 65., FMath::Abs(Delta.Z));
	const FVector Inward = -(Radial * Radial * Radial * Radial * Radial).GetSafeNormal();
	const double Grain = FMath::PerlinNoise3D(P / 64.);
	const FVector Contour = Local + Inward * (6. + 7. * Grain) + FVector::UpVector * (5. * Grain);
	OutPosition = FMath::Lerp(OutPosition, Contour, Blend);
	const FVector Shoulder = (Inward - .26 * FVector::UpVector).GetSafeNormal();
	OutNormal = FMath::Lerp(OutNormal, Shoulder, Blend).GetSafeNormal();
}

TArray<FProcMeshSection> AcVaultedChamber::Build(const FAcEnvCell& Cell, const FRoom& Room)
{
	TArray<FVector> Rim;
	for (int32 Index = 0; Index < 4; ++Index)
	{
		if (!(Room.Doors & (1 << Index))) { continue; }
		const FVector Axis = VaultSides[Index];
		const FRotator Turn(0., 90. - Axis.Rotation().Yaw, 0.);
		AppendInnerRim(FTransform(Turn, FVector(0., -450., 0.)), Rim);
		AcNarrowPassage::AppendChamberRim(FTransform(Turn, FVector(0., -500., 0.)), Rim, true);
	}
	TArray<FProcMeshSection> Levels;
	Levels.SetNum(3);
	for (const FAcEnvCellPatch& Patch : Cell.Patches)
	{
		const FVector Along = AcEnvCellPatch::Along(Patch.Normal);
		const FVector Up = FVector::CrossProduct(Patch.Normal, Along);
		TArray<FVector> Points;
		for (const FVector2D& UV : Patch.Outline)
		{
			const FVector Raw = (Patch.Normal * Patch.Distance + Along * UV.X + Up * UV.Y) * FVector(100., -100., 100.);
			// Adjacent planes reconstruct the same ledge within millimetres.
			// Weld them before sampling the relief. Keep the exact jamb width.
			FVector Point = Raw.GridSnap(1.);
			if (FMath::Abs(FMath::Abs(Raw.X) - VaultHalfDoor) < .1) { Point.X = FMath::Sign(Raw.X) * VaultHalfDoor; }
			if (FMath::Abs(FMath::Abs(Raw.Y) - VaultHalfDoor) < .1) { Point.Y = FMath::Sign(Raw.Y) * VaultHalfDoor; }
			Points.Add(Point);
		}
		const FVector Normal = Patch.Normal * FVector(1., -1., 1.);
		const double Spacing = Normal.Z > .99 ? 65. : 20.;
		AcExcavatedPassageMesh::AddChamberPanel(Levels, Points, Spacing, 16., [&](const FVector& P)
		{
			return VaultVertex(P, Normal, Room);
		}, Rim);
	}
	return Levels;
}
