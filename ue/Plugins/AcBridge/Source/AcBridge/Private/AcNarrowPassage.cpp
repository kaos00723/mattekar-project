#include "AcNarrowPassage.h"

#include "AcEnvCellProfile.h"
#include "AcEnvCellPatch.h"
#include "AcExcavatedPassageMesh.h"
#include "AcWorldStreamerTypes.h"
#include "Math/RandomStream.h"
#include "ProceduralMeshComponent.h"

// Recover a blind passage from the cross section at its only opening.
// The floor tells us where the straight part stops. The back can be a
// flat wall or a fan of sloping faces meeting at one recessed point.
static bool MeasurePassageEnd(const FAcEnvCell& Cell, bool bOchre, AcNarrowPassage::FRun& OutRun)
{
	const FAcEnvCellPortal& Door = Cell.Portals[0];
	if (!Door.bHasBounds) { return false; }
	const FVector Size = Door.Max - Door.Min;
	const bool bVault = FMath::IsNearlyEqual(Size.Z, 3.75, .002) && FMath::IsNearlyEqual(Size.Size2D(), 5.3334, .002);
	if (!bVault && (!FMath::IsNearlyEqual(Size.Z, 3., .002) || !FMath::IsNearlyEqual(Size.Size2D(), 3.3334, .002))) { return false; }
	const FVector Origin = Door.Min + FVector(Size.X, Size.Y, 0.) * .5;
	const FVector Inward = -Origin.GetSafeNormal2D();
	const FVector Right = FVector::CrossProduct(FVector::UpVector, Inward);
	if (!FMath::IsNearlyZero(Origin.Z, .002) || !FMath::IsNearlyEqual(Origin.Size2D(), 5., .002) ||
		!FMath::IsNearlyEqual(FMath::Abs(FVector::DotProduct(Size, Right)), Size.Size2D(), .002)) { return false; }

	const uint32 Floor = bOchre ? 0x08000246u : 0x0800017Au;
	const uint32 Roof = bOchre ? 0x08000245u : 0x0800017Cu;
	const uint32 Low = bOchre ? 0x08000248u : 0x080003B9u;
	const uint32 High = bOchre ? 0x08000247u : 0x080003B8u;
	double Depth = 0., Reach = 0., Rise = 0.;
	TArray<FVector2D, TInlineAllocator<4>> Bank;
	for (const FAcEnvCellPatch& Patch : Cell.Patches)
	{
		if (!Cell.Surfaces.IsValidIndex(Patch.Slot)) { return false; }
		const FVector Along = AcEnvCellPatch::Along(Patch.Normal);
		const FVector Up = FVector::CrossProduct(Patch.Normal, Along);
		for (const FVector2D& Point : Patch.Outline)
		{
			const FVector Local = Patch.Normal * Patch.Distance + Along * Point.X + Up * Point.Y - Origin;
			const double Distance = FVector::DotProduct(Local, Inward);
			if (Cell.Surfaces[Patch.Slot] == Floor) { Depth = FMath::Max(Depth, Distance); }
			if (Distance > Reach)
			{
				Reach = Distance;
				Rise = Local.Z;
			}
			const double Width = FVector::DotProduct(Local, Right);
			if (Width > .5 && FMath::Abs(Distance) < .002)
			{
				const FVector2D Sample(Width, Local.Z);
				if (!Bank.ContainsByPredicate([&](const FVector2D& Other) { return Other.Equals(Sample, .001); }))
				{
					Bank.Add(Sample);
				}
			}
		}
	}
	if (Bank.Num() != (bVault ? 4 : 3) || Depth < 1.8 || Depth > 5.) { return false; }
	Bank.Sort([](const FVector2D& A, const FVector2D& B) { return A.Y < B.Y; });
	if (bVault && (Reach - Depth < .5 || Reach > 5. || Rise < 1. || Rise > 3.)) { return false; }
	if (!bVault && !FMath::IsNearlyEqual(Reach, Depth, .002)) { return false; }

	// Reconstruct the expected surfaces, including both courses on a flat
	// end. A door, a hole or another finish anywhere rejects the whole fit.
	const FVector Offset = Depth * Inward;
	const FVector Tip = Origin + Reach * Inward + Rise * FVector::UpVector;
	const FVector Interior = Origin + Offset * .5 + FVector::UpVector;
	const FVector Render(1., -1., 1.);
	FBox Bounds(ForceInit);
	TArray<AcEnvCellProfile::FFace, TInlineAllocator<16>> Faces;
	const auto Face = [&](uint32 Finish, const FVector& A, const FVector& B, const FVector& C, bool bTriangle)
	{
		const FVector Cross = FVector::CrossProduct(B - A, C - A);
		const FVector Normal = Cross.GetSafeNormal() * FMath::Sign(FVector::DotProduct(Interior - A, Cross));
		Faces.Add({Finish, Normal, FVector::DotProduct(A, Normal), Cross.Size() * (bTriangle ? .5 : 1.)});
		Bounds += A * Render;
		Bounds += B * Render;
		Bounds += C * Render;
	};
	const auto Corner = [&](int32 Index, double Side)
	{
		return Origin + Right * (Side * Bank[Index].X) + FVector::UpVector * Bank[Index].Y;
	};
	for (int32 Index = 0; Index < Bank.Num(); ++Index)
	{
		const FVector A = Corner(Index, -1.), B = Corner(Index, 1.);
		if (Index == 0 || Index == Bank.Num() - 1)
		{
			Face(Index == 0 ? Floor : Roof, A, B, A + Offset, false);
			if (bVault) { Face(Index == 0 ? Low : High, A + Offset, B + Offset, Tip, true); }
		}
		if (Index == 0) { continue; }
		const uint32 Finish = Index == 1 ? Low : High;
		for (const double Side : {-1., 1.})
		{
			const FVector From = Corner(Index - 1, Side), To = Corner(Index, Side);
			Face(Finish, From, To, From + Offset, false);
			if (bVault) { Face(Finish, From + Offset, To + Offset, Tip, true); }
		}
		if (!bVault) { Face(Finish, A + Offset, B + Offset, Corner(Index - 1, -1.) + Offset, false); }
	}
	const FBox Openings[] = {FBox(Door.Min, Door.Max)};
	if (!AcEnvCellProfile::Matches(Cell, Faces, Bounds, Openings)) { return false; }

	OutRun.Count = 1;
	OutRun.bOchre = bOchre;
	OutRun.bGrade = false;
	OutRun.Ends[0] = {Origin * Render * 100., Right * Render * (50. * Size.Size2D()), false};
	OutRun.EndWall.Depth = Depth * 100.;
	OutRun.EndWall.Recess = bVault ? (Reach - Depth) * 100. : 0.;
	OutRun.EndWall.Rise = bVault ? Rise * 100. : 150.;
	for (int32 Index = 0; Index < Bank.Num(); ++Index) { OutRun.EndWall.Bank[Index] = Bank[Index] * 100.; }
	return true;
}

