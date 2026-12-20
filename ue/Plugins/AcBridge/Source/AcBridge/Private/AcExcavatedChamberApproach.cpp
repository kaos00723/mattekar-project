#include "AcExcavatedPassageMesh.h"

#include "AcEnvCellPatch.h"
#include "Math/RandomStream.h"
#include "ProceduralMeshComponent.h"

// At the entry Y is the hall axis. A ten-metre radius turns the lane onto the far exit's X axis.
static double TrackDistance(const FVector& P)
{
	if (P.Y <= 0.) { return FMath::Abs(P.X); }
	if (P.X >= 1000.) { return FMath::Abs(P.Y - 1000.); }
	return FMath::Abs(FMath::Sqrt(FMath::Square(P.X - 1000.) + FMath::Square(P.Y)) - 1000.);
}

static double Fade(double Start, double End, double Value)
{
	return 1. - FMath::SmoothStep(Start, End, Value);
}

// The shallow offset is shared by all panels, including those in another cell.
// Leave the hallway end pinned, and fade onto the native chamber beyond the turn.
static FProcMeshVertex ApproachVertex(const FVector& Local, const FTransform& Frame)
{
	const FVector P = Frame.TransformPosition(Local);
	const double Across = TrackDistance(P);
	const double Variation = 15. * FMath::Sin(P.Y / 71. + P.X / 113.) + 8. * FMath::Cos(P.Y / 37.);
	const double Lane = Fade(125., 254., Across + Variation) * Fade(1050., 1480., P.X) * Fade(24., 98., P.Z);
	const double Pocket = Fade(445., 660., P.X + 500.) * Fade(415., 685., FMath::Abs(P.Y - 80.)) *
		Fade(372., 463., P.Z + Variation);
	const double Throat = Fade(-200., 72., P.Y) * Fade(270., 385., FMath::Abs(P.X)) * Fade(310., 400., P.Z);
	const double Coverage = FMath::Max3(Lane, Pocket, Throat);
	const double Bed = FMath::Sin((P.Z + 10. * FMath::Sin(P.Y / 135.)) / 18.);
	const double Relief = 10. + 4. * Bed + 3.5 * FMath::Sin(P.Y / 73. + P.Z / 41.) + 1.8 * FMath::Cos(P.X / 67. - P.Z / 23.);
	const double Inward = -FMath::Clamp(P.X / 225., -1., 1.);
	const double Side = FMath::SmoothStep(32., 160., P.Z);
	const FVector Offset(Inward * Side * Relief, 0., 1.6 + Side * 1.2);
	FProcMeshVertex V;
	V.Position = Local + Frame.InverseTransformVectorNoScale(Offset);
	// One bank normal field crosses the native triangle diagonals and cell boundaries.
	const double Mouth = Fade(-275., 45., P.Y) * Fade(265., 345., FMath::Abs(P.X));
	const double AlongWall = FMath::SmoothStep(145., 430., FMath::Abs(P.X)) + Mouth;
	const double BackWall = Fade(-450., -35., P.Y) * (1. - Mouth);
	const FVector Facing = FVector(Inward * AlongWall, BackWall, 0.).GetSafeNormal();
	const double Rise = FMath::SmoothStep(0., 74., P.Z) * FMath::Lerp(.55, .97, FMath::SmoothStep(235., 340., P.Z));
	const double Pitch = FMath::Clamp(Rise + .032 * Bed * Rise, 0., .996);
	const FVector Surface = (Facing * Pitch + FVector::UpVector * FMath::Sqrt(1. - Pitch * Pitch)).GetSafeNormal();
	V.Normal = Frame.InverseTransformVectorNoScale(Surface);
	V.Tangent = FProcMeshTangent(AcEnvCellPatch::Along(V.Normal), false);
	V.Color = FColor(0, FMath::RoundToInt(255. * Coverage), 0, FMath::RoundToInt(128. * Fade(2., 52., P.Z)));
	V.UV0 = FVector2D(FMath::Min(Across / 100., 15.), -64. + P.Y / 200.);
	return V;
}

static void AddApproachTriangle(FProcMeshSection& Level, const FVector& A, const FVector& B, const FVector& C,
	const FTransform& Frame, double Spacing)
{
	const int32 Steps = FMath::Max(1, FMath::CeilToInt(FMath::Max3(FVector::Dist(A, B), FVector::Dist(A, C), FVector::Dist(B, C)) / Spacing));
	const auto Triangle = [&](int32 I, int32 J, int32 K)
	{
		const auto& V = Level.ProcVertexBuffer;
		if (V[I].Color.G || V[J].Color.G || V[K].Color.G)
		{
			Level.ProcIndexBuffer.Append({static_cast<uint32>(I), static_cast<uint32>(J), static_cast<uint32>(K)});
		}
	};
	int32 Previous = 0;
	for (int32 Row = 0; Row <= Steps; ++Row)
	{
		const int32 Start = Level.ProcVertexBuffer.Num();
		for (int32 Col = 0; Col <= Row; ++Col)
		{
			const FVector Base = A + ((B - A) * (Row - Col) + (C - A) * Col) / Steps;
			const FProcMeshVertex V = ApproachVertex(Base, Frame);
			Level.ProcVertexBuffer.Add(V);
			Level.SectionLocalBox += V.Position;
			if (Col > 0) { Triangle(Previous + Col - 1, Start + Col - 1, Start + Col); }
			if (Col > 0 && Col < Row) { Triangle(Previous + Col - 1, Start + Col, Previous + Col); }
		}
		Previous = Start;
	}
}

