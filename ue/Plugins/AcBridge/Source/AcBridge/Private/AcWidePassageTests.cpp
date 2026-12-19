#include "AcDarkChamber.h"

#include "AcDungeonGeneration.h"
#include "AcExcavatedPassage.h"
#include "AcWorldStreamerTypes.h"
#include "Misc/AutomationTest.h"
#include "ProceduralMeshComponent.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcWidePassageTest, "Mattekar.WorldStream.EarthTunnel.WidePassage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcWidePassageTest::RunTest(const FString&)
{
	using namespace AcDarkChamber;
	TMap<uint16, FAcEnvCell> Cells;
	for (uint16 Index = 1; Index <= 2; ++Index)
	{
		FAcEnvCell& Cell = Cells.Add(Index);
		Cell.ShapeKey = 0x01940000;
		Cell.Surfaces = {0x0800017Cu, FloorSurface, 0x0800017Du};
		Cell.AcPos = FVector(20. + 10. * Index, -50., -36.);
		Cell.AcRot = FRotator(0., -90., 0.).Quaternion();
		Cell.Portals.AddDefaulted_GetRef().OtherCell = Index - 1;
		Cell.Portals.AddDefaulted_GetRef().OtherCell = Index + 1;
		FAcEnvCellPatch& Roof = Cell.Patches.AddDefaulted_GetRef();
		Roof.Normal = -FVector::UpVector;
		Roof.Distance = -5.;
		Roof.Outline = {{-2., -5.}, {2., -5.}, {2., 5.}, {-2., 5.}};
	}
	const TSharedRef<AcDungeonGeneration::FBlockSnapshot> Block = MakeShared<AcDungeonGeneration::FBlockSnapshot>();
	Block->Cells.Emplace(1u, Cells[1]);
	Block->Cells.Emplace(2u, Cells[2]);
	Block->Index();
	FAcExcavatedPassage Family;
	TestTrue(TEXT("A block of straight passages alone starts a generation job"), !!Family.MakeJob(Block));
	const auto FindCell = [&Cells](uint16 Index) { return Cells.Find(Index); };
	FTile First, Second;
	TestTrue(TEXT("The dark run fits"), MeasureWidePassage(Cells[1], FindCell, First));
	TestTrue(TEXT("The following tile fits"), MeasureWidePassage(Cells[2], FindCell, Second));
	TMap<uint32, FTile> Tiles;
	Tiles.Add(1, First);
	Tiles.Add(2, Second);
	CenterWidePassageCharts(Tiles);
	const TArray<FProcMeshSection> Start = Build(Cells[1], Tiles[1]);
	const TArray<FProcMeshSection> End = Build(Cells[2], Tiles[2]);
	int32 Shared = 0;
	bool bSculpted = false;
	for (const FProcMeshVertex& Vertex : Start[0].ProcVertexBuffer)
	{
		if (FMath::IsNearlyEqual(Vertex.Position.Y, 500., .01))
		{
			TestTrue(TEXT("An untreated portal keeps the original lid"), FMath::IsNearlyEqual(Vertex.Position.Z, 500., .01));
		}
		if (!FMath::IsNearlyEqual(Vertex.Position.Y, -500., .01)) { continue; }
		bSculpted |= FMath::Abs(Vertex.Position.Z - 500.) > 5.;
		const FVector Point = First.Frame.TransformPosition(Vertex.Position);
		if (End.Last().ProcVertexBuffer.ContainsByPredicate([&](const FProcMeshVertex& Other)
			{ return Second.Frame.TransformPosition(Other.Position).Equals(Point, .01) && Other.UV0.Equals(Vertex.UV0, .001); }))
		{
			++Shared;
		}
	}
	TestTrue(TEXT("The relief continues across a join"), bSculpted);
	TestTrue(TEXT("Adjacent detail levels agree along the crown"), Shared >= 20);
	Cells[2].Surfaces[2] = 0x08000249u;
	TestFalse(TEXT("Other finishes on this shell stay native"), MeasureWidePassage(Cells[2], FindCell, Second));
	MeasureWidePassage(Cells[1], FindCell, First);
	TestEqual(TEXT("The mixed boundary returns to the portal"), int32(First.OpenSides), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcWideJunctionTest, "Mattekar.WorldStream.EarthTunnel.WideJunction",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcWideJunctionTest::RunTest(const FString&)
{
	using namespace AcDarkChamber;
	TMap<uint16, FAcEnvCell> Cells;
	for (uint16 Part = 0; Part < 4; ++Part)
	{
		FAcEnvCell& Cell = Cells.Add(Part);
		Cell.ShapeKey = 0x01950000u + Part;
		Cell.Surfaces = {FloorSurface, 0x0800017Du, 0x0800017Cu};
		Cell.AcPos = FVector(-158., 135., 0.);
		Cell.AcRot = FQuat::Identity;
	}
	const uint16 Arms[] = {0, 1, 3};
	for (const uint16 Arm : Arms)
	{
		Cells[2].Portals.AddDefaulted_GetRef().OtherCell = Arm;
		Cells[Arm].Portals.AddDefaulted_GetRef().OtherCell = 2;
		Cells[Arm].Portals.AddDefaulted_GetRef().OtherCell = 4 + Arm;
	}
	// The side branch opens onto two native cells through one polygon.
	Cells[1].Portals.AddDefaulted_GetRef().OtherCell = 8;
	FAcEnvCell& Run = Cells.Add(4);
	Run.ShapeKey = 0x01940000;
	Run.Surfaces = {0x0800017Cu, FloorSurface, 0x0800017Du};
	Run.AcPos = Cells[2].AcPos + FVector(10., 0., 0.);
	Run.AcRot = FRotator(0., -90., 0.).Quaternion();
	Run.Portals.AddDefaulted_GetRef().OtherCell = 0;
	Run.Portals.AddDefaulted_GetRef().OtherCell = 9;
	const auto FindCell = [&Cells](uint16 Index) { return Cells.Find(Index); };
	FTile Junction, Straight;
	for (uint16 Part = 0; Part < 4; ++Part)
	{
		TestTrue(TEXT("Every sibling finds the junction"), MeasureWidePassage(Cells[Part], FindCell, Junction));
		TestEqual(TEXT("Only the right arm joins"), int32(Junction.OpenSides), 4);
	}
	MeasureWidePassage(Run, FindCell, Straight);
	TestEqual(TEXT("The rotated straight joins back"), int32(Straight.OpenSides), 2);
	FTransform Mount = FTransform::Identity;
	bool bCeiling = false;
	TArray<uint16> Members;
	TestFalse(TEXT("No light on the arm"), FindPocket(Cells[0], FindCell, Mount, bCeiling, Members));
	TestTrue(TEXT("One light opposite the branch"), FindPocket(Cells[2], FindCell, Mount, bCeiling, Members));
	TestEqual(TEXT("Count lamps on all three arms"), Members.Num(), 3);

	FAcEnvCellPatch& Roof = Run.Patches.AddDefaulted_GetRef();
	Roof.Normal = -FVector::UpVector;
	Roof.Distance = -5.;
	Roof.Outline = {{-2., -5.}, {2., -5.}, {2., 5.}, {-2., 5.}};
	FAcEnvCellPatch& ArmRoof = Cells[0].Patches.AddDefaulted_GetRef();
	ArmRoof.Normal = -FVector::UpVector;
	ArmRoof.Distance = -5.;
	ArmRoof.Outline = {{2., -2.}, {5., -2.}, {5., 2.}, {2., 2.}};
	TMap<uint32, FTile> Tiles;
	Tiles.Add(0, Junction);
	Tiles.Add(4, Straight);
	CenterWidePassageCharts(Tiles);
	const TArray<FProcMeshSection> ArmLevels = Build(Cells[0], Tiles[0]);
	const TArray<FProcMeshSection> RunLevels = Build(Run, Tiles[4]);
	int32 Shared = 0;
	for (const FProcMeshVertex& Vertex : ArmLevels.Last().ProcVertexBuffer)
	{
		if (!FMath::IsNearlyEqual(Vertex.Position.X, 500., .01)) { continue; }
		TestTrue(TEXT("Distant junction retains local texture precision"), Vertex.UV0.Size() < 3.);
		const FVector Point = Junction.Frame.TransformPosition(Vertex.Position);
		if (RunLevels[0].ProcVertexBuffer.ContainsByPredicate([&](const FProcMeshVertex& Other)
			{ return Straight.Frame.TransformPosition(Other.Position).Equals(Point, .01) &&
				Vertex.UV0.Equals(Other.UV0, .001); }))
		{
			++Shared;
		}
	}
	TestTrue(TEXT("The crown and grain meet across the rotated seam"), Shared >= 20);
	Cells[1].Surfaces[1] = 0x08000180u;
	TestFalse(TEXT("Reject a mixed junction as a unit"), MeasureWidePassage(Cells[0], FindCell, Junction));
	MeasureWidePassage(Run, FindCell, Straight);
	TestEqual(TEXT("Its neighbor returns to the native section"), int32(Straight.OpenSides), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcShaftHallTest, "Mattekar.WorldStream.EarthTunnel.ShaftHall",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcShaftHallTest::RunTest(const FString&)
{
	using namespace AcDarkChamber;
	FAcEnvCell Cells[6];
	const auto FindCell = [&](uint16 Index) -> const FAcEnvCell* { return Index < 6 ? &Cells[Index] : nullptr; };
	const auto Link = [&](uint16 From, uint16 Polygon, uint16 To)
	{
		FAcEnvCellPortal& Portal = Cells[From].Portals.AddDefaulted_GetRef();
		Portal.OtherCell = To;
		Portal.PolygonId = Polygon;
	};
	Cells[0].ShapeKey = 0x00BD0000;
	Cells[0].Surfaces = {FloorSurface, 0x0800017Bu};
	Cells[0].AcRot = FQuat::Identity;
	Cells[0].AcPos = FVector(12., 91., -36.);
	Cells[5].ShapeKey = 0x00640000;
	Cells[5].AcPos = Cells[0].AcPos + FVector(0., 0., 6.);
	Link(0, 6, 5);
	Link(5, 4, 0);
	for (uint16 End = 1; End <= 2; ++End)
	{
		const uint16 Lid = End + 2;
		Cells[End].ShapeKey = End == 1 ? 0x01970000 : 0x019B0000;
		Cells[End].Surfaces = {0x0800017Bu, FloorSurface};
		Cells[End].AcRot = FRotator(0., End == 1 ? 180. : 0., 0.).Quaternion();
		Cells[End].AcPos = Cells[0].AcPos + FVector(0., End == 1 ? -10. : 10., 0.);
		Cells[Lid].ShapeKey = 0x00CA0000;
		Cells[Lid].Surfaces = {0x0800017Cu};
		Cells[Lid].AcRot = FQuat::Identity;
		Cells[Lid].AcPos = Cells[End].AcPos + FVector(0., 0., 6.);
		Link(0, End == 1 ? 8 : 7, End);
		Link(End, 7, 0);
		Link(End, 8, Lid);
		Link(Lid, 0, End);
	}
	FTile Tile;
	for (uint16 Index = 0; Index < 5; ++Index)
	{
		TestTrue(TEXT("The rotated chamber fits as one"), MeasureShaftHall(Cells[Index], FindCell, Tile));
		FTransform Mount = FTransform::Identity;
		TArray<uint16> Members;
		bool bCeiling = false;
		const bool bLit = FindPocket(Cells[Index], FindCell, Mount, bCeiling, Members);
		TestTrue(TEXT("Each wall and cap has a candidate source"), bLit);
		if (Index >= 3)
		{
			TestTrue(TEXT("Lid counts lights below"), bCeiling && Members.Contains(Index - 2));
			FAcEnvCellPatch& Roof = Cells[Index].Patches.AddDefaulted_GetRef();
			Roof.Normal = -FVector::UpVector;
			Roof.Distance = 0.;
			Roof.Outline = {{-5., -5.}, {5., -5.}, {5., 5.}, {-5., 5.}};
			const TArray<FProcMeshSection> Levels = Build(Cells[Index], Tile);
			int32 RimCount = 0;
			double Drop = 0.;
			for (const FProcMeshVertex& Vertex : Levels[0].ProcVertexBuffer)
			{
				const FVector Point = Tile.Frame.TransformPosition(Vertex.Position);
				Drop = FMath::Max(Drop, -Vertex.Position.Z);
				if (FMath::IsNearlyEqual(FMath::Abs(Point.X), 500., .01) && FMath::IsNearlyZero(Vertex.Position.Z, .01))
				{
					++RimCount;
				}
			}
			TestTrue(TEXT("The vault stays close to the shell"), Drop > 5. && Drop < 40.);
			TestTrue(TEXT("The roof meets the native shaft rim"), RimCount >= 20);
		}
	}
	TestFalse(TEXT("Leave the shaft lining alone"), MeasureShaftHall(Cells[5], FindCell, Tile));
	Cells[4].Surfaces[0] = OchreRoof;
	TestFalse(TEXT("A mixed lid declines both ends"), MeasureShaftHall(Cells[1], FindCell, Tile));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcFlatRoomTest, "Mattekar.WorldStream.EarthTunnel.FlatRoom",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcFlatRoomTest::RunTest(const FString&)
{
	using namespace AcDarkChamber;
	FAcEnvCell Cells[5];
	const auto FindCell = [&](uint16 Id) -> const FAcEnvCell* { return Id < 5 ? &Cells[Id] : nullptr; };
	const auto Link = [](FAcEnvCell& From, uint16 To, const FVector& Min, const FVector& Max)
	{
		FAcEnvCellPortal& Portal = From.Portals.AddDefaulted_GetRef();
		Portal.OtherCell = To;
		Portal.bHasBounds = true;
		Portal.Min = Min;
		Portal.Max = Max;
	};
	const auto Face = [](FAcEnvCell& Cell, const FVector& Normal, double Distance, int32 Slot, double Height)
	{
		FAcEnvCellPatch& Patch = Cell.Patches.AddDefaulted_GetRef();
		Patch.Normal = Normal;
		Patch.Distance = Distance;
		Patch.Slot = Slot;
		const double Start = Normal.Z ? -5. : 0.;
		Patch.Outline = {{-5., Start}, {5., Start}, {5., Height}, {-5., Height}};
	};
	for (uint16 Id = 0; Id < 2; ++Id)
	{
		FAcEnvCell& Body = Cells[Id];
		FAcEnvCell& Lid = Cells[Id + 2];
		Body.AcPos = FVector(0., Id * 10., 0.);
		Body.AcRot = FRotator(0., Id ? -90. : 90., 0.).Quaternion();
		Lid.AcPos = Body.AcPos + FVector(0., 0., 6.);
		Lid.AcRot = FQuat::Identity;
		Body.Surfaces = {FloorSurface, 0x0800017Bu};
		Lid.Surfaces = {0x0800017Cu};
		Link(Body, Id + 2, FVector(-5., -5., 6.), FVector(5., 5., 6.));
		Link(Lid, Id, FVector(-5., -5., 0.), FVector(5., 5., 0.));
		Link(Body, 1 - Id, FVector(5., -5., 0.), FVector(5., 5., 6.));
		Face(Lid, -FVector::UpVector, 0., 0, 5.);
		Face(Body, FVector::UpVector, 0., 0, 5.);
		Face(Body, FVector::YAxisVector, -5., 1, 6.);
		Face(Body, -FVector::YAxisVector, -5., 1, 6.);
		Face(Body, FVector::XAxisVector, -5., 1, 6.);
	}
	FTile Tile;
	FChamberSurvey Survey;
	int32 Seats = 0;
	for (const FAcEnvCell& Cell : MakeArrayView(Cells, 4))
	{
		TestTrue(TEXT("Both bays and their rotated caps fit"), Survey.MeasureFlatRoom(Cell, FindCell, Tile));
		TestEqual(TEXT("Two floors and six walls"), Tile.Panels.Num(), 8);
		FTransform Mount = FTransform::Identity;
		TArray<uint16> Members;
		bool bCeiling = false;
		if (FindPocket(Cell, FindCell, Mount, bCeiling, Members))
		{
			++Seats;
			TestEqual(TEXT("Include the other half of the bay"), Members.Num(), 1);
		}
	}
	TestEqual(TEXT("A single seat per bay"), Seats, 2);
	Cells[3].AcPos.Z += 6.;
	TestFalse(TEXT("An open shaft invalidates the whole group"), FChamberSurvey().MeasureFlatRoom(Cells[0], FindCell, Tile));
	Cells[3].AcPos.Z -= 6.;
	Cells[1].Surfaces[1] = OchreWall;
	TestFalse(TEXT("A mixed finish declines the far lid too"), FChamberSurvey().MeasureFlatRoom(Cells[2], FindCell, Tile));

	// Raise both caps another four metres. The rotated floor mouths
	// now have a second, independently rotated pair of neighbours.
	for (uint16 Id = 0; Id < 2; ++Id)
	{
		Cells[Id].Surfaces = {OchreFloor, OchreWall};
		FAcEnvCell& Lid = Cells[Id + 2];
		Lid.Surfaces = {OchreRoof, OchreUpperWall};
		Lid.Patches[0].Distance = -4.;
		const double Side = Id ? -5. : 5.;
		Link(Lid, 3 - Id, FVector(-5., Side, 0.), FVector(5., Side, 4.));
		Face(Lid, Id ? -FVector::YAxisVector : FVector::YAxisVector, -5., 1, 4.);
		Face(Lid, FVector::XAxisVector, -5., 1, 4.);
		Face(Lid, -FVector::XAxisVector, -5., 1, 4.);
	}
	Survey = {};
	Seats = 0;
	for (const FAcEnvCell& Cell : MakeArrayView(Cells, 4))
	{
		TestTrue(TEXT("Upper openings match independently"), Survey.MeasureFlatRoom(Cell, FindCell, Tile));
		TestEqual(TEXT("Raised roof"), Tile.RoofHeight(), 1000.);
		TestTrue(TEXT("Use the ochre treatment"), Tile.IsOchre());
		FTransform Mount = FTransform::Identity;
		TArray<uint16> Members;
		bool bCeiling = false;
		if (FindPocket(Cell, FindCell, Mount, bCeiling, Members))
		{
			++Seats;
			TestEqual(TEXT("Retail lights in either layer take precedence"), Members.Num(), 1);
			if (bCeiling) { TestTrue(TEXT("Mount sits on the raised ceiling"), Mount.GetLocation().Z > 320.); }
		}
	}
	TestEqual(TEXT("Raised bays each own one light"), Seats, 2);
	Cells[3].Portals.Last().OtherCell = 0;
	TestFalse(TEXT("Decline a disconnected upper return"), FChamberSurvey().MeasureFlatRoom(Cells[0], FindCell, Tile));
	Cells[3].Portals.Last().OtherCell = 2;
	Cells[2].Surfaces[1] = 0x0800018Au;
	TestFalse(TEXT("Wrong upper finish declines the other bay"), FChamberSurvey().MeasureFlatRoom(Cells[1], FindCell, Tile));

	// One square ends at six metres, the other opens through an
	// intermediate course. Enter from the top, then query the cached floor.
	Cells[2].Surfaces = {OchreRoof};
	Cells[2].Patches.SetNum(1);
	Cells[2].Patches[0].Distance = 0.;
	Cells[2].Portals.SetNum(1);
	FAcEnvCell& Middle = Cells[3];
	FAcEnvCell& Cap = Cells[4];
	Middle.Portals.SetNum(1);
	Middle.Patches.Reset();
	Middle.Surfaces = {OchreUpperWall};
	Cap.AcPos = Middle.AcPos + FVector(0., 0., 6.);
	Cap.Surfaces = {OchreRoof, OchreUpperWall};
	Link(Middle, 4, FVector(-5., -5., 6.), FVector(5., 5., 6.));
	Link(Cap, 3, FVector(-5., -5., 0.), FVector(5., 5., 0.));
	Face(Cap, -FVector::UpVector, -4., 0, 5.);
	for (const FVector& Axis : {FVector::XAxisVector, -FVector::XAxisVector, FVector::YAxisVector, -FVector::YAxisVector})
	{
		Face(Middle, Axis, -5., 0, 6.);
		Face(Cap, Axis, -5., 1, 4.);
	}
	Survey = {};
	TestTrue(TEXT("Measure from the high lid"), Survey.MeasureFlatRoom(Cap, FindCell, Tile));
	TestEqual(TEXT("Full vault"), Tile.BayCrown, 1600.);
	TestTrue(TEXT("Cached low bay"), Survey.MeasureFlatRoom(Cells[0], FindCell, Tile));
	TestEqual(TEXT("Low lid"), Tile.BayCrown, 600.);
	TestEqual(TEXT("Room height shared by both bays"), Tile.RoofHeight(), 1600.);
	TestEqual(TEXT("One lowered ceiling"), Tile.LowerLids.Num(), 1);
	FTransform Seat = FTransform::Identity;
	TArray<uint16> Reach;
	bool bOverhead = false;
	TestTrue(TEXT("A vein in the middle course"), FindPocket(Middle, FindCell, Seat, bOverhead, Reach, &Survey));
	TestFalse(TEXT("On the bank"), bOverhead);
	TestTrue(TEXT("Covers the upper wall"), Reach.Contains(4));
	TestFalse(TEXT("No duplicate light above it"), FindPocket(Cap, FindCell, Seat, bOverhead, Reach, &Survey));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcBankedRoomTest, "Mattekar.WorldStream.EarthTunnel.BankedRoom",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcBankedRoomTest::RunTest(const FString&)
{
	using namespace AcDarkChamber;
	FAcEnvCell Cells[8];
	const auto FindCell = [&](uint16 Id) -> const FAcEnvCell* { return Id < 8 ? &Cells[Id] : nullptr; };
	const auto Link = [](FAcEnvCell& Cell, uint16 Other, const FVector& Center, const FVector& Extent)
	{
		FAcEnvCellPortal& Portal = Cell.Portals.AddDefaulted_GetRef();
		Portal.OtherCell = Other;
		Portal.Min = Center - Extent;
		Portal.Max = Center + Extent;
		Portal.bHasBounds = true;
	};
	// Each quarter is turned into the next. One wall of the lower
	// course meets a double-height ramp opening at the bottom.
	const FVector Positions[] = {{0., 0., 0.}, {10., 0., 0.}, {10., -10., 0.}, {0., -10., 0.}};
	for (uint16 Corner = 0; Corner < 4; ++Corner)
	{
		FAcEnvCell& Body = Cells[Corner];
		FAcEnvCell& Cap = Cells[Corner + 4];
		Body.ShapeKey = 0x02970000;
		Cap.ShapeKey = 0x02990000;
		Body.AcPos = Positions[Corner];
		Cap.AcPos = Body.AcPos + FVector(0., 0., 6.);
		Cap.AcRot = Body.AcRot = FRotator(0., -90. * Corner, 0.).Quaternion();
		Body.Surfaces = {FloorSurface};
		Cap.Surfaces = {0x0800017Cu};
		Link(Body, Corner + 4, FVector(0., 0., 6.), FVector(5., 5., 0.));
		Link(Cap, Corner, FVector::ZeroVector, FVector(5., 5., 0.));
		Link(Body, (Corner + 1) % 4, FVector(5., 0., 3.), FVector(0., 5., 3.));
		Link(Body, (Corner + 3) % 4, FVector(0., -5., 3.), FVector(5., 0., 3.));
		for (FAcEnvCell* Part : {&Body, &Cap})
		{
			FAcEnvCellPatch& Face = Part->Patches.AddDefaulted_GetRef();
			Face.Slot = 0;
			Face.Normal = Part == &Body ? FVector::UpVector : -FVector::UpVector;
			Face.Distance = Part == &Body ? 0. : -3.;
			Face.Outline = {{-5., -5.}, {5., -5.}, {5., 5.}, {-5., 5.}};
		}
	}
	FChamberSurvey Survey;
	FTile Tile;
	int32 Pockets = 0;
	for (const FAcEnvCell& Cell : Cells)
	{
		if (!TestTrue(TEXT("Turned quarters fit"), Survey.MeasureBankedRoom(Cell, FindCell, Tile))) { return false; }
		bool bCeiling = false;
		FTransform Seat = FTransform::Identity;
		TArray<uint16> Reach;
		if (FindPocket(Cell, FindCell, Seat, bCeiling, Reach, &Survey))
		{
			++Pockets;
			TestTrue(TEXT("The lid supplies the light"), bCeiling);
			TestEqual(TEXT("Count the retail lights below"), Reach.Num(), 1);
			TestTrue(TEXT("Seat follows the deformed lid"), Seat.GetTranslation().Z > 200.);
		}
	}
	TestEqual(TEXT("One pocket per column"), Pockets, 4);
	Survey.MeasureBankedRoom(Cells[0], FindCell, Tile);
	for (const FProcMeshSection& Section : Build(Cells[0], Tile))
	{
		TestTrue(TEXT("Tread stays on the collision plane"), Section.SectionLocalBox.IsValid &&
			FMath::IsNearlyZero(Section.SectionLocalBox.Min.Z) && FMath::IsNearlyZero(Section.SectionLocalBox.Max.Z));
	}
	Cells[3].Surfaces[0] = OchreFloor;
	TestFalse(TEXT("Different material across the room"), FChamberSurvey().MeasureBankedRoom(Cells[4], FindCell, Tile));
	Cells[3].Surfaces[0] = FloorSurface;
	Cells[0].Portals[1].Max.Z = 12.;
	TestFalse(TEXT("A mismatched wall is not a ramp"), FChamberSurvey().MeasureBankedRoom(Cells[0], FindCell, Tile));
	Cells[0].ShapeKey = 0x041E0000;
	TestTrue(TEXT("Lower return meets a tall ramp"), FChamberSurvey().MeasureBankedRoom(Cells[0], FindCell, Tile));
	Cells[1].Portals[2].OtherCell = 99;
	TestFalse(TEXT("Missing return refuses both halves"), FChamberSurvey().MeasureBankedRoom(Cells[0], FindCell, Tile));
	return true;
}

#endif