bool AcNarrowPassage::Measure(const FAcEnvCell& Cell, FRun& OutRun)
{
	const int32 Count = Cell.Portals.Num();
	if (Count < 1 || Count > 3) { return false; }
	const bool bOchre = Cell.Surfaces.Contains(0x08000247u);
	if (!bOchre && !Cell.Surfaces.Contains(0x080003B8u)) { return false; }
	if (Count == 1) { return MeasurePassageEnd(Cell, bOchre, OutRun); }

	FVector Interior = FVector::ZeroVector;
	for (const FAcEnvCellPortal& Portal : Cell.Portals)
	{
		if (!Portal.bHasBounds) { return false; }
		Interior += (Portal.Min + Portal.Max) / (2. * Count);
	}
	FBox Bounds(ForceInit);
	TArray<FBox, TInlineAllocator<3>> Openings;
	FVector Centers[3] = {FVector::ZeroVector, FVector::ZeroVector, FVector::ZeroVector};
	FVector Spans[3] = {FVector::ZeroVector, FVector::ZeroVector, FVector::ZeroVector};
	for (int32 End = 0; End < Count; ++End)
	{
		const FAcEnvCellPortal& Portal = Cell.Portals[End];
		const FVector Size = Portal.Max - Portal.Min;
		if (!FMath::IsNearlyEqual(Size.Z, 3., .002) || !FMath::IsWithinInclusive(Size.Size2D(), 3.1, 3.6)) { return false; }
		Openings.Emplace(Portal.Min, Portal.Max);
		Centers[End] = Portal.Min + .5 * FVector(Size.X, Size.Y, 0.);
		// A diagonal portal's box has two possible diagonals. Take the one
		// transverse to travel, then verify the resulting planes below.
		const FVector Across = FVector::CrossProduct(FVector::UpVector, (Interior - Centers[End]).GetSafeNormal2D());
		Spans[End] = .5 * FVector(Across.X < 0. ? -Size.X : Size.X, Across.Y < 0. ? -Size.Y : Size.Y, 0.);
		if (FVector::DotProduct(Spans[End], Across) < 1.) { return false; }
		Bounds += Portal.Min * FVector(1., -1., 1.);
		Bounds += Portal.Max * FVector(1., -1., 1.);
	}
	const bool bGrade = FMath::Abs(Centers[0].Z - Centers[1].Z) > .002;
	if (Count == 3 && bGrade) { return false; }
	const FVector FloorNormal = bGrade ? FVector(0., -.6, 1.).GetSafeNormal() : FVector::UpVector;
	const double Distance = bGrade ? -3. * FloorNormal.Z : 0.;
	for (int32 End = 0; End < Count; ++End)
	{
		if (!FMath::IsNearlyEqual(FVector::DotProduct(Centers[End], FloorNormal), Distance, .002) ||
			FMath::Abs(FVector::DotProduct(Spans[End], FloorNormal)) > .002) { return false; }
	}
	// Walk the opening edges clockwise in AC space. The gaps between
	// consecutive openings must be exactly the two banks. At a fork the
	// two branches touch, leaving no third wall at their shared tip.
	const int32 Step = Count == 3 && FVector::CrossProduct(Centers[1] - Centers[0], Centers[2] - Centers[0]).Z > 0. ? 2 : 1;
	FVector TwiceArea = FVector::ZeroVector;
	TArray<AcEnvCellProfile::FFace, TInlineAllocator<6>> Faces;
	for (int32 End = 0; End < Count; ++End)
	{
		const int32 Next = (End + Step) % Count;
		const FVector Start = Centers[End] + Spans[End];
		const FVector Finish = Centers[Next] - Spans[Next];
		TwiceArea += FVector::CrossProduct(Centers[End] - Spans[End], Start) + FVector::CrossProduct(Start, Finish);
		const FVector Bank = Finish - Start;
		const double Length = Bank.Size2D();
		if (Length < .002) { continue; }
		if (Length < 1. || Length > 10.1) { return false; }
		const FVector Normal = FVector::CrossProduct(Bank, FVector::UpVector) / Length;
		const double Plane = FVector::DotProduct(Start, Normal);
		Faces.Add({bOchre ? 0x08000247u : 0x080003B8u, Normal, Plane, 1.5 * Length});
		Faces.Add({bOchre ? 0x08000248u : 0x080003B9u, Normal, Plane, 1.5 * Length});
	}
	if (Faces.Num() != 4) { return false; }
	const double Area = TwiceArea.Size() * .5;
	Faces.Add({bOchre ? 0x08000246u : 0x0800017Au, FloorNormal, Distance, Area});
	Faces.Add({bOchre ? 0x08000245u : 0x0800017Cu, -FloorNormal, -Distance - 3. * FloorNormal.Z, Area});
	if (!AcEnvCellProfile::Matches(Cell, Faces, Bounds, Openings)) { return false; }

	OutRun.Count = Count;
	// A sweep follows the same bank along both ends. A fork uses the
	// perimeter orientation above for all three apertures.
	if (Count == 2) { Spans[1] *= -1.; }
	OutRun.bOchre = bOchre;
	OutRun.bGrade = bGrade;
	const FVector Render(100., -100., 100.);
	for (int32 End = 0; End < Count; ++End)
	{
		OutRun.Ends[End] = {Centers[End] * Render, Spans[End] * Render, false};
	}
	return true;
}