TArray<FProcMeshSection> AcExcavatedPassageMesh::BuildApproach(const FAcEnvCell& Cell, const FTransform& EntranceFrame)
{
	TArray<FProcMeshSection> Levels;
	Levels.SetNum(3);
	for (const FAcEnvCellPatch& Patch : Cell.Patches)
	{
		const FVector Along = AcEnvCellPatch::Along(Patch.Normal);
		const FVector Up = FVector::CrossProduct(Patch.Normal, Along);
		TArray<FVector> Points;
		for (const FVector2D& UV : Patch.Outline)
		{
			Points.Add((Patch.Normal * Patch.Distance + Along * UV.X + Up * UV.Y) * FVector(100., -100., 100.));
		}
		for (int32 I = 2; I < Points.Num(); ++I)
		{
			for (int32 Level = 0; Level < Levels.Num(); ++Level)
			{
				AddApproachTriangle(Levels[Level], Points[0], Points[I - 1], Points[I], EntranceFrame, 25. * (1 << Level));
			}
		}
	}
	return Levels;
}

void AcExcavatedPassageMesh::ApplyMouthCharts(TArray<FProcMeshSection>& Levels, TConstArrayView<FTransform> Charts,
	TConstArrayView<FTransform> Rounded)
{
	if (Charts.IsEmpty())
	{
		return;
	}
	TArray<bool, TInlineAllocator<4>> Arches;
	for (const FTransform& Chart : Charts)
	{
		Arches.Add(Rounded.ContainsByPredicate([&](const FTransform& Join) { return Chart.Equals(Join); }));
	}
	for (FProcMeshSection& Level : Levels)
	{
		for (FProcMeshVertex& Vertex : Level.ProcVertexBuffer)
		{
			// A passage can have a chamber on either end. Use the nearer
			// opening and fade out before switching coordinate systems.
			int32 Nearest = 0;
			double Distance = UE_BIG_NUMBER;
			double Second = UE_BIG_NUMBER;
			for (int32 Index = 0; Index < Charts.Num(); ++Index)
			{
				const FVector Point = Charts[Index].TransformPosition(Vertex.Position);
				const double Range = Point.Size2D();
				if (Range < Distance)
				{
					Second = Distance;
					Distance = Range;
					Nearest = Index;
				}
				else
				{
					Second = FMath::Min(Second, Range);
				}
			}
			const FTransform& Chart = Charts[Nearest];
			const FVector P = Chart.TransformPosition(Vertex.Position);
			const double Weight = FMath::SmoothStep(35., 135., Second - Distance);
			Vertex.UV2 = FVector2D(P.X, P.Y) / 100.;
			// The sign selects dark stone on both sides of this opening. A run
			// can meet a different finish at its far end. Zero means no blend.
			Vertex.UV3 = FVector2D(P.Z / 100., Arches[Nearest] ? -Weight : Weight);

			// Compute the common lighting normal here, where both the opening
			// and the cell basis are known. ShellNormal in the shader is world space.
			const double Across = FMath::Abs(P.X);
			if (Arches[Nearest])
			{
				// Roll the passage and the chamber toward one shared bevel at the rim.
				// Above the jambs its direction follows the arch around to the soffit.
				const double Radius = FMath::Max(Across - 191., P.Z - 322.);
				const double Blend = Weight * Fade(0., 68., FMath::Abs(P.Y)) * Fade(3., 61., Radius) *
					FMath::SmoothStep(0., 16., P.Z);
				if (Blend > 0.)
				{
					const FVector Bevel(-P.X / 167., -.76, FMath::Min(.12, (172. - P.Z) / 139.));
					const FVector Target = Chart.InverseTransformVectorNoScale(Bevel.GetSafeNormal());
					Vertex.Normal = FMath::Lerp(Vertex.Normal, Target, Blend).GetSafeNormal();
					Vertex.Tangent = FProcMeshTangent(AcEnvCellPatch::Along(Vertex.Normal), false);
				}
				continue;
			}
			const double Blend = Weight * Fade(4., 125., FMath::Abs(P.Y)) * Fade(265., 370., Across) *
				Fade(376., 420., P.Z) * FMath::SmoothStep(0., 25., P.Z);
			if (Blend > 0.)
			{
				const double Roof = FMath::SmoothStep(260., 375., P.Z) * Fade(128., 260., Across);
				const double Toe = .19 * Fade(110., 206., P.Z);
				const FVector Inward(-FMath::Sign(P.X) * (1. - Roof), -.13, Toe - Roof);
				const FVector Target = Chart.InverseTransformVectorNoScale(Inward.GetSafeNormal());
				// On the room's front face, a side-wall normal would graze
				// the surface and cast a dark band around the opening.
				const double Alignment = FVector::DotProduct(Vertex.Normal, Target);
				const double Roll = FMath::SmoothStep(.10, .70, Alignment);
				Vertex.Normal = FMath::Lerp(Vertex.Normal, Target, Blend * Roll).GetSafeNormal();
				Vertex.Tangent = FProcMeshTangent(AcEnvCellPatch::Along(Vertex.Normal), false);
			}
		}
	}
}

// A broken course has a steep eroded face below and a longer dusty surface above.
static double RockCourse(double Z, double Crest, double Width)
{
	const double T = (Z - Crest) / Width;
	return FMath::SmoothStep(-.82, -.12, T) * Fade(.06, 1.72, T);
}

