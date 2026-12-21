#include "AcDarkChamber.h"

#include "AcDungeonGeneration.h"
#include "AcExcavatedPassage.h"
#include "AcNarrowPassage.h"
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
	for (int32 Corner = 0; Corner < 4; ++Corner)
	{
		FAcEnvCell& Body = Cells[Corner];
		FAcEnvCellPatch& Bank = Body.Patches.AddDefaulted_GetRef();
		Bank.Slot = Body.Surfaces.Add(0x0800024Bu);
		Bank.Normal = FVector::XAxisVector;
		Bank.Distance = -5.;
		Bank.Outline = {{-5., 3.}, {5., 3.}, {5., 6.}, {-5., 6.}};
	}
	FChamberSurvey Iron;
	TestTrue(TEXT("A complete iron band keeps the charcoal walk"),
		Iron.MeasureBankedRoom(Cells[2], FindCell, Tile) && Tile.bIronBank && !Tile.IsOchre());
	TestTrue(TEXT("The cap carries the blue-grey slate above the iron band"),
		Iron.MeasureBankedRoom(Cells[6], FindCell, Tile) && Tile.bIronBank);
	TestTrue(TEXT("The same cap in the plain charcoal room keeps its finish"),
		Survey.MeasureBankedRoom(Cells[6], FindCell, Tile) && !Tile.bIronBank);
	Cells[0].ShapeKey = 0x041E0000;
	FAcEnvCellPatch& Triangle = Cells[0].Patches.AddDefaulted_GetRef();
	Triangle.Slot = Cells[0].Surfaces.Add(0x080003B8u);
	Triangle.Normal = FVector::XAxisVector;
	Triangle.Distance = -5.;
	Triangle.Outline = {{-5., 0.}, {5., 6.}, {-5., 6.}};
	TestTrue(TEXT("A triangular return on a ramp continues the mineral bank"),
		FChamberSurvey().MeasureBankedRoom(Cells[0], FindCell, Tile) && Tile.bIronBank);
	Cells[0].ShapeKey = 0x02970000;
	TestFalse(TEXT("An unrelated lining cannot borrow the ramp fit"),
		FChamberSurvey().MeasureBankedRoom(Cells[0], FindCell, Tile));
	Cells[0].Patches.Pop();
	Cells[0].Surfaces.Pop();
	Cells[3].Surfaces[1] = 0x0800017Bu;
	TestFalse(TEXT("A mixed bank waits for its own fit"), FChamberSurvey().MeasureBankedRoom(Cells[0], FindCell, Tile));
	FChamberSurvey Mixed;
	TestTrue(TEXT("A mineral bank can join a plain room through a measured return"),
		Mixed.MeasureConnectedRoom(Cells[0], FindCell, Tile) && Tile.bIronBank);
	TestTrue(TEXT("A mixed room retains a continuous charcoal ceiling"),
		Mixed.MeasureConnectedRoom(Cells[4], FindCell, Tile) && !Tile.bIronBank);
	// At a surface entrance the preferred bank cannot own a dungeon light.
	const TArray<FVector2D> FullRoof = Cells[4].Patches[0].Outline;
	Cells[4].Patches[0].Outline = {{-1., -5.}, {1., -5.}, {1., 5.}, {-1., 5.}};
	bool bAboveEntry = false;
	FTransform EntryMount = FTransform::Identity;
	TArray<uint16> EntryMembers;
	TestTrue(TEXT("The wide bank normally wins over a narrow roof"),
		FindPocket(Cells[0], FindCell, EntryMount, bAboveEntry, EntryMembers, &Mixed) && !bAboveEntry);
	EntryMembers.Reset();
	Cells[0].bSeenOutsideKnown = true;
	Cells[0].bSeenOutside = true;
	TestTrue(TEXT("An enclosed roof lights the entrance and still checks its fixtures"),
		FindPocket(Cells[4], FindCell, EntryMount, bAboveEntry, EntryMembers, &Mixed) &&
		bAboveEntry && EntryMembers.Contains(0) && EntryMount.GetScale3D().X > 2.5);
	Cells[0].bSeenOutside = false;
	Cells[0].bSeenOutsideKnown = false;
	Cells[4].Patches[0].Outline = FullRoof;
	Cells[0].ShapeKey = 0x01E70002;
	Cells[0].Patches.Pop();
	Cells[3].Surfaces[1] = 0x0800024Bu;
	FChamberSurvey Split;
	TestTrue(TEXT("A split walk permits the slate ceiling over the mineral room"),
		Split.MeasureConnectedRoom(Cells[6], FindCell, Tile) && Tile.bIronBank);
	Cells[6].Surfaces[0] = 0x08000369u;
	TestFalse(TEXT("A mineral bank cannot borrow a slate roof across a side portal"),
		FChamberSurvey().MeasureConnectedRoom(Cells[2], FindCell, Tile));
	Cells[6].Surfaces[0] = 0x0800017Cu;
	Cells[0].ShapeKey = 0x02970000;
	Cells[0].Patches.Add(Cells[1].Patches[1]);
	Cells[3].Surfaces[1] = 0x0800017Bu;
	const FAcEnvCellPatch LastWall = Cells[3].Patches.Pop();
	FChamberSurvey OpenBank;
	TestTrue(TEXT("A plain interior walk shares the bank fit but keeps its own material"),
		OpenBank.MeasureBankedRoom(Cells[3], FindCell, Tile) && !Tile.bIronBank);
	TestTrue(TEXT("The slate continues above the interior walk"),
		OpenBank.MeasureBankedRoom(Cells[7], FindCell, Tile) && Tile.bIronBank);
	Cells[3].Patches.Add(LastWall);
	for (int32 Corner = 0; Corner < 4; ++Corner)
	{
		Cells[Corner].Patches.Pop();
		Cells[Corner].Surfaces.Pop();
	}
	Cells[0].Portals[1].Max.Z = 12.;
	TestFalse(TEXT("A mismatched wall is not a ramp"), FChamberSurvey().MeasureBankedRoom(Cells[0], FindCell, Tile));
	Cells[0].ShapeKey = 0x041E0000;
	TestTrue(TEXT("Lower return meets a tall ramp"), FChamberSurvey().MeasureBankedRoom(Cells[0], FindCell, Tile));
	Cells[1].Portals[2].OtherCell = 99;
	TestFalse(TEXT("Missing return refuses both halves"), FChamberSurvey().MeasureBankedRoom(Cells[0], FindCell, Tile));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcConnectedRoomTest, "Mattekar.WorldStream.EarthTunnel.ConnectedRoom",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcConnectedRoomTest::RunTest(const FString&)
{
	using namespace AcDarkChamber;
	FAcEnvCell Cells[3];
	const auto FindCell = [&](uint16 Id) -> const FAcEnvCell* { return Id < 3 ? &Cells[Id] : nullptr; };
	const auto Link = [](FAcEnvCell& From, uint16 To, const FVector& Min, const FVector& Max)
	{
		FAcEnvCellPortal& Portal = From.Portals.AddDefaulted_GetRef();
		Portal.OtherCell = To;
		Portal.bHasBounds = true;
		Portal.Min = Min;
		Portal.Max = Max;
	};
	// A triangular bay under a separate lid, open on the east to a
	// different lining. The unused foreign slot cannot veto the floor.
	FAcEnvCell& Body = Cells[0];
	FAcEnvCell& Lid = Cells[1];
	Body.ShapeKey = 0x016E0000;
	Lid.ShapeKey = 0x016F0000;
	Body.AcPos = FVector::ZeroVector;
	Lid.AcPos = FVector(0., 0., 6.);
	Body.AcRot = Lid.AcRot = FQuat::Identity;
	Body.Surfaces = {OchreFloor, OchreWall, 0x0800024Bu};
	Lid.Surfaces = {OchreRoof};
	FAcEnvCellPatch& Floor = Body.Patches.AddDefaulted_GetRef();
	Floor.Slot = 0;
	Floor.Normal = FVector::UpVector;
	Floor.Distance = 0.;
	Floor.Outline = {{-5., -5.}, {5., -5.}, {5., 5.}};
	FAcEnvCellPatch& Wall = Body.Patches.AddDefaulted_GetRef();
	Wall.Slot = 1;
	Wall.Normal = FVector(1., -1., 0.).GetSafeNormal();
	Wall.Distance = 0.;
	const double Span = FMath::Sqrt(50.);
	Wall.Outline = {{-Span, 0.}, {Span, 0.}, {Span, 6.}, {-Span, 6.}};
	FAcEnvCellPatch& Roof = Lid.Patches.AddDefaulted_GetRef();
	Roof.Slot = 0;
	Roof.Normal = -FVector::UpVector;
	Roof.Distance = 0.;
	Roof.Outline = {{-5., 5.}, {5., -5.}, {5., 5.}};
	Link(Body, 1, FVector(-5., -5., 6.), FVector(5., 5., 6.));
	Link(Lid, 0, FVector(-5., -5., 0.), FVector(5., 5., 0.));
	Link(Body, 2, FVector(5., -5., 0.), FVector(5., 5., 6.));
	Cells[2].ShapeKey = 0x00940000;
	Cells[2].Surfaces = {0x0800024Bu};
	Cells[2].Patches.Add(Wall);
	Cells[2].Patches[0].Slot = 0;
	FChamberSurvey Survey;
	FTile Tile;
	if (!TestTrue(TEXT("Start at the diagonal cap"), Survey.MeasureConnectedRoom(Lid, FindCell, Tile))) { return false; }
	TestTrue(TEXT("Shared ochre frame"), Survey.MeasureConnectedRoom(Body, FindCell, Tile) && Tile.IsOchre());
	int32 Seats = 0;
	for (const FAcEnvCell& Part : MakeArrayView(Cells, 2))
	{
		FTransform Mount = FTransform::Identity;
		bool bCeiling = false;
		TArray<uint16> Reach;
		if (FindPocket(Part, FindCell, Mount, bCeiling, Reach, &Survey))
		{
			++Seats;
			TestTrue(TEXT("Check the other layer for torches"), Reach.Num() == 1 && FindCell(Reach[0]) != &Part && Reach[0] != 2);
		}
	}
	TestEqual(TEXT("One slot for both layers"), Seats, 1);
	const TArray<FProcMeshSection> Sections = Build(Body, Tile);
	TestFalse(TEXT("Built the triangular bay"), Sections.IsEmpty());
	for (const FProcMeshSection& Section : Sections)
	{
		bool bLevel = true;
		bool bPinned = false;
		for (const FProcMeshVertex& Vertex : Section.ProcVertexBuffer)
		{
			if (Vertex.Normal.Z > .99) { bLevel &= FMath::IsNearlyZero(Vertex.Position.Z, .001); }
			bPinned |= Vertex.Position.Z > 240. && Vertex.Position.Z < 360. &&
				FVector::DistSquared2D(Vertex.Position, FVector(500., -500., 0.)) < .001;
		}
		TestTrue(TEXT("Tread follows retail"), bLevel);
		TestTrue(TEXT("The jamb meets the unchanged lining"), bPinned);
	}
	Body.Portals[0].OtherCell = 3;
	TestFalse(TEXT("Missing return declines the connected fit"), FChamberSurvey().MeasureConnectedRoom(Lid, FindCell, Tile));

	// One broad return above the walk serves several narrower polygons.
	Body.ShapeKey = 0x00520000;
	Body.Portals[0].OtherCell = 1;
	Body.Portals[0].Max.Y = -2.;
	Body.Patches[0].Distance = 6.;
	Body.Patches[0].Outline = {{-5., -2.}, {5., -2.}, {5., 2.}, {-5., 2.}};
	if (!TestTrue(TEXT("Full cap over a split return"), FChamberSurvey().MeasureConnectedRoom(Body, FindCell, Tile))) { return false; }
	for (const FProcMeshSection& Section : Build(Body, Tile))
	{
		TestTrue(TEXT("Upper walk stays level"), Section.ProcVertexBuffer.ContainsByPredicate([](const FProcMeshVertex& Vertex)
		{
			return Vertex.Normal.Z > .99 && FMath::IsNearlyEqual(Vertex.Position.Z, 600., .001);
		}) && !Section.ProcVertexBuffer.ContainsByPredicate([](const FProcMeshVertex& Vertex)
		{
			return Vertex.Normal.Z > .99 && !FMath::IsNearlyEqual(Vertex.Position.Z, 600., .001);
		}));
	}
	Body.Portals[0].Min.Z = 5.;
	TestFalse(TEXT("Reject a tilted return"), FChamberSurvey().MeasureConnectedRoom(Body, FindCell, Tile));

	// An entire square cap sits on its own portal. Only a return
	// into a different lining should hold the ceiling flat here.
	Body.ShapeKey = 0x00D80000;
	Body.Portals[0].Min.Z = 6.;
	Body.Portals[0].Max.Y = 5.;
	Body.Patches[0].Distance = 0.;
	Body.Patches[0].Outline = {{-5., -5.}, {5., -5.}, {5., 5.}, {-5., 5.}};
	Body.Patches[1].Normal = FVector::XAxisVector;
	Body.Patches[1].Distance = -5.;
	Body.Patches[1].Outline = {{-5., 0.}, {5., 0.}, {5., 6.}, {-5., 6.}};
	Lid.ShapeKey = 0x00CA0000;
	Roof.Outline = {{-5., 5.}, {-5., -5.}, {5., -5.}, {5., 5.}};
	if (!TestTrue(TEXT("Measure beside the foreign opening"), FChamberSurvey().MeasureConnectedRoom(Lid, FindCell, Tile))) { return false; }
	TestTrue(TEXT("Keep the external opening fixed"), Tile.LowerLids.IsEmpty());
	// The bank across the threshold has a separate lining and a
	// shorter return. The walk and its ceiling still fit together.
	Cells[2].ShapeKey = 0x01EE0000;
	Cells[2].AcPos = FVector(10., 0., 0.);
	Cells[2].AcRot = FQuat::Identity;
	Cells[2].Surfaces = {OchreWall};
	Link(Cells[2], 0, FVector(-5., -2., 0.), FVector(-5., 2., 3.));
	TestTrue(TEXT("Bank arch stops at a shared mouth"),
		FChamberSurvey().MeasureConnectedRoom(Lid, FindCell, Tile) && Tile.LowerLids.IsEmpty());
	Cells[2].AcPos.X += 1.;
	TestFalse(TEXT("A displaced arch cannot supply a return"),
		FChamberSurvey().MeasureConnectedRoom(Body, FindCell, Tile));
	Cells[2].Portals.Reset();
	Body.Portals.SetNum(1);
	FChamberSurvey Closed;
	FTile Lower;
	if (!TestTrue(TEXT("Measure both faces of the sealed bay"), Closed.MeasureConnectedRoom(Lid, FindCell, Tile) &&
		Closed.MeasureConnectedRoom(Body, FindCell, Lower))) { return false; }
	const TArray<FProcMeshSection> Caps = Build(Lid, Tile);
	const TArray<FProcMeshSection> Walls = Build(Body, Lower);
	if (!TestTrue(TEXT("Built the cap and walls"), Caps.Num() && Caps.Num() == Walls.Num())) { return false; }
	for (int32 Level = 0; Level < Caps.Num(); ++Level)
	{
		double Deepest = -600.;
		double Shallowest = 600.;
		bool bJoined = false;
		for (const FProcMeshVertex& Vertex : Caps[Level].ProcVertexBuffer)
		{
			Deepest = FMath::Max(Deepest, -Vertex.Position.Z);
			Shallowest = FMath::Min(Shallowest, -Vertex.Position.Z);
			if (Vertex.Position.X > -499.9 || bJoined) { continue; }
			const FVector Point = Tile.Frame.TransformPosition(Vertex.Position);
			bJoined = Walls[Level].ProcVertexBuffer.ContainsByPredicate([&](const FProcMeshVertex& Other)
			{
				return Lower.Frame.TransformPosition(Other.Position).Equals(Point, .01);
			});
		}
		TestTrue(TEXT("Sculpt on both sides of the cap"), Deepest - Shallowest > 25. &&
			Shallowest < 0. && Shallowest >= -50. && Deepest > 0. && Deepest < 40.);
		TestTrue(TEXT("Wall follows the displaced cap"), bJoined);
	}

	// Look along an open row of caps. The emitter follows its own vein
	// across repeat surveys, without copying the next column's mount.
	Body.Patches.SetNum(1);
	FTransform Previous = FTransform::Identity;
	for (int32 Column = 0; Column < 4; ++Column)
	{
		Tile.Frame.SetTranslation(FVector(Column * 1000., 0., 600.));
		Tile.LowerLids = {Tile.Frame.GetTranslation()};
		bool bCeiling = false;
		TArray<uint16> Reach;
		FTransform Mount = FTransform::Identity;
		if (!TestTrue(TEXT("Overhead light"), FitBankedPocket(Lid, Tile, FindCell, Mount, bCeiling, Reach) && bCeiling)) { return false; }
		const FVector Seat = Mount.GetLocation();
		TestTrue(TEXT("Seat stays on the cap"), FMath::Abs(Seat.X) < 400. && FMath::Abs(Seat.Y) < 400. &&
			Seat.Z >= -35. && Seat.Z <= 49.);
		if (Column > 0)
		{
			TestFalse(TEXT("Distinct positions"), Seat.Equals(Previous.GetLocation(), 1.));
			TestFalse(TEXT("Distinct strikes"), Mount.GetRotation().Equals(Previous.GetRotation(), .001));
		}
		Previous = Mount;
		Reach.Reset();
		TestTrue(TEXT("Repeatable mount"), FitBankedPocket(Lid, Tile, FindCell, Mount, bCeiling, Reach) &&
			Previous.Equals(Mount, .001) && Reach.Num() == 1);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcRampPocketTest, "Mattekar.WorldStream.EarthTunnel.RampPocket",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcRampPocketTest::RunTest(const FString&)
{
	using namespace AcDarkChamber;
	FAcEnvCell Parts[2];
	const auto FindCell = [&](uint16 Id) -> const FAcEnvCell* { return Id < 2 ? &Parts[Id] : nullptr; };
	for (int32 I = 0; I < 2; ++I)
	{
		Parts[I].AcPos = FVector(0., 0., I * 6.);
		Parts[I].AcRot = FQuat::Identity;
		FAcEnvCellPortal& Link = Parts[I].Portals.AddDefaulted_GetRef();
		Link.bHasBounds = true;
		Link.OtherCell = 1 - I;
		Link.Min = FVector(-5., -5., I ? 0. : 6.);
		Link.Max = FVector(5., 5., Link.Min.Z);
	}
	FAcEnvCell& Ramp = Parts[0];
	FAcEnvCell& Cap = Parts[1];
	Ramp.ShapeKey = 0x041D0000;
	Ramp.Surfaces = {OchreFloor};
	FAcEnvCellPatch& Slope = Ramp.Patches.AddDefaulted_GetRef();
	Slope.Normal = FVector(0., -.6, 1.).GetSafeNormal();
	Slope.Distance = -3. * Slope.Normal.Z;
	Slope.Outline = {{-5., 4.287}, {-5., -7.374}, {5., -7.374}, {5., 4.287}};
	Cap.ShapeKey = 0x02810000;
	Cap.Surfaces = {0x0800024Fu};
	FAcEnvCellPatch& Roof = Cap.Patches.AddDefaulted_GetRef();
	Roof.Normal = -FVector::UpVector;
	Roof.Distance = -3.;
	Roof.Outline = {{-5., 5.}, {-5., -5.}, {5., -5.}, {5., 5.}};
	FTile Tile;
	FChamberSurvey Survey;
	if (!TestTrue(TEXT("Alternate cap over ochre ramp"), Survey.MeasureConnectedRoom(Cap, FindCell, Tile))) { return false; }
	FTransform Mount = FTransform::Identity;
	bool bCeiling = false;
	TArray<uint16> Reach;
	TestFalse(TEXT("No second light on the roof"), FitBankedPocket(Cap, Tile, FindCell, Mount, bCeiling, Reach));
	if (!TestTrue(TEXT("Ramp owns the pocket"), Survey.MeasureConnectedRoom(Ramp, FindCell, Tile) &&
		FitBankedPocket(Ramp, Tile, FindCell, Mount, bCeiling, Reach))) { return false; }
	const FVector Point = Mount.GetLocation();
	TestTrue(TEXT("Seam lies on the grade"), !bCeiling &&
		Mount.GetUnitAxis(EAxis::Y).Equals(Slope.Normal * FVector(1., -1., 1.), .001) &&
		FMath::Abs(Point.Z + .6 * (Point.Y + 500.)) < .01);
	TestTrue(TEXT("Retail lighting checks both layers"), Reach.Num() == 1 && Reach[0] == 1);
	Ramp.Surfaces[0] = FloorSurface;
	TestFalse(TEXT("No alternate cap on an unrelated finish"), FChamberSurvey().MeasureConnectedRoom(Cap, FindCell, Tile));

	// One storey below the sloped lid, a completely flat landing has
	// no wall of its own on which to put a pocket.
	Ramp.ShapeKey = 0x02800000;
	Slope.Normal = FVector::UpVector;
	Slope.Distance = 0.;
	Slope.Outline = Roof.Outline;
	for (uint16 Other : {uint16(2), uint16(3)})
	{
		Ramp.Portals.AddDefaulted_GetRef().OtherCell = Other;
	}
	Cap.AcPos.Z = 12.;
	Cap.ShapeKey = 0x04200000;
	Cap.Surfaces[0] = 0x0800017Cu;
	Roof.Normal = FVector(0., .6, -1.).GetSafeNormal();
	Roof.Distance = 0.;
	Roof.Outline = {{-5., 5.831}, {-5., -5.831}, {5., -5.831}, {5., 5.831}};
	Tile = FTile();
	Reach.Reset();
	TestFalse(TEXT("No duplicate landing light"), FitBankedPocket(Ramp, Tile, FindCell, Mount, bCeiling, Reach));
	TestTrue(TEXT("Sloped crown lights the landing"), FitBankedPocket(Cap, Tile, FindCell, Mount, bCeiling, Reach) &&
		bCeiling && Reach.Num() == 1 && Reach[0] == 0 &&
		Mount.GetUnitAxis(EAxis::Y).Equals(Roof.Normal * FVector(1., -1., 1.), .001));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcMineGalleryTest, "Mattekar.WorldStream.EarthTunnel.Chamber.MineGallery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcMineGalleryTest::RunTest(const FString&)
{
	using namespace AcDarkChamber;
	FAcEnvCell Parts[6];
	const auto Find = [&](uint32 Id) -> const FAcEnvCell*
	{
		return Id >= 0x100 && Id < 0x106 ? &Parts[Id - 0x100] : nullptr;
	};
	const auto Link = [&](int32 From, int32 To, const FVector& Min, const FVector& Max)
	{
		FAcEnvCellPortal& Portal = Parts[From].Portals.AddDefaulted_GetRef();
		Portal.OtherCell = 0x100 + To;
		Portal.bHasBounds = true;
		Portal.Min = Min;
		Portal.Max = Max;
	};
	// Two opposite diagonal banks share their local east edge.
	for (int32 Index = 0; Index < 4; ++Index)
	{
		const bool bCap = Index >= 2;
		FAcEnvCell& Cell = Parts[Index];
		Cell.ShapeKey = bCap ? 0x016D0000 : 0x016E0000;
		Cell.AcRot = FRotator(0., (Index % 2) * 180., 0.).Quaternion();
		Cell.AcPos = FVector((Index % 2) * 10., 0., bCap ? 6. : 0.);
		FAcEnvCellPatch& Plane = Cell.Patches.AddDefaulted_GetRef();
		Plane.Slot = Cell.Surfaces.Add(bCap ? OchreRoof : OchreFloor);
		Plane.Normal = bCap ? -FVector::UpVector : FVector::UpVector;
		Plane.Distance = 0.;
		Plane.Outline = {{-5., -5.}, {5., -5.}, {5., 5.}};
		const double Height = bCap ? 0. : 6.;
		Link(Index, Index ^ 2, FVector(-5., -5., Height), FVector(5., 5., Height));
		if (bCap) { continue; }
		FAcEnvCellPatch& Bank = Cell.Patches.AddDefaulted_GetRef();
		Bank.Slot = Cell.Surfaces.Add(OchreWall);
		Bank.Normal = FVector(1., -1., 0.).GetSafeNormal();
		Bank.Distance = 0.;
		const double Span = FMath::Sqrt(50.);
		Bank.Outline = {{-Span, 0.}, {Span, 0.}, {Span, 6.}, {-Span, 6.}};
		Link(Index, Index ^ 1, FVector(5., -5., 0.), FVector(5., 5., 6.));
	}
	TMap<uint32, FTile> Tiles;
	MeasureMine(0x100, Find, Tiles);
	if (!TestEqual(TEXT("both banks and both caps fit"), Tiles.Num(), 4)) { return false; }
	const TArray<FProcMeshSection> Mesh = Build(Parts[0], Tiles[0x100]);
	double MinU = 100.;
	double MaxU = -100.;
	for (const FProcMeshVertex& Vertex : Mesh[0].ProcVertexBuffer)
	{
		if (Vertex.Color.R != 255) { continue; }
		const double U = Vertex.UV0.X + Vertex.UV0.Y;
		MinU = FMath::Min(MinU, U);
		MaxU = FMath::Max(MaxU, U);
	}
	TestTrue(TEXT("texture runs along the diagonal bank"), MaxU - MinU > 6.);
	TestTrue(TEXT("the shared edge agrees through a half turn"),
		Tiles[0x100].Frame.TransformPosition(FVector(500., 132., 0.)).Equals(
		Tiles[0x101].Frame.TransformPosition(FVector(500., -132., 0.)), .01));
	FTransform Mount = FTransform::Identity;
	bool bCeiling = false;
	TArray<uint16> Members;
	TestTrue(TEXT("the wall light shares the lid's retail budget"),
		FindPocket(Parts[0], Find, Mount, bCeiling, Members) && !bCeiling &&
		Members.Contains(0x100) && Members.Contains(0x102));
	Members.Reset();
	TestTrue(TEXT("the opposite bank also lights its own half of the diagonal"),
		FindPocket(Parts[1], Find, Mount, bCeiling, Members) && !bCeiling &&
		Members.Contains(0x101) && Members.Contains(0x103));
	Members.Reset();
	TestFalse(TEXT("the lid cannot repeat its bank's light"),
		FindPocket(Parts[3], Find, Mount, bCeiling, Members));
	Tiles.Reset();
	Parts[3].Surfaces[0] = 0x0800017Cu;
	MeasureMine(0x100, Find, Tiles);
	TestTrue(TEXT("a mixed finish rejects both columns"), Tiles.IsEmpty());
	Parts[3].Surfaces[0] = OchreRoof;
	// Turn south off the first bay. Its straight east wall meets the
	// opposite diagonal across the grid vertex at the room origin.
	Parts[4] = Parts[0];
	Parts[4].Portals.Reset();
	Parts[4].ShapeKey = 0x00BD0000;
	Parts[4].AcPos = FVector(0., -10., 0.);
	FAcEnvCellPatch& Side = Parts[4].Patches[1];
	Side.Normal = -FVector::XAxisVector;
	Side.Distance = -5.;
	Side.Outline = {{-5., 0.}, {5., 0.}, {5., 6.}, {-5., 6.}};
	Parts[5] = Parts[2];
	Parts[5].Portals.Reset();
	Parts[5].ShapeKey = 0x00CA0000;
	Parts[5].AcPos = FVector(0., -10., 6.);
	Link(0, 4, FVector(-5., -5., 0.), FVector(5., -5., 6.));
	Link(4, 0, FVector(-5., 5., 0.), FVector(5., 5., 6.));
	Link(4, 5, FVector(-5., -5., 6.), FVector(5., 5., 6.));
	Link(5, 4, FVector(-5., -5., 0.), FVector(5., 5., 0.));
	MeasureMine(0x100, Find, Tiles);
	if (!TestEqual(TEXT("the turn fits"), Tiles.Num(), 6)) { return false; }
	const FTile& Diagonal = Tiles[0x101];
	const FTile& Straight = Tiles[0x104];
	const TArray<FProcMeshSection> BankMesh = Build(Parts[1], Diagonal);
	const TArray<FProcMeshSection> SideMesh = Build(Parts[4], Straight);
	for (int32 Level = 0; Level < BankMesh.Num(); ++Level)
	{
		int32 Samples = 0;
		for (const FProcMeshVertex& A : BankMesh[Level].ProcVertexBuffer)
		{
			if (!A.Color.R || !A.UV0.IsNearlyZero(.001)) { continue; }
			const FProcMeshVertex* B = SideMesh[Level].ProcVertexBuffer.FindByPredicate([&](const FProcMeshVertex& V)
			{
				return V.Color.R && V.UV0.IsNearlyZero(.001) && FMath::IsNearlyEqual(V.UV1.X, A.UV1.X, .001);
			});
			const FVector Point = Diagonal.Frame.TransformPosition(A.Position);
			if (!B || !Point.Equals(Straight.Frame.TransformPosition(B->Position), .01) ||
				!Diagonal.Frame.TransformVector(A.Normal).Equals(Straight.Frame.TransformVector(B->Normal), .001))
			{
				AddError(TEXT("the two sides disagree at the bend"));
				return false;
			}
			if (A.UV1.X < .01) { TestTrue(TEXT("the foot stays pinned"), Point.IsNearlyZero(.01)); }
			if (A.UV1.X > .9 && A.UV1.X < 1.7)
			{
				TestTrue(TEXT("the corner rolls back close to collision"), Point.X > 0. && Point.Size2D() < 25.);
				++Samples;
			}
		}
		TestTrue(TEXT("sampled the shared edge at walking height"), Samples > 1);
	}
	// A lit ceiling next to the bank uses a different grid key. A second
	// survey of that bay must only gather the nearby panels.
	Parts[4].ShapeKey = 0x00650000;
	int32 Reads = 0;
	const auto CountedFind = [&](uint16 Id)
	{
		++Reads;
		return Find(Id);
	};
	FChamberSurvey Survey;
	Members.Reset();
	TestTrue(TEXT("the bank starts the survey"), FindPocket(Parts[0], Find, Mount, bCeiling, Members, &Survey));
	Members.Reset();
	FTransform Ceiling = FTransform::Identity;
	TestTrue(TEXT("the next ceiling fits independently"), FindPocket(Parts[5], CountedFind, Ceiling, bCeiling, Members) && bCeiling);
	const int32 IndependentReads = Reads;
	Reads = 0;
	Members.Reset();
	TestTrue(TEXT("the surveyed ceiling keeps its seat and light budget"),
		FindPocket(Parts[5], CountedFind, Mount, bCeiling, Members, &Survey) && bCeiling && Mount.Equals(Ceiling) &&
		Members.Contains(0x104) && Members.Contains(0x105));
	TestTrue(TEXT("the next bay skips run validation"), Reads < IndependentReads);
	Tiles.Reset();
	Parts[1].Portals.Pop();
	MeasureMine(0x100, Find, Tiles);
	TestTrue(TEXT("a missing return rejects the run"), Tiles.IsEmpty());
	TestFalse(TEXT("no light on an incomplete bank"), FindPocket(Parts[0], Find, Mount, bCeiling, Members));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSplitBankTest, "Mattekar.WorldStream.EarthTunnel.SplitBank",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSplitBankTest::RunTest(const FString&)
{
	using namespace AcDarkChamber;
	FAcEnvCell Cells[2];
	const auto Find = [&](uint16 Id) -> const FAcEnvCell* { return Id < 2 ? &Cells[Id] : nullptr; };
	for (int32 Index = 0; Index < 2; ++Index)
	{
		FAcEnvCell& Part = Cells[Index];
		Part.AcRot = FQuat::Identity;
		Part.AcPos = FVector(0., 0., 6. * Index);
		Part.ShapeKey = Index ? 0x00CA0000u : 0x022B0001u;
		Part.Surfaces = {Index ? 0x0800017Cu : FloorSurface, 0x0800025Au};
		FAcEnvCellPortal& Link = Part.Portals.AddDefaulted_GetRef();
		Link.bHasBounds = true;
		Link.OtherCell = 1 - Index;
		Link.Min = FVector(-5., -5., Index ? 0. : 6.);
		Link.Max = FVector(Index ? 5. : -.2, 5., Link.Min.Z);
		FAcEnvCellPatch& Patch = Part.Patches.AddDefaulted_GetRef();
		Patch.Slot = 0;
		Patch.Normal = Index ? -FVector::UpVector : FVector::UpVector;
		Patch.Distance = Index ? 0. : -6.;
		Patch.Outline = {{-5., -5.}, {Link.Max.X, -5.}, {Link.Max.X, 5.}, {-5., 5.}};
	}
	FChamberSurvey Survey;
	FTile Tile;
	if (!TestTrue(TEXT("The smaller return fits under a common lid"),
		Survey.MeasureConnectedRoom(Cells[0], Find, Tile))) { return false; }
	for (const FProcMeshSection& Level : Build(Cells[0], Tile))
	{
		TestTrue(TEXT("The recessed walk stays on the original plane"), !Level.ProcVertexBuffer.IsEmpty() &&
			!Level.ProcVertexBuffer.ContainsByPredicate([](const FProcMeshVertex& Vertex)
			{
				return !FMath::IsNearlyEqual(Vertex.Position.Z, -600., .01);
			}));
	}
	FTransform Mount = FTransform::Identity;
	bool bCeiling = false;
	TArray<uint16> Members;
	TestFalse(TEXT("No second light on the walk"), FindPocket(Cells[0], Find, Mount, bCeiling, Members));
	TestTrue(TEXT("The shared lid checks the walk for lamps"),
		FindPocket(Cells[1], Find, Mount, bCeiling, Members) && bCeiling && Members.Contains(0));
	Cells[1].Portals[0].Min.X = .2;
	TestFalse(TEXT("Disjoint returns stay separate"), FChamberSurvey().MeasureConnectedRoom(Cells[0], Find, Tile));
	Cells[1].Portals[0].Min.X = -5.;
	Cells[0].Patches[0].Slot = 1;
	TestFalse(TEXT("Only an unused foreign slot is allowed"), FChamberSurvey().MeasureConnectedRoom(Cells[0], Find, Tile));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcBankArchTest, "Mattekar.WorldStream.EarthTunnel.BankArch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcBankArchTest::RunTest(const FString&)
{
	using namespace AcDarkChamber;
	FAcEnvCell Cell;
	Cell.ShapeKey = 0x06260000;
	Cell.Surfaces = {0x080004E7u};
	FAcEnvCellPatch& Lintel = Cell.Patches.AddDefaulted_GetRef();
	Lintel.Normal = -FVector::UpVector;
	Lintel.Distance = -3.;
	constexpr double Half = 5. / 3.;
	Lintel.Outline = {{Half, -5.}, {Half, -4.5}, {-Half, -4.5}, {-Half, -5.}};
	FTile Tile;
	Tile.Gallery = EGallery::OchreBankedRoom;
	Tile.bPinnedPortals = true;
	const FVector Center(0., -500., 0.);
	Tile.Exits.Add(Center);
	AcNarrowPassage::FRun Run;
	const FVector Span(100. * Half, 0., 0.);
	Run.Ends[0] = {Center, Span, false};
	Run.Ends[1] = {Center - FVector(0., 500., 0.), Span, false};
	const TArray<FTransform> Charts{FTransform(-Center)};
	const TArray<FProcMeshSection> Hall = AcNarrowPassage::Build(Run, 0, Charts);
	const TArray<FProcMeshSection> Room = Build(Cell, Tile, Charts);
	if (!TestTrue(TEXT("Both sides built"), Hall.Num() == Room.Num() && !Room.IsEmpty())) { return false; }
	for (int32 Level = 0; Level < Room.Num(); ++Level)
	{
		int32 Matched = 0;
		for (const FProcMeshVertex& Vertex : Hall[Level].ProcVertexBuffer)
		{
			if (!FMath::IsNearlyEqual(Vertex.Position.Y, Center.Y, .01) || Vertex.Position.Z < 260.) { continue; }
			if (Room[Level].ProcVertexBuffer.ContainsByPredicate([&](const FProcMeshVertex& Other)
			{
				return Vertex.Position.Equals(Other.Position, .01);
			})) { ++Matched; }
		}
		TestTrue(TEXT("The lintel follows the arch through both shoulders"), Matched >= 9);
		TestTrue(TEXT("The back of the short throat stays on the return"),
			Room[Level].ProcVertexBuffer.ContainsByPredicate([](const FProcMeshVertex& Vertex)
			{
				return FMath::IsNearlyEqual(Vertex.Position.Y, -450., .01) && FMath::IsNearlyEqual(Vertex.Position.Z, 300., .01);
			}));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcRampLandingTest, "Mattekar.WorldStream.EarthTunnel.RampLanding",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcRampLandingTest::RunTest(const FString&)
{
	using namespace AcDarkChamber;
	FAcEnvCell Cells[2];
	const auto FindCell = [&](uint16 Id) -> const FAcEnvCell* { return Id < 2 ? &Cells[Id] : nullptr; };
	for (int32 I = 0; I < 2; ++I)
	{
		Cells[I].AcPos = FVector(0., I * 10., 0.);
		Cells[I].AcRot = FQuat::Identity;
		Cells[I].Surfaces = {OchreFloor};
		FAcEnvCellPortal& Link = Cells[I].Portals.AddDefaulted_GetRef();
		Link.bHasBounds = true;
		Link.OtherCell = 1 - I;
		Link.Min = FVector(-5., I ? -5. : 5., 0.);
		Link.Max = FVector(5., Link.Min.Y, 6.);
	}
	Cells[0].ShapeKey = 0x041D0000;
	FAcEnvCellPatch& Ramp = Cells[0].Patches.AddDefaulted_GetRef();
	Ramp.Normal = FVector(0., -.6, 1.).GetSafeNormal();
	Ramp.Distance = -3. * Ramp.Normal.Z;
	const double Top = 5. * Ramp.Normal.Z;
	const double Bottom = -8.6 * Ramp.Normal.Z;
	Ramp.Outline = {{-5., Top}, {-5., Bottom}, {5., Bottom}, {5., Top}};
	Cells[1].ShapeKey = 0x02760000;
	for (double X : {-5., 0.})
	{
		FAcEnvCellPatch& Flat = Cells[1].Patches.AddDefaulted_GetRef();
		Flat.Normal = FVector::UpVector;
		Flat.Outline = {{X, -5.}, {X + 5., -5.}, {X + 5., 5.}, {X, 5.}};
	}
	FChamberSurvey Survey;
	FTile Flight;
	FTile Landing;
	if (!TestTrue(TEXT("Split landing fits"), Survey.MeasureConnectedRoom(Cells[0], FindCell, Flight) &&
		Survey.MeasureConnectedRoom(Cells[1], FindCell, Landing))) { return false; }
	const TArray<FProcMeshSection> Grades = Build(Cells[0], Flight);
	const TArray<FProcMeshSection> Flats = Build(Cells[1], Landing);
	if (!TestTrue(TEXT("Both sides built"), Grades.Num() && Grades.Num() == Flats.Num())) { return false; }
	for (int32 Level = 0; Level < Grades.Num(); ++Level)
	{
		for (double X : {-500., 500.})
		{
			const FProcMeshVertex* Lip = Grades[Level].ProcVertexBuffer.FindByPredicate([X](const FProcMeshVertex& Vertex)
			{
				return Vertex.Position.Equals(FVector(X, -500., 0.), .01);
			});
			if (!TestNotNull(TEXT("Crest stays on collision"), Lip)) { return false; }
			TestTrue(TEXT("Grade rolls into the floor"), Lip->Normal.Y > .1 && Lip->Normal.Y < .4);
			TestTrue(TEXT("Shared stone and shading"), Flats[Level].ProcVertexBuffer.ContainsByPredicate([&](const FProcMeshVertex& Vertex)
			{
				return Vertex.Position.Equals(FVector(X, 500., 0.), .01) && Vertex.Normal.Equals(Lip->Normal, .001) &&
					Vertex.Color == Lip->Color;
			}));
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcShaftLightingTest, "Mattekar.WorldStream.EarthTunnel.ShaftLighting",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcShaftLightingTest::RunTest(const FString&)
{
	using namespace AcDarkChamber;
	FAcEnvCell Parts[2];
	for (int32 Index = 0; Index < 2; ++Index)
	{
		FAcEnvCell& Part = Parts[Index];
		// Visit the lid first, including in sorted cell order.
		Part.ShapeKey = 0x058C0001 - Index;
		Part.AcPos = FVector::ZeroVector;
		Part.AcRot = FQuat::Identity;
		Part.Surfaces = {0x0800017Cu};
		FAcEnvCellPortal& Portal = Part.Portals.AddDefaulted_GetRef();
		Portal.OtherCell = 1 - Index;
		Portal.bHasBounds = true;
		Portal.Min = FVector(-3.5, -3.5, 3.);
		Portal.Max = FVector(3.5, 3.5, 3.);
	}
	FAcEnvCellPortal& Door = Parts[1].Portals.AddDefaulted_GetRef();
	Door.OtherCell = 2;
	Door.bHasBounds = true;
	Door.Min = FVector(-4.5, -5. / 3., 0.);
	Door.Max = FVector(-4.5, 5. / 3., 3.);
	FAcEnvCellPatch& SideWall = Parts[1].Patches.AddDefaulted_GetRef();
	SideWall.Normal = -FVector::YAxisVector;
	SideWall.Distance = -4.5f;
	SideWall.Outline = {{-2., 0.}, {2., 0.}, {2., 3.}, {-2., 3.}};
	FAcEnvCellPatch& Wall = Parts[1].Patches.AddDefaulted_GetRef();
	Wall.Normal = -FVector::XAxisVector;
	Wall.Distance = -4.5f;
	Wall.Outline = {{-2., 0.}, {2., 0.}, {2., 3.}, {-2., 3.}};
	for (const double Side : {-1., 1.})
	{
		FAcEnvCellPatch& Pitch = Parts[0].Patches.AddDefaulted_GetRef();
		Pitch.Normal = FVector(.8 * Side, 0., -.6);
		Pitch.Distance = -5.1f;
		Pitch.Outline = {{-1., 1.}, {1., 1.}, {1., 3.}, {-1., 3.}};
	}
	FTile Tile;
	Tile.Gallery = EGallery::BankedRoom;
	Tile.bPinnedPortals = true;
	const auto Find = [&](uint16 Id) -> const FAcEnvCell* { return Id < 2 ? &Parts[Id] : nullptr; };
	for (int32 Index = 0; Index < 2; ++Index)
	{
		bool bCeiling = false;
		FTransform Mount = FTransform::Identity;
		TArray<uint16> Reach;
		if (!TestTrue(TEXT("Each surface has a vein"), FitBankedPocket(Parts[Index], Tile, Find, Mount, bCeiling, Reach)))
		{
			return false;
		}
		TestTrue(TEXT("Opposite sides of the well"), Index == 0 ? bCeiling && Mount.GetLocation().X < -200. :
			!bCeiling && Mount.GetLocation().X > 400.);
		TestTrue(TEXT("Both yield to retail lights across the opening"), Reach.Num() == 1 && Reach[0] == 1 - Index);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcShaftLandingTest, "Mattekar.WorldStream.EarthTunnel.ShaftLanding",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcShaftLandingTest::RunTest(const FString&)
{
	using namespace AcDarkChamber;
	// The open ring sits six metres above a second floor. Its sloped
	// ceiling ends at a short vertical collar under the upper walk.
	FAcEnvCell Parts[5];
	const uint32 Shapes[] = {0x05860000, 0x05850000, 0x05850001, 0x05850002, 0x058C0000};
	for (int32 Index = 0; Index < 5; ++Index)
	{
		FAcEnvCell& Part = Parts[Index];
		Part.ShapeKey = Shapes[Index];
		Part.AcPos = FVector(0., 0., Index == 0 ? -6. : Index == 4 ? 6. : 0.);
		Part.AcRot = FQuat::Identity;
		Part.Surfaces = {0x0800017Cu};
		if (Index > 0)
		{
			Part.Portals.AddDefaulted_GetRef().OtherCell = Index - 1;
			Parts[Index - 1].Portals.AddDefaulted_GetRef().OtherCell = Index;
		}
		FAcEnvCellPatch& Face = Part.Patches.AddDefaulted_GetRef();
		Face.Normal = -FVector::XAxisVector;
		Face.Distance = -4.5f;
		Face.Outline = {{-2., 0.}, {2., 0.}, {2., 3.}, {-2., 3.}};
	}
	FAcEnvCellPatch& Pitch = Parts[2].Patches[0];
	Pitch.Normal = FVector(.8, 0., -.6);
	Pitch.Distance = -5.1f;
	Pitch.Outline = {{-1., 1.}, {1., 1.}, {1., 3.}, {-1., 3.}};
	Parts[3].Patches[0].Outline = {{-2., 5.5}, {2., 5.5}, {2., 6.}, {-2., 6.}};
	FTile Tile;
	Tile.Gallery = EGallery::BankedRoom;
	Tile.bPinnedPortals = true;
	const auto Find = [&](uint16 Id) -> const FAcEnvCell* { return Id < 5 ? &Parts[Id] : nullptr; };
	for (int32 Index = 0; Index < 5; ++Index)
	{
		FTransform Mount = FTransform::Identity;
		bool bCeiling = false;
		TArray<uint16> Reach;
		const bool bOwns = FitBankedPocket(Parts[Index], Tile, Find, Mount, bCeiling, Reach);
		TestEqual(TEXT("Each walk and the pitch own light, the collar does not"), bOwns, Index != 3);
		if (!bOwns) { continue; }
		TestEqual(TEXT("Only the pitch lights from above"), bCeiling, Index == 2);
		TestTrue(TEXT("Retail light checks stop at the next walk"), Index == 0 || Index == 4 ? Reach.IsEmpty() :
			Reach.Num() == 2 && Reach.Contains(3) && Reach.Contains(3 - Index));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcShaftDoorTest, "Mattekar.WorldStream.EarthTunnel.ShaftDoor",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcShaftDoorTest::RunTest(const FString&)
{
	using namespace AcDarkChamber;
	FAcEnvCell Cells[2];
	for (int32 Index = 0; Index < 2; ++Index)
	{
		Cells[Index].ShapeKey = 0x058C0000 + Index * 2;
		FAcEnvCellPortal& Portal = Cells[Index].Portals.AddDefaulted_GetRef();
		Portal.OtherCell = 1 - Index;
		Portal.bHasBounds = true;
		Portal.Min = FVector(-5. / 3., 4.5, 0.);
		Portal.Max = FVector(5. / 3., 4.5, 3.);
	}
	FAcEnvCellPatch& Wall = Cells[0].Patches.AddDefaulted_GetRef();
	Wall.Normal = -FVector::YAxisVector;
	Wall.Distance = -4.5f;
	Wall.Outline = {{5. / 3., 0.}, {4.5, 0.}, {4.5, 3.}, {5. / 3., 3.}};
	FAcEnvCellPatch& Jamb = Cells[1].Patches.AddDefaulted_GetRef();
	Jamb.Normal = -FVector::XAxisVector;
	Jamb.Distance = -5.f / 3.f;
	Jamb.Outline = {{-5., 0.}, {-4.5, 0.}, {-4.5, 3.}, {-5., 3.}};
	FTile Tile;
	Tile.Gallery = EGallery::BankedRoom;
	Tile.bPinnedPortals = true;
	Tile.Exits.Add(FVector(0., -500., 0.));
	const TArray<FTransform> Charts{FTransform(FRotator(0., 180., 0.), FVector(0., -500., 0.))};
	const TArray<FProcMeshSection> Room = Build(Cells[0], Tile);
	const TArray<FProcMeshSection> Passage = Build(Cells[1], Tile, Charts);
	if (!TestTrue(TEXT("Both sides built"), Room.Num() && Room.Num() == Passage.Num())) { return false; }
	for (const FProcMeshSection& Level : Passage)
	{
		bool bFoot = false;
		bool bFlare = false;
		bool bArch = false;
		for (const FProcMeshVertex& V : Level.ProcVertexBuffer)
		{
			const FVector& P = V.Position;
			if (P.Z < 180. && !TestTrue(TEXT("Walking width clear"), P.X >= 166.65)) { return false; }
			bFoot |= P.Equals(FVector(500. / 3., -450., 0.), .01);
			if (!Room.Last().ProcVertexBuffer.ContainsByPredicate([&](const FProcMeshVertex& Other)
				{ return P.Equals(Other.Position, .01) && V.Normal.Equals(Other.Normal, .01); })) { continue; }
			bFlare |= P.Z > 90. && P.Z < 170. && P.X > 170. && P.Y < -455.;
			bArch |= P.Z > 250. && P.Z < 290. && P.X < 150.;
		}
		TestTrue(TEXT("Threshold pinned"), bFoot);
		TestTrue(TEXT("Jamb shares a rounded edge with the wall"), bFlare);
		TestTrue(TEXT("Arch reaches the room across detail levels"), bArch);
	}

	// The well's wall turns away at the jamb instead of continuing
	// across the doorway plane. Keep the normal continuous at that turn.
	Wall.Normal = FVector(-.6, -.8, 0.);
	Wall.Distance = -4.6f;
	const double Start = .8 * (5. / 3.) - .6 * 4.5;
	Wall.Outline = {{Start, 0.}, {Start + 1.6, 0.}, {Start + 1.6, 3.}, {Start, 3.}};
	Tile.Gallery = EGallery::OchreBankedRoom;
	for (const uint32 Shape : {0x061C0000u, 0x061D0000u})
	{
		Cells[0].ShapeKey = Shape;
		Cells[1].ShapeKey = Shape + 1;
		const TArray<FProcMeshSection> Facets = Build(Cells[0], Tile);
		const TArray<FProcMeshSection> Return = Build(Cells[1], Tile, Charts);
		if (!TestTrue(TEXT("Both well pieces built"), !Facets.IsEmpty() && !Return.IsEmpty())) { return false; }
		TestTrue(TEXT("Angled bank and passage share a flared jamb"), Return[0].ProcVertexBuffer.ContainsByPredicate(
			[&](const FProcMeshVertex& V)
			{
				if (V.Position.Z < 90. || V.Position.Z > 170. || V.Position.X <= 170.) { return false; }
				return Facets.Last().ProcVertexBuffer.ContainsByPredicate([&](const FProcMeshVertex& Other)
				{
					return V.Position.Equals(Other.Position, .01) && V.Normal.Equals(Other.Normal, .001) &&
						V.UV0.Equals(Other.UV0, .001);
				});
			}));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcShaftCrownTest, "Mattekar.WorldStream.EarthTunnel.ShaftCrown",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcShaftCrownTest::RunTest(const FString&)
{
	using namespace AcDarkChamber;
	FAcEnvCell Cells[2];
	for (int32 Index = 0; Index < 2; ++Index)
	{
		FAcEnvCell& Cell = Cells[Index];
		Cell.ShapeKey = 0x058C0000 + Index;
		Cell.AcRot = FQuat::Identity;
		Cell.AcPos = FVector::ZeroVector;
		Cell.Surfaces = {0x0800017Cu};
		FAcEnvCellPortal& Portal = Cell.Portals.AddDefaulted_GetRef();
		Portal.OtherCell = 1 - Index;
		Portal.bHasBounds = true;
		Portal.Min = FVector(-3.5, -3.5, 3.002);
		Portal.Max = FVector(3.5, 3.5, 3.002);
	}
	FAcEnvCellPatch& Shelf = Cells[0].Patches.AddDefaulted_GetRef();
	Shelf.Normal = -FVector::UpVector;
	Shelf.Distance = -3.002f;
	Shelf.Outline = {{3.5, -3.5}, {4.5, -3.5}, {4.5, 3.5}, {3.5, 3.5}};
	FAcEnvCellPatch& Wall = Cells[1].Patches.AddDefaulted_GetRef();
	Wall.Normal = -FVector::XAxisVector;
	Wall.Distance = -3.5;
	Wall.Outline = {{-3.5, 3.002}, {3.5, 3.002}, {3.5, 3.85}, {-3.5, 3.85}};
	FAcEnvCellPatch& Pitch = Cells[1].Patches.AddDefaulted_GetRef();
	Pitch.Normal = FVector(-.8, 0., -.6);
	Pitch.Distance = -5.11f;
	Pitch.Outline = {{-3.5, .98}, {3.5, .98}, {2., 2.98}, {-2., 2.98}};
	const auto Find = [&](uint16 Id) -> const FAcEnvCell* { return Id < 2 ? &Cells[Id] : nullptr; };
	FChamberSurvey Survey;
	FTile Base, Top;
	if (!TestTrue(TEXT("Connected shaft"), Survey.MeasureConnectedRoom(Cells[0], Find, Base) &&
		Survey.MeasureConnectedRoom(Cells[1], Find, Top))) { return false; }
	const TArray<FProcMeshSection> Lower = Build(Cells[0], Base);
	const TArray<FProcMeshSection> Upper = Build(Cells[1], Top);
	if (!TestTrue(TEXT("Both meshes"), Lower.Num() && Lower.Num() == Upper.Num())) { return false; }
	for (const FProcMeshSection& Level : Upper)
	{
		// UV1 retains the original elevation after the stone has moved.
		const FProcMeshVertex* Lip = Level.ProcVertexBuffer.FindByPredicate([](const FProcMeshVertex& V)
		{
			return FMath::Abs(V.UV1.X - 3.002) < .0001 && V.Position.X < 349. && V.Normal.Z < -.5;
		});
		if (!TestNotNull(TEXT("Fractional soffit rolls into the wall"), Lip)) { return false; }
		const FProcMeshVertex* Match = Lower.Last().ProcVertexBuffer.FindByPredicate(
			[&](const FProcMeshVertex& V) { return V.Position.Equals(Lip->Position, .01); });
		if (!TestNotNull(TEXT("Closed rim across detail levels"), Match)) { return false; }
		TestTrue(TEXT("Shared rim normal"), Match->Normal.Equals(Lip->Normal, .001));
		TestTrue(TEXT("Continuous rim projection"), Match->UV0.Equals(Lip->UV0, .001) && Match->Color.R == Lip->Color.R);
		TestTrue(TEXT("Pitch turns gradually and retains texture area"), Level.ProcVertexBuffer.ContainsByPredicate(
			[&](const FProcMeshVertex& V)
			{
				return FMath::Abs(V.UV1.X - 3.85) < .0001 && V.Normal.Z < -.2 && V.Normal.Z > -.5 &&
					FMath::Abs(V.Position.Y - Lip->Position.Y) < 10. &&
					V.Color.R == 0 && FVector2D::Distance(V.UV0, Lip->UV0) > .4;
			}));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcShaftCollarTest, "Mattekar.WorldStream.EarthTunnel.ShaftCollar",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcShaftCollarTest::RunTest(const FString&)
{
	using namespace AcDarkChamber;
	FAcEnvCell Slope, Collar;
	Slope.ShapeKey = 0x05850001;
	Collar.ShapeKey = 0x05850002;
	for (FAcEnvCell* Cell : {&Slope, &Collar})
	{
		FAcEnvCellPortal& Rim = Cell->Portals.AddDefaulted_GetRef();
		Rim.bHasBounds = true;
		Rim.Min = FVector(-2.5, -2.5, 5.5);
		Rim.Max = FVector(2.5, 2.5004, 5.5);
	}
	FAcEnvCellPortal& Base = Slope.Portals.AddDefaulted_GetRef();
	Base.bHasBounds = true;
	Base.Min = FVector(-3.74, -3.74, 3.);
	Base.Max = FVector(3.74, 3.74, 3.);
	for (double End : {-2.5004, 2.5})
	{
		FAcEnvCellPatch& Pitch = Slope.Patches.AddDefaulted_GetRef();
		Pitch.Normal = FVector(-.8, 0., -.6);
		Pitch.Distance = -5.3f;
		Pitch.Outline = {{0., .8375}, {End, .8375}, {End, 2.9}, {0., 2.9}};
	}
	FAcEnvCellPatch& Wall = Collar.Patches.AddDefaulted_GetRef();
	Wall.Normal = -FVector::XAxisVector;
	Wall.Distance = -2.5f;
	Wall.Outline = {{-2.5004, 5.5}, {2.5, 5.5}, {2.5, 6.}, {-2.5004, 6.}};
	FTile Tile;
	Tile.Gallery = EGallery::BankedRoom;
	Tile.bPinnedPortals = true;
	Tile.Ledges.Add({FVector(250., 0., 600.), -FVector::XAxisVector, 250., false});
	const TArray<FProcMeshSection> Lower = Build(Slope, Tile);
	const TArray<FProcMeshSection> Upper = Build(Collar, Tile);
	if (!TestTrue(TEXT("Both surfaces built"), Lower.Num() && Lower.Num() == Upper.Num())) { return false; }
	for (const FProcMeshSection& Level : Upper)
	{
		int32 Samples = 0;
		for (const FProcMeshVertex& V : Level.ProcVertexBuffer)
		{
			if (FMath::Abs(V.UV1.X - 5.5) > .0001) { continue; }
			++Samples;
			const bool bShared = Lower.Last().ProcVertexBuffer.ContainsByPredicate([&](const FProcMeshVertex& Other)
			{
				return Other.Position.Equals(V.Position, .01) && Other.Normal.Equals(V.Normal, .001) &&
					Other.UV0.Equals(V.UV0, .001) && Other.Color.R == V.Color.R;
			});
			if (!TestTrue(TEXT("The rolled lip meets both slope halves across detail levels"), bShared)) { return false; }
		}
		TestTrue(TEXT("Sampled the whole edge"), Samples > 10);
		TestTrue(TEXT("Upper rim stays close to walking height"), Level.ProcVertexBuffer.ContainsByPredicate(
			[](const FProcMeshVertex& V)
			{
				return FMath::Abs(V.Position.Y) < .1 && V.Position.Z >= 595.5 && V.Position.Z <= 600. &&
					V.Position.X >= 242. && V.Position.X < 250.;
			}));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcChamberLedgeTest, "Mattekar.WorldStream.EarthTunnel.ExposedLedge",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcChamberLedgeTest::RunTest(const FString&)
{
	using namespace AcDarkChamber;
	FAcEnvCell Landing;
	Landing.ShapeKey = 0x00650000;
	Landing.Surfaces = {OchreFloor};
	FAcEnvCellPatch& Floor = Landing.Patches.AddDefaulted_GetRef();
	Floor.Normal = FVector::UpVector;
	Floor.Distance = 0.;
	Floor.Outline = {{-5., -5.}, {5., -5.}, {5., 5.}, {-5., 5.}};
	FAcEnvCell Drop;
	Drop.ShapeKey = 0x00D80000;
	Drop.Surfaces = {OchreWall};
	FAcEnvCellPatch& Wall = Drop.Patches.AddDefaulted_GetRef();
	Wall.Normal = FVector::XAxisVector;
	Wall.Distance = -5.;
	Wall.Outline = {{-5., 0.}, {5., 0.}, {5., 6.}, {-5., 6.}};
	FTile Tile;
	Tile.Gallery = EGallery::OchreBankedRoom;
	Tile.bPinnedPortals = true;
	Tile.Ledges.Add({FVector(500., 0., 0.), FVector::XAxisVector, 500., false});
	const TArray<FProcMeshSection> Treads = Build(Landing, Tile);
	const FVector Offset(1000., 0., -600.);
	Tile.Frame.SetTranslation(Offset);
	const TArray<FProcMeshSection> Banks = Build(Drop, Tile);
	if (!TestTrue(TEXT("Built both sides"), Treads.Num() && Treads.Num() == Banks.Num())) { return false; }
	for (int32 I = 0; I < Treads.Num(); ++I)
	{
		const FProcMeshVertex* Tip = Treads[I].ProcVertexBuffer.FindByPredicate([](const FProcMeshVertex& Vertex)
		{
			return Vertex.Position.X > 500. && FMath::Abs(Vertex.Position.Y) < .1;
		});
		if (!TestNotNull(TEXT("The lip projects over the drop"), Tip)) { return false; }
		TestTrue(TEXT("Keep the rim close to collision"), Tip->Position.Z < 0. && Tip->Position.Z >= -4.5);
		TestTrue(TEXT("Shared position and normal at the turn"), Banks[I].ProcVertexBuffer.ContainsByPredicate([&](const FProcMeshVertex& Other)
		{
			return (Other.Position + Offset).Equals(Tip->Position, .01) && Other.Normal.Equals(Tip->Normal, .001);
		}));
		TestFalse(TEXT("Leave the interior walk flat"), Treads[I].ProcVertexBuffer.ContainsByPredicate([](const FProcMeshVertex& Vertex)
		{
			return Vertex.Position.X < 450. && FMath::Abs(Vertex.Position.Z) > .001;
		}));
	}
	return true;
}

#endif
