#include "AcExcavatedPassageMesh.h"

#include "AcDarkChamber.h"
#include "AcDungeonGeneration.h"
#include "AcEnvCellPatch.h"
#include "AcExcavatedChamberFit.h"
#include "AcNarrowPassage.h"
#include "AcWorldStreamerTypes.h"
#include "Misc/AutomationTest.h"
#include "ProceduralMeshComponent.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcDarkChamberJoinTest, "Mattekar.WorldStream.EarthTunnel.Chamber.DarkJoin",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcDarkChamberJoinTest::RunTest(const FString&)
{
	FAcEnvCell Cell;
	const double Half = 5. / 3.;
	for (const double Side : {-1., 1.})
	{
		FAcEnvCellPatch& Bank = Cell.Patches.AddDefaulted_GetRef();
		Bank.Normal = FVector::XAxisVector;
		Bank.Distance = -5.;
		Bank.Outline = {{Side * Half, 0.}, {Side * 5., 0.}, {Side * 5., 6.}, {Side * Half, 3.}};
		if (Side < 0.) { Bank.Outline.Swap(0, 3); Bank.Outline.Swap(1, 2); }
	}
	FAcEnvCellPatch& Top = Cell.Patches.AddDefaulted_GetRef();
	Top.Normal = FVector::XAxisVector;
	Top.Distance = -5.;
	Top.Outline = {{-Half, 3.}, {Half, 3.}, {5., 6.}, {-5., 6.}};
	AcDarkChamber::FTile Tile;
	Tile.Frame.SetTranslation(FVector(-1000., 0., 0.));
	Tile.OpenSides = 1;
	const FTransform Room[] = {FTransform(FRotator(0., -90., 0.), FVector(0., -500., 0.))};
	const FTransform Tunnel[] = {FTransform::Identity};
	AcNarrowPassage::FRun Run;
	Run.Ends[0].HalfSpan = FVector(Half * 100., 0., 0.);
	Run.Ends[1] = {FVector(0., 1000., 0.), Run.Ends[0].HalfSpan, false};
	const TArray<FProcMeshSection> Walls = AcDarkChamber::Build(Cell, Tile, Room);
	const TArray<FProcMeshSection> Passage = AcNarrowPassage::Build(Run, 0, Tunnel);
	int32 Samples = 0;
	bool bCurved = false;
	for (const FProcMeshVertex& Vertex : Passage.Last().ProcVertexBuffer)
	{
		const FVector& P = Vertex.Position;
		if (FMath::Abs(P.Y) > .01 || P.Z < .01) { continue; }
		TestTrue(TEXT("clear below head height"), P.Z > 200. || FMath::Abs(P.X) >= Half * 100. - .01);
		bCurved |= P.Z > 205. && P.Z < 285. && FMath::Abs(P.X) < 140.;
		const FVector Target = Room[0].InverseTransformPosition(P);
		for (const FProcMeshSection& Level : Walls)
		{
			if (!Level.ProcVertexBuffer.ContainsByPredicate([&](const FProcMeshVertex& Other)
				{ return Other.Position.Equals(Target, .01); }))
			{
				AddError(TEXT("Unmatched arch sample at ") + P.ToString());
				return false;
			}
		}
		++Samples;
	}
	TestTrue(TEXT("rounded shoulders above both banks"), bCurved && Samples > 20);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcDarkChamberWallTest, "Mattekar.WorldStream.EarthTunnel.Chamber.DarkWall",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcDarkChamberWallTest::RunTest(const FString&)
{
	FAcEnvCell Cell;
	FAcEnvCellPatch& Wall = Cell.Patches.AddDefaulted_GetRef();
	Wall.Normal = FVector::XAxisVector;
	Wall.Distance = -5.;
	Wall.Outline = {{-5., 0.}, {-5. / 3., 0.}, {-5. / 3., 3.}, {-5., 6.}};
	AcDarkChamber::FTile Tile;
	Tile.Frame.SetTranslation(FVector(-1000., 0., 0.));
	Tile.OpenSides = 1;
	for (const FProcMeshSection& Level : AcDarkChamber::Build(Cell, Tile))
	{
		int32 Pinned = 0;
		bool bRecessed = false;
		for (const FProcMeshVertex& Vertex : Level.ProcVertexBuffer)
		{
			const FVector& P = Vertex.Position;
			if (FMath::IsNearlyEqual(FMath::Abs(P.Y), 500. / 3., .01) && P.Z <= 300.)
			{
				TestTrue(TEXT("jamb stays on the passage plane"), FMath::IsNearlyEqual(P.X, -500., .01));
				++Pinned;
			}
			if (P.Z < 200.) { bRecessed |= P.X < -510.; }
		}
		TestTrue(TEXT("samples along the full return"), Pinned > 10);
		TestTrue(TEXT("clefts cut back into the wall"), bRecessed);
	}
	// Adjacent squares use different local origins and may choose different
	// LODs. A doorway on just one side cannot pull their shared edge apart.
	Wall.Outline = {{-5., 0.}, {5., 0.}, {5., 6.}, {-5., 6.}};
	const TArray<FProcMeshSection> First = AcDarkChamber::Build(Cell, Tile);
	Tile.Frame.AddToTranslation(FVector(0., 1000., 0.));
	Tile.OpenSides = 0;
	const TArray<FProcMeshSection> Next = AcDarkChamber::Build(Cell, Tile);
	int32 Matched = 0;
	for (const FProcMeshVertex& Vertex : First[0].ProcVertexBuffer)
	{
		if (!FMath::IsNearlyEqual(Vertex.UV0.Y, 5., .001)) { continue; }
		const FVector Other = Vertex.Position - FVector(0., 1000., 0.);
		if (Next.Last().ProcVertexBuffer.ContainsByPredicate([&](const FProcMeshVertex& Candidate)
			{ return Candidate.Position.Equals(Other, .01) && Candidate.Normal.Equals(Vertex.Normal, .001); }))
		{
			++Matched;
		}
		else { AddError(TEXT("The wall splits at the edge of the doorway cell.")); return false; }
	}
	TestTrue(TEXT("shared wall samples"), Matched > 10);
	// A clipped corner continues into a separate upper wall for the last four metres.
	Tile.bTallOctagon = true;
	Tile.Frame.SetTranslation(FVector(-1000., -1000., 0.));
	Wall.Normal = FVector(1., -1., 0.).GetSafeNormal();
	Wall.Distance = 0.;
	const double Span = FMath::Sqrt(50.);
	Wall.Outline = {{-Span, 0.}, {Span, 0.}, {Span, 6.}, {-Span, 6.}};
	const TArray<FProcMeshSection> Lower = AcDarkChamber::Build(Cell, Tile);
	Tile.Frame.AddToTranslation(FVector(0., 0., 600.));
	Wall.Outline = {{-Span, 0.}, {Span, 0.}, {Span, 4.}, {-Span, 4.}};
	const TArray<FProcMeshSection> Upper = AcDarkChamber::Build(Cell, Tile);
	int32 Joined = 0;
	for (const FProcMeshVertex& Vertex : Lower[0].ProcVertexBuffer)
	{
		if (!FMath::IsNearlyEqual(Vertex.UV1.X, 6., .001)) { continue; }
		const FVector Other = Vertex.Position - FVector(0., 0., 600.);
		if (!Upper.Last().ProcVertexBuffer.ContainsByPredicate([&](const FProcMeshVertex& Candidate)
			{ return Candidate.Position.Equals(Other, .01) && Candidate.Normal.Equals(Vertex.Normal, .001); }))
		{
			AddError(TEXT("The clipped wall separates at the upper course."));
			return false;
		}
		++Joined;
	}
	TestTrue(TEXT("shared samples across the diagonal"), Joined > 10);
	// The side of the overhang is a different cell from the low lid.
	// Compare their shared boundary across two levels of detail.
	Tile.bTallOctagon = false;
	Tile.bDroppedCenter = true;
	Tile.Frame.SetTranslation(FVector(1000., 0., 600.));
	Wall.Normal = FVector::XAxisVector;
	Wall.Distance = -5.;
	Wall.Outline = {{-5., 0.}, {5., 0.}, {5., 4.}, {-5., 4.}};
	const TArray<FProcMeshSection> Side = AcDarkChamber::Build(Cell, Tile);
	Tile.Frame.SetTranslation(FVector(0., 0., 600.));
	Wall.Normal = -FVector::UpVector;
	Wall.Distance = 0.;
	Wall.Outline = {{-5., -5.}, {5., -5.}, {5., 5.}, {-5., 5.}};
	const TArray<FProcMeshSection> Lid = AcDarkChamber::Build(Cell, Tile);
	int32 Shared = 0;
	for (const FProcMeshVertex& Vertex : Side[0].ProcVertexBuffer)
	{
		if (!FMath::IsNearlyEqual(Vertex.UV1.X, 6., .001)) { continue; }
		const FVector Edge = Vertex.Position + FVector(1000., 0., 0.);
		if (!Lid.Last().ProcVertexBuffer.ContainsByPredicate([&](const FProcMeshVertex& Candidate)
			{ return Candidate.Position.Equals(Edge, .01); }))
		{
			AddError(TEXT("The lowered ceiling separates from the inner wall."));
			return false;
		}
		++Shared;
	}
	TestTrue(TEXT("Sculpted lip joins the lid"), Shared > 10 && Lid[0].SectionLocalBox.Min.Z < -30.);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcExcavatedChamberFootingTest, "Mattekar.WorldStream.EarthTunnel.Chamber.Footing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcExcavatedChamberFootingTest::RunTest(const FString&)
{
	FAcEnvCell Cell;
	FAcEnvCellPatch& Bank = Cell.Patches.AddDefaulted_GetRef();
	Bank.Normal = FVector(3., 0., 5.).GetSafeNormal();
	Bank.Distance = 0.f;
	Bank.Outline = {{-3., .5}, {3., .5}, {3., 5.83}, {-3., 5.83}};
	const FTransform ChamberFrame(FVector(0., 1200., 0.));
	for (const FProcMeshSection& Level : AcExcavatedPassageMesh::BuildChamber(Cell, ChamberFrame))
	{
		double MaxDeviation = 0.;
		for (const FProcMeshVertex& Vertex : Level.ProcVertexBuffer)
		{
			MaxDeviation = FMath::Max(MaxDeviation, FMath::Abs(FVector::DotProduct(Vertex.Position, Bank.Normal)));
		}
		TestTrue(TEXT("The bank is rendered"), Level.ProcVertexBuffer.Num() > 4);
		TestTrue(TEXT("The visible bank sits on the native collision plane"), MaxDeviation < .01);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSmallChamberTest, "Mattekar.WorldStream.EarthTunnel.Chamber.Small",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSmallChamberTest::RunTest(const FString&)
{
	// Rotate the same threshold onto the third corner. Only the three-exit
	// room carries a tread out through it. Neither can move the floor.
	FAcEnvCell Cell;
	FAcEnvCellPatch& Patch = Cell.Patches.AddDefaulted_GetRef();
	Patch.Normal = FVector::UpVector;
	Patch.Distance = 0.;
	const FVector Along = AcEnvCellPatch::Along(Patch.Normal);
	const FVector Up = FVector::CrossProduct(Patch.Normal, Along);
	const FVector Corners[] = {{0., 5., 0.}, {2., 5., 0.}, {2., 0., 0.}, {0., 0., 0.}};
	for (const FVector& Corner : Corners)
	{
		Patch.Outline.Emplace(FVector::DotProduct(Corner, Along), FVector::DotProduct(Corner, Up));
	}
	const FTransform Turn(FRotator(0., 180., 0.), FVector(1000., 1000., 0.));
	for (const uint8 Doors : {3, 7})
	{
		const TArray<FProcMeshSection> Levels = AcExcavatedPassageMesh::BuildChamber(Cell, Turn, {Doors, 0});
		TestEqual(TEXT("all detail levels"), Levels.Num(), 3);
		for (const FProcMeshSection& Level : Levels)
		{
			const FProcMeshVertex* Sill = Level.ProcVertexBuffer.FindByPredicate([](const FProcMeshVertex& Vertex)
			{
				return Vertex.Position.Equals(FVector(0., -500., 0.), .01);
			});
			if (!TestNotNull(TEXT("native sill retained"), Sill)) { return false; }
			TestEqual(TEXT("wear follows the actual opening"), Sill->UV0.X < .01, Doors == 7);
			TestTrue(TEXT("floor height follows retail throughout"), FMath::Abs(Level.SectionLocalBox.Min.Z) < .01 &&
				FMath::Abs(Level.SectionLocalBox.Max.Z) < .01);
		}
	}
	const FTransform Side(FVector(1000., 0., 0.));
	for (const uint8 Doors : {8, 10})
	{
		const TArray<FProcMeshSection> Levels = AcExcavatedPassageMesh::BuildChamber(Cell, Side, {0, Doors});
		for (const FProcMeshSection& Level : Levels)
		{
			const FProcMeshVertex* Sill = Level.ProcVertexBuffer.FindByPredicate([](const FProcMeshVertex& Vertex)
			{
				return Vertex.Position.Equals(FVector(0., -500., 0.), .01);
			});
			if (!TestNotNull(TEXT("Centred doorway meets the tunnel floor"), Sill)) { return false; }
			TestEqual(TEXT("Only open banks carry wear to the sill"), Sill->UV0.X < .01, Doors == 10);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcExcavatedChamberScreeTest, "Mattekar.WorldStream.EarthTunnel.Chamber.Scree",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcExcavatedChamberScreeTest::RunTest(const FString&)
{
	FAcEnvCell Cell;
	FAcEnvCellPatch& Bank = Cell.Patches.AddDefaulted_GetRef();
	Bank.Normal = FVector(3., 0., 5.).GetSafeNormal();
	Bank.Distance = 0.f;
	Bank.Outline = {{-3., 0.}, {3., 0.}, {3., 5.83}, {-3., 5.83}};
	const FTransform Side(FVector(0., 1000., 0.));
	const FTransform Lane(FRotator(0., 90., 0.), FVector(1000., 1000., 0.));
	const TArray<FProcMeshSection> Deposits = AcExcavatedPassageMesh::BuildChamber(Cell, Side);
	const TArray<FProcMeshSection> Clear = AcExcavatedPassageMesh::BuildChamber(Cell, Lane);
	TSet<FVector> NearStones;
	for (int32 Level = 0; Level < Deposits.Num(); ++Level)
	{
		int32 Fragments = 0;
		for (const FProcMeshVertex& V : Deposits[Level].ProcVertexBuffer)
		{
			if (V.Position.X <= .1) { continue; }
			++Fragments;
			if (Level == 0) { NearStones.Add(V.Position); }
			TestTrue(TEXT("Fragments stay seated across detail levels"), NearStones.Contains(V.Position));
			TestTrue(TEXT("Loose stones hug the foot of the slope"), V.Position.X < 145. && FMath::Abs(V.Position.Z) < 12.);
		}
		TestTrue(TEXT("A bank sheds stones onto the adjacent flat"), Fragments > 0);
		TestFalse(TEXT("The same edge across the walking lane stays clear"),
			Clear[Level].ProcVertexBuffer.ContainsByPredicate([](const FProcMeshVertex& V) { return V.Position.X > .1; }));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcExcavatedChamberMouthTest, "Mattekar.WorldStream.EarthTunnel.Chamber.Mouth",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcExcavatedChamberMouthTest::RunTest(const FString&)
{
	FAcEnvCell Cell;
	FAcEnvCellPatch& Head = Cell.Patches.AddDefaulted_GetRef();
	Head.Normal = -FVector::XAxisVector;
	Head.Distance = -5.f;
	Head.Outline = {{-1.45, 3.75}, {1.45, 3.75}, {1.45, 5.15}, {-1.45, 5.15}};
	// Identify socket vertices by native height. The projecting lip can also cross 375 cm.
	const FTransform ChamberFrame(FVector(2000., 1000., 0.));
	for (const FProcMeshSection& Level : AcExcavatedPassageMesh::BuildChamber(Cell, ChamberFrame))
	{
		int32 SocketSamples = 0;
		double Deepest = 500.;
		double Projection = 0.;
		for (const FProcMeshVertex& Vertex : Level.ProcVertexBuffer)
		{
			Deepest = FMath::Max(Deepest, Vertex.Position.X);
			if (Vertex.Position.Z < 430. && Vertex.Normal.Z < -.5)
			{
				Projection = FMath::Max(Projection, 500. - Vertex.Position.X);
			}
			if (FMath::IsNearlyEqual(Vertex.UV0.Y * 100., 375., .01))
			{
				++SocketSamples;
				TestTrue(TEXT("The tunnel socket stays on the native plane"), FMath::IsNearlyEqual(Vertex.Position.X, 500., .01) &&
					FMath::IsNearlyEqual(Vertex.Position.Z, 375., .01));
			}
		}
		TestTrue(TEXT("The socket is sampled along its width"), SocketSamples > 4);
		TestTrue(TEXT("The exit has a visible underside"), Projection > 40.);
		TestTrue(TEXT("The face above the socket has a recessed bed"), Deepest > 530.);
	}
	// The entrance faces the other axis and meets a different passage.
	Head.Normal = -FVector::YAxisVector;
	for (const FProcMeshSection& Level : AcExcavatedPassageMesh::BuildChamber(Cell, FTransform::Identity))
	{
		int32 EdgeSamples = 0;
		double Lowest = 600.;
		double Deepest = 500.;
		double Projection = 0.;
		for (const FProcMeshVertex& Vertex : Level.ProcVertexBuffer)
		{
			Deepest = FMath::Max(Deepest, -Vertex.Position.Y);
			Projection = FMath::Max(Projection, Vertex.Position.Y + 500.);
			Lowest = FMath::Min(Lowest, Vertex.Position.Z);
			if (FMath::IsNearlyEqual(Vertex.UV0.Y * 100., 375., .01))
			{
				++EdgeSamples;
				TestTrue(TEXT("Entry joins the passage at native depth"), FMath::IsNearlyEqual(Vertex.Position.Y, -500., .01) &&
					FMath::IsNearlyEqual(Vertex.Position.Z, 375., .01));
			}
		}
		TestTrue(TEXT("The entrance recedes above the fixed edge"), EdgeSamples > 4 && Deepest > 530.);
		TestTrue(TEXT("The entrance projects into the chamber"), Projection > 60.);
		TestTrue(TEXT("The chipped lip stays well overhead"), Lowest > 320.);
	}
	Head.Outline = {{1.45, 3.75}, {2.3029, 3.10}, {2.3029, 4.50}, {1.45, 4.50}};
	for (const FProcMeshSection& Level : AcExcavatedPassageMesh::BuildChamber(Cell, FTransform::Identity))
	{
		int32 JointSamples = 0;
		for (const FProcMeshVertex& Vertex : Level.ProcVertexBuffer)
		{
			const FVector& P = Vertex.Position;
			if (FMath::IsNearlyEqual(Vertex.UV0.Y * 100., 375. - (FMath::Abs(P.X) - 145.) * 65. / 85.29, .01))
			{
				++JointSamples;
				TestTrue(TEXT("The sloping return stays sealed"), FMath::IsNearlyEqual(P.Y, -500., .01) &&
					FMath::IsNearlyEqual(P.Z, Vertex.UV0.Y * 100., .01));
			}
		}
		TestTrue(TEXT("Joint follows the diagonal"), JointSamples > 2);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcExcavatedMouthReturnTest, "Mattekar.WorldStream.EarthTunnel.Chamber.Return",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcExcavatedMouthReturnTest::RunTest(const FString&)
{
	// The entry cheek runs from the socket to the diagonal cut by the bank.
	FAcEnvCell Cell;
	FAcEnvCellPatch& Cheek = Cell.Patches.AddDefaulted_GetRef();
	Cheek.Normal = FVector(-210., 0., 36.667).GetSafeNormal();
	Cheek.Distance = 2.3 * Cheek.Normal.X;
	const FVector Along = AcEnvCellPatch::Along(Cheek.Normal);
	const FVector Up = FVector::CrossProduct(Cheek.Normal, Along);
	const FVector Corners[] = {{2.3, 0., 0.}, {2.3, 5., 0.}, {2.66667, 5., 2.1}, {2.66667, 3.5, 2.1}};
	for (const FVector& Corner : Corners)
	{
		Cheek.Outline.Emplace(FVector::DotProduct(Corner, Along), FVector::DotProduct(Corner, Up));
	}
	FAcEnvCell RampCell;
	FAcEnvCellPatch& Ramp = RampCell.Patches.AddDefaulted_GetRef();
	Ramp.Normal = FVector(0., -.6, 1.).GetSafeNormal();
	Ramp.Distance = 0.;
	const FVector SlopeAlong = AcEnvCellPatch::Along(Ramp.Normal);
	const FVector SlopeUp = FVector::CrossProduct(Ramp.Normal, SlopeAlong);
	const FVector RampCorners[] = {Corners[0], Corners[3], {5., 3.5, 2.1}, {5., 0., 0.}};
	for (const FVector& Corner : RampCorners)
	{
		Ramp.Outline.Emplace(FVector::DotProduct(Corner, SlopeAlong), FVector::DotProduct(Corner, SlopeUp));
	}
	const TArray<FProcMeshSection> Ramps = AcExcavatedPassageMesh::BuildChamber(RampCell, FTransform::Identity);
	const TArray<FProcMeshSection> Cheeks = AcExcavatedPassageMesh::BuildChamber(Cell, FTransform::Identity);
	for (int32 Index = 0; Index < Cheeks.Num(); ++Index)
	{
		const FProcMeshSection& Level = Cheeks[Index];
		bool bHasScree = false;
		double EdgeError = 0.;
		double Clearance = 500.;
		int32 LipSamples = 0;
		for (const FProcMeshVertex& Vertex : Level.ProcVertexBuffer)
		{
			if (Vertex.UV0.X < 0.) // Loose scree is separate from the wall.
			{
				bHasScree = true;
				TestTrue(TEXT("Loose stone stays low and to the side"), Vertex.Position.Z <= 7.5 && Vertex.Position.X > 165.);
				continue;
			}
			const FVector& P = Vertex.Position;
			const double Height = Vertex.UV0.Y * 100.;
			const double NativeWidth = 230. + Height * 36.667 / 210.;
			if (P.Y < -499.99 || Height < .01)
			{
				EdgeError = FMath::Max3(EdgeError, FMath::Abs(P.X - NativeWidth), FMath::Abs(P.Z - Height));
			}
			// A player can stand about 24 cm beyond the original visible lip.
			if (Height > 125. && Height < 185. && FMath::IsNearlyEqual(Height, -.6 * P.Y, .01))
			{
				++LipSamples;
				TestTrue(TEXT("The visible shelf reaches the supported stance"), P.X <= NativeWidth - 24.);
				TestTrue(TEXT("The shelf follows the grade"), P.Z >= Height - .01 && P.Z <= Height + 5.);
				TestTrue(TEXT("The separate slope and cheek share a smooth rim"),
					Ramps[Index].ProcVertexBuffer.ContainsByPredicate([&Vertex](const FProcMeshVertex& Other)
					{
						return Other.Position.Equals(Vertex.Position, .01) && Other.Normal.Equals(Vertex.Normal, .01);
					}));
			}
			Clearance = FMath::Min(Clearance, P.X);
		}
		TestTrue(TEXT("The bank leaves stone at the toe"), bHasScree);
		TestTrue(TEXT("The bank samples the edge of the grade"), LipSamples > 1);
		TestTrue(TEXT("The centre lane stays clear"), Clearance >= 219.99);
		TestTrue(TEXT("The floor and socket stay pinned"), EdgeError < .01);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcExcavatedMouthChartTest, "Mattekar.WorldStream.EarthTunnel.Chamber.SharedSocket",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcExcavatedMouthChartTest::RunTest(const FString&)
{
	using namespace AcExcavatedPassageMesh;
	FAcEnvCell Room;
	FAcEnvCellPortal& Upper = Room.Portals.AddDefaulted_GetRef();
	Upper.bHasBounds = true;
	Upper.Min = FVector(-5., -2.34, 3.);
	Upper.Max = FVector(-5., 2.34, 3.75);
	FAcEnvCell Hall;
	Hall.AcPos = FVector(-10., 0., 0.);
	Hall.AcRot = FRotator(0., 90., 0.).Quaternion();
	FAcEnvCellPortal& Back = Hall.Portals.AddDefaulted_GetRef();
	Back.OtherCell = 17;
	Back.bHasBounds = true;
	Back.Min = FVector(-2.67, -5., 0.);
	Back.Max = FVector(2.67, -5., 3.75);
	FTransform RoomFrame = FTransform::Identity;
	FTransform HallFrame = FTransform::Identity;
	TestTrue(TEXT("A full return covers a rotated upper opening"),
		FindMouthFrames(17, Room, Upper, Hall, RoomFrame, HallFrame));
	FAcEnvCellPortal Lower = Upper;
	Lower.Min = FVector(-5., -2.67, 0.);
	Lower.Max = FVector(-5., 2.67, 3.);
	FTransform LowerFrame = FTransform::Identity;
	FTransform OtherFrame = FTransform::Identity;
	TestTrue(TEXT("Both parts agree on the same floor and portal"),
		FindMouthFrames(17, Room, Lower, Hall, LowerFrame, OtherFrame) &&
		RoomFrame.Equals(LowerFrame) && OtherFrame.Equals(HallFrame));
	Back.Min.Z = 3.1;
	TestFalse(TEXT("An unrelated opening above the floor is rejected"),
		FindMouthFrames(17, Room, Lower, Hall, LowerFrame, OtherFrame));
	Back.Min.Z = 0.;
	Back.Min.Y = Back.Max.Y = 5.;
	TestFalse(TEXT("The return must occupy the same plane"),
		FindMouthFrames(17, Room, Upper, Hall, LowerFrame, OtherFrame));

	TArray<FProcMeshSection> A, B;
	A.SetNum(1);
	B.SetNum(1);
	const FVector Edge(-500., 255., 145.);
	A[0].ProcVertexBuffer.AddDefaulted_GetRef().Position = Edge;
	const FTransform ToRoom(FRotator(0., -90., 0.), FVector(-1000., 0., 0.));
	const FVector OtherEdge = ToRoom.InverseTransformPosition(Edge);
	B[0].ProcVertexBuffer.AddDefaulted_GetRef().Position = OtherEdge;
	B[0].ProcVertexBuffer.AddDefaulted_GetRef().Position = FVector(OtherEdge.X, -OtherEdge.Y, Edge.Z);
	A[0].ProcVertexBuffer[0].Normal = -FVector::YAxisVector;
	B[0].ProcVertexBuffer[0].Normal = FVector(1., .1, .2).GetSafeNormal();
	B[0].ProcVertexBuffer[1].Normal = FVector::XAxisVector;
	const TArray<FTransform> RoomCharts{RoomFrame};
	const TArray<FTransform> BothEnds{HallFrame, FTransform(FVector(0., 500., 0.))};
	ApplyMouthCharts(A, RoomCharts);
	ApplyMouthCharts(B, BothEnds);
	const FProcMeshVertex& Left = A[0].ProcVertexBuffer[0];
	const FProcMeshVertex& Right = B[0].ProcVertexBuffer[0];
	const FProcMeshVertex& Far = B[0].ProcVertexBuffer[1];
	TestTrue(TEXT("Both fits use identical sill coordinates"), Left.UV2.Equals(Right.UV2, .001) &&
		Left.UV3.Equals(Right.UV3, .001) && Left.UV3.Y == 1.);
	TestTrue(TEXT("The opposite opening keeps its own chart"), FMath::Abs(Far.UV2.Y) < .001 &&
		FMath::IsNearlyEqual(Far.UV2.X, -Right.UV2.X, .001) && Far.UV3.Y == 1.);
	TestTrue(TEXT("Normals agree after the quarter turn"),
		Left.Normal.Equals(ToRoom.TransformVectorNoScale(Right.Normal), .001));
	TestTrue(TEXT("Blending leaves the opening fixed"), Left.Position.Equals(Edge, .001) &&
		ToRoom.TransformPosition(Right.Position).Equals(Edge, .001));
	// Only one end of this rotated passage joins a dark chamber.
	ApplyMouthCharts(A, RoomCharts, RoomCharts);
	ApplyMouthCharts(B, BothEnds, MakeArrayView(&HallFrame, 1));
	TestTrue(TEXT("Both sides share the dark finish without changing the far opening"),
		Left.UV3.Y == -1. && Right.UV3.Y == -1. && Far.UV3.Y == 1.);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcExcavatedChamberHeadroomTest, "Mattekar.WorldStream.EarthTunnel.Chamber.Headroom",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcExcavatedChamberHeadroomTest::RunTest(const FString&)
{
	// Stand at the 3 m bank crest against a solid wall, away from the sockets.
	FAcEnvCell Cell;
	FAcEnvCellPatch& Wall = Cell.Patches.AddDefaulted_GetRef();
	Wall.Normal = -FVector::XAxisVector;
	Wall.Distance = -5.f;
	Wall.Outline = {{-5., 3.}, {5., 3.}, {5., 6.}, {-5., 6.}};
	for (const FProcMeshSection& Level : AcExcavatedPassageMesh::BuildChamber(Cell, FTransform(FVector(2000., 0., 0.))))
	{
		bool bHasOverhang = false;
		double Lowest = 600.;
		for (const FProcMeshVertex& Vertex : Level.ProcVertexBuffer)
		{
			if (Vertex.Position.X < 499.99)
			{
				bHasOverhang = true;
				Lowest = FMath::Min(Lowest, Vertex.Position.Z);
			}
		}
		TestTrue(TEXT("A rock shelf projects above the crest"), bHasOverhang);
		TestTrue(TEXT("A standing player fits under the shelf"), Lowest > 500.);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcExcavatedChamberRootsTest, "Mattekar.WorldStream.EarthTunnel.Chamber.Roots",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcExcavatedChamberRootsTest::RunTest(const FString&)
{
	FAcEnvCell Cell;
	FAcEnvCellPatch& Ceiling = Cell.Patches.AddDefaulted_GetRef();
	Ceiling.Normal = -FVector::UpVector;
	Ceiling.Distance = -3.f;
	Ceiling.Outline = {{-5., -5.}, {5., -5.}, {5., 5.}, {-5., 5.}};
	TArray<AcExcavatedPassageMesh::FRoofTile> Tiles;
	for (int32 Y = 0; Y < 3; ++Y)
	{
		for (int32 X = 0; X < 3; ++X)
		{
			Tiles.Add({&Cell, FTransform(FVector(X * 1000., Y * 1000., 600.))});
		}
	}
	const FTransform Frame(FVector(1000., 1000., 600.));
	for (const FProcMeshSection& Section : AcExcavatedPassageMesh::BuildChamberRoots(Tiles, Frame))
	{
		double Exposed = 0.;
		bool bBuried = false;
		for (const FProcMeshVertex& V : Section.ProcVertexBuffer)
		{
			const FVector P = Frame.TransformPosition(V.Position);
			const double Depth = AcExcavatedPassageMesh::ChamberRoofHeight(FVector(P.X, P.Y, 900.)) - P.Z;
			Exposed = FMath::Max(Exposed, Depth);
			bBuried |= Depth < -2.;
		}
		TestTrue(TEXT("The vault owns visible roots at this distance"), !Section.ProcIndexBuffer.IsEmpty());
		TestTrue(TEXT("A root emerges then returns into the vault"), bBuried && Exposed > 3. && Exposed < 18.);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcExcavatedPassageMeshTest, "Mattekar.WorldStream.EarthTunnel.Junction.Opening",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcExcavatedPassageMeshTest::RunTest(const FString&)
{
	// The ceiling lifts behind the mouth. Its opening edge must still land on
	// the neighbour's native roof, even when the two use different mesh levels.
	FAcEnvCell Cell;
	FAcEnvCellPatch& Ceiling = Cell.Patches.AddDefaulted_GetRef();
	Ceiling.Normal = -FVector::UpVector;
	Ceiling.Distance = -3.75f;
	Ceiling.Outline = {{0, -1.45}, {5, -1.45}, {5, 1.45}, {0, 1.45}};
	const TArray<FProcMeshSection> Levels = AcExcavatedPassageMesh::Build(Cell, false);
	TArray<double> ReferenceEdge;
	for (int32 Level = 0; Level < Levels.Num(); ++Level)
	{
		TArray<double> Edge;
		double Highest = 0.;
		for (const FProcMeshVertex& Vertex : Levels[Level].ProcVertexBuffer)
		{
			Highest = FMath::Max(Highest, Vertex.Position.Z);
			if (FMath::IsNearlyEqual(Vertex.Position.X, 500., .01))
			{
				TestTrue(TEXT("Socket stays at native height"), FMath::IsNearlyEqual(Vertex.Position.Z, 375., .01));
				Edge.Add(Vertex.Position.Y);
			}
		}
		Edge.Sort();
		TestTrue(TEXT("Opening sampled across its width"), Edge.Num() > 2);
		TestTrue(TEXT("Vault has relief inside socket"), Highest > 395.);
		if (Level == 0)
		{
			ReferenceEdge = Edge;
		}
		else
		{
			TestTrue(TEXT("Independent levels meet at the same samples"), Edge == ReferenceEdge);
		}
	}
	TestTrue(TEXT("Distance levels produced"), Levels.Num() > 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcExcavatedLintelTest, "Mattekar.WorldStream.EarthTunnel.Junction.Lintel",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcExcavatedLintelTest::RunTest(const FString&)
{
	using AcExcavatedPassageMesh::ELowerFit;
	// Split the roof through the projecting bed. The two parts can use
	// different detail levels and different loose rock on the ground.
	const auto Strip = [](double Start, double End, uint32 Scatter, uint32 Crown)
	{
		FAcEnvCell Cell;
		FAcEnvCellPatch& Roof = Cell.Patches.AddDefaulted_GetRef();
		Roof.Normal = -FVector::UpVector;
		Roof.Distance = -3.75f;
		Roof.Outline = {{Start, -1.45}, {End, -1.45}, {End, 1.45}, {Start, 1.45}};
		return AcExcavatedPassageMesh::Build(Cell, false, nullptr, false, ELowerFit::Crossing, Scatter, Crown);
	};
	const auto Center = Strip(2.6, 4.335, 0, 0);
	TArray<FVector> Join;
	for (const FProcMeshVertex& Vertex : Center[0].ProcVertexBuffer)
	{
		if (FMath::IsNearlyEqual(Vertex.UV0.Y, -4.335, .001)) { Join.Add(Vertex.Position); }
	}
	TestTrue(TEXT("Ledge passes through the shared edge"), Join.ContainsByPredicate(
		[](const FVector& Point) { return Point.Z < 355.; }));
	for (const FProcMeshSection& Level : Strip(4.335, 5., 2, 0))
	{
		int32 Matched = 0;
		for (const FProcMeshVertex& Vertex : Level.ProcVertexBuffer)
		{
			if (FMath::IsNearlyEqual(Vertex.UV0.Y, -4.335, .001) && Join.ContainsByPredicate(
				[&](const FVector& Point) { return Point.Equals(Vertex.Position, .02); })) { ++Matched; }
		}
		TestEqual(TEXT("The mouth meets the center at every detail level"), Matched, Join.Num());
	}
	for (uint32 Variant = 0; Variant < 4; ++Variant)
	{
		const auto Levels = Strip(2.6, 5., 0, Variant);
		double Left = 500., Right = 500.;
		for (const FProcMeshVertex& Vertex : Levels[0].ProcVertexBuffer)
		{
			double& Lowest = Vertex.Position.Y < 0. ? Left : Right;
			Lowest = FMath::Min(Lowest, Vertex.Position.Z);
		}
		TestTrue(TEXT("The lower shoulder changes sides"), Variant == 0 || Variant == 3 ? Right < Left : Left < Right);
		TestTrue(TEXT("Overhead stone leaves room for the camera"), FMath::Min(Left, Right) > 300.);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcExcavatedShoulderTest, "Mattekar.WorldStream.EarthTunnel.Junction.Shoulder",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcExcavatedShoulderTest::RunTest(const FString&)
{
	// The two charts share the corner at AC (0, 1.45, 3.75), on the bank opposite the stem.
	FAcEnvCell Cell;
	FAcEnvCellPatch& Roof = Cell.Patches.AddDefaulted_GetRef();
	Roof.Normal = -FVector::UpVector;
	Roof.Distance = -3.75f;
	Roof.Outline = {{0, -1.45}, {2, -1.45}, {2, 0}, {0, 0}};
	FAcEnvCellPatch& Bank = Cell.Patches.AddDefaulted_GetRef();
	const FVector Rim(0., 1.45, 3.75), Heel(0., 2.3029, 3.1);
	Bank.Normal = FVector::CrossProduct(FVector::XAxisVector, Rim - Heel).GetSafeNormal();
	Bank.Distance = FVector::DotProduct(Bank.Normal, Rim);
	const FVector Up = FVector::CrossProduct(Bank.Normal, FVector::XAxisVector);
	const double Top = FVector::DotProduct(Up, Rim), Bottom = FVector::DotProduct(Up, Heel);
	Bank.Outline = {{0, Top}, {2, Top}, {2, Bottom}, {0, Bottom}};

	for (const FProcMeshSection& Level : AcExcavatedPassageMesh::Build(Cell, false))
	{
		TArray<FProcMeshVertex> Shared;
		for (const FProcMeshVertex& Vertex : Level.ProcVertexBuffer)
		{
			if (Vertex.UV0.Equals(FVector2D(-1.45, 0.), .001))
			{
				Shared.Add(Vertex);
			}
		}
		if (!TestEqual(TEXT("Both charts reach the shoulder"), Shared.Num(), 2)) { return false; }
		TestTrue(TEXT("Shoulder is rounded in geometry"), Shared[0].Position.Y > -144.);
		TestTrue(TEXT("Charts meet"), Shared[0].Position.Equals(Shared[1].Position, .01));
		TestTrue(TEXT("Light and projected grain cross the join"), Shared[0].Normal.Equals(Shared[1].Normal, .001));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcExcavatedWallFootTest, "Mattekar.WorldStream.EarthTunnel.Junction.WallFoot",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcExcavatedWallFootTest::RunTest(const FString&)
{
	FAcEnvCell Cell;
	FAcEnvCellPatch& Floor = Cell.Patches.AddDefaulted_GetRef();
	Floor.Normal = FVector::UpVector;
	Floor.Distance = 0.f;
	Floor.Outline = {{0, 0}, {2, 0}, {2, 2.3}, {0, 2.3}};
	FAcEnvCellPatch& Wall = Cell.Patches.AddDefaulted_GetRef();
	const FVector Foot(0., 2.3, 0.), Top(0., 2.66667, 2.1);
	Wall.Normal = FVector::CrossProduct(FVector::XAxisVector, Top - Foot).GetSafeNormal();
	Wall.Distance = FVector::DotProduct(Wall.Normal, Foot);
	const FVector Up = FVector::CrossProduct(Wall.Normal, FVector::XAxisVector);
	const double A = FVector::DotProduct(Up, Foot), B = FVector::DotProduct(Up, Top);
	Wall.Outline = {{0, A}, {2, A}, {2, B}, {0, B}};
	for (const FProcMeshSection& Level : AcExcavatedPassageMesh::Build(Cell, false))
	{
		TArray<FProcMeshVertex> Toe;
		bool bHasStones = false;
		double ShelfHeight = 0.;
		double SkirtHeight = 0.;
		for (const FProcMeshVertex& Vertex : Level.ProcVertexBuffer)
		{
			if (Vertex.UV0.X > 20.)
			{
				bHasStones |= Vertex.UV0.X == 24.;
				if (Vertex.UV0.X == 26.)
				{
					ShelfHeight = FMath::Max(ShelfHeight, Vertex.Position.Z);
					SkirtHeight = FMath::Min(SkirtHeight, Vertex.Position.Z);
					TestTrue(TEXT("Shelf respects the wall ends"), Vertex.Position.X > 0. && Vertex.Position.X < 200.);
				}
				TestTrue(TEXT("Loose stone stays at the bank"), Vertex.Position.Y < -165.);
			}
			else if (Vertex.UV0.Equals(FVector2D(-2.3, 0.), .001)) { Toe.Add(Vertex); }
			else if (Vertex.Position.Y > -120.) { TestTrue(TEXT("Traffic floor stays flat"), FMath::Abs(Vertex.Position.Z) < .01); }
		}
		TestTrue(TEXT("Wall foot carries loose rock"), bHasStones);
		TestTrue(TEXT("Shelf crosses the bank and embeds below grade"), ShelfHeight > 12. && SkirtHeight < 0.);
		if (!TestEqual(TEXT("Both courses touch the toe"), Toe.Num(), 2)) { return false; }
		TestTrue(TEXT("Bank rises from the lane"), Toe[0].Position.Z > 2.);
		TestTrue(TEXT("No crack under the sediment"), Toe[0].Position.Equals(Toe[1].Position, .01));
		TestTrue(TEXT("Ground finish crosses the toe"), Toe[0].Color.G == Toe[1].Color.G);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcGradeFlightTest, "Mattekar.WorldStream.EarthTunnel.Junction.GradeFlight",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcGradeFlightTest::RunTest(const FString&)
{
	using namespace AcChamberFit;
	AcDungeonGeneration::FBlockSnapshot Block;
	TMap<uint32, EPart> Parts;
	for (int32 Index = 0; Index < 3; ++Index)
	{
		const uint32 Id = 0x100 + Index;
		FAcEnvCell Cell;
		Cell.AcPos = FVector(0., -10. * Index, -6. * Index);
		Cell.AcRot = Index == 2 ? FRotator(0., -90., 0.).Quaternion() : FQuat::Identity;
		Parts.Add(Id, Index == 2 ? EPart::GrayElbow : EPart::Descent);
		Block.Cells.Emplace(Id, MoveTemp(Cell));
	}
	Block.Index();
	const auto Link = [&Block](int32 From, int32 To, const FVector& Center)
	{
		FAcEnvCellPortal& Door = Block.Cells[From].Value.Portals.AddDefaulted_GetRef();
		Door.OtherCell = 0x100 + To;
		Door.bHasBounds = true;
		Door.Min = Center;
		Door.Max = Center + FVector(0., 0., 3.75);
	};
	Link(0, 1, FVector(0., -5., -6.));
	Link(1, 0, FVector(0., 5., 0.));
	Link(1, 2, FVector(0., -5., -6.));
	const TMap<uint32, FGradeFit> Open = FindGradeFits(Block, Parts, {});
	TestFalse(TEXT("One-way exit leaves the rim alone"), Open.Contains(0x102));
	Link(2, 1, FVector(-5., 0., 0.));
	const TMap<uint32, FGradeFit> Fit = FindGradeFits(Block, Parts, {});
	if (!TestEqual(TEXT("Both grades and the turn"), Fit.Num(), 3)) { return false; }
	TestEqual(TEXT("First grade starts the chart"), Fit[0x100].FlightIndex, 0);
	TestEqual(TEXT("Lower grade continues it"), Fit[0x101].FlightIndex, 1);
	TestEqual(TEXT("Continuation and landing"), Fit[0x101].Ends.Num(), 2);
	TestTrue(TEXT("Foot of the slope meets the rotated west arm"),
		Fit[0x102].Ends[0].bLower && Fit[0x102].Ends[0].Rim.Equals(FVector(-500., 0., 0.)));

	// On a diagonal turn the bend mask controls both the wall finish and the floor track.
	FProcMeshSection Bend;
	for (const double X : {-500., -450., -300.})
	{
		FProcMeshVertex& Bank = Bend.ProcVertexBuffer.AddDefaulted_GetRef();
		Bank.Position = FVector(X, 230., 310.);
		Bank.Color = FColor(255, 0, 0, 255);
	}
	FProcMeshVertex& Floor = Bend.ProcVertexBuffer.AddDefaulted_GetRef();
	Floor.Position = FVector(-500., 0., 0.);
	Floor.Color = FColor(255, 255, 0, 0);
	AcExcavatedPassageMesh::BlendGradeEnds(Bend, Fit[0x102].Ends, false, 0);
	const TArray<FProcMeshVertex>& Vertices = Bend.ProcVertexBuffer;
	TestTrue(TEXT("The bank matches the grade and fades back into the turn"),
		Vertices[0].Color.R == 0 && Vertices[1].Color.R > 0 && Vertices[1].Color.R < 255 && Vertices[2].Color.R == 255);
	TestTrue(TEXT("The curved wear track continues to the rim"), Floor.Color.R == 255);

	// A four-way landing presents its +X mouth to the same descent.
	Parts[0x102] = EPart::LandingEntry;
	FAcEnvCell& Entry = Block.Cells[2].Value;
	Entry.AcRot = FRotator(0., 90., 0.).Quaternion();
	Entry.Portals.Reset();
	Link(2, 1, FVector(5., 0., 0.));
	Link(2, 3, FVector(4.335, 0., 0.));
	TestFalse(TEXT("Standalone crossing retains the native rim"), FindGradeFits(Block, Parts, {}).Contains(0x102));
	const TMap<uint32, FGradeFit> Joined = FindGradeFits(Block, Parts, {0x101, 0x102});
	if (!TestTrue(TEXT("Joined four-way entry shares the ramp fit"), Joined.Contains(0x102) &&
		Joined[0x102].Ends.Num() == 1 && Joined[0x101].Ends.Num() == 2)) { return false; }
	const AcExcavatedPassageMesh::FGradeEnd& Mouth = Joined[0x102].Ends[0];
	TestTrue(TEXT("Landing bisects the grade at the east arm"), Mouth.bLower && !Mouth.bContinuous &&
		Mouth.Rim.Equals(FVector(500., 0., 0.)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcExcavatedDescentTest, "Mattekar.WorldStream.EarthTunnel.Junction.Descent",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcExcavatedDescentTest::RunTest(const FString&)
{
	FAcEnvCell Cell;
	FAcEnvCellPatch& Floor = Cell.Patches.AddDefaulted_GetRef();
	Floor.Normal = FVector(0., -.6, 1.).GetSafeNormal();
	Floor.Distance = -3. * Floor.Normal.Z;
	const FVector Up = FVector::CrossProduct(Floor.Normal, FVector::XAxisVector);
	for (const FVector& P : {FVector(-1., 5., 0.), FVector(1., 5., 0.), FVector(1., -5., -6.), FVector(-1., -5., -6.)})
	{
		Floor.Outline.Emplace(P.X, FVector::DotProduct(P, Up));
	}
	const FTransform Frame(FRotator(0., -90., 0.), FVector(1000., 0., 0.));
	const FTransform* Frames[] = {&Frame, nullptr};
	for (const FTransform* Bay : Frames)
	{
		using AcExcavatedPassageMesh::ELowerFit;
		for (FProcMeshSection& Level : AcExcavatedPassageMesh::Build(Cell, false, Bay, true,
			Bay ? ELowerFit::None : ELowerFit::Straight))
		{
			const AcExcavatedPassageMesh::FGradeEnd Ends[] = {
				{ FVector(0., -500., 0.), false, true }, { FVector(0., 500., -600.), true, false }
			};
			AcExcavatedPassageMesh::BlendGradeEnds(Level, Ends, true, 1);
			TestTrue(TEXT("Upper and lower landings keep their elevations"),
				FMath::IsNearlyEqual(Level.SectionLocalBox.Min.Z, -600., .02) && FMath::Abs(Level.SectionLocalBox.Max.Z) < .02);
			for (const FProcMeshVertex& V : Level.ProcVertexBuffer)
			{
				if (!TestTrue(TEXT("Traffic lane follows the playable grade"),
					FMath::Abs(V.Position.Z + .6 * (V.Position.Y + 500.)) < .02 && V.Color.G == 255 && V.Color.B == 255)) { return false; }
				if (FMath::Abs(V.Position.Y + 500.) < .02)
				{
					TestTrue(TEXT("Full pitch and continuous shale at the upper join"),
						V.Normal.Equals(FVector(0., .6, 1.).GetSafeNormal(), .001) && V.UV1.Equals(FVector2D(1., 1.)));
				}
				if (FMath::Abs(V.Position.Y - 500.) < .02)
				{
					TestTrue(TEXT("Bisect the landing angle"), FMath::IsNearlyEqual(V.Normal.Y, .267, .002));
				}
			}
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcExcavatedStraightTest, "Mattekar.WorldStream.EarthTunnel.Junction.Straight",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcExcavatedStraightTest::RunTest(const FString&)
{
	FAcEnvCell Hall;
	for (const double Height : {0., 3.75})
	{
		FAcEnvCellPatch& Plane = Hall.Patches.AddDefaulted_GetRef();
		Plane.Normal = Height == 0. ? FVector::UpVector : -FVector::UpVector;
		Plane.Distance = -Height;
		Plane.Outline = {{-1., -5.}, {1., -5.}, {1., 5.}, {-1., 5.}};
	}
	for (const FProcMeshSection& Level : AcExcavatedPassageMesh::Build(Hall, false, nullptr, false, AcExcavatedPassageMesh::ELowerFit::Straight))
	{
		int32 Ends = 0;
		bool bRaised = false;
		for (const FProcMeshVertex& Vertex : Level.ProcVertexBuffer)
		{
			const bool bFloor = Vertex.Normal.Z > 0.;
			if (bFloor) { TestTrue(TEXT("The walking lane stays level"), FMath::Abs(Vertex.Position.Z) < .02); }
			if (FMath::IsNearlyEqual(FMath::Abs(Vertex.UV0.X), 5., .001))
			{
				++Ends;
				TestTrue(TEXT("Both end rings keep the original section"),
					Vertex.Position.Equals(FVector(-100. * Vertex.UV0.Y, 100. * Vertex.UV0.X, bFloor ? 0. : 375.), .02));
			}
			bRaised |= !bFloor && Vertex.Position.Z > 395.;
		}
		TestTrue(TEXT("Both ends have rim samples"), Ends > 4);
		TestTrue(TEXT("The vault rises between ends"), bRaised);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcExcavatedGrayElbowTest, "Mattekar.WorldStream.EarthTunnel.Junction.GrayElbow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcExcavatedGrayElbowTest::RunTest(const FString&)
{
	using AcExcavatedPassageMesh::ELowerFit;
	// Two level roof panels meet on the inner west socket; a previously extended
	// three-way connector ends here at native height instead.
	const auto RoofStrip = [](double Start, double End)
	{
		FAcEnvCell Cell;
		FAcEnvCellPatch& Roof = Cell.Patches.AddDefaulted_GetRef();
		Roof.Normal = -FVector::UpVector;
		Roof.Distance = -3.75f;
		Roof.Outline = {{Start, -1.45}, {End, -1.45}, {End, 1.45}, {Start, 1.45}};
		return Cell;
	};
	const FAcEnvCell Turn = RoofStrip(-3.02, -1.20), Mouth = RoofStrip(-5., -3.02);
	TArray<FVector> Rim;
	const TArray<FProcMeshSection> TurnLevels = AcExcavatedPassageMesh::Build(Turn, false, nullptr, false, ELowerFit::Elbow);
	for (const FProcMeshVertex& Vertex : TurnLevels[0].ProcVertexBuffer)
	{
		if (FMath::IsNearlyEqual(Vertex.UV0.Y, 3.02, .001)) { Rim.Add(Vertex.Position); }
	}
	if (!TestTrue(TEXT("The bend vault rises over the inner socket"), Rim.ContainsByPredicate(
		[](const FVector& Point) { return Point.Z > 400.; }))) { return false; }
	for (const FProcMeshSection& Level : AcExcavatedPassageMesh::Build(Mouth, false, nullptr, false, ELowerFit::Elbow))
	{
		int32 Count = 0;
		for (const FProcMeshVertex& Vertex : Level.ProcVertexBuffer)
		{
			if (FMath::IsNearlyEqual(Vertex.UV0.Y, 5., .001))
			{
				TestTrue(TEXT("Native outer mouth stays pinned"), FMath::IsNearlyEqual(Vertex.Position.Z, 375., .02));
			}
			if (FMath::IsNearlyEqual(Vertex.UV0.Y, 3.02, .001))
			{
				++Count;
				TestTrue(TEXT("Full bend socket survives a change of detail"), Rim.ContainsByPredicate(
					[&](const FVector& Point) { return Point.Equals(Vertex.Position, .02); }));
			}
		}
		TestEqual(TEXT("All inner socket samples meet"), Count, Rim.Num());
	}
	for (FProcMeshSection& Level : AcExcavatedPassageMesh::Build(Mouth, false, nullptr, false, ELowerFit::Elbow))
	{
		const int32 Original = Level.ProcIndexBuffer.Num();
		AcExcavatedPassageMesh::JoinFittedEnd(Level, FVector(500., 0., 0.));
		TestEqual(TEXT("No return across a missing edge"), Level.ProcIndexBuffer.Num(), Original);
		AcExcavatedPassageMesh::JoinFittedEnd(Level, FVector(-500., 0., 0.));
		TestTrue(TEXT("The roof overlaps a fitted neighbour at every detail"), Level.SectionLocalBox.Min.X < -525.);
	}
	const TArray<FProcMeshSection> Joined = AcExcavatedPassageMesh::Build(Turn, false, nullptr, false, ELowerFit::ElbowToConnector);
	for (const FProcMeshVertex& Vertex : Joined[0].ProcVertexBuffer)
	{
		if (FMath::IsNearlyEqual(Vertex.UV0.Y, 3.02, .001))
		{
			TestTrue(TEXT("Existing three-way connector meets the bend"), FMath::IsNearlyEqual(Vertex.Position.Z, 375., .02));
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcExcavatedLandingTest, "Mattekar.WorldStream.EarthTunnel.Junction.Landing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcExcavatedLandingTest::RunTest(const FString&)
{
	using AcExcavatedPassageMesh::ELowerFit;
	FAcEnvCell Ramp, Entry;
	FAcEnvCellPatch& Roof = Ramp.Patches.AddDefaulted_GetRef();
	Roof.Normal = FVector(0., .6, -1.).GetSafeNormal();
	Roof.Distance = FVector::DotProduct(Roof.Normal, FVector(0., -5., -2.25));
	const FVector Across = -FVector::XAxisVector, Up = FVector::CrossProduct(Roof.Normal, Across);
	for (const FVector& P : {FVector(-1.45, -5., -2.25), FVector(1.45, -5., -2.25),
		FVector(1.45, -2.5, -.75), FVector(-1.45, -2.5, -.75)})
	{
		Roof.Outline.Emplace(FVector::DotProduct(P, Across), FVector::DotProduct(P, Up));
	}
	FAcEnvCellPatch& LevelRoof = Entry.Patches.AddDefaulted_GetRef();
	LevelRoof.Normal = -FVector::UpVector;
	LevelRoof.Distance = -3.75f;
	LevelRoof.Outline = {{4.335, -1.45}, {5., -1.45}, {5., 1.45}, {4.335, 1.45}};
	// A grade approached through a bend has no junction frame. Its lower
	// edge must match an unmodified neighbour, even at a different detail.
	for (const FProcMeshSection& Level : AcExcavatedPassageMesh::Build(Ramp, false, nullptr, true, ELowerFit::Straight))
	{
		int32 Samples = 0;
		for (const FProcMeshVertex& Vertex : Level.ProcVertexBuffer)
		{
			if (FMath::IsNearlyEqual(Vertex.UV0.X, 5., .001))
			{
				++Samples;
				TestTrue(TEXT("Independent ramp keeps the lower rim"),
					Vertex.Position.Equals(FVector(-100. * Vertex.UV0.Y, 500., -225.), .03));
			}
		}
		TestTrue(TEXT("Independent ramp spans the opening"), Samples > 2);
	}
	const FTransform RampFrame(FRotator(0., -90., 0.), FVector(1000., 0., 0.));
	const FTransform LandingFrame(FRotator(0., 180., 0.), FVector(2000., 0., -600.));
	TArray<FVector> Ring;
	// A standalone crossing can meet native geometry on its +X side at any detail level.
	for (const FProcMeshSection& Level : AcExcavatedPassageMesh::Build(Entry, false, nullptr, false, ELowerFit::Crossing))
	{
		int32 RimSamples = 0;
		for (const FProcMeshVertex& V : Level.ProcVertexBuffer)
		{
			if (FMath::IsNearlyEqual(V.UV0.Y, -5., .001))
			{
				++RimSamples;
				TestTrue(TEXT("Standalone mouth keeps the native roof"), FMath::IsNearlyEqual(V.Position.Z, 375., .02));
			}
		}
		TestTrue(TEXT("The standalone mouth has a full rim"), RimSamples > 2);
	}
	const auto LandingLevels = AcExcavatedPassageMesh::Build(Entry, false, nullptr, false, ELowerFit::Landing);
	for (const FProcMeshVertex& V : LandingLevels[0].ProcVertexBuffer)
	{
		if (FMath::IsNearlyEqual(V.UV0.Y, -5., .001)) { Ring.Add(LandingFrame.TransformPosition(V.Position)); }
	}
	if (!TestTrue(TEXT("Lower ring has a sculpted vault"), Ring.Num() > 2 && Ring[0].Z > -225.)) { return false; }
	for (const FProcMeshSection& Level : AcExcavatedPassageMesh::Build(Ramp, false, &RampFrame, true, ELowerFit::Ramp))
	{
		int32 Matched = 0;
		for (const FProcMeshVertex& V : Level.ProcVertexBuffer)
		{
			if (!FMath::IsNearlyEqual(V.UV0.Y, -15., .001)) { continue; }
			if (!TestTrue(TEXT("Each ramp level meets the landing"), Ring.ContainsByPredicate([&](const FVector& P)
				{ return P.Equals(RampFrame.TransformPosition(V.Position), .03); }))) { return false; }
			++Matched;
		}
		TestEqual(TEXT("The full socket is shared"), Matched, Ring.Num());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcExcavatedConnectorTest, "Mattekar.WorldStream.EarthTunnel.Junction.Connector",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcExcavatedConnectorTest::RunTest(const FString&)
{
	FAcEnvCell Connector;
	FAcEnvCellPatch& Roof = Connector.Patches.AddDefaulted_GetRef();
	Roof.Normal = -FVector::UpVector;
	Roof.Distance = -3.75f;
	Roof.Outline = {{-5., -1.45}, {-3.0199, -1.45}, {-3.0199, 1.45}, {-5., 1.45}};
	for (const double Yaw : {0., 90., 180.})
	{
		const FQuat Turn = FRotator(0., Yaw, 0.).Quaternion();
		const FVector Axis = Turn.RotateVector(FVector::XAxisVector);
		const FTransform Frame(Turn, Axis * 1000.);
		FAcEnvCell Mouth;
		FAcEnvCellPatch& Near = Mouth.Patches.AddDefaulted_GetRef();
		Near.Normal = Roof.Normal;
		Near.Distance = Roof.Distance;
		for (const FVector& Corner : {FVector(4.335, -1.45, 0.), FVector(5., -1.45, 0.),
			FVector(5., 1.45, 0.), FVector(4.335, 1.45, 0.)})
		{
			Near.Outline.Add(FVector2D(Turn.RotateVector(Corner)));
		}
		const auto MouthLevels = AcExcavatedPassageMesh::Build(Mouth, false, &FTransform::Identity);
		const auto ConnectorLevels = AcExcavatedPassageMesh::Build(Connector, false, &Frame);
		const auto Station = [&Axis](const FProcMeshVertex& V) { return 100. * (Axis.Y * V.UV0.X - Axis.X * V.UV0.Y); };
		TArray<FProcMeshVertex> Rim;
		for (const FProcMeshVertex& V : MouthLevels[0].ProcVertexBuffer)
		{
			if (FMath::IsNearlyEqual(Station(V), 500., .01)) { Rim.Add(V); }
		}
		if (!TestTrue(TEXT("Rounded roof crosses the old socket"), Rim.Num() > 2 && Rim[0].Position.Z > 375.)) { return false; }
		for (const FProcMeshSection& Level : ConnectorLevels)
		{
			int32 Matched = 0;
			for (const FProcMeshVertex& V : Level.ProcVertexBuffer)
			{
				if (FMath::IsNearlyEqual(Station(V), 698., .01))
				{
					TestTrue(TEXT("Retail end stays seated"), FMath::IsNearlyEqual(V.Position.Z, 375., .01));
				}
				if (!FMath::IsNearlyEqual(Station(V), 500., .01)) { continue; }
				TestTrue(TEXT("Shared sample and shading survive rotation"), Rim.ContainsByPredicate([&](const FProcMeshVertex& Other)
				{
					return Other.Position.Equals(Frame.TransformPosition(V.Position), .01) &&
						Other.Normal.Equals(Frame.TransformVectorNoScale(V.Normal), .001) && Other.Color == V.Color;
				}));
				++Matched;
			}
			TestEqual(TEXT("Cross-level socket count"), Matched, Rim.Num());
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcOchreGalleryTest, "Mattekar.WorldStream.EarthTunnel.Chamber.OchreGallery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcOchreGalleryTest::RunTest(const FString&)
{
	// An open shaft next to a playable ledge. Both columns reach
	// the same roof, but only one descends to the lower floor.
	using namespace AcDarkChamber;
	FAcEnvCell Parts[5];
	const FVector Half(5., 5., 0.);
	for (int32 Index = 0; Index < 5; ++Index)
	{
		FAcEnvCell& Cell = Parts[Index];
		const bool bRaised = Index >= 3;
		const bool bRoof = Index == 2 || Index == 4;
		const bool bFloor = Index == 0 || Index == 3;
		Cell.AcPos = FVector(bRaised ? 10. : 0., 0., (bRaised ? Index - 2 : Index) * 6.);
		Cell.AcRot = FQuat::Identity;
		const FVector Rise(0., 0., bRoof ? 4. : 6.);
		const auto Link = [&](int32 Other, const FVector& Min, const FVector& Max)
		{
			FAcEnvCellPortal& Portal = Cell.Portals.AddDefaulted_GetRef();
			Portal.OtherCell = 0x100 + Other;
			Portal.bHasBounds = true;
			Portal.Min = Min;
			Portal.Max = Max;
		};
		if (!bFloor) { Link(Index - 1, -Half, Half); }
		if (!bRoof) { Link(Index + 1, Rise - Half, Rise + Half); }
		if (Index)
		{
			const FVector Side(bRaised ? -5. : 5., 0., 0.);
			const FVector Span(0., 5., 0.);
			Link(Index + (bRaised ? -2 : 2), Side - Span, Side + Span + Rise);
		}
		if (bRoof || bFloor)
		{
			FAcEnvCellPatch& Plane = Cell.Patches.AddDefaulted_GetRef();
			Plane.Slot = Cell.Surfaces.Add(bFloor ? OchreFloor : OchreRoof);
			Plane.Normal = bFloor ? FVector::UpVector : -FVector::UpVector;
			Plane.Distance = bFloor ? 0. : -4.;
			Plane.Outline = {{-5., -5.}, {5., -5.}, {5., 5.}, {-5., 5.}};
		}
		for (const FVector& Axis : {FVector::XAxisVector, -FVector::XAxisVector, FVector::YAxisVector, -FVector::YAxisVector})
		{
			if (Index && Axis.X == (bRaised ? -1. : 1.)) { continue; }
			FAcEnvCellPatch& Wall = Cell.Patches.AddDefaulted_GetRef();
			Wall.Slot = Cell.Surfaces.Add(bFloor ? OchreWall : OchreUpperWall);
			Wall.Normal = -Axis;
			Wall.Distance = -5.;
			if (Index == 1 && Axis.Y == 1.)
			{
				constexpr double Edge = 5. / 3.;
				Link(8, FVector(-Edge, 5., 0.), FVector(Edge, 5., 3.));
				Wall.Outline = {{-5., 0.}, {-Edge, 0.}, {-Edge, 3.}, {Edge, 3.}, {Edge, 0.}, {5., 0.}, {5., 6.}, {-5., 6.}};
				continue;
			}
			Wall.Outline = {{-5., 0.}, {5., 0.}, {5., Rise.Z}, {-5., Rise.Z}};
		}
	}
	const auto Find = [&](uint32 Id) -> const FAcEnvCell* { return Id >= 0x100 && Id < 0x105 ? &Parts[Id - 0x100] : nullptr; };
	TMap<uint32, FTile> Tiles;
	MeasureGallery(0x101, Find, Tiles);
	if (!TestEqual(TEXT("both storeys fit"), Tiles.Num(), 5)) { return false; }
	const TArray<FProcMeshSection> Lower = Build(Parts[0], Tiles.FindChecked(0x100));
	int32 Pins = 0;
	for (const FProcMeshVertex& V : Lower.Last().ProcVertexBuffer)
	{
		if (FMath::IsNearlyEqual(V.UV1.X, 6., .001) && FMath::IsNearlyEqual(V.UV0.X, 5., .001))
		{
			if (!V.Position.Equals(FVector(500., V.UV0.Y * 100., 600.), .01))
			{
				AddError(TEXT("rock shifted the walkable edge"));
				return false;
			}
			++Pins;
		}
	}
	TestTrue(TEXT("tested the balcony edge"), Pins > 10);
	const TArray<FProcMeshSection> Upper = Build(Parts[1], Tiles.FindChecked(0x101));
	int32 Sides = 0;
	for (const FProcMeshVertex& V : Lower.Last().ProcVertexBuffer)
	{
		if (!FMath::IsNearlyEqual(V.UV1.X, 6., .001) || !FMath::IsNearlyEqual(V.UV0.Y, -5., .001) ||
			FMath::Abs(V.UV0.X) < 1.68 || FMath::Abs(V.UV0.X) > 3.) { continue; }
		if (!Upper[0].ProcVertexBuffer.ContainsByPredicate([&](const FProcMeshVertex& Above)
			{ return V.Position.Equals(Above.Position + FVector(0., 0., 600.), .01); }))
		{
			AddError(TEXT("the wall split below a raised doorway"));
			return false;
		}
		++Sides;
	}
	TestTrue(TEXT("checked both sides of the raised sill"), Sides >= 12);
	FTransform Pocket = FTransform::Identity;
	TArray<uint16> Members;
	bool bCeiling = false;
	TestTrue(TEXT("a roof light cannot suppress the wall below"), FindPocket(Parts[0], Find, Pocket, bCeiling, Members) &&
		!bCeiling && Members.Contains(0x101) && !Members.Contains(0x102));
	Members.Reset();
	TestTrue(TEXT("the raised corner counts its own lamps, not the lower floor"),
		FindPocket(Parts[3], Find, Pocket, bCeiling, Members) && !bCeiling &&
		Members.Num() == 2 && Members.Contains(0x103) && Members.Contains(0x104) &&
		Pocket.GetLocation().Y > 400. && // The opposite wall ends at the raised doorway.
		Pocket.GetLocation().Z > 0. && Pocket.GetLocation().Z < 300. &&
		FVector::DotProduct(Pocket.GetLocation(), Pocket.GetUnitAxis(EAxis::Y)) < -400.);
	Members.Reset();
	TestFalse(TEXT("the raised doorway stays clear"), FindPocket(Parts[1], Find, Pocket, bCeiling, Members));
	Parts[3].Portals.Last().OtherCell = 0x102;
	TestFalse(TEXT("no floating light on a rejected landing"), FindPocket(Parts[3], Find, Pocket, bCeiling, Members));
	Tiles.Reset();
	MeasureGallery(0x101, Find, Tiles);
	TestTrue(TEXT("broken return leaves the whole hall in retail"), Tiles.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcLowGalleryTest, "Mattekar.WorldStream.EarthTunnel.Chamber.LowGallery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcLowGalleryTest::RunTest(const FString&)
{
	using namespace AcDarkChamber;
	for (const bool bMirror : {false, true})
	{
		FAcEnvCell Parts[9];
		const auto Find = [&](uint32 Id) -> const FAcEnvCell*
		{
			return Id >= 0x100 && Id < 0x109 ? &Parts[Id - 0x100] : nullptr;
		};
		const auto Link = [&](int32 From, int32 To, const FVector& Min, const FVector& Max)
		{
			FAcEnvCellPortal& Portal = Parts[From].Portals.AddDefaulted_GetRef();
			Portal.OtherCell = 0x100 + To;
			Portal.bHasBounds = true;
			Portal.Min = Min;
			Portal.Max = Max;
		};
		const FVector Half(5., 5., 0.);
		const FVector Height(0., 0., 6.);
		const FVector Exit = bMirror ? -FVector::YAxisVector : -FVector::XAxisVector;
		for (int32 Index = 0; Index < 8; ++Index)
		{
			const bool bFloor = Index < 4;
			FAcEnvCell& Cell = Parts[Index];
			Cell.AcPos = FVector((Index & 1) * 10., ((Index >> 1) & 1) * 10., bFloor ? 0. : 6.);
			Cell.AcRot = FQuat::Identity;
			FAcEnvCellPatch& Plane = Cell.Patches.AddDefaulted_GetRef();
			Plane.Slot = Cell.Surfaces.Add(bFloor ? OchreFloor : OchreRoof);
			Plane.Normal = bFloor ? FVector::UpVector : -FVector::UpVector;
			Plane.Distance = 0.;
			Plane.Outline = {{-5., -5.}, {5., -5.}, {5., 5.}, {-5., 5.}};
			if (!bFloor)
			{
				Link(Index, Index - 4, -Half, Half);
				continue;
			}
			Cell.ShapeKey = Index ? 0x00940000 : bMirror ? 0x007D0000 : 0x00700000;
			Link(Index, Index + 4, Height - Half, Height + Half);
			for (const int32 Step : {1, 2})
			{
				const FVector Axis = Step == 1 ? FVector::XAxisVector : FVector::YAxisVector;
				const FVector Side = Axis * ((Index & Step) ? 5. : -5.);
				const FVector Span = Half - Side.GetAbs();
				Link(Index, Index ^ Step, -Side - Span, -Side + Span + Height);
				FAcEnvCellPatch& Wall = Cell.Patches.AddDefaulted_GetRef();
				Wall.Slot = Cell.Surfaces.Add(OchreWall);
				Wall.Normal = -Side / 5.;
				Wall.Distance = -5.;
				Wall.Outline = {{-5., 0.}, {5., 0.}, {5., 6.}, {-5., 6.}};
				if (!Index && Side == Exit * 5.)
				{
					constexpr double Edge = 5. / 3.;
					Wall.Outline = {{-5., 0.}, {-Edge, 0.}, {-Edge, 3.}, {Edge, 3.}, {Edge, 0.}, {5., 0.}, {5., 6.}, {-5., 6.}};
					Parts[8].AcPos = Side * 2.;
					Parts[8].AcRot = FQuat::Identity;
					Link(0, 8, Side - Span / 3., Side + Span / 3. + Height * .5);
					Link(8, 0, -Side - Span / 3., -Side + Span / 3. + Height * .5);
				}
			}
		}
		TMap<uint32, FTile> Tiles;
		MeasureGallery(0x100, Find, Tiles);
		if (!TestEqual(TEXT("four corners and their lids, excluding the hall"), Tiles.Num(), 8)) { return false; }
		const TArray<FProcMeshSection> Bank = Build(Parts[3], Tiles.FindChecked(0x103));
		int32 Samples = 0;
		for (const FProcMeshVertex& Vertex : Bank[0].ProcVertexBuffer)
		{
			if (Vertex.UV0.X < 14.99 || Vertex.UV0.Y > -4.99 || Vertex.UV1.X < .5) { continue; }
			++Samples;
			if (Vertex.Position.X > 500.01 || Vertex.Position.Y < -500.01)
			{
				AddError(TEXT("an adjoining shaft can show through the cut corner"));
				return false;
			}
		}
		TestTrue(TEXT("sampled the shared vertical corner"), Samples > 10);
		for (const FProcMeshSection& Level : Bank)
		{
			int32 Joined = 0;
			for (const FProcMeshVertex& Vertex : Level.ProcVertexBuffer)
			{
				if (!Vertex.UV0.Equals(FVector2D(15., -5.), .001) || Vertex.UV1.X < 1. || Vertex.UV1.X > 1.8) { continue; }
				const FVector Setback = FVector(500., -500., 0.) - Vertex.Position;
				if (Vertex.Normal.X > -.25 || Vertex.Normal.Y < .25 || Setback.Size2D() > 25.)
				{
					AddError(TEXT("the bank needs a shared normal and a shallow turn at player height"));
					return false;
				}
				++Joined;
			}
			TestTrue(TEXT("sampled both walls at the rounded edge"), Joined >= 8);
		}
		FTransform Mount = FTransform::Identity;
		TArray<uint16> Members;
		bool bCeiling = false;
		TestTrue(TEXT("a closed bank checks the lamps in its own bay"),
			FindPocket(Parts[3], Find, Mount, bCeiling, Members) && !bCeiling &&
			Members.Contains(0x103) && Members.Contains(0x107));
		TestFalse(TEXT("no pocket on the entrance"), FindPocket(Parts[0], Find, Mount, bCeiling, Members));
		Parts[7].Surfaces[0] = FloorSurface;
		Tiles.Reset();
		MeasureGallery(0x100, Find, Tiles);
		TestTrue(TEXT("a foreign lid rejects the room"), Tiles.IsEmpty());
		Parts[7].Surfaces[0] = OchreRoof;
		Parts[8].Portals.Reset();
		TestFalse(TEXT("a broken tunnel return also rejects the light"), FindPocket(Parts[3], Find, Mount, bCeiling, Members));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcJumpShaftTest, "Mattekar.WorldStream.EarthTunnel.Chamber.JumpShaft",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcJumpShaftTest::RunTest(const FString&)
{
	using namespace AcDarkChamber;
	FAcEnvCell Parts[8];
	const auto Find = [&](uint32 Id) -> const FAcEnvCell*
	{
		return Id >= 0x100 && Id < 0x108 ? &Parts[Id - 0x100] : nullptr;
	};
	const auto Link = [&](int32 From, int32 To, const FVector& Min, const FVector& Max)
	{
		FAcEnvCellPortal& Portal = Parts[From].Portals.AddDefaulted_GetRef();
		Portal.OtherCell = 0x100 + To;
		Portal.bHasBounds = true;
		Portal.Min = Min;
		Portal.Max = Max;
	};
	const FVector Half(5., 5., 0.);
	const FVector Rise(0., 0., 6.);
	constexpr uint32 Shapes[] = {0x00590000, 0x00640000, 0x005B0000, 0x00CA0000};
	int32 Hall = 4;
	for (int32 Level = 0; Level < 4; ++Level)
	{
		FAcEnvCell& Cell = Parts[Level];
		Cell.ShapeKey = Shapes[Level];
		Cell.AcRot = FQuat::Identity;
		Cell.AcPos = Rise * Level;
		if (Level) { Link(Level, Level - 1, -Half, Half); }
		if (Level < 3) { Link(Level, Level + 1, Rise - Half, Rise + Half); }
		if (!Level || Level == 3)
		{
			FAcEnvCellPatch& Plane = Cell.Patches.AddDefaulted_GetRef();
			Plane.Slot = Cell.Surfaces.Add(Level ? OchreRoof : OchreFloor);
			Plane.Normal = Level ? -FVector::UpVector : FVector::UpVector;
			Plane.Distance = 0.;
			Plane.Outline = {{-5., -5.}, {5., -5.}, {5., 5.}, {-5., 5.}};
			if (Level) { continue; }
		}
		for (const FVector& Axis : {FVector::XAxisVector, -FVector::XAxisVector, FVector::YAxisVector, -FVector::YAxisVector})
		{
			FAcEnvCellPatch& Wall = Cell.Patches.AddDefaulted_GetRef();
			Wall.Slot = Cell.Surfaces.Add(Level ? OchreUpperWall : OchreWall);
			Wall.Normal = -Axis;
			Wall.Distance = -5.;
			Wall.Outline = {{-5., 0.}, {5., 0.}, {5., 6.}, {-5., 6.}};
			if (Level == 1 || !Axis.X) { continue; }
			constexpr double Edge = 5. / 3.;
			Wall.Outline = {{-5., 0.}, {-Edge, 0.}, {-Edge, 3.}, {Edge, 3.}, {Edge, 0.}, {5., 0.}, {5., 6.}, {-5., 6.}};
			const FVector Side = Axis * 5.;
			const FVector Span(0., Edge, 0.);
			Parts[Hall].AcRot = FQuat::Identity;
			Parts[Hall].AcPos = Cell.AcPos + Side * 2.;
			Link(Level, Hall, Side - Span, Side + Span + Rise * .5);
			Link(Hall, Level, -Side - Span, -Side + Span + Rise * .5);
			++Hall;
		}
	}
	TMap<uint32, FTile> Tiles;
	MeasureGallery(0x101, Find, Tiles);
	if (!TestEqual(TEXT("the shaft stops at both pairs of doors"), Tiles.Num(), 4)) { return false; }
	const TArray<FProcMeshSection> Middle = Build(Parts[1], Tiles.FindChecked(0x101));
	int32 Pins = 0;
	for (const FProcMeshVertex& Vertex : Middle[0].ProcVertexBuffer)
	{
		if (Vertex.UV1.X < 11.99 || FMath::Abs(Vertex.UV0.Y) > 1.66) { continue; }
		if (!Vertex.Position.Equals(FVector(100. * Vertex.UV0.X, 100. * Vertex.UV0.Y, 600.), .01))
		{
			AddError(TEXT("the upper sill shifted under a platform"));
			return false;
		}
		++Pins;
	}
	TestTrue(TEXT("checked the lip below both upper doors"), Pins > 30);
	FTransform Mount = FTransform::Identity;
	bool bCeiling = false;
	TArray<uint16> Members;
	TestTrue(TEXT("the middle wall has a separate light budget"),
		FindPocket(Parts[1], Find, Mount, bCeiling, Members) && !bCeiling &&
		Members.Num() == 1 && Members[0] == 0x101);
	Members.Reset();
	TestTrue(TEXT("the cap light sits on the shallow roof above the jump"),
		FindPocket(Parts[3], Find, Mount, bCeiling, Members) && bCeiling &&
		Members.Num() == 1 && Members[0] == 0x103 &&
		Mount.GetLocation().Z < 0. && Mount.GetLocation().Z > -50.);
	for (const int32 Landing : {0, 2})
	{
		Members.Reset();
		TestTrue(TEXT("each jump landing checks the local doorway light"),
			FindPocket(Parts[Landing], Find, Mount, bCeiling, Members) && !bCeiling &&
			Members.Num() == 1 && Members[0] == 0x100 + Landing);
	}
	Parts[7].Portals.Reset();
	Tiles.Reset();
	MeasureGallery(0x101, Find, Tiles);
	TestTrue(TEXT("a missing upper return rejects the stack"), Tiles.IsEmpty());
	TestFalse(TEXT("no light on an incomplete shaft"), FindPocket(Parts[1], Find, Mount, bCeiling, Members));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