struct FChamberFloor
{
	double Shale = 0.;
	double Blend = 0.;
};

// All cells share the same shale and silt mask on the native walking surface.
namespace
{
struct FChamberSample
{
	FVector MouthPoint{FVector::ZeroVector};
	FVector Across{FVector::XAxisVector};
	FVector Inward{FVector::YAxisVector};
	double Track = 0.;
	double Distance = 0.;
	double Opening = 0.;
};
}

using AcExcavatedPassageMesh::FChamberDoors;

// Both room sizes use the same centre as the large vault. Rotate each
// real doorway onto the entry sculpt, then bend its tread into the room.
static FChamberSample SampleChamber(const FVector& P, FChamberDoors Doors)
{
	FChamberSample Sample;
	if (!Doors.Corners && !Doors.Sides)
	{
		Sample.MouthPoint = P;
		Sample.Track = TrackDistance(P);
		Sample.Distance = FMath::Min(FVector2D(P.X, P.Y + 500.).Size(), FVector2D(P.X - 2500., P.Y - 1000.).Size());
		const double Entry = Fade(235., 355., FMath::Abs(P.X)) * Fade(-300., 50., P.Y);
		const double Exit = Fade(235., 355., FMath::Abs(P.Y - 1000.)) * FMath::SmoothStep(1950., 2310., P.X);
		Sample.Opening = FMath::Max(Entry, Exit);
		return Sample;
	}

	const FVector Relative = P - FVector(1000., 1000., 0.);
	Sample.Track = UE_BIG_NUMBER;
	Sample.Distance = UE_BIG_NUMBER;
	const FVector Axes[] = {FVector::XAxisVector, FVector::YAxisVector, -FVector::XAxisVector, -FVector::YAxisVector};
	for (int32 Corner = 0; Corner < 4; ++Corner)
	{
		const bool bSide = (Doors.Sides & (1u << ((Corner + 1) % 4))) != 0;
		if (!bSide && !(Doors.Corners & (1u << Corner))) { continue; }
		const FVector Across = Axes[Corner], Inward = Axes[(Corner + 1) % 4];
		const double Side = FVector::DotProduct(Relative, Across) + (bSide ? 0. : 500.);
		const double Depth = FVector::DotProduct(Relative, Inward) + (bSide ? 1500. : 1000.);
		const double Bend = FMath::SmoothStep(330., 1000., Depth);
		const double Lane = bSide ? FVector2D(Side, FMath::Max(0., Depth - 1500.)).Size() :
			FVector2D(Side - 500. * Bend, FMath::Max(0., Depth - 1000.)).Size();
		Sample.Track = FMath::Min(Sample.Track, Lane);
		const double Distance = FVector2D(Side, Depth).Size();
		if (Distance < Sample.Distance)
		{
			Sample.Distance = Distance;
			Sample.Across = Across;
			Sample.Inward = Inward;
			Sample.MouthPoint = FVector(Side, Depth - 500., P.Z);
			Sample.Opening = Fade(235., 355., FMath::Abs(Side)) * Fade(200., 550., Depth);
		}
	}
	return Sample;
}

static double ChamberWear(const FVector& P, double Track)
{
	const FVector2D Relative(1000. - P.Y, P.X - 1000.);
	const double Feather = 18. * FMath::Sin(Relative.Y / 81. + Relative.X / 140.) +
		12. * FMath::Sin(Relative.Y / 159.);
	return Fade(116., 355., Track + Feather) * Fade(2735., 2980., P.X);
}

static FChamberFloor FitTerraceFloor(const FVector& P, const FChamberSample& Sample, bool bSmall)
{
	const double Blend = Fade(5., 54., P.Z) * FMath::SmoothStep(185., 475., Sample.Distance);
	if (Blend <= 0.) { return {}; }
	const double X = FMath::Abs(P.X - 1000.);
	const double Y = FMath::Abs(P.Y - 1000.);
	const double Edge = FMath::Lerp(X, Y, FMath::SmoothStep(-200., 200., Y - X));
	const double Strike = P.X * .74 + P.Y * .67;
	const double Break = FMath::PerlinNoise2D(FVector2D(P.X, P.Y) / 170.);
	const double Shore = Edge - ((bSmall ? 248. : 558.) + 109. * FMath::Sin(Strike / 275.) + 39. * FMath::Sin(Strike / 122. + .8) + 49. * Break);
	const double AlongRoute = FMath::SmoothStep(147., 408., Sample.Track + 56. * Break);
	const double Gully = FMath::Abs(FMath::Sin((Strike + .25 * Edge + 62. * Break) / 174.));
	const double Outer = FMath::SmoothStep(70., 280., Shore);
	const double Crest = FMath::SmoothStep(-108., 126., Shore);
	const double Exposed = FMath::Lerp(Gully, 1., .26 * Outer);
	const double Shelf = Crest * AlongRoute * FMath::Lerp(.10, 1., FMath::SmoothStep(.12, .37, Exposed));
	return {Shelf, Blend * (1. - .56 * ChamberWear(P, Sample.Track))};
}

struct FChamberMouth
{
	double Recess = 0.;
	double Shoulder = 0.;
	double Overhang = 0.;
	double Drop = 0.;
	double Reveal = 0.;
};

