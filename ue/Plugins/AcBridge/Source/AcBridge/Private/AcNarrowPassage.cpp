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

// Intersect the two passage axes to find the landing. Each open side
// can extend beyond the square, even when the branch is at one end.
static bool MeasureSquareHub(const FAcEnvCell& Cell, bool bOchre, AcNarrowPassage::FRun& OutRun)
{
	constexpr double Half = 5. / 3.;
	const double Floor = Cell.Portals[0].Min.Z;
	FVector Center(0., 0., Floor);
	bool bAcross = false;
	bool bAlong = false;
	TArray<FBox> Openings;
	for (const FAcEnvCellPortal& Portal : Cell.Portals)
	{
		const FVector Size = Portal.Max - Portal.Min;
		if (!Portal.bHasBounds || !FMath::IsNearlyEqual(Size.Z, 3., .002) ||
			!FMath::IsNearlyEqual(Portal.Min.Z, Floor, .002)) { return false; }
		if (Size.Equals(FVector(2. * Half, 0., 3.), .002))
		{
			Center.X = (Portal.Min.X + Portal.Max.X) * .5;
			bAcross = true;
		}
		else if (Size.Equals(FVector(0., 2. * Half, 3.), .002))
		{
			Center.Y = (Portal.Min.Y + Portal.Max.Y) * .5;
			bAlong = true;
		}
		else { return false; }
		Openings.Emplace(Portal.Min, Portal.Max);
	}
	if (!bAcross || !bAlong) { return false; }

	const FVector Axes[] = {FVector::ForwardVector, FVector::RightVector, -FVector::ForwardVector, -FVector::RightVector};
	const FVector Mirror(1., -1., 1.);
	const FVector Radius(Half, Half, 0.);
	FBox Bounds((Center * Mirror) - Radius, (Center * Mirror) + Radius + FVector::UpVector * 3.);
	double Reach[4] = {};
	bool Open[4] = {};
	double Area = 4. * Half * Half;
	AcNarrowPassage::FRun Run;
	Run.bHub = true;
	Run.bOchre = bOchre;
	Run.Count = Openings.Num();
	Run.Hub = Center * Mirror * 100.;
	for (int32 End = 0; End < Run.Count; ++End)
	{
		const FBox& Box = Openings[End];
		const FVector Point = Box.GetCenter() - FVector::UpVector * 1.5;
		const FVector Delta = Point - Center;
		const int32 Side = Box.GetSize().X > 1. ? (Delta.Y > 0. ? 1 : 3) : (Delta.X > 0. ? 0 : 2);
		const double Depth = FVector::DotProduct(Delta, Axes[Side]);
		if (Open[Side] || Depth < Half - .002 || Depth > 5. * Half + .002 ||
			!Delta.Equals(Axes[Side] * Depth, .002)) { return false; }
		Open[Side] = true;
		Reach[Side] = FMath::Max(0., Depth - Half);
		Area += Reach[Side] * 2. * Half;
		Bounds += Box.Min * Mirror;
		Bounds += Box.Max * Mirror;
		const FVector Across = FVector::CrossProduct(FVector::UpVector, Axes[Side] * Mirror);
		Run.Ends[End] = {Point * Mirror * 100., Across * (50. * Box.GetSize().Size2D()), false};
	}
	TArray<AcEnvCellProfile::FFace> Faces;
	for (int32 Side = 0; Side < 4; ++Side)
	{
		const double Length = (Open[Side] ? 0. : 2. * Half) + Reach[(Side + 1) % 4] + Reach[(Side + 3) % 4];
		if (Length < .002) { continue; }
		const FVector Normal = -Axes[Side];
		const double Distance = FVector::DotProduct(Normal, Center) - Half;
		Faces.Add({bOchre ? 0x08000247u : 0x080003B8u, Normal, Distance, Length * 1.5});
		Faces.Add({bOchre ? 0x08000248u : 0x080003B9u, Normal, Distance, Length * 1.5});
	}
	// A bare floor and ceiling with four portals is also a room tile.
	// Require some drawn bank before selecting a passage finish.
	if (Faces.IsEmpty()) { return false; }
	Faces.Add({bOchre ? 0x08000246u : 0x0800017Au, FVector::UpVector, Floor, Area});
	Faces.Add({bOchre ? 0x08000245u : 0x0800017Cu, -FVector::UpVector, -Floor - 3., Area});
	if (!AcEnvCellProfile::Matches(Cell, Faces, Bounds, Openings)) { return false; }
	OutRun = Run;
	return true;
}

