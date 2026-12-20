#include "AcDarkChamber.h"

#include "AcDungeonGeneration.h"
#include "Misc/AutomationTest.h"
#include "ProceduralMeshComponent.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcChamberFixturesTest, "Mattekar.WorldStream.EarthTunnel.Chamber.WallFixtures",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcChamberFixturesTest::RunTest(const FString&)
{
	using namespace AcDarkChamber;
	AcDungeonGeneration::FBlockSnapshot Block;
	FAcEnvCell Cell;
	Cell.AcPos = FVector(70., -70., 0.);
	Cell.AcRot = FRotator(0., -90., 0.).Quaternion();
	FAcEnvCellPatch& Wall = Cell.Patches.AddDefaulted_GetRef();
	Wall.Slot = Cell.Surfaces.Add(OchreWall);
	Wall.Normal = FVector::XAxisVector;
	Wall.Distance = -5.;
	Wall.Outline = {{-5., 6.}, {-5., 0.}, {-1.67, 0.}, {-1.67, 3.}};
	const auto Place = [&](uint32 Model, const FVector& Local)
	{
		FAcScenePlacement& Static = Cell.Statics.AddDefaulted_GetRef();
		Static.ModelId = Model;
		Static.AcPos = Cell.AcPos + Cell.AcRot.RotateVector(Local);
	};
	Place(0x0200026E, {-4.82, -2.1, 1.76});
	Place(0x020001BD, {-4.89, -4.9, 3.1});
	Place(0x0200026E, {-4.82, 0., 1.76}); // In the opening.
	Place(0x020001BD, {-2., -2., 2.}); // Away from the wall.
	Place(0x02000360, {-4.9, -3., 1.}); // Bare light.
	FAcEnvCellPortal& Edge = Cell.Portals.AddDefaulted_GetRef();
	Edge.bHasBounds = true;
	Edge.OtherCell = 0x101;
	Edge.Min = FVector(-5., -5., 0.);
	Edge.Max = FVector(5., -5., 6.);
	FAcEnvCell Neighbor;
	Neighbor.AcPos = Cell.AcPos + FVector(-10., 0., 0.);
	Block.Cells.Emplace(0x100, Cell);
	Block.Cells.Emplace(0x101, Neighbor);
	Block.Index();
	TMap<uint32, FTile> Tiles;
	FTile& North = Tiles.Add(0x100);
	North.Frame = FTransform(Cell.AcRot.Inverse(), FVector(0., -1000., 0.));
	North.OpenSides = 2;
	Tiles.Add(0x101).Frame.SetTranslation(FVector(-1000., -1000., 0.));
	FitWallFixtures(Block, Tiles);
	const FTile& Fitted = Tiles.FindChecked(0x100);
	const FTile& Next = Tiles.FindChecked(0x101);
	if (!TestEqual(TEXT("Only the wall torch and lantern have backing"), Fitted.WallFixtures.Num(), 2) ||
		!TestEqual(TEXT("Only the lantern overlaps the return"), Next.WallFixtures.Num(), 1)) { return false; }
	TestTrue(TEXT("Rotated return sees the same mount"),
		Next.WallFixtures[0].Plate.Equals(Fitted.WallFixtures[1].Plate, .01) &&
		Next.WallFixtures[0].Normal.Equals(Fitted.WallFixtures[1].Normal, .001));
	const TArray<FProcMeshSection> Levels = Build(Cell, Fitted);
	if (!TestFalse(TEXT("Built the torch wall"), Levels.IsEmpty())) { return false; }
	for (const FProcMeshSection& Level : Levels)
	{
		TestTrue(TEXT("Keep the bracket on the retail wall"),
			Level.ProcVertexBuffer.ContainsByPredicate([](const FProcMeshVertex& Vertex)
			{
				const FVector& Point = Vertex.Position;
				return FMath::Abs(Point.Y - 210.) < 26. && FMath::Abs(Point.Z - 176.) < 30. &&
					FMath::Abs(Point.X + 500.) < .1;
			}));
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