// Roll the chamber wall out over the path before cutting into the bed above.
// Recessing it directly from the socket leaves a knife edge seen from below.
static FChamberMouth FitChamberMouth(const FVector& P)
{
	const bool bEntry = P.Y < -335.;
	const double Depth = bEntry ? P.Y + 500. : 2500. - P.X;
	if (Depth >= 165. || P.Z <= 300. || P.Z >= 563.)
	{
		return {};
	}
	const double Face = Fade(5., 165., Depth);
	const double Side = bEntry ? P.X : P.Y - 1000.;
	const double Across = FMath::Abs(Side);
	const double Phase = bEntry ? 1.7 : 0.;
	const double WeatheredEdge = 17. * FMath::Sin(Side / 112. + Phase) + 10. * FMath::Sin(Side / 53. + P.Z / 78.);
	// A low arch of exposed rock rolls into the cheeks. Chip a second, shallower
	// course into its outer edge, breaking the straight line across the lintel.
	const double Arch = P.Z + 115. * FMath::Square(Side / 315.) + WeatheredEdge;
	// Measure up from the flat roof and its two sloping returns. The rock
	// starts flush at the joint, then projects into the room, clear of the banks.
	const double Rise = P.Z - 375. + FMath::Max(0., Across - 145.) * (65. / 85.29);
	const double Roll = 1. - FMath::Square(1. - FMath::Clamp(Rise / 51., 0., 1.));
	const double Width = Fade(66., 231., Across) * FMath::SmoothStep(310., 350., P.Z);
	const double Fracture = FMath::Sin(Side / 38. + Phase) + .55 * FMath::Cos(Side / 23. + P.Z / 48.);
	const double Brow = Face * Roll * Fade(47., 141., Rise + .65 * WeatheredEdge + 12. * Fracture) * Width;
	const double Head = FMath::SmoothStep(440., 490., P.Z) * Fade(475., 547., Arch);
	const double Jamb = FMath::SmoothStep(267., 303., Across) * Fade(323., 438., Across + WeatheredEdge) *
		FMath::SmoothStep(300., 353., P.Z) * Fade(410., 493., P.Z + WeatheredEdge);
	const double Outside = FMath::Max(FMath::SmoothStep(375., 402., P.Z), FMath::SmoothStep(267., 303., Across));
	const double Shoulder = Face * Outside * FMath::SmoothStep(300., 355., P.Z) * Fade(496., 563., P.Z) *
		FMath::Max(RockCourse(Arch, 489., 35.), RockCourse(Across + WeatheredEdge, 370., 51.));
	const double Mount = bEntry ? 0. : Fade(25., 135., FVector2D(Side - 245., P.Z - 416.).Size());
	const double Recess = (Face * FMath::Max(Head, .55 * Jamb) + .18 * Shoulder) * (1. - .87 * Mount);
	// A chipped lower lip sits in front of the socket. Its drop grows only
	// with the projecting rock, never on the seam or over the walkable banks.
	const double Chip = FMath::PerlinNoise2D(FVector2D(Side / 61. + Phase, Arch / 108.));
	const double Overhang = Brow * (98. + .58 * WeatheredEdge + 15. * Fracture + 26. * Chip) * (1. - Mount);
	const double Drop = Brow * (1. - Mount) * FMath::Clamp(29. + 24. * Chip - 10. * Fracture, 7., 52.);
	// Carry exposed stone from the tunnel onto the underside, breaking back
	// into the chamber's clay where the brow turns up.
	const double Reveal = Face * Fade(165., 234., Across) * Fade(9., 61., Rise + 11. * Fracture);
	return {Recess, Shoulder, Overhang, Drop, Reveal};
}

// Retail can support a player beyond the drawn edge of the 60 percent
// grade. Carry that grade out over the cheek and carve below the lip.
// The two panels need the same displacement along their shared diagonal.
static FVector RoundMouthBanks(const FChamberSample& Sample, FVector* InOutNormal)
{
	const FVector& P = Sample.MouthPoint;
	const bool bEntry = P.Y < 0.;
	const double Depth = bEntry ? P.Y + 500. : 2500. - P.X;
	const double Across = bEntry ? P.X : 1000. - P.Y;
	if (Depth <= 0. || Depth >= 500. || P.Z <= 2. || P.Z >= 300. || FMath::Abs(Across) >= 470.)
	{
		return FVector::ZeroVector;
	}
	const double Width = 230. + 36.667 * FMath::Clamp(P.Z / 210., 0., 1.) -
		.36377 * FMath::Max(0., P.Z - 210.);
	const double FromWall = FMath::Abs(Across) - Width;
	const double BelowGrade = .60 * (500. - Depth) - P.Z;
	const double Reach = FMath::SmoothStep(0., 135., Depth) * Fade(410., 500., Depth) *
		FMath::SmoothStep(2., 83., P.Z) * Fade(248., 300., P.Z) * Fade(24., 119., FMath::Abs(FromWall));
	if (Reach <= 0.)
	{
		return FVector::ZeroVector;
	}

	const double Side = FMath::Sign(Across);
	const double Phase = (bEntry ? .42 : 4.16) + 1.7 * Side;
	const double Chip = FMath::PerlinNoise2D(FVector2D(Depth / 66. + Phase, P.Z / 84.));
	const double Fold = 14. * FMath::Sin(Depth / 72. + Phase) + 18. * Chip;
	const double Bed = P.Z + Fold;
	const double Spur = RockCourse(Bed, 68., 33.) + RockCourse(Bed, 164., 39.);
	const double Joint = RockCourse(Bed, 122., 24.);
	const double Lip = Fade(2., 58. + Fold, BelowGrade);
	// Keep the supported stance on top, but let the beds break forward and
	// recede beneath it. Even the largest spur leaves a 4.4 m clear lane.
	const double Extension = FMath::Clamp(29. + 16. * Spur - 8. * Joint + 13. * Chip, 25., 46.);
	const double Face = 22. * Spur - 14. * Joint + 15. * Chip - 6.;
	const double Inset = Reach * FMath::Min(Width - 220., FMath::Lerp(Face, Extension, Lip));
	const double Rise = Reach * Lip * FMath::Clamp(3. + 2. * Spur + 3. * Chip, 0., 5.);
	const FVector ToLane = Side * (bEntry ? -Sample.Across : Sample.Inward);
	if (InOutNormal)
	{
		// Both panels turn through the same normal at the rim, even when
		// the ramp and the return are generated by different cells.
		const FVector Uphill = bEntry ? -Sample.Inward : Sample.Across;
		const FVector Rim = (ToLane + FVector::UpVector - .6 * Uphill).GetSafeNormal();
		const double Distance = FMath::Max(FMath::Abs(FromWall), FMath::Abs(BelowGrade));
		const double Roll = Fade(2., 38. + 22. * Spur + 14. * Chip, Distance) *
			FMath::SmoothStep(0., 52., Depth) * FMath::SmoothStep(2., 32., P.Z);
		*InOutNormal = FMath::Lerp(*InOutNormal, Rim, Roll).GetSafeNormal();
	}
	return ToLane * Inset + FVector::UpVector * Rise;
}

