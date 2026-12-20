#include "AcDarkChamber.h"

#include "AcWorldStreamerTypes.h"
#include "Misc/AutomationTest.h"
#include "ProceduralMeshComponent.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcBridgeRavineTest, "Mattekar.WorldStream.EarthTunnel.Chamber.BridgeRavine",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcBridgeRavineTest::RunTest(const FString&)
{
	using namespace AcDarkChamber;
	TMap<uint32, FAcEnvCell> Cells;
	// The bridge and the path below it occupy the same grid position.
	for (uint16 Id = 0x100; Id <= 0x105; ++Id)
	{
		const bool bLid = Id == 0x104;
		const bool bWalk = Id == 0x100 || Id == 0x105;
		FAcEnvCell& Cell = Cells.Add(Id);
		Cell.AcPos = FVector(0., 0., bWalk ? 0. : 6. * (Id - 0x100));
		Cell.AcRot = FQuat::Identity;
		if (bLid) { Cell.ShapeKey = 0x00CA0000; }
		FAcEnvCellPatch& Patch = Cell.Patches.AddDefaulted_GetRef();
		Patch.Slot = Cell.Surfaces.Add(bWalk ? FloorSurface : bLid ? 0x0800017Cu : 0x0800018Au);
		Patch.Normal = bWalk ? FVector::UpVector : bLid ? -FVector::UpVector : FVector::RightVector;
		Patch.Distance = Id == 0x100 ? 6. : bWalk || bLid ? 0. : -5.;
		Patch.Outline = {{-5., -5.}, {5., -5.}, {5., 5.}, {-5., 5.}};
		if (Id == 0x100) { Cell.Surfaces.Add(0x0800017Cu); }
	}
	const auto Link = [&](uint16 Id, uint16 Other, const FVector& Min, const FVector& Max)
	{
		FAcEnvCellPortal& Portal = Cells.FindChecked(Id).Portals.AddDefaulted_GetRef();
		Portal.OtherCell = Other;
		Portal.bHasBounds = true;
		Portal.Min = Min;
		Portal.Max = Max;
	};
	for (uint16 Id = 0x100; Id <= 0x105; ++Id)
	{
		if (Id == 0x104) { continue; }
		const uint16 Above = Id == 0x105 ? 0x101 : Id + 1;
		Link(Id, Above, {-5., -5., 6.}, {5., 5., 6.});
		Link(Above, Id, {-5., -5., 0.}, {5., 5., 0.});
	}
	Link(0x101, 0x200, {-5. / 3., -5., 0.}, {5. / 3., -5., 3.});
	const auto Find = [&](uint32 Id) { return Cells.Find(Id); };
	TMap<uint32, FTile> Tiles;
	MeasureRavine(0x100, Find, Tiles);
	TestEqual(TEXT("Keep both walks and stop at the side doorway"), Tiles.Num(), 6);
	FTransform Mount = FTransform::Identity;
	bool bCeiling = false;
	TArray<uint16> Members;
	bool bVisibleOnly = true;
	TestTrue(TEXT("Find ceiling seam from the lid"),
		FindPocket(Cells.FindChecked(0x104), Find, Mount, bCeiling, Members, nullptr, &bVisibleOnly));
	TestFalse(TEXT("High markers still count in the vault"), bVisibleOnly);
	TestTrue(TEXT("Seam shares the top course"), bCeiling && Members.Contains(0x103) && Members.Contains(0x104));
	// A separate path under the bridge can carry a lantern. The floor
	// below must account for it without taking light from the upper bays.
	FAcEnvCell& Under = Cells.Add(0x106);
	Under.AcPos = FVector::ZeroVector;
	Under.AcRot = FQuat::Identity;
	Under.Surfaces.Add(FloorSurface);
	Under.Patches.Add(Cells.FindChecked(0x105).Patches[0]);
	Link(0x105, 0x106, {2., -5., 0.}, {2., 5., 4.});
	Link(0x106, 0x105, {2., -5., 0.}, {2., 5., 4.});
	FAcEnvCell& Foot = Cells.FindChecked(0x105);
	FAcEnvCellPatch& Bank = Foot.Patches.AddDefaulted_GetRef();
	Bank.Slot = Foot.Surfaces.Add(0x0800017Bu);
	Bank.Normal = FVector::RightVector;
	Bank.Distance = -5.;
	Bank.Outline = {{2., 0.}, {5., 0.}, {5., 6.}, {2., 6.}};
	TestTrue(TEXT("Fit the solid bank beside the arch"), FindPocket(Foot, Find, Mount, bCeiling, Members, nullptr, &bVisibleOnly));
	TestTrue(TEXT("Yield the lower bank to a fixture, not a bare floor pool"), bVisibleOnly);
	TestTrue(TEXT("Stay on the strip below the deck"), !bCeiling && Mount.GetTranslation().X < -200. &&
		Mount.GetTranslation().X > -500. && Mount.GetTranslation().Z < 300.);
	TestTrue(TEXT("Share only lower fixtures"), Members.Contains(0x105) && Members.Contains(0x106) && Members.Num() == 2);
	Bank.Outline[2].X = 3.;
	TestFalse(TEXT("Skip a bank that narrows over the opening"), FindPocket(Foot, Find, Mount, bCeiling, Members));
	Tiles.Reset();
	Cells.FindChecked(0x104).Portals.Reset();
	MeasureRavine(0x100, Find, Tiles);
	TestTrue(TEXT("Leave an incomplete stack alone"), Tiles.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcBridgeStoneTest, "Mattekar.WorldStream.EarthTunnel.Chamber.BridgeStone",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcBridgeStoneTest::RunTest(const FString&)
{
	// A shared chord on the face and underside of the span. Even at the
	// coarsest detail the two rings must agree between the original corners.
	const FVector Peak(0., 197., 500.);
	const FVector Next(400. * FMath::Sin(UE_DOUBLE_PI / 8.), 197., 500. * FMath::Cos(UE_DOUBLE_PI / 8.));
	const FVector Chord = Next - Peak;
	const FVector Under = FVector::CrossProduct(FVector::RightVector, Chord).GetSafeNormal();
	const auto BuildFace = [](const FVector& Normal, const TArray<FVector>& Points)
	{
		TArray<FProcMeshSection> Levels;
		Levels.SetNum(3);
		AcDarkChamber::AddBridgePanel(Levels, Points, Normal, FTransform::Identity, [&](const FVector& Point)
		{
			FProcMeshVertex Vertex;
			Vertex.Position = Point;
			Vertex.Normal = Normal;
			Vertex.Color = FColor::White;
			return Vertex;
		});
		return Levels;
	};
	const TArray<FProcMeshSection> Side = BuildFace(FVector::RightVector, {Peak, Next, {500., 197., 600.}});
	const FVector Width(0., 394., 0.);
	const TArray<FProcMeshSection> Arch = BuildFace(Under, {Next, Peak, Peak - Width, Next - Width});
	for (int32 Level = 0; Level < 3; ++Level)
	{
		int32 Shared = 0;
		for (const FProcMeshVertex& V : Side[Level].ProcVertexBuffer)
		{
			if (Arch[Level].ProcVertexBuffer.ContainsByPredicate([&](const FProcMeshVertex& Other)
				{ return Other.Position.Equals(V.Position, .01); })) { ++Shared; }
		}
		TestTrue(TEXT("The arch and cheek share the full edge"), Shared >= 13);
	}
	const TArray<FProcMeshSection> Deck = BuildFace(FVector::UpVector,
		{{-500., -197., 600.}, {500., -197., 600.}, {500., 197., 600.}, {-500., 197., 600.}});
	TestFalse(TEXT("Keep the walking line within two centimetres of collision"),
		Deck[0].ProcVertexBuffer.ContainsByPredicate([](const FProcMeshVertex& V)
			{ return FMath::Abs(V.Position.Y) < 100. && FMath::Abs(V.Position.Z - 600.) > 2.; }));
	TestTrue(TEXT("The worn shoulder breaks the deck outline"),
		Deck[0].ProcVertexBuffer.ContainsByPredicate([](const FProcMeshVertex& V)
			{ return FMath::Abs(V.Position.Y) > 199.; }));
	return true;
}

#endif