// Half of a cross section, floor center to roof center. The native column
// keeps a rectangular rim wherever an adjoining cell has no matching cut.
namespace
{
struct FBankSample
{
	double NativeWidth;
	double NativeHeight;
	double Width;
	double Height;
};
}
// Stop just inside the opening so the two banks at a fork tip never cross.
static constexpr FBankSample NarrowBank[] = {
	{0., 0., 0., 0.}, {.28, 0., .28, 0.}, {.54, 0., .54, 0.}, {.72, 0., .72, 0.},
	{.87, 0., .86, 1.}, {1., 0., .95, 6.}, {1., 17., .99, 18.}, {1., 39., .99, 39.},
	{1., 67., .99, 67.}, {1., 92., .99, 92.}, {1., 123., .99, 123.},
	{1., 151., .99, 151.}, {1., 176., .99, 176.}, {1., 202., .99, 202.},
	{1., 231., .966, 231.}, {1., 258., .897, 259.}, {1., 280., .81, 277.},
	{1., 300., .708, 290.}, {.79, 300., .55, 304.}, {.54, 300., .39, 311.},
	{.26, 300., .19, 315.}, {0., 300., 0., 316.}
};
static constexpr int32 HalfRing = UE_ARRAY_COUNT(NarrowBank) - 1;
static constexpr int32 RingSize = HalfRing * 2;