static FVector ChamberOffset(const FVector& P, double& OutCut, FChamberFloor& OutFloor,
	FChamberDoors Doors = {}, FVector* InOutNormal = nullptr)
{
	const double X = P.X - 1000., Y = P.Y - 1000.;
	const double WeightX = FMath::SmoothStep(-260., 260., FMath::Abs(X) - FMath::Abs(Y));
	const FVector Facing = FVector(-FMath::Sign(X) * WeightX, -FMath::Sign(Y) * (1. - WeightX), 0.).GetSafeNormal();
	const double Fold = FMath::Sin(P.X / 253. + P.Y / 387.) + .44 * FMath::Cos(P.Y / 174. - P.X / 413.);
	const double Break = FMath::PerlinNoise2D(FVector2D(P.X + .22 * P.Z, P.Y - .14 * P.Z) / 160.);
	const double Warp = 30. * Fold + 23. * Break;
	const double Run = P.X * .78 + P.Y * .66;
	const double Bank = FMath::SmoothStep(0., 30., P.Z);
	const double Crown = FMath::SmoothStep(548., 681., P.Z + 12. * Fold);
	const double Foot = RockCourse(P.Z, 25. + .38 * Warp, 21.);
	const double Low = RockCourse(P.Z, 96. + Warp, 43.);
	const double Middle = RockCourse(P.Z, 238. + 1.25 * Warp, 60.);
	const double High = RockCourse(P.Z, 518. + .78 * Warp, 60.);
	const double Island = FMath::SmoothStep(-.38, .44, Break + .35 * FMath::Sin(Run / 201.));
	const double Cut = Foot * .46 + Low * (.54 + .42 * Island) +
		Middle * (1. - .59 * Island) + High * (.25 + .59 * Island);
	// Broad rock spurs continue around the shoulders. Leave the quartz course seated in its host.
	const double Shoulder = FMath::SmoothStep(192., 326., P.Z) * (1. - .91 * RockCourse(P.Z, 417., 54.));
	const double Flank = FMath::Clamp(1.8 * Break + .6 * FMath::Sin(Run / 155. + .57 * Fold), -1., 1.);
	const double Depth = 5. + Bank * (Foot * 20. + Low * (37. + 26. * Island) +
		Middle * (95. - 52. * Island) + High * (27. + 49. * Island) + Shoulder * (32. * Flank - 22.));
	// Follow the chamber-to-exit diagonal with one continuous offset bed.
	const double AlongFault = .85 * (P.X - 2500.) + .53 * Y;
	const double AcrossFault = .53 * (P.X - 2500.) - .85 * Y + 163. +
		49. * FMath::Sin(AlongFault / 351.) + 29. * Fold + 15. * Break;
	const double FaultReach = FMath::SmoothStep(-2650., -1850., AlongFault) * Fade(-144., 88., AlongFault);
	const double OriginalFault = FMath::SmoothStep(-53., -11., AcrossFault);
	// Broad, interrupted beds replace the sharp quartz-lit step. The quartz
	// slot keeps its original rock seat in this shared chamber frame.
	const double RollWidth = 1. + .20 * FMath::Sin(AlongFault / 171.);
	const double Bedding = AcrossFault + 15. * FMath::Sin(AlongFault / 136.) +
		9. * FMath::Sin(AlongFault / 67. + .5);
	const double SoftFault = FMath::SmoothStep(-112. * RollWidth, 91. * RollWidth, Bedding);
	const double Seat = FMath::SmoothStep(20., 86., FVector2D(P.X - 1295., P.Y - 620.).Size());
	const double Plates = Fade(41., 102., Bedding) * FMath::SmoothStep(-66., -23., Bedding) *
		(8. * FMath::Sin(AlongFault / 69.) + 5. * FMath::Cos(AlongFault / 141.));
	const double Fault = FMath::Lerp(OriginalFault, SoftFault, Seat) * Fade(132., 592., AcrossFault) * FaultReach;
	// Broken ledges catch the grazing light along the fault. Keep the quartz seat
	// and everything below the roof tiles (including both passage mouths) fixed.
	const double Shelf = RockCourse(Bedding, -114. + 21. * Fold, 60.) +
		.68 * RockCourse(Bedding, 224. + 36. * Break, 82.);
	const double Roof = FMath::SmoothStep(600., 735., P.Z) * FMath::SmoothStep(100., 205.,
		FVector2D(P.X - 1295., P.Y - 620.).Size());
	const double Ledges = Roof * (Shelf * FaultReach * (28. + 31. * Island) + 19. * Break + 12. * Fold);
	const double Vault = 10. + (73. + 22. * Island) * Fault + 10. * Fold + 8. * Break + Plates * Seat * FaultReach + Ledges;
	const FChamberSample Sample = SampleChamber(P, Doors);
	const double Keep = 1. - Sample.Opening * Fade(375., 443., P.Z);
	OutCut = FMath::Lerp(FMath::Clamp(Cut, 0., 1.) * Bank, Fault, Crown) * Keep;
	OutFloor = FitTerraceFloor(P, Sample, Doors.Corners != 0);
	// Native banks can be walked right up to their 3 m crest. Recess the
	// wall above that crest until the rock is above a standing character.
	const double Wall = FMath::SmoothStep(300., 390., P.Z);
	const double AboveStanding = FMath::SmoothStep(560., 650., P.Z);
	const double Recess = FMath::Clamp(.45 * Depth, 0., 20.);
	const double WallRelief = Wall * (1. - Crown) * FMath::Lerp(-Recess, Depth, AboveStanding);
	const FChamberMouth Mouth = FitChamberMouth(Sample.MouthPoint);
	const FVector IntoRock = Sample.MouthPoint.Y < -335. ? -Sample.Inward : Sample.Across;
	FVector Offset = (Facing * WallRelief - FVector::UpVector * (Crown * AboveStanding * Vault)) * Keep +
		IntoRock * (66. * Mouth.Recess - Mouth.Overhang) - FVector::UpVector * Mouth.Drop +
		RoundMouthBanks(Sample, InOutNormal);

	// Run the same folded strata through both storeys and across the roof.
	// Cut into the wall up to head height. Only the high cornice projects.
	const double Upper = FMath::SmoothStep(304., 367., P.Z) * (1. - Sample.Opening);
	if (Upper > 0.)
	{
		const double Strike = AcrossFault + .12 * AlongFault;
		const double Bed = P.Z + .37 * Warp + .08 * AlongFault + .13 * Strike;
		const double Split = FMath::PerlinNoise2D(FVector2D(AlongFault / 338., Strike / 200.));
		const double Bedrock = FMath::PerlinNoise2D(FVector2D((AlongFault + .16 * P.Z) / 381., Bed / 149.));
		const double Course = Bed + 20. * Split + 12. * Bedrock;
		const double Joint = FMath::Abs(FMath::Sin(Course / 55.));
		const double Rib = FMath::SmoothStep(.04, .79, Joint) * (.64 + .36 * Island);
		const double Fracture = Fade(.03, .36, FMath::Abs(Split + .31 * Bedrock));
		const double Block = FMath::Clamp(.31 + .63 * Rib + .42 * Bedrock - .35 * Fracture, 0., 1.);
		const double WallSeat = FMath::SmoothStep(21., 58., FMath::Abs(P.Z - 417.));
		const double Lip = RockCourse(P.Z, 602. + Warp, 74.);
		Offset += Facing * Upper * WallSeat * (Lip * AboveStanding * (32. + 43. * Block) -
			Fade(555., 635., P.Z) * 36. * (1. - Block));

		// Keep the overhead quartz bed and the two mouth returns in place.
		// A cap on the drop leaves headroom above the highest walkable bank.
		// The high beds cut back into the crown as far as the low
		// beds project. Leave the fault, quartz seat and returns intact.
		const double Drop = Roof * Upper * (53. * Block - 35. + 21. * Split - 36. * Fault);
		Offset.Z -= FMath::Min(Drop, FMath::Max(0., P.Z + Offset.Z - 580.));
		OutCut = FMath::Lerp(OutCut, Block, Upper);
	}
	return Offset;
}



