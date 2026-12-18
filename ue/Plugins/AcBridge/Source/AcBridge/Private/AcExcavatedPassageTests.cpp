#include "AcExcavatedPassageMesh.h"

#include "AcEnvCellPatch.h"
#include "AcWorldStreamerTypes.h"
#include "Misc/AutomationTest.h"
#include "ProceduralMeshComponent.h"

#if WITH_DEV_AUTOMATION_TESTS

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
		const TArray<FProcMeshSection> Levels = AcExcavatedPassageMesh::BuildChamber(Cell, Turn, Doors);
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
		for (const FProcMeshSection& Level : AcExcavatedPassageMesh::Build(Cell, false, Bay, true,
			Bay ? ELowerFit::None : ELowerFit::Straight))
		{
			TestTrue(TEXT("Upper and lower landings keep their elevations"),
				FMath::IsNearlyEqual(Level.SectionLocalBox.Min.Z, -600., .02) && FMath::Abs(Level.SectionLocalBox.Max.Z) < .02);
			for (const FProcMeshVertex& V : Level.ProcVertexBuffer)
			{
				if (!TestTrue(TEXT("Traffic lane follows the playable grade"),
					FMath::Abs(V.Position.Z + .6 * (V.Position.Y + 500.)) < .02 && V.Color.G == 255 && V.Color.B == 255)) { return false; }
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

#endif // WITH_DEV_AUTOMATION_TESTS