static double NarrowEase(double Value)
{
	const double T = FMath::Clamp(Value, 0., 1.);
	return T * T * (3. - 2. * T);
}

static void AppendNarrowRing(FProcMeshSection& Section, const FVector& Center, const FVector& Span,
	double Shape, bool bGrade, double Relief, double FromStart, uint32 Variant)
{
	for (int32 Column = 0; Column < RingSize; ++Column)
	{
		const int32 Index = FMath::Min(Column, RingSize - Column);
		const FBankSample& Sample = NarrowBank[Index];
		const double Side = Column > HalfRing ? -1. : 1.;
		const double Width = Side * FMath::Lerp(Sample.NativeWidth, Sample.Width, Shape);
		const double Height = FMath::Lerp(Sample.NativeHeight, Sample.Height, Shape);
		const double Fold = FMath::PerlinNoise2D(FVector2D(FromStart / 123. + 7.3 * Variant,
			Height / 91. + Width * .74));
		const double Break = FMath::PerlinNoise2D(FVector2D(FromStart / 53., Height / 45. - Width * 1.47 + Variant));
		const double Upper = NarrowEase((Height - 195.) / 98.);
		const double Cut = Relief * NarrowEase(Height / 48.) * (5. + 13. * Fold + 6. * Break);
		const double Vault = Relief * Upper * (7. + 31. * Fold + 12. * Break);
		FProcMeshVertex& Vertex = Section.ProcVertexBuffer.AddDefaulted_GetRef();
		Vertex.Position = Center + Width * (Span + Span.GetSafeNormal() * Cut) + FVector::UpVector * (Height + Vault);
		Section.SectionLocalBox += Vertex.Position;
		// Carry the distance across the lane even as it turns.
		Vertex.UV0 = FVector2D(FMath::Abs(Width) * 2.18, -32.);
		const double Bed = NarrowEase((Height - 130. + Relief * (28. * Fold + 12. * Break)) / 40.);
		Vertex.Color = FColor(0, Index <= 5 ? 255 : 0, bGrade ? 255 : 192, FMath::RoundToInt(255. * Bed));
	}
}

