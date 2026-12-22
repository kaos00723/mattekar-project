#include "AcDarkChamber.h"

#include "AcEnvCellPatch.h"
#include "AcWorldStreamerTypes.h"
#include "Misc/AutomationTest.h"
#include "ProceduralMeshComponent.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcBankOutcropTest, "Mattekar.WorldStream.EarthTunnel.BankOutcrop",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcBankOutcropTest::RunTest(const FString&)
{
	using namespace AcDarkChamber;
	FAcEnvCell Cells[4];
	const auto FindCell = [&](uint16 Id) -> const FAcEnvCell* { return &Cells[Id]; };
	TMap<uint16, FTile> Tiles;
	const TArray<uint16> Members{0, 1, 2, 3};
	for (const uint16 Id : Members)
	{
		FTile& Tile = Tiles.Add(Id);
		Tile.Gallery = EGallery::BankedRoom;
		const FRotator Turn(0., 90. * Id, 0.);
		Tile.Frame = FTransform(Turn, Turn.RotateVector(FVector(-500., -500., 0.)));
		Cells[Id].Surfaces = {FloorSurface};
		FAcEnvCellPatch& Face = Cells[Id].Patches.AddDefaulted_GetRef();
		Face.Slot = 0;
		Face.Normal = FVector(-.6, .6, 1.).GetSafeNormal();
		Face.Distance = -3. * Face.Normal.Z;
		const FVector Along = AcEnvCellPatch::Along(Face.Normal);
		const FVector Up = FVector::CrossProduct(Face.Normal, Along);
		for (const FVector& Point : {FVector(0., -5., 0.), FVector(5., -5., 3.), FVector(5., 0., 0.)})
		{
			Face.Outline.Emplace(Point | Along, Point | Up);
		}
	}
	FindBankOutcrops(MakeArrayView(Members).Left(3), FindCell, Tiles);
	TestTrue(TEXT("An open fan keeps the original slopes"), Tiles[0].Outcrops.IsEmpty());
	FindBankOutcrops(Members, FindCell, Tiles);
	TMap<FIntVector, FVector> Normals;
	int32 Matches = 0;
	double Lowest = 0.;
	double Highest = 0.;
	bool bFlatFoot = true;
	bool bSharedRim = true;
	for (const uint16 Id : Members)
	{
		const FTile& Tile = Tiles[Id];
		if (!TestEqual(TEXT("One face per quarter"), Tile.Outcrops.Num(), 1)) { return false; }
		const TArray<FProcMeshSection> Levels = BuildBankedRoom(Cells[Id], Tile, {});
		for (const FProcMeshVertex& Vertex : Levels[Id % 3].ProcVertexBuffer)
		{
			const FVector P = Tile.Frame.TransformPosition(Vertex.Position);
			const double Retail = 300. - .6 * (FMath::Abs(P.X) + FMath::Abs(P.Y));
			Lowest = FMath::Min(Lowest, P.Z - Retail);
			Highest = FMath::Max(Highest, P.Z - Retail);
			if (Retail < .01)
			{
				bFlatFoot &= FMath::Abs(P.Z) < .01;
			}
			if (FMath::Min(FMath::Abs(P.X), FMath::Abs(P.Y)) < .01)
			{
				const FIntVector Key(P.GridSnap(.01) * 100.);
				const FVector Normal = Tile.Frame.TransformVectorNoScale(Vertex.Normal);
				if (const FVector* Previous = Normals.Find(Key))
				{
					++Matches;
					bSharedRim &= Previous->Equals(Normal, .001);
				}
				Normals.Add(Key, Normal);
			}
		}
	}
	TestTrue(TEXT("The foot stays on the floor"), bFlatFoot);
	TestTrue(TEXT("Turned faces share ridge normals across detail levels"), Matches > 60 && bSharedRim);
	TestTrue(TEXT("Ridges soften within the walking tolerance"), Lowest < -3. && Lowest >= -7.01);
	TestTrue(TEXT("Stone relief stays close to collision"), Highest > 4. && Highest <= 11.01);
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
	Cells[2].ShapeKey = 0x028B0001;
	TestFalse(TEXT("A foreign ceiling alone cannot support a mineral doorway"),
		FChamberSurvey().MeasureConnectedRoom(Cells[2], FindCell, Tile));
	const FAcEnvCell OriginalCap = Cells[6];
	Cells[6].ShapeKey = 0x02930000;
	Cells[6].Surfaces[0] = 0x0800018Au;
	Cells[6].Patches[0] = Cells[2].Patches[1];
	Cells[6].Patches[0].Slot = 0;
	FChamberSurvey Tall;
	TestTrue(TEXT("A stone course above the arch supports a mineral doorway"),
		Tall.MeasureConnectedRoom(Cells[2], FindCell, Tile) && Tile.bIronBank);
	TestEqual(TEXT("The iron neighbours leave only the upper join"), Tile.CharcoalJoins.Num(), 1);
	TestTrue(TEXT("The upper wall keeps its own finish"),
		Tall.MeasureConnectedRoom(Cells[6], FindCell, Tile) && !Tile.bIronBank);
	Cells[1].Surfaces[1] = 0x0800017Bu;
	FAcEnvCellPatch& Slope = Cells[2].Patches.AddDefaulted_GetRef();
	Slope.Slot = 0;
	Slope.Normal = FVector(3., 0., 5.).GetSafeNormal();
	Slope.Distance = 0.;
	const double Rise = FMath::Sqrt(34.);
	Slope.Outline = {{-5., 0.}, {5., 0.}, {5., Rise}, {-5., Rise}};
	if (TestTrue(TEXT("A charcoal side joins the turned doorway"),
		FChamberSurvey().MeasureConnectedRoom(Cells[2], FindCell, Tile)))
	{
		bool bTop = false;
		bool bSide = false;
		bool bOre = false;
		bool bSlopeJoin = false;
		bool bWallJoin = false;
		for (const FProcMeshSection& Section : Build(Cells[2], Tile))
		{
			for (const FProcMeshVertex& Vertex : Section.ProcVertexBuffer)
			{
				bTop |= Vertex.Position.Z > 599. && Vertex.Color.B == 0;
				bSide |= Vertex.Position.Z < 400. && Vertex.Position.Y > 499. && Vertex.Color.B == 0;
				bOre |= Vertex.Position.Z > 290. && Vertex.Color.B == 255;
				if (Vertex.Color.G == 18 && Vertex.Normal.Z > .3 && Vertex.Normal.Z < .7)
				{
					bSlopeJoin |= Vertex.Color.R == 0;
					bWallJoin |= Vertex.Color.R == 255;
				}
			}
		}
		TestTrue(TEXT("Ore fades at both joins and stays inside the arch"), bTop && bSide && bOre);
		TestTrue(TEXT("Slope and wall share a shaded crest across distinct projections"), bSlopeJoin && bWallJoin);
	}
	Cells[2].Patches.Pop();
	Cells[1].Surfaces[1] = 0x0800024Bu;
	Cells[2].ShapeKey = 0x02970000;
	TestFalse(TEXT("A charcoal wall alone cannot finish a regular bank"),
		FChamberSurvey().MeasureConnectedRoom(Cells[2], FindCell, Tile));
	Cells[6].ShapeKey = 0x02840000;
	Cells[6].Surfaces[0] = 0x080003CEu;
	FChamberSurvey Ice;
	TestTrue(TEXT("A mineral bank can stop at a vertical ice wall"),
		Ice.MeasureConnectedRoom(Cells[2], FindCell, Tile) && Tile.bIronBank && Tile.bPinnedPortals);
	TestFalse(TEXT("The ice course stays outside the Earthen fit"),
		Ice.MeasureConnectedRoom(Cells[6], FindCell, Tile));
	Cells[6].Patches[0].Normal = -FVector::UpVector;
	TestFalse(TEXT("An ice lid is not a vertical return"),
		FChamberSurvey().MeasureConnectedRoom(Cells[2], FindCell, Tile));
	Cells[6].Patches[0].Normal = FVector::XAxisVector;
	Cells[6].Portals.Reset();
	TestFalse(TEXT("The ice wall must connect back to this bank"),
		FChamberSurvey().MeasureConnectedRoom(Cells[2], FindCell, Tile));
	Cells[6] = OriginalCap;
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

#endif
