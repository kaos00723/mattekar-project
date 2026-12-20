#include "AcDarkChamber.h"

#include "AcWorldStreamerTypes.h"
#include "Misc/AutomationTest.h"
#include "ProceduralMeshComponent.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcDeepGalleryTest, "Mattekar.WorldStream.EarthTunnel.Chamber.DeepGallery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcDeepGalleryTest::RunTest(const FString&)
{
	using namespace AcDarkChamber;
	// A narrow trench below a 6 x 3 walk. Four empty bays join the
	// trench to the roof. Neither doorway belongs to a walkable neighbour.
	TMap<FIntVector, uint16> Ids;
	TMap<uint32, FAcEnvCell> Cells;
	for (int32 Z = 0; Z < 4; ++Z)
	{
		for (int32 Y = 0; Y < 3; ++Y)
		{
			for (int32 X = 0; X < 6; ++X)
			{
				if (Z < 2 && (Y != 1 || X == 0 || X == 5)) { continue; }
				const uint16 Id = 0x100 + Ids.Num();
				Ids.Add(FIntVector(X, Y, Z), Id);
				FAcEnvCell& Part = Cells.Add(Id);
				Part.AcPos = FVector(10. * X, 10. * Y, 6. * Z);
				Part.AcRot = FQuat::Identity;
			}
		}
	}
	const auto Link = [](FAcEnvCell& Cell, uint16 Other, const FVector& Min, const FVector& Max)
	{
		FAcEnvCellPortal& Portal = Cell.Portals.AddDefaulted_GetRef();
		Portal.OtherCell = Other;
		Portal.bHasBounds = true;
		Portal.Min = Min;
		Portal.Max = Max;
	};
	Cells.Add(0x200);
	Cells.Add(0x202);
	for (const TPair<FIntVector, uint16>& Pair : Ids)
	{
		FAcEnvCell& Cell = Cells.FindChecked(Pair.Value);
		const FIntVector Key = Pair.Key;
		const uint16 Below = Ids.FindRef(Key - FIntVector(0, 0, 1));
		const uint16 Above = Ids.FindRef(Key + FIntVector(0, 0, 1));
		const FVector Half(5., 5., 0.);
		const FVector Rise(0., 0., Above ? 6. : 4.);
		if (Below) { Link(Cell, Below, -Half, Half); }
		if (Above) { Link(Cell, Above, Rise - Half, Rise + Half); }
		if (!Below || !Above)
		{
			FAcEnvCellPatch& Plane = Cell.Patches.AddDefaulted_GetRef();
			Plane.Slot = Cell.Surfaces.Add(Below ? OchreRoof : OchreFloor);
			Plane.Normal = Below ? -FVector::UpVector : FVector::UpVector;
			Plane.Distance = Below ? -4. : 0.;
			Plane.Outline = {{-5., -5.}, {5., -5.}, {5., 5.}, {-5., 5.}};
		}
		for (const FIntVector Step : {FIntVector(1, 0, 0), FIntVector(-1, 0, 0), FIntVector(0, 1, 0), FIntVector(0, -1, 0)})
		{
			const FVector Side(Step.X * 5., Step.Y * 5., 0.);
			const FVector Span = Half - Side.GetAbs();
			if (const uint16 Next = Ids.FindRef(Key + Step))
			{
				Link(Cell, Next, Side - Span, Side + Span + Rise);
				continue;
			}
			FAcEnvCellPatch& Wall = Cell.Patches.AddDefaulted_GetRef();
			Wall.Slot = Cell.Surfaces.Add(Below ? OchreUpperWall : OchreWall);
			Wall.Normal = -Side / 5.;
			Wall.Distance = -5.;
			if (!Below && Key.Y == 1 && Step.X == 1)
			{
				constexpr double Edge = 5. / 3.;
				const uint16 Outside = 0x200 + Key.Z;
				FAcEnvCell& Next = Cells.FindChecked(Outside);
				Next.AcPos = Cell.AcPos + 2. * Side;
				Next.AcRot = FQuat::Identity;
				Link(Cell, Outside, FVector(5., -Edge, 0.), FVector(5., Edge, 3.));
				Link(Next, Pair.Value, FVector(-5., -Edge, 0.), FVector(-5., Edge, 3.));
				Wall.Outline = {{-5., 0.}, {-Edge, 0.}, {-Edge, 3.}, {Edge, 3.}, {Edge, 0.}, {5., 0.}, {5., 6.}, {-5., 6.}};
			}
			else { Wall.Outline = {{-5., 0.}, {5., 0.}, {5., Rise.Z}, {-5., Rise.Z}}; }
		}
		if (Cell.Patches.IsEmpty()) { Cell.ShapeKey = 0x006B0000; }
		if (!Above && Cell.Patches.Num() == 2) { Cell.ShapeKey = 0x00D90000; }
		if (!Above && Cell.Patches.Num() == 3) { Cell.ShapeKey = 0x00950000; }
	}
	const auto Find = [&](uint32 Id) -> const FAcEnvCell* { return Cells.Find(Id); };
	const uint16 Middle = Ids.FindChecked(FIntVector(1, 1, 1));
	const uint16 Corner = Ids.FindChecked(FIntVector(0, 0, 2));
	const uint16 Void = Ids.FindChecked(FIntVector(1, 1, 2));
	const uint16 Pool = Ids.FindChecked(FIntVector(1, 1, 0));
	FAcScenePlacement& Water = Cells[Pool].Statics.AddDefaulted_GetRef();
	Water.ModelId = 0x0100404C;
	Water.AcPos = Cells[Pool].AcPos + FVector(0., 0., .3);
	TMap<uint32, FTile> Tiles;
	MeasureGallery(Middle, Find, Tiles);
	if (!TestEqual(TEXT("only solid bays are replaced"), Tiles.Num(), Ids.Num() - 4)) { return false; }
	TestFalse(TEXT("drop stays open"), Tiles.Contains(Void));
	TestTrue(TEXT("the water plane selects the flooded finish"), Tiles.FindChecked(Pool).bFlooded);
	TestFalse(TEXT("the adjacent dry floor stays dry"), Tiles.FindChecked(Ids.FindChecked(FIntVector(2, 1, 0))).bFlooded);
	TestEqual(TEXT("upper walk height"), Tiles.FindChecked(Corner).Frame.GetTranslation().Z, 1200.);
	TestEqual(TEXT("roof clears the upper walk"), Tiles.FindChecked(Corner).RoofHeight(), 2200.);
	FChamberSurvey Survey;
	TArray<uint16> Members;
	FTransform Mount = FTransform::Identity;
	bool bCeiling = false;
	const uint16 Cap = Ids.FindChecked(FIntVector(0, 0, 3));
	const FTile& OverWater = Tiles.FindChecked(Ids.FindChecked(FIntVector(1, 1, 3)));
	TestTrue(TEXT("the lid sees water through the open shaft"),
		OverWater.ReflectedPools.Contains(Tiles.FindChecked(Pool).Frame.GetTranslation()));
	TestTrue(TEXT("reflections spill above the walk"), Tiles.FindChecked(Cap).UsesPoolLight());
	TestFalse(TEXT("a distant dry lid stays dry"), Tiles.FindChecked(Ids.FindChecked(FIntVector(5, 1, 3))).UsesPoolLight());
	TestTrue(TEXT("upper corner wall owns the mineral and checks the walk below"),
		FindPocket(Cells[Cap], Find, Mount, bCeiling, Members, &Survey) && !bCeiling && Members.Contains(Corner));
	TestFalse(TEXT("no duplicate mineral below the cap"), FindPocket(Cells[Corner], Find, Mount, bCeiling, Members, &Survey));
	const uint16 Lid = Ids.FindChecked(FIntVector(2, 0, 3));
	Members.Reset();
	TestTrue(TEXT("one seam above the long bank"), FindPocket(Cells[Lid], Find, Mount, bCeiling, Members, &Survey) &&
		bCeiling && Members.Contains(Ids.FindChecked(FIntVector(2, 0, 2))));
	Members.Reset();
	TestTrue(TEXT("a low wall light bridges the longer gap"),
		FindPocket(Cells[Ids.FindChecked(FIntVector(4, 0, 2))], Find, Mount, bCeiling, Members, &Survey) &&
		!bCeiling && Mount.GetTranslation().Z < 300.);
	Members.Reset();
	TestTrue(TEXT("the single bay between two high lights gets a low seam"),
		FindPocket(Cells[Ids.FindChecked(FIntVector(1, 0, 2))], Find, Mount, bCeiling, Members, &Survey) &&
		!bCeiling && Members.Contains(Ids.FindChecked(FIntVector(1, 0, 3))));
	const TArray<FProcMeshSection> Roof = Build(Cells[Ids.FindChecked(FIntVector(1, 1, 3))], OverWater);
	if (!TestFalse(TEXT("built the vault over open water"), Roof.IsEmpty())) { return false; }
	for (const FProcMeshSection& Level : Roof)
	{
		TestTrue(TEXT("the arch crosses the retail ceiling and preserves relief"),
			Level.ProcVertexBuffer.ContainsByPredicate([](const FProcMeshVertex& Vertex) { return Vertex.Position.Z > 405.; }) &&
			Level.ProcVertexBuffer.ContainsByPredicate([](const FProcMeshVertex& Vertex) { return Vertex.Position.Z < 390.; }));
	}
	Tiles.Reset();
	Cells[Void].Portals.Pop();
	MeasureGallery(Middle, Find, Tiles);
	TestTrue(TEXT("a broken return leaves the entire gallery native"), Tiles.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcGalleryArchTest, "Mattekar.WorldStream.EarthTunnel.Chamber.GalleryArch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcGalleryArchTest::RunTest(const FString&)
{
	using namespace AcDarkChamber;
	// A high bay beside the hanging block and one above a balcony
	// both have four metres of wall between the upper sill and lid.
	for (const bool bDropped : {false, true})
	{
		FTile Bay;
		Bay.bDroppedCenter = bDropped;
		Bay.Gallery = bDropped ? EGallery::None : EGallery::Tiered;
		const double Sill = bDropped ? 600. : 1200.;
		Bay.Frame.SetTranslation(FVector(1000., 0., Sill));
		if (!bDropped)
		{
			Bay.Panels.Add(FPanel{FVector(1500., 0., Sill), -FVector::XAxisVector, 400.});
		}
		FAcEnvCell Cell;
		FAcEnvCellPatch& Lid = Cell.Patches.AddDefaulted_GetRef();
		Lid.Slot = Cell.Surfaces.Add(OchreRoof);
		Lid.Normal = -FVector::UpVector;
		Lid.Distance = -4.;
		Lid.Outline = {{-5., -5.}, {5., -5.}, {5., 5.}, {-5., 5.}};
		const TArray<FProcMeshSection> Roof = Build(Cell, Bay);
		if (!TestFalse(TEXT("Built the upper bay"), Roof.IsEmpty())) { return false; }
		for (const FProcMeshSection& Level : Roof)
		{
			TestTrue(TEXT("The vault rises toward the original plane between shoulders"),
				Level.ProcVertexBuffer.ContainsByPredicate([](const FProcMeshVertex& Vertex)
					{ return FMath::Abs(Vertex.Position.X) < 250. && Vertex.Position.Z > 380.; }));
			TestTrue(TEXT("The outer shoulder keeps its depth"),
				Level.ProcVertexBuffer.ContainsByPredicate([](const FProcMeshVertex& Vertex)
					{ return Vertex.Position.X > 350. && Vertex.Position.Z < 330.; }));
		}
		if (!bDropped)
		{
			Bay.Panels[0].bDoor = true;
			const FVector Head = Bay.LocalSeat(FVector(1500., 0., Sill + 300.));
			const FVector Crown = Bay.LocalSeat(FVector(1500., 0., Sill + 400.));
			TestTrue(TEXT("Leave the high opening clear and keep rock above it"),
				Head.Z > 275. && Crown.Z - Head.Z > 50.);
		}
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