static void SetRingNormal(FProcMeshSection& Section, int32 Base, int32 Column, const FVector& Along)
{
	FProcMeshVertex& Vertex = Section.ProcVertexBuffer[Base + Column];
	const FVector& Next = Section.ProcVertexBuffer[Base + (Column + 1) % RingSize].Position;
	const FVector& Previous = Section.ProcVertexBuffer[Base + (Column + RingSize - 1) % RingSize].Position;
	const FVector Around = (Next - Vertex.Position).GetSafeNormal() + (Vertex.Position - Previous).GetSafeNormal();
	Vertex.Normal = FVector::CrossProduct(Around, Along).GetSafeNormal();
	Vertex.Tangent = FProcMeshTangent(Around.GetSafeNormal(), false);
}

// A fork has no single travel direction. Join the three rims around
// the perimeter, then fan the floor and roof into the interior.
static FProcMeshSection BuildNarrowFork(const AcNarrowPassage::FRun& Run)
{
	FProcMeshSection Section;
	FVector Center = FVector::ZeroVector;
	for (const AcNarrowPassage::FOpening& Opening : Run.Ends)
	{
		Center += Opening.Center / 3.;
		const int32 Base = Section.ProcVertexBuffer.Num();
		AppendNarrowRing(Section, Opening.Center, Opening.HalfSpan, Opening.bJoined ? 1. : 0., false, 0., 0., 0);
		const FVector Inward = FVector::CrossProduct(FVector::UpVector, Opening.HalfSpan);
		for (int32 Column = 0; Column < RingSize; ++Column)
		{
			SetRingNormal(Section, Base, Column, Inward);
		}
	}
	const auto Hub = [&](double Height, bool bRoof) -> uint32
	{
		FProcMeshVertex& Vertex = Section.ProcVertexBuffer.AddDefaulted_GetRef();
		Vertex.Position = Center + FVector::UpVector * Height;
		Vertex.Normal = bRoof ? -FVector::UpVector : FVector::UpVector;
		Vertex.UV0 = FVector2D(0., -32.);
		Vertex.Color = FColor(0, bRoof ? 0 : 255, 192, bRoof ? 255 : 0);
		Section.SectionLocalBox += Vertex.Position;
		return Section.ProcVertexBuffer.Num() - 1;
	};
	const uint32 Floor = Hub(0., false);
	const uint32 Roof = Hub(329., true);
	const int32 Step = FVector::CrossProduct(Run.Ends[1].Center - Run.Ends[0].Center,
		Run.Ends[2].Center - Run.Ends[0].Center).Z > 0. ? 1 : 2;
	constexpr int32 Toe = 5;
	constexpr int32 Shoulder = 17;
	for (int32 End = 0; End < 3; ++End)
	{
		const uint32 Base = End * RingSize;
		const uint32 Next = ((End + Step) % 3) * RingSize;
		for (int32 Column = -Toe; Column < Toe; ++Column)
		{
			Section.ProcIndexBuffer.Append({Floor, Base + (Column + 1 + RingSize) % RingSize, Base + (Column + RingSize) % RingSize});
		}
		for (int32 Column = Shoulder; Column < RingSize - Shoulder; ++Column)
		{
			Section.ProcIndexBuffer.Append({Roof, Base + Column + 1, Base + Column});
		}
		const uint32 Opposite = Next + RingSize;
		Section.ProcIndexBuffer.Append({Floor, Opposite - Toe, Base + Toe, Roof, Base + Shoulder, Opposite - Shoulder});
		for (int32 Column = Toe; Column < Shoulder; ++Column)
		{
			const uint32 A = Base + Column, B = Opposite - Column;
			if (!Section.ProcVertexBuffer[A].Position.Equals(Section.ProcVertexBuffer[B].Position, .001))
			{
				Section.ProcIndexBuffer.Append({A, B, A + 1});
			}
			if (!Section.ProcVertexBuffer[A + 1].Position.Equals(Section.ProcVertexBuffer[B - 1].Position, .001))
			{
				Section.ProcIndexBuffer.Append({B, B - 1, A + 1});
			}
		}
	}
	return Section;
}