// When a portal is diagonal its bounding box has two possible spans.
// The ends of the real diagonal are corners of the floor.
static bool HasFloorPoint(const FAcEnvCell& Cell, const FVector& Point)
{
	for (const FAcEnvCellPatch& Patch : Cell.Patches)
	{
		if (Patch.Normal.Z < .7) { continue; }
		const FVector Along = AcEnvCellPatch::Along(Patch.Normal);
		const FVector Across = FVector::CrossProduct(Patch.Normal, Along);
		for (const FVector2D& UV : Patch.Outline)
		{
			if ((Patch.Normal * Patch.Distance + Along * UV.X + Across * UV.Y).Equals(Point, .002)) { return true; }
		}
	}
	return false;
}

// A widening fork has a segmented bank. Walk its actual lower edges
// from jamb to jamb, checking the upper course against the same planes.
static bool TraceBank(const FAcEnvCell& Cell, uint32 Finish, const FVector& Start, const FVector& End,
	TArray<FVector>& OutPath)
{
	OutPath.Add(Start);
	for (int32 Edge = 0; Edge < 6 && !OutPath.Last().Equals(End, .002); ++Edge)
	{
		const FVector Before = OutPath.Last();
		for (const FAcEnvCellPatch& Patch : Cell.Patches)
		{
			if (!Cell.Surfaces.IsValidIndex(Patch.Slot) || Cell.Surfaces[Patch.Slot] != Finish ||
				FMath::Abs(Patch.Normal.Z) > .0001) { continue; }
			const FVector Along = AcEnvCellPatch::Along(Patch.Normal);
			const FVector Up = FVector::CrossProduct(Patch.Normal, Along);
			for (int32 Index = 0; Index < Patch.Outline.Num(); ++Index)
			{
				const auto Point = [&](int32 I)
				{
					const FVector2D& UV = Patch.Outline[I % Patch.Outline.Num()];
					return Patch.Normal * Patch.Distance + Along * UV.X + Up * UV.Y;
				};
				const FVector A = Point(Index);
				const FVector B = Point(Index + 1);
				if (!A.Equals(OutPath.Last(), .002) || !FMath::IsNearlyEqual(B.Z, Start.Z, .002)) { continue; }
				if (OutPath.Num() >= 2 && (OutPath.Last() - OutPath.Last(1)).GetSafeNormal().Equals((B - A).GetSafeNormal(), .0001))
				{
					OutPath.Pop();
				}
				OutPath.Add(B);
				break;
			}
			if (!OutPath.Last().Equals(Before, .002)) { break; }
		}
		if (OutPath.Last().Equals(Before, .002)) { return false; }
	}
	if (!OutPath.Last().Equals(End, .002)) { return false; }
	OutPath.Last() = End;
	return true;
}