double AcExcavatedPassageMesh::ChamberRoofHeight(const FVector& Native)
{
	double Cut = 0.;
	FChamberFloor Floor;
	return Native.Z + ChamberOffset(Native, Cut, Floor).Z;
}

static FProcMeshVertex ChamberVertex(const FVector& Local, const FVector& LocalNormal, const FTransform& Frame, FChamberDoors Doors)
{
	const FVector P = Frame.TransformPosition(Local);
	const double X = P.X - 1000., Y = P.Y - 1000.;
	const double WeightX = FMath::SmoothStep(-260., 260., FMath::Abs(X) - FMath::Abs(Y));
	const FVector Facing = FVector(-FMath::Sign(X) * WeightX, -FMath::Sign(Y) * (1. - WeightX), 0.).GetSafeNormal();
	const double Pitch = FMath::SmoothStep(0., 53., P.Z) * FMath::Lerp(.52, .997, FMath::SmoothStep(240., 365., P.Z));
	const FVector Lower = Facing * Pitch + FVector::UpVector * FMath::Sqrt(1. - Pitch * Pitch);
	const double RoofPitch = .54 * FMath::SmoothStep(Doors.Corners ? 400. : 900., Doors.Corners ? 920. : 1420., FMath::Max(FMath::Abs(X), FMath::Abs(Y)));
	const FVector Roof = Facing * RoofPitch - FVector::UpVector * FMath::Sqrt(1. - RoofPitch * RoofPitch);
	const FVector Sculpt = FMath::Lerp(Lower, Roof, FMath::SmoothStep(540., 665., P.Z)).GetSafeNormal();
	const FVector Host = Frame.TransformVectorNoScale(LocalNormal);
	const FChamberSample Sample = SampleChamber(P, Doors);
	const FChamberMouth Mouth = FitChamberMouth(Sample.MouthPoint);
	const double Reveal = FMath::Max(Fade(215., 355., Sample.Track) * Fade(345., 418., P.Z),
		FMath::SmoothStep(0., 18., Mouth.Overhang));
	FVector Base = FMath::Lerp(Sculpt, Host, FMath::Lerp(.20, 1., Reveal)).GetSafeNormal();
	double Cut = 0., Unused = 0.;
	FChamberFloor Floor;
	const FVector Offset = ChamberOffset(P, Cut, Floor, Doors, &Base);
	const FVector Along = AcEnvCellPatch::Along(Base);
	const FVector Rise = FVector::CrossProduct(Base, Along);
	// Transform the surface tangents by the same displacement that forms the ledge.
	const auto Bent = [&](const FVector& Tangent)
	{
		FChamberFloor UnusedFloor;
		const FVector Ahead = ChamberOffset(P + Tangent * 6., Unused, UnusedFloor, Doors);
		const FVector Behind = ChamberOffset(P - Tangent * 6., Unused, UnusedFloor, Doors);
		return Tangent + (Ahead - Behind) / 12.;
	};
	const FVector BedNormal = FVector::CrossProduct(Bent(Along), Bent(Rise)).GetSafeNormal();
	const FVector Normal = FMath::Lerp(Base, BedNormal, .73).GetSafeNormal();
	FProcMeshVertex V;
	V.Position = Local + Frame.InverseTransformVectorNoScale(Offset);
	V.Normal = Frame.InverseTransformVectorNoScale(Normal);
	V.Tangent = FProcMeshTangent(AcEnvCellPatch::Along(V.Normal), false);
	V.Color = FColor(FMath::RoundToInt(255. * Floor.Shale), FMath::RoundToInt(255. * Fade(4., 38., P.Z)),
		FMath::RoundToInt(255. * Floor.Blend), FMath::RoundToInt(255. * Cut));
	// Follow displaced faces in the vault. On the banks and the beveled
	// exit keep the original height that controls the walking surface.
	const double SurfaceHeight = P.Z > 540. ? P.Z + Offset.Z : P.Z;
	V.UV0 = FVector2D(Sample.Track * (1. - .25 * ChamberWear(P, Sample.Track)), SurfaceHeight) / 100.;
	// The bank toe is one tile from the room centre. Below the arch use
	// the negative half of the shoulder channel for sediment and seepage.
	const double Toe = FMath::SmoothStep(Doors.Corners ? 185. : 685., Doors.Corners ? 495. : 995., FMath::Max(FMath::Abs(X), FMath::Abs(Y))) *
		Fade(10., 104., P.Z) * FMath::SmoothStep(165., 316., Sample.Track);
	V.UV1 = FVector2D(FMath::Max(Mouth.Recess, Mouth.Reveal), Mouth.Shoulder - Toe);
	return V;
}