// The wider alcove uses its measured bevels up to the last flat floor
// edge. The narrow one uses the same rim as the through passages.
static void AppendVaultRing(FProcMeshSection& Section, const AcNarrowPassage::FEndWall& Wall,
	const FVector& Center, const FVector& Across, double Distance, uint32 Variant)
{
	const double Weight = NarrowEase(Distance / 124.);
	for (int32 Column = 0; Column < RingSize; ++Column)
	{
		const int32 Index = FMath::Min(Column, RingSize - Column);
		const double Side = Column > HalfRing ? -1. : 1.;
		FVector2D Point = FVector2D::ZeroVector;
		if (Index <= 5) { Point = Wall.Bank[0] * NarrowBank[Index].NativeWidth; }
		else if (Index <= 12) { Point = FMath::Lerp(Wall.Bank[0], Wall.Bank[1], (Index - 5.) / 7.); }
		else if (Index <= 15) { Point = FMath::Lerp(Wall.Bank[1], Wall.Bank[2], (Index - 12.) / 3.); }
		else if (Index <= 17) { Point = FMath::Lerp(Wall.Bank[2], Wall.Bank[3], (Index - 15.) * .5); }
		else { Point = FVector2D(Wall.Bank[3].X * NarrowBank[Index].NativeWidth, Wall.Bank[3].Y); }
		const double Fold = FMath::PerlinNoise2D(FVector2D(Distance / 86. + Variant, Point.Y / 74. + Side * 3.7));
		const double Relief = Weight * NarrowEase(Point.Y / 60.) * (6. + 13. * Fold);
		const double Lift = Weight * NarrowEase((Point.Y - 232.) / 132.) * (18. + 19. * Fold);
		FProcMeshVertex& Vertex = Section.ProcVertexBuffer.AddDefaulted_GetRef();
		Vertex.Position = Center + Across * (Side * (Point.X + Relief)) + FVector::UpVector * (Point.Y + Lift);
		Vertex.UV0 = FVector2D(Point.X / 100., -32.);
		Vertex.Color = FColor(0, Index <= 5 ? 255 : 0, 192, FMath::RoundToInt(255. * NarrowEase((Point.Y - 170. + 31. * Fold) / 64.)));
		Section.SectionLocalBox += Vertex.Position;
	}
}

// Shrink the last ring into the measured back. Cut shelves along the
// bedding instead of repeating the triangular facets of the source.
static void ClosePassageEnd(FProcMeshSection& Section, const AcNarrowPassage::FEndWall& Wall,
	const FVector& Base, const FVector& Axis, const FVector& Across, int32 Rows, uint32 Variant)
{
	const int32 Rim = Section.ProcVertexBuffer.Num() - RingSize;
	const FVector Tip = Base + Axis * Wall.Recess + FVector::UpVector * Wall.Rise;
	const double Bed = Wall.Bank[1].Y;
	for (int32 Row = 1; Row <= Rows; ++Row)
	{
		const double T = static_cast<double>(Row) / Rows;
		for (int32 Column = 0; Column < (Row == Rows ? 1 : RingSize); ++Column)
		{
			const FVector Edge = Section.ProcVertexBuffer[Rim + Column].Position;
			const FVector Point = FMath::Lerp(Edge, Tip, T);
			const double X = FVector::DotProduct(Point - Base, Across);
			const double Z = Point.Z - Base.Z;
			const double Fold = FMath::PerlinNoise2D(FVector2D(X / 97. + Variant * 1.38, Z / 68.));
			const double Chip = FMath::PerlinNoise2D(FVector2D(X / 39., Z / 34. - 4.13 * Variant));
			const double Course = Z - 35. * Fold - .12 * X - 9. * Chip;
			const double Ledge = FMath::Exp(-FMath::Square((Course - Bed + 18.) / 22.));
			const double Relief = NarrowEase(T * 4.) * (8. + 24. * Fold + 9. * Chip - 15. * Ledge);
			FProcMeshVertex& Vertex = Section.ProcVertexBuffer.AddDefaulted_GetRef();
			Vertex.Position = Point + Axis * Relief;
			Vertex.Normal = -Axis;
			Vertex.Tangent = FProcMeshTangent(Across, false);
			Vertex.UV0 = FVector2D(FMath::Abs(X) / 100., -32.);
			Vertex.Color = FColor(0, 0, 192, FMath::RoundToInt(255. * NarrowEase((Course - Bed + 23.) / 43.)));
			Section.SectionLocalBox += Vertex.Position;
		}
	}
}