bool AcNarrowPassage::Measure(const FAcEnvCell& Cell, FRun& OutRun)
{
	const int32 Count = Cell.Portals.Num();
	if (Count < 1 || Count > 4) { return false; }
	const bool bOchre = Cell.Surfaces.Contains(0x08000247u);
	if (!bOchre && !Cell.Surfaces.Contains(0x080003B8u)) { return false; }
	OutRun = FRun();
	// Where a blind end abuts both cheeks of a split gate, retail
	// repeats the same opening for each destination. The end profile
	// still checks every portal and the whole fan of backing faces.
	if (Count == 1 || (Count == 2 && Cell.Portals[0].Min.Equals(Cell.Portals[1].Min, .002) &&
		Cell.Portals[0].Max.Equals(Cell.Portals[1].Max, .002)))
	{
		return MeasurePassageEnd(Cell, bOchre, OutRun);
	}
	if (MeasureSquareHub(Cell, bOchre, OutRun)) { return true; }
	if (Count == 4) { return false; }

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
	bool bTapered = false;
	for (int32 End = 0; End < Count; ++End)
	{
		const FAcEnvCellPortal& Portal = Cell.Portals[End];
		const FVector Size = Portal.Max - Portal.Min;
		if (!FMath::IsNearlyEqual(Size.Z, 3., .002) || !FMath::IsWithinInclusive(Size.Size2D(), 2.6, 3.6)) { return false; }
		bTapered |= Size.Size2D() < 3.2;
		Openings.Emplace(Portal.Min, Portal.Max);
		Centers[End] = Portal.Min + .5 * FVector(Size.X, Size.Y, 0.);
		// A diagonal portal's box has two possible diagonals. Take the one
		// transverse to travel, then verify the resulting planes below.
		const FVector Across = FVector::CrossProduct(FVector::UpVector, (Interior - Centers[End]).GetSafeNormal2D());
		Spans[End] = .5 * FVector(Across.X < 0. ? -Size.X : Size.X, Across.Y < 0. ? -Size.Y : Size.Y, 0.);
		if (Size.X > .002 && Size.Y > .002 && (!HasFloorPoint(Cell, Centers[End] + Spans[End]) ||
			!HasFloorPoint(Cell, Centers[End] - Spans[End])))
		{
			Spans[End].Y *= -1.;
			if (FVector::DotProduct(Spans[End], Across) < 0.) { Spans[End] *= -1.; }
		}
		if (FVector::DotProduct(Spans[End], Across) < 1.) { return false; }
		Bounds += Portal.Min * FVector(1., -1., 1.);
		Bounds += Portal.Max * FVector(1., -1., 1.);
	}
	// Either axis can carry a grade. Recover its plane from the two
	// thresholds and check the whole tread and soffit against that plane.
	const FVector Travel = Centers[1] - Centers[0];
	const bool bGrade = FMath::Abs(Travel.Z) > .002;
	if (Count == 3 && bGrade) { return false; }
	if (bGrade && FMath::Abs(Travel.Z) > Travel.Size2D()) { return false; }
	const FVector FloorNormal = bGrade ? (FVector::UpVector - Travel.GetSafeNormal2D() * (Travel.Z / Travel.Size2D())).GetSafeNormal() :
		FVector::UpVector;
	const double Distance = FVector::DotProduct(Centers[0], FloorNormal);
	for (int32 End = 0; End < Count; ++End)
	{
		if (!FMath::IsNearlyEqual(FVector::DotProduct(Centers[End], FloorNormal), Distance, .002) ||
			FMath::Abs(FVector::DotProduct(Spans[End], FloorNormal)) > .002) { return false; }
	}
	// Walk the opening edges clockwise in AC space. The gaps between
	// consecutive openings are banks. At a fork two branches can
	// touch, leaving no wall at their shared tip.
	const int32 Step = Count == 3 && FVector::CrossProduct(Centers[1] - Centers[0], Centers[2] - Centers[0]).Z > 0. ? 2 : 1;
	// Detect a shared tip before walking either bank. The opposite wall
	// must be available for the light mount in either portal order.
	OutRun.bFan = Count == 2 && ((Centers[0] + Spans[0]).Equals(Centers[1] - Spans[1], .002) ||
		(Centers[1] + Spans[1]).Equals(Centers[0] - Spans[0], .002));
	const bool bTrace = Count == 2 && !bGrade && (bTapered || OutRun.bFan);
	FVector TwiceArea = FVector::ZeroVector;
	TArray<AcEnvCellProfile::FFace, TInlineAllocator<6>> Faces;
	for (int32 End = 0; End < Count; ++End)
	{
		const int32 Next = (End + Step) % Count;
		const FVector Start = Centers[End] + Spans[End];
		const FVector Finish = Centers[Next] - Spans[Next];
		TwiceArea += FVector::CrossProduct(Centers[End] - Spans[End], Start);
		if (Start.Equals(Finish, .002)) { continue; }
		TArray<FVector> Path;
		const uint32 Lower = bOchre ? 0x08000248u : 0x080003B9u;
		if (bTrace)
		{
			if (!TraceBank(Cell, Lower, Start, Finish, Path)) { return false; }
		}
		else { Path = {Start, Finish}; }
		for (int32 Index = 1; Index < Path.Num(); ++Index)
		{
			const FVector Bank = Path[Index] - Path[Index - 1];
			const double Length = Bank.Size2D();
			if (Length < 1. || Length > 10.1) { return false; }
			const FVector Normal = FVector::CrossProduct(Bank, FVector::UpVector) / Length;
			const double Plane = FVector::DotProduct(Path[Index], Normal);
			Faces.Add({bOchre ? 0x08000247u : 0x080003B8u, Normal, Plane, 1.5 * Length});
			Faces.Add({Lower, Normal, Plane, 1.5 * Length});
			TwiceArea += FVector::CrossProduct(Path[Index - 1], Path[Index]);
		}
		if (bTrace)
		{
			OutRun.bFan |= Path.Num() > 2;
			for (int32 Index = 0; Index < Path.Num(); ++Index)
			{
				OutRun.Banks[End].Add(Path[Index] * FVector(100., -100., 100.));
			}
		}
	}
	if (Faces.IsEmpty() || (Count == 3 && Faces.Num() > 4)) { return false; }
	if (OutRun.bFan)
	{
		// A fan is only valid if every segment faces the common center.
		for (const AcEnvCellProfile::FFace& Face : Faces)
		{
			if (FVector::DotProduct(Interior, Face.Normal) <= Face.Distance + .05) { return false; }
		}
	}
	if (Count == 3 && Faces.Num() == 2)
	{
		OutRun.bFan = true;
		for (int32 End = 0; End < Count; ++End)
		{
			const FVector A = Centers[End] + Spans[End];
			const FVector B = Centers[(End + Step) % Count] - Spans[(End + Step) % Count];
			if (!A.Equals(B, .002)) { OutRun.Banks[0] = {A * FVector(100., -100., 100.), B * FVector(100., -100., 100.)}; }
		}
	}
	const double Area = TwiceArea.Size() * .5;
	Faces.Add({bOchre ? 0x08000246u : 0x0800017Au, FloorNormal, Distance, Area});
	Faces.Add({bOchre ? 0x08000245u : 0x0800017Cu, -FloorNormal, -Distance - 3. * FloorNormal.Z, Area});
	if (!AcEnvCellProfile::Matches(Cell, Faces, Bounds, Openings)) { return false; }

	OutRun.Count = Count;
	// A sweep follows the same bank along both ends. A fan uses the
	// perimeter orientation above for all its apertures.
	if (Count == 2 && !OutRun.bFan) { Spans[1] *= -1.; }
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

void AcNarrowPassage::AppendChamberRim(const FTransform& Chart, TArray<FVector>& OutPoints, bool bIncludeFloor)
{
	for (int32 Column = 0; Column < RingSize; ++Column)
	{
		const FBankSample& Sample = NarrowBank[FMath::Min(Column, RingSize - Column)];
		if (!bIncludeFloor && Sample.NativeHeight == 0.) { continue; }
		const double Side = Column > HalfRing ? -1. : 1.;
		OutPoints.Add(Chart.InverseTransformPosition(FVector(Side * Sample.NativeWidth * (500. / 3.), 0., Sample.NativeHeight)));
	}
}

FVector AcNarrowPassage::JoinedOffset(const FVector& Point)
{
	constexpr double Half = 500. / 3.;
	const double Across = FMath::Abs(Point.X);
	const double Height = FMath::Clamp(Point.Z, 0., 300.);
	const double Travel = Height <= .01 ? Across : Height >= 299.99 ? 2. * Half + 300. - Across : Half + Height;
	for (int32 Index = 1; Index <= HalfRing; ++Index)
	{
		const FBankSample& A = NarrowBank[Index - 1];
		const FBankSample& B = NarrowBank[Index];
		const double From = A.NativeHeight + Half * (A.NativeHeight < 300. ? A.NativeWidth : 2. - A.NativeWidth);
		const double To = B.NativeHeight + Half * (B.NativeHeight < 300. ? B.NativeWidth : 2. - B.NativeWidth);
		if (Travel > To + .001) { continue; }
		const double T = FMath::Clamp((Travel - From) / (To - From), 0., 1.);
		return FVector(FMath::Sign(Point.X) * (Half * FMath::Lerp(A.Width, B.Width, T) - Across), 0.,
			FMath::Lerp(A.Height, B.Height, T) - Height);
	}
	return FVector::ZeroVector;
}

// The outer corner erodes back into the rock. Round the shoulders above
// standing height, and keep the walking plane and both feet of the jamb fixed.
FVector AcNarrowPassage::ChamberOffset(const FVector& Point)
{
	const double Side = FMath::Sign(Point.X);
	const double Across = FMath::Abs(Point.X);
	const double Z = Point.Z;
	const double Turn = FMath::SmoothStep(184., 300., Z);
	const double Width = FMath::Min(1., Across / (500. / 3.));
	const double Rise = FMath::Clamp((Z - 170.) / 130., 0., 1.);
	const double Fold = FMath::Sin(Z / 53. + Side * 1.3);
	const double Break = FMath::PerlinNoise2D(FVector2D(Point.X / 48., Z / 53.));
	const double Flare = FMath::SmoothStep(0., 72., Z) * (1. - Turn) * (17. + 11. * Fold + 13. * Break);
	// Map the two sides of the square corner onto the same quarter ellipse.
	// Its tangents meet even where the last upright sample turns onto the roof.
	const double Shoulder = (500. / 3.) * (FMath::Sqrt(1. - .5 * Rise * Rise) - 1.);
	const double Arch = 130. * (FMath::Sqrt(1. - .5 * Width * Width) - 1.);
	return FVector(Side * Width * (Flare + Shoulder), 0., Turn * (9. + 7. * Break) + Rise * Arch);
}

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
		// A landing can sit well below the tile origin. Both sides of each
		// opening measure the wall beds from the same tread elevation.
		Vertex.UV1 = FVector2D(Center.Z / 100., 0.);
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

// Follow the openings in perimeter order. Straight extensions use the same
// sweep and the same boundary normals as a separate passage in the next cell.
static FProcMeshSection BuildPassageHub(const AcNarrowPassage::FRun& Run, uint32 Variant, int32 Level)
{
	constexpr double Half = 500. / 3.;
	FProcMeshSection Section;
	FVector Center = Run.Hub;
	TArray<AcNarrowPassage::FOpening, TInlineAllocator<4>> Ports;
	for (int32 End = 0; End < Run.Count; ++End)
	{
		AcNarrowPassage::FOpening& Rim = Ports.Add_GetRef(Run.Ends[End]);
		if (!Run.bHub) { Center += Rim.Center / Run.Count; continue; }
		const FVector Outward = FVector::CrossProduct(Rim.HalfSpan, FVector::UpVector).GetSafeNormal();
		if ((Rim.Center - Center).Size2D() <= Half + .2) { continue; }
		Rim.Center = Center + Outward * Half;
		Rim.bJoined = true;
	}
	Ports.Sort([Center](const AcNarrowPassage::FOpening& A, const AcNarrowPassage::FOpening& B)
	{
		return (A.Center - Center).Rotation().Yaw < (B.Center - Center).Rotation().Yaw;
	});
	for (const AcNarrowPassage::FOpening& Rim : Ports)
	{
		const int32 Base = Section.ProcVertexBuffer.Num();
		AppendNarrowRing(Section, Rim.Center, Rim.HalfSpan, Rim.bJoined ? 1. : 0., false, 0., 0., 0);
		const FVector Inward = FVector::CrossProduct(FVector::UpVector, Rim.HalfSpan);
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
		Vertex.UV1 = FVector2D(Center.Z / 100., 0.);
		Vertex.Color = FColor(0, bRoof ? 0 : 255, 192, bRoof ? 255 : 0);
		Section.SectionLocalBox += Vertex.Position;
		return Section.ProcVertexBuffer.Num() - 1;
	};
	const uint32 Floor = Hub(0., false);
	const uint32 Roof = Hub(329., true);
	constexpr int32 Toe = 5;
	constexpr int32 Shoulder = 17;
	for (int32 End = 0; End < Run.Count; ++End)
	{
		const int32 Next = (End + 1) % Run.Count;
		const uint32 Base = End * RingSize;
		for (int32 Column = -Toe; Column < Toe; ++Column)
		{
			Section.ProcIndexBuffer.Append({Floor, Base + (Column + 1 + RingSize) % RingSize, Base + (Column + RingSize) % RingSize});
		}
		for (int32 Column = Shoulder; Column < RingSize - Shoulder; ++Column)
		{
			Section.ProcIndexBuffer.Append({Roof, Base + Column + 1, Base + Column});
		}
		// The two banks either touch at the tip or continue around one
		// or two closed sides. Run the toe and shoulder over the same path.
		uint32 Previous = Base;
		const auto Strip = [&](uint32 Start, int32 Step)
		{
			const uint32 Low = Start + Step * Toe;
			const uint32 High = Start + Step * Shoulder;
			Section.ProcIndexBuffer.Append({Floor, Low, Previous + Toe, Roof, Previous + Shoulder, High});
			for (int32 Column = Toe; Column < Shoulder; ++Column)
			{
				const uint32 A = Previous + Column, B = Start + Step * Column;
				if (!Section.ProcVertexBuffer[A].Position.Equals(Section.ProcVertexBuffer[B].Position, .001))
				{
					Section.ProcIndexBuffer.Append({A, B, A + 1});
				}
				if (!Section.ProcVertexBuffer[A + 1].Position.Equals(Section.ProcVertexBuffer[B + Step].Position, .001))
				{
					Section.ProcIndexBuffer.Append({B, B + Step, A + 1});
				}
			}
			Previous = Start;
		};
		const auto Sample = [&](const FVector& Edge, const FVector& Outside, double T, double Distance)
		{
			const FVector Span = Outside * Half;
			FProcMeshSection Slice;
			AppendNarrowRing(Slice, Edge - Span, Span, 1., false,
				FMath::Sin(UE_DOUBLE_PI * T), Distance, Variant);
			const uint32 Start = Section.ProcVertexBuffer.Num() - Toe;
			for (int32 Column = Toe; Column <= Shoulder; ++Column)
			{
				SetRingNormal(Slice, 0, Column, FVector::CrossProduct(FVector::UpVector, Span));
				Section.ProcVertexBuffer.Add(Slice.ProcVertexBuffer[Column]);
				Section.SectionLocalBox += Slice.ProcVertexBuffer[Column].Position;
			}
			Strip(Start, 1);
		};
		if (Run.bFan && Run.Count == 2)
		{
			for (const TArray<FVector>& Path : Run.Banks)
			{
				if (Path.IsEmpty() || !Path[0].Equals(Ports[End].Center + Ports[End].HalfSpan, .2)) { continue; }
				const auto Outward = [&](int32 Edge)
				{
					return FVector::CrossProduct(Path[Edge] - Path[Edge - 1], FVector::UpVector).GetSafeNormal();
				};
				for (int32 Edge = 1; Edge < Path.Num(); ++Edge)
				{
					const FVector A = Path[Edge - 1], B = Path[Edge];
					const int32 Steps = FMath::Max(3, FMath::CeilToInt((B - A).Size() / (23. * (1 << Level))));
					const FVector First = Edge == 1 ? Ports[End].HalfSpan.GetSafeNormal() :
						(Outward(Edge - 1) + Outward(Edge)).GetSafeNormal();
					const FVector Last = Edge == Path.Num() - 1 ? -Ports[Next].HalfSpan.GetSafeNormal() :
						(Outward(Edge) + Outward(Edge + 1)).GetSafeNormal();
					for (int32 Row = 1; Row <= Steps; ++Row)
					{
						if (Row == Steps && Edge == Path.Num() - 1) { break; }
						const double T = static_cast<double>(Row) / Steps;
						const double Progress = (Edge - 1 + T) / (Path.Num() - 1);
						const FVector Outside = FMath::Lerp(First, Last, T).GetSafeNormal();
						Sample(FMath::Lerp(A, B, T), Outside, Progress, Progress * 500.);
					}
				}
			}
		}
		if (Run.bHub)
		{
			const FVector First = Ports[End].HalfSpan.GetSafeNormal();
			const FVector Last = -Ports[Next].HalfSpan.GetSafeNormal();
			const int32 Sides = FVector::DotProduct(First, Last) > .5 ? 1 :
				FVector::CrossProduct(First, Last).Z > .5 ? 2 : 0;
			const int32 Steps = Sides * FMath::Max(4, 16 >> Level);
			for (int32 Row = 1; Row < Steps; ++Row)
			{
				const double T = static_cast<double>(Row) / Steps;
				const double Turn = FMath::SmoothStep(.35, .65, T);
				const FVector Outside = FMath::Lerp(First, Last, Turn).GetSafeNormal();
				const FVector Point = Sides == 1 ?
					First + (1. - 2. * T) * FVector::CrossProduct(First, FVector::UpVector) :
					First * FMath::Min(1., 3. - 4. * T) + Last * FMath::Min(1., 4. * T - 1.);
				Sample(Center + Half * Point, Outside, T, T * Sides * 2. * Half);
			}
		}
		Strip((Next + 1) * RingSize, -1);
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

// EnvCell depth ordering shrinks each rendered shell about a different
// centre. Turn a short skirt behind the adjoining wall to close the
// sub-millimetre gap without moving the shared ring or the walking plane.
static void BackChamberRim(FProcMeshSection& Section, int32 Row, const FTransform& Chart)
{
	const uint32 Rim = Row * RingSize;
	const uint32 Back = Section.ProcVertexBuffer.Num();
	for (int32 Column = 0; Column < RingSize; ++Column)
	{
		FProcMeshVertex Vertex = Section.ProcVertexBuffer[Rim + Column];
		const FVector Point = Chart.TransformPosition(Vertex.Position);
		const FVector Outward = FVector(Point.X, 0., Point.Z - 150.).GetSafeNormal();
		Vertex.Position += Chart.InverseTransformVectorNoScale(Outward * .35 - FVector::YAxisVector * .2);
		Section.ProcVertexBuffer.Add(Vertex);
		Section.SectionLocalBox += Vertex.Position;
	}
	const uint32 First = Row == 0 ? Back : Rim;
	const uint32 Second = Row == 0 ? Rim : Back;
	for (uint32 Column = 0; Column < RingSize; ++Column)
	{
		const uint32 Next = (Column + 1) % RingSize;
		Section.ProcIndexBuffer.Append({First + Column, Second + Column, First + Next,
			First + Next, Second + Column, Second + Next});
	}
}

TArray<FProcMeshSection> AcNarrowPassage::Build(const FRun& Run, uint32 Variant, TConstArrayView<FTransform> ChamberEnds)
{
	const FOpening& Start = Run.Ends[0];
	const bool bBlind = Run.Count == 1;
	const FVector Across = Start.HalfSpan.GetSafeNormal();
	const FVector Axis = FVector::CrossProduct(FVector::UpVector, Across);
	const FOpening End = bBlind ? FOpening{Start.Center + Axis * Run.EndWall.Depth, Start.HalfSpan, true} : Run.Ends[1];
	const double Length = (End.Center - Start.Center).Size2D();
	TArray<FProcMeshSection> Levels;
	if (Run.bHub || Run.bFan || Run.Count == 3)
	{
		for (int32 Level = 0; Level < 3; ++Level)
		{
			Levels.Add(BuildPassageHub(Run, Variant, Level));
		}
		for (int32 Index = 0; Run.bHub && Index < Run.Count; ++Index)
		{
			const FOpening& Rim = Run.Ends[Index];
			const FVector Outside = FVector::CrossProduct(Rim.HalfSpan, FVector::UpVector).GetSafeNormal();
			constexpr double Half = 500. / 3.;
			if ((Rim.Center - Run.Hub).Size2D() <= Half + .2) { continue; }
			FRun Arm;
			Arm.Ends[0] = Rim;
			Arm.Ends[1] = {Run.Hub + Half * Outside, Rim.HalfSpan, true};
			const TArray<FProcMeshSection> Extensions = Build(Arm, Variant + Index);
			for (int32 Level = 0; Level < Levels.Num(); ++Level)
			{
				FProcMeshSection& Section = Levels[Level];
				const FProcMeshSection& Extension = Extensions[Level];
				const uint32 Base = Section.ProcVertexBuffer.Num();
				Section.ProcVertexBuffer.Append(Extension.ProcVertexBuffer);
				for (const uint32 Vertex : Extension.ProcIndexBuffer) { Section.ProcIndexBuffer.Add(Base + Vertex); }
				Section.SectionLocalBox += Extension.SectionLocalBox;
			}
		}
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
				if (Run.bGrade)
				{
					// Orient the shale downhill regardless of portal order. Keep
					// UV0.Y below the narrow passage marker and fade at both rims.
					const bool bDownhill = Start.Center.Z > End.Center.Z;
					const double Downhill = bDownhill ? FromStart : FromEnd;
					for (int32 Column = 0; Column < RingSize; ++Column)
					{
						FProcMeshVertex& Vertex = Section.ProcVertexBuffer[Row * RingSize + Column];
						if ((Column > HalfRing) == bDownhill) { Vertex.UV0.X *= -1.; }
						Vertex.UV0.Y -= Downhill / 100.;
						Vertex.UV1.Y = FMath::Min(FromStart, FromEnd) / 100.;
					}
				}
			}
			for (const FTransform& Chart : ChamberEnds)
			{
				const double Distance = FMath::Abs(Chart.TransformPosition(Center).Y);
				if (Distance >= 116.) { continue; }
				const double Weight = 1. - NarrowEase(Distance / 116.);
				for (int32 Column = 0; Column < RingSize; ++Column)
				{
					FVector& Position = Section.ProcVertexBuffer[Row * RingSize + Column].Position;
					const FVector Offset = ChamberOffset(Chart.TransformPosition(Position));
					Position += Chart.InverseTransformVectorNoScale(Offset) * Weight;
					Section.SectionLocalBox += Position;
				}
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
		for (const FTransform& Chart : ChamberEnds)
		{
			BackChamberRim(Section, Chart.TransformPosition(Start.Center).IsNearlyZero(.01) ? 0 : Rows, Chart);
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
	// Only the passage owns the fallen chips at a shared arch. Seat one
	// broken block against each jamb and taper the scatter onto the sill.
	for (const FTransform& Chart : ChamberEnds)
	{
		for (const double Side : {-1., 1.})
		{
			const double Size = Random.FRandRange(16.f, 24.f);
			for (int32 Index = 0; Index < 7; ++Index)
			{
				const double Radius = Index == 0 ? Size : Random.FRandRange(3.f, 12.f);
				const double Lateral = Index == 0 ? 164. : Random.FRandRange(128.f, 178.f);
				const double Depth = Index == 0 ? 0. : Random.FRandRange(-38.f, 14.f);
				const FVector Base = Chart.InverseTransformPosition(FVector(Side * Lateral, Depth, 0.));
				const uint32 Seed = Random.GetUnsignedInt();
				for (FProcMeshSection& Section : Levels)
				{
					AcExcavatedPassageMesh::AddStone(Section, Base, Radius, Seed, false);
				}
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
	if (Run.bFan)
	{
		// A pinched turn has no bank at its shared tip. Mount on the
		// longest actual wall segment instead of spanning two apertures.
		FVector A = FVector::ZeroVector, B = FVector::ZeroVector;
		for (const TArray<FVector>& Path : Run.Banks)
		{
			for (int32 Index = 1; Index < Path.Num(); ++Index)
			{
				if ((Path[Index] - Path[Index - 1]).SizeSquared() > (B - A).SizeSquared())
				{
					A = Path[Index - 1];
					B = Path[Index];
				}
			}
		}
		const FVector Inward = FVector::CrossProduct(FVector::UpVector, B - A).GetSafeNormal();
		return FTransform(FRotator(0., Inward.Rotation().Yaw - 90., 0.),
			(A + B) * .5 + FVector::UpVector * 224. - Inward * 3.);
	}
	if (Run.bHub)
	{
		// Light a solid return. A four-way has only the sides of its approaches.
		const FOpening* Longest = &Run.Ends[0];
		FVector Back = FVector::ZeroVector;
		for (int32 Index = 0; Index < Run.Count; ++Index)
		{
			const FOpening& Rim = Run.Ends[Index];
			if ((Rim.Center - Run.Hub).Size2D() > (Longest->Center - Run.Hub).Size2D()) { Longest = &Rim; }
			Back -= FVector::CrossProduct(Rim.HalfSpan, FVector::UpVector).GetSafeNormal();
		}
		if (Run.Count == 4)
		{
			const FVector Across = Longest->HalfSpan.GetSafeNormal();
			const FVector Root = Longest->Center + FVector::CrossProduct(FVector::UpVector, Across) * 146. +
				Across * 170. + FVector::UpVector * 224.;
			return FTransform(FRotator(0., (-Across).Rotation().Yaw - 90., 0.), Root);
		}
		const FVector Outside = FMath::Abs(Back.X) > .5 ? FVector(Back.X, 0., 0.) : Back;
		return FTransform(FRotator(0., (-Outside).Rotation().Yaw - 90., 0.),
			Run.Hub + Outside * 170. + FVector::UpVector * 224.);
	}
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