// Keep the same edge samples at every LOD, including opposite windings in the next cell.
void AcExcavatedPassageMesh::AddChamberPanel(TArray<FProcMeshSection>& Levels, const TArray<FVector>& Points,
	double Spacing, double EdgeSpacing, TFunctionRef<FProcMeshVertex(const FVector&)> MakeVertex,
	TConstArrayView<FVector> BoundarySamples)
{
	FVector Center = FVector::ZeroVector;
	TArray<FVector> Ring;
	for (int32 I = 0; I < Points.Num(); ++I)
	{
		Center += Points[I];
		const FVector& A = Points[I];
		const FVector& B = Points[(I + 1) % Points.Num()];
		// A generated passage supplies its exact ring. Keep the wall's usual
		// sample spacing on all other edges, including shared patch diagonals.
		if (!BoundarySamples.IsEmpty())
		{
			TArray<double, TInlineAllocator<16>> Fractions;
			const FVector Edge = B - A;
			const double LengthSquared = Edge.SizeSquared();
			for (const FVector& Sample : BoundarySamples)
			{
				const double T = FVector::DotProduct(Sample - A, Edge) / FMath::Max(.001, LengthSquared);
				if (T > .0001 && T < .9999 && (A + Edge * T).Equals(Sample, .01)) { Fractions.Add(T); }
			}
			if (!Fractions.IsEmpty())
			{
				Ring.Add(A);
				Fractions.Sort();
				for (const double T : Fractions) { Ring.Add(A + Edge * T); }
				continue;
			}
		}
		const int32 Count = FMath::Max(1, FMath::RoundToInt(FVector::Dist(A, B) / EdgeSpacing));
		for (int32 K = 0; K < Count; ++K) { Ring.Add(FMath::Lerp(A, B, static_cast<double>(K) / Count)); }
	}
	Center /= Points.Num();
	double Radius = 0.;
	for (const FVector& P : Points) { Radius = FMath::Max(Radius, FVector::Dist(Center, P)); }
	for (int32 Level = 0; Level < Levels.Num(); ++Level)
	{
		FProcMeshSection& Section = Levels[Level];
		const auto Add = [&](const FVector& P)
		{
			const FProcMeshVertex V = MakeVertex(P);
			Section.SectionLocalBox += V.Position;
			return static_cast<uint32>(Section.ProcVertexBuffer.Add(V));
		};
		const uint32 Middle = Add(Center);
		const int32 Rows = FMath::Max(1, FMath::CeilToInt(Radius / (Spacing * (1 << Level))));
		const uint32 Count = Ring.Num();
		for (int32 Row = 1; Row <= Rows; ++Row)
		{
			const uint32 Start = Section.ProcVertexBuffer.Num();
			for (const FVector& P : Ring) { Add(FMath::Lerp(Center, P, static_cast<double>(Row) / Rows)); }
			for (uint32 I = 0; I < Count; ++I)
			{
				const uint32 J = (I + 1) % Count;
				const uint32 Inner = Row == 1 ? Middle : Start - Count + I;
				Section.ProcIndexBuffer.Append({Inner, Start + I, Start + J});
				if (Row > 1) { Section.ProcIndexBuffer.Append({Inner, Start + J, Start - Count + J}); }
			}
		}
	}
}