TArray<FProcMeshSection> AcNarrowPassage::Build(const FRun& Run, uint32 Variant)
{
	const FOpening& Start = Run.Ends[0];
	const bool bBlind = Run.Count == 1;
	const FVector Across = Start.HalfSpan.GetSafeNormal();
	const FVector Axis = FVector::CrossProduct(FVector::UpVector, Across);
	const FOpening End = bBlind ? FOpening{Start.Center + Axis * Run.EndWall.Depth, Start.HalfSpan, true} : Run.Ends[1];
	const double Length = (End.Center - Start.Center).Size2D();
	TArray<FProcMeshSection> Levels;
	if (Run.Count == 3)
	{
		Levels.Init(BuildNarrowFork(Run), 3);
		return Levels;
	}
	Levels.SetNum(3);
	for (int32 Level = 0; Level < Levels.Num(); ++Level)
	{
		FProcMeshSection& Section = Levels[Level];
		const int32 StraightRows = FMath::Max(5, FMath::CeilToInt(Length / (17. * (1 << Level))));
		const int32 CapRows = bBlind ? FMath::Max(6, 21 >> Level) : 0;
		const int32 Rows = StraightRows + FMath::Max(0, CapRows - 1);
		Section.ProcVertexBuffer.Reserve((Rows + 1) * RingSize + 1);
		for (int32 Row = 0; Row <= StraightRows; ++Row)
		{
			const double T = static_cast<double>(Row) / StraightRows;
			const FVector Center = FMath::Lerp(Start.Center, End.Center, T);
			const FVector Span = FMath::Lerp(Start.HalfSpan, End.HalfSpan, T);
			const double FromStart = T * Length, FromEnd = (1. - T) * Length;
			const double Shape = (Start.bJoined ? 1. : NarrowEase(FromStart / 116.)) *
				(End.bJoined ? 1. : NarrowEase(FromEnd / 116.));
			// Detail can vary between pieces. The rings themselves depend
			// only on the shared opening, including at different levels.
			if (bBlind && Run.EndWall.Recess > 0.)
			{
				AppendVaultRing(Section, Run.EndWall, Center, Across, FromStart, Variant);
			}
			else
			{
				const double Relief = NarrowEase((bBlind ? FromStart : FMath::Min(FromStart, FromEnd)) / 86.);
				AppendNarrowRing(Section, Center, Span, Shape, Run.bGrade, Relief, FromStart, Variant);
			}
			// Wrap the existing scree band around the foot of the back wall.
			if (bBlind && FromEnd < 112.)
			{
				for (int32 Column = 0; Column < RingSize; ++Column)
				{
					FProcMeshVertex& Vertex = Section.ProcVertexBuffer[Row * RingSize + Column];
					const double Drift = FVector::DotProduct(Vertex.Position - Center, Across) * .14;
					const double Bank = NarrowEase((92. - FromEnd + Drift) / 92.);
					Vertex.UV0.X = FMath::Sqrt(FMath::Square(Vertex.UV0.X) + FMath::Square(1.96 * Bank));
				}
			}
		}
		if (bBlind)
		{
			ClosePassageEnd(Section, Run.EndWall, End.Center, Axis, Across, CapRows, Variant);
		}
		const auto Point = [&Section](int32 Row, int32 Column) -> const FVector&
		{
			return Section.ProcVertexBuffer[Row * RingSize + (Column + RingSize) % RingSize].Position;
		};
		for (int32 Row = 0; Row <= Rows; ++Row)
		{
			for (int32 Column = 0; Column < RingSize; ++Column)
			{
				const uint32 A = Row * RingSize + Column;
				FVector Along = Point(FMath::Min(Rows, Row + 1), Column) - Point(FMath::Max(0, Row - 1), Column);
				if (Row == 0 || (!bBlind && Row == Rows))
				{
					// Neighbours can turn or change pitch. Both use the
					// opening's own perpendicular at the seam.
					Along = FVector::CrossProduct(FVector::UpVector, Run.Ends[Row == 0 ? 0 : 1].HalfSpan);
				}
				SetRingNormal(Section, Row * RingSize, Column, Along);
				if (Row < Rows)
				{
					const uint32 B = Row * RingSize + (Column + 1) % RingSize;
					Section.ProcIndexBuffer.Append({A, A + RingSize, B, B, A + RingSize, B + RingSize});
				}
				else if (bBlind)
				{
					const uint32 B = Row * RingSize + (Column + 1) % RingSize;
					Section.ProcIndexBuffer.Append({A, static_cast<uint32>(Section.ProcVertexBuffer.Num() - 1), B});
				}
			}
		}
	}
	FRandomStream Random(Variant + 317);
	for (const double Side : {-1., 1.})
	{
		for (double Along = 35.; Along < Length - 30.; Along += Random.FRandRange(27.f, 72.f))
		{
			const double T = Along / Length;
			const FVector Bank = bBlind ? Across * Run.EndWall.Bank[0].X : FMath::Lerp(Start.HalfSpan, End.HalfSpan, T);
			const FVector Base = FMath::Lerp(Start.Center, End.Center, T) + Bank * (Side * Random.FRandRange(.76f, .945f));
			const double Radius = Random.FRandRange(3.f, 11.f);
			const uint32 Seed = Random.GetUnsignedInt();
			for (FProcMeshSection& Section : Levels)
			{
				AcExcavatedPassageMesh::AddStone(Section, Base, Radius, Seed, false);
			}
		}
	}
	if (bBlind)
	{
		// A fall of broken rock collects at one foot of the back wall.
		// Leave the central lane clear for a portal or an encounter.
		const double Side = (Variant & 1u) ? 1. : -1.;
		for (int32 Index = 0; Index < 18; ++Index)
		{
			const double Size = Index == 0 ? 32. : Random.FRandRange(4.f, 19.f);
			const double Offset = Random.FRandRange(.54f, .9f) * Run.EndWall.Bank[0].X;
			const FVector Base = End.Center + Across * (Side * Offset) - Axis * Random.FRandRange(3.f, 50.f);
			const uint32 Seed = Random.GetUnsignedInt();
			for (FProcMeshSection& Section : Levels)
			{
				AcExcavatedPassageMesh::AddStone(Section, Base, Size, Seed, false);
			}
		}
	}
	return Levels;
}

