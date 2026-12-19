#include "AcVaultedChamber.h"

#include "AcEnvCellPatch.h"
#include "AcExcavatedPassageMesh.h"
#include "AcNarrowPassage.h"
#include "AcWorldStreamerTypes.h"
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

TArray<FProcMeshSection> AcVaultedChamber::Build(const FAcEnvCell& Cell, const FRoom& Room)
{
	TArray<FVector> Rim;
	for (int32 Index = 0; Index < 4; ++Index)
	{
		if (!(Room.Doors & (1 << Index))) { continue; }
		const FVector Axis = VaultSides[Index];
		const FRotator Turn(0., 90. - Axis.Rotation().Yaw, 0.);
		for (const double Distance : {450., 500.})
		{
			const FTransform Chart(Turn, FVector(0., -Distance, 0.));
			AcNarrowPassage::AppendChamberRim(Chart, Rim, true);
		}
		// The ledge runs past the jamb in a single polygon. Sample its
		// overhang at the same intervals as the wall that meets it.
		const FVector Across(Axis.Y, -Axis.X, 0.);
		const int32 Steps = FMath::RoundToInt((450. - VaultHalfDoor) / 16.);
		for (const double Side : {-1., 1.})
		{
			for (int32 Step = 1; Step < Steps; ++Step)
			{
				const double X = FMath::Lerp(VaultHalfDoor, 450., static_cast<double>(Step) / Steps);
				const FVector Foot = Axis * 450. + Across * (Side * X);
				Rim.Add(Foot);
				Rim.Add(Foot + FVector::UpVector * 300.);
			}
		}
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