// Only a sloped face with an edge on the native floor owns a deposit.
// Ignore horizontal tile seams and the openings at both ends of the lane.
static void AddChamberScree(TArray<FProcMeshSection>& Levels, TConstArrayView<FVector> Points,
	const FVector& Normal, const FTransform& Frame, FChamberDoors Doors)
{
	const FVector Inward = Normal.GetSafeNormal2D();
	for (int32 Edge = 0; Edge < Points.Num(); ++Edge)
	{
		const FVector A = Points[Edge], B = Points[(Edge + 1) % Points.Num()];
		const FVector Start = Frame.TransformPosition(A), End = Frame.TransformPosition(B);
		if (FMath::Abs(Start.Z) > .1 || FMath::Abs(End.Z) > .1) { continue; }
		const double Length = FVector::Dist(A, B);
		const FVector Along = (B - A).GetSafeNormal();
		FRandomStream Random(HashCombineFast(GetTypeHash(Start), GetTypeHash(End)));
		// A steep return sheds a small fan at its chamber end. Its other
		// floor edges run to the socket and should not get a row of stones.
		const bool bReturn = Normal.Z < .25;
		const double StartRange = SampleChamber(Start, Doors).Distance;
		const double EndRange = SampleChamber(End, Doors).Distance;
		if (bReturn && FMath::Max(StartRange, EndRange) < 500.) { continue; }
		const double First = bReturn ? Random.FRandRange(36.f, 82.f) : Random.FRandRange(20.f, 94.f);
		for (double Run = First; Run < Length; Run += (bReturn ? Length : Random.FRandRange(85.f, 228.f)))
		{
			const double Anchor = bReturn && EndRange > StartRange ? Length - Run : Run;
			const int32 Count = bReturn ? Random.RandRange(17, 27) : Random.RandRange(7, 21);
			const double Reach = bReturn ? 48. : Random.FRandRange(36.f, 125.f);
			for (int32 Index = 0; Index < Count; ++Index)
			{
				const double Size = Index == 0 ? 1. : FMath::Square(Random.FRand());
				const double Radius = 2.2 + (bReturn ? 12. : 10.) * Size;
				const double Station = Anchor + (bReturn && Index == 0 ? 0. : Random.FRandRange(-49.f, 49.f));
				if (Station < Radius || Station + Radius > Length) { continue; }
				const double Drift = Reach * FMath::Square(Random.FRand()) * (1. - .7 * Size);
				const FVector Center = A + Station * Along + (Radius + Drift) * Inward;
				if (!bReturn && SampleChamber(Frame.TransformPosition(Center), Doors).Track < 206. + Radius) { continue; }
				const uint32 Seed = Random.GetUnsignedInt();
				for (int32 Level = 0; Level < Levels.Num(); ++Level)
				{
					if (Radius >= 3. * Level)
					{
						AcExcavatedPassageMesh::AddStone(Levels[Level], Center, Radius, Seed, true);
					}
				}
			}
		}
	}
}

TArray<FProcMeshSection> AcExcavatedPassageMesh::BuildChamber(const FAcEnvCell& Cell, const FTransform& EntranceFrame, FChamberDoors Doors)
{
	FTransform Frame = EntranceFrame;
	if (Doors.Corners) { Frame.AddToTranslation(FVector(500., 500., 0.)); }
	TArray<FProcMeshSection> Levels;
	Levels.SetNum(3);
	for (const FAcEnvCellPatch& Patch : Cell.Patches)
	{
		const FVector Along = AcEnvCellPatch::Along(Patch.Normal);
		const FVector Up = FVector::CrossProduct(Patch.Normal, Along);
		TArray<FVector> Points;
		for (const FVector2D& UV : Patch.Outline)
		{
			Points.Add((Patch.Normal * Patch.Distance + Along * UV.X + Up * UV.Y) * FVector(100., -100., 100.));
		}
		if (Points.Num() < 3) { continue; }
		const FVector Normal = Patch.Normal * FVector(1., -1., 1.);
		const double Spacing = Normal.Z > .99 ? 23. : (Normal.Z > .1 && Normal.Z < .25 ? 12. : 19.);
		AddChamberPanel(Levels, Points, Spacing, 24., [&](const FVector& Point)
		{
			return ChamberVertex(Point, Normal, Frame, Doors);
		});
		if (Normal.Z > .1 && Normal.Z < .99)
		{
			AddChamberScree(Levels, Points, Normal, Frame, Doors);
		}
	}
	return Levels;
}