FTransform AcNarrowPassage::QuartzMount(const FRun& Run)
{
	if (Run.Count == 1)
	{
		const FVector Across = Run.Ends[0].HalfSpan.GetSafeNormal();
		const FVector Axis = FVector::CrossProduct(FVector::UpVector, Across);
		const FVector Root = Run.Ends[0].Center + Axis * (.61 * Run.EndWall.Depth) +
			Across * (Run.EndWall.Bank[1].X + 4.) + FVector::UpVector * (Run.EndWall.Recess > 0. ? 222. : 214.);
		return FTransform(FRotator(0., (-Across).Rotation().Yaw - 90., 0.), Root);
	}
	// Prefer the long, outside bank of a bend. Put the root just behind
	// its face, with the crystals' local +Y pointing into the lane.
	const FVector Along = Run.Ends[1].Center - Run.Ends[0].Center;
	const FVector Difference = Run.Ends[1].HalfSpan - Run.Ends[0].HalfSpan;
	const double Side = FVector::DotProduct(Along, Difference) < 0. ? -1. : 1.;
	const FVector Bank = Along + Side * Difference;
	const FVector Inward = Side * FVector::CrossProduct(FVector::UpVector, Bank).GetSafeNormal();
	const FVector Root = (Run.Ends[0].Center + Run.Ends[1].Center + Side * (Run.Ends[0].HalfSpan + Run.Ends[1].HalfSpan)) * .5;
	return FTransform(FRotator(0., Inward.Rotation().Yaw - 90., 0.), Root + FVector(0., 0., 224.) - 3. * Inward);
}
