#include "AcNarrowPassage.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "AcDungeonLightRules.h"
#include "AcWorldStreamerTypes.h"
#include "Misc/AutomationTest.h"
#include "ProceduralMeshComponent.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcNarrowPassageTest, "Mattekar.WorldStream.EarthTunnel.Narrow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcNarrowPassageTest::RunTest(const FString& Parameters)
{
	FAcEnvCell Cell;
	Cell.Surfaces = {0x0800017A, 0x0800017C, 0x080003B8, 0x080003B9};
	const auto Face = [&Cell](int32 Slot, const FVector& Normal, double Distance, double Width, double Bottom, double Top)
	{
		FAcEnvCellPatch& Patch = Cell.Patches.AddDefaulted_GetRef();
		Patch.Slot = Slot;
		Patch.Normal = Normal;
		Patch.Distance = Distance;
		Patch.Outline = {FVector2D(-Width, Bottom), FVector2D(Width, Bottom), FVector2D(Width, Top), FVector2D(-Width, Top)};
	};
	Face(0, FVector::UpVector, 0., 1.67, -5., 5.);
	Face(1, -FVector::UpVector, -3., 1.67, -5., 5.);
	for (const double Side : {-1., 1.})
	{
		Face(2, FVector(Side, 0., 0.), -1.67, 5., 1.5, 3.);
		Face(3, FVector(Side, 0., 0.), -1.67, 5., 0., 1.5);
		FAcEnvCellPortal& Portal = Cell.Portals.AddDefaulted_GetRef();
		Portal.bHasBounds = true;
		Portal.Min = FVector(-1.67, Side * 5., 0.);
		Portal.Max = FVector(1.67, Side * 5., 3.);
	}
	AcNarrowPassage::FRun Run;
	if (!TestTrue(TEXT("Recognize a run without a shape key"), AcNarrowPassage::Measure(Cell, Run))) { return false; }
	Run.Ends[0].bJoined = true;
	const FTransform Mount = AcNarrowPassage::QuartzMount(Run);
	TestTrue(TEXT("Quartz points into the lane"), Mount.GetUnitAxis(EAxis::Y).X * Mount.GetLocation().X < 0.);
	AcDungeonLightRules::FRuleSet Rules;
	Rules.Name = TEXT("EarthTunnel");
	Rules.bRetailLightsFirst = true;
	AcDungeonLightRules::FRule& Rule = Rules.Rules.AddDefaulted_GetRef();
	Rule.Selector = AcDungeonLightRules::ESelector::NarrowPassage;
	Rule.Id = TEXT("narrow");
	Rule.Minimum = 1;
	FAcLightSlot& Pocket = Rule.Slots.AddDefaulted_GetRef();
	Pocket.Kind = EAcLightSlotKind::QuartzPocket;
	Pocket.Clearance = FBox(FVector(-40., 0., -30.), FVector(40., 50., 24.));
	TArray<AcDungeonLightRules::FRuleRoom> Rooms;
	AcDungeonLightRules::Generate(Rules, Cell, [](uint16) -> const FAcEnvCell* { return nullptr; },
		[](const FAcEnvCell&) { return false; }, Rooms);
	if (!TestEqual(TEXT("One light budget for the run"), Rooms.Num(), 1)) { return false; }
	FAcLightRoom& Room = Rooms[0].Room;
	const TArray<FBox> Posts{
		FBox(FVector(-190., -60., 0.), FVector(-128., 60., 300.)),
		FBox(FVector(128., -60., 0.), FVector(190., 60., 300.))};
	Room.FitPassageQuartz(7, Posts);
	const FAcLightSlotResolution Result = AcPrefabLightSlots::Resolve(Room, {}, Posts);
	const int32 Lit = Result.States.IndexOfByKey(EAcLightSlotState::Lit);
	TestTrue(TEXT("A single pocket clears paired posts and stays away from the ends"),
		Result.LightCount == 1 && Lit != INDEX_NONE &&
		FMath::Abs(Room.Slots[Lit].Mount.GetLocation().Y) < 300. &&
		Room.Slots[Lit].PrefabClearance().Min.Y * Room.Slots[Lit].PrefabClearance().Max.Y > 0.);
	const TArray<FVector> Torch{Mount.GetLocation()};
	TestFalse(TEXT("A retail torch suppresses every alternate"),
		AcPrefabLightSlots::Resolve(Room, Torch, Posts).States.Contains(EAcLightSlotState::Lit));
	const TArray<FProcMeshSection> Levels = AcNarrowPassage::Build(Run, 1);
	const TArray<FTransform> Arch{FTransform(FVector(0., 500., 0.))};
	for (const FProcMeshSection& Level : AcNarrowPassage::Build(Run, 1, Arch))
	{
		TestTrue(TEXT("The arch covers the depth nudge below the tread at every detail level"),
			Level.ProcVertexBuffer.ContainsByPredicate([](const FProcMeshVertex& Vertex)
		{
			return FMath::Abs(Vertex.Position.X) < 1. && Vertex.Position.Y < -500.06 && Vertex.Position.Z < 0.;
		}));
		TestFalse(TEXT("Arch debris stays clear of the central two metres"),
			Level.ProcVertexBuffer.ContainsByPredicate([](const FProcMeshVertex& Vertex)
		{
			return Vertex.UV0.X > 20. && FMath::Abs(Vertex.Position.X) < 100.;
		}));
	}
	Cell.Portals.Swap(0, 1);
	Cell.Surfaces = {0x08000246, 0x08000245, 0x08000247, 0x08000248};
	if (!TestTrue(TEXT("Reverse ochre run"), AcNarrowPassage::Measure(Cell, Run) && Run.bOchre)) { return false; }
	Run.Ends[1].bJoined = true;
	const FProcMeshSection Reverse = AcNarrowPassage::Build(Run, 3).Last();
	for (const FProcMeshSection& Level : Levels)
	{
		TestTrue(TEXT("Retail rim and raised joined roof"), Level.ProcVertexBuffer.ContainsByPredicate([](const FProcMeshVertex& Vertex)
		{
			return Vertex.Position.Equals(FVector(167., -500., 300.), .001);
		}) && Level.ProcVertexBuffer.ContainsByPredicate([](const FProcMeshVertex& Vertex)
		{
			return Vertex.Position.Equals(FVector(0., 500., 316.), .001);
		}));
		for (const FProcMeshVertex& Vertex : Level.ProcVertexBuffer)
		{
			if (!FMath::IsNearlyEqual(Vertex.Position.Y, 500., .001)) { continue; }
			TestTrue(TEXT("Shared rim survives reversed order, variation and detail"), Reverse.ProcVertexBuffer.ContainsByPredicate(
				[&Vertex](const FProcMeshVertex& Other)
				{
					return Vertex.Position.Equals(Other.Position, .001) && Vertex.Normal.Equals(Other.Normal, .001);
				}));
		}
	}
	Cell.Surfaces[0] = 0x0800017A;
	TestFalse(TEXT("Mixed finish"), AcNarrowPassage::Measure(Cell, Run));
	Cell.Surfaces[0] = 0x08000246;
	Cell.Patches.Pop();
	TestFalse(TEXT("Missing bank"), AcNarrowPassage::Measure(Cell, Run));

	// A missing connection alone is not a blind end. Require the entire
	// back and verify that the new fill keeps the matching entrance.
	Cell.Patches.Reset();
	Cell.Portals.Reset();
	Face(0, FVector::UpVector, 0., 1.6667, -5., -2.);
	Face(1, -FVector::UpVector, -3., 1.6667, 2., 5.);
	for (const double Side : {-1., 1.})
	{
		Face(2, FVector(Side, 0., 0.), -1.6667, 1.5, 1.5, 3.);
		Face(3, FVector(Side, 0., 0.), -1.6667, 1.5, 0., 1.5);
		for (int32 Index = 0; Index < 2; ++Index)
		{
			for (FVector2D& Point : Cell.Patches.Last(Index).Outline) { Point.X -= Side * 3.5; }
		}
	}
	FAcEnvCellPortal& Mouth = Cell.Portals.AddDefaulted_GetRef();
	Mouth.bHasBounds = true;
	Mouth.Min = FVector(-1.6667, -5., 0.);
	Mouth.Max = FVector(1.6667, -5., 3.);
	Face(2, FVector(0., -1., 0.), 2., 1.6667, 1.5, 3.);
	TestFalse(TEXT("Half a back is not an end"), AcNarrowPassage::Measure(Cell, Run));
	Face(3, FVector(0., -1., 0.), 2., 1.6667, 0., 1.5);
	if (!TestTrue(TEXT("Closed ochre end"), AcNarrowPassage::Measure(Cell, Run) && Run.Count == 1)) { return false; }
	FAcEnvCellPortal Cheek = Mouth;
	Cheek.OtherCell = 0x102;
	Cell.Portals.Add(Cheek);
	if (!TestTrue(TEXT("Two returns share the same blind mouth"),
		AcNarrowPassage::Measure(Cell, Run) && Run.Count == 1)) { return false; }
	Run.Ends[0].bJoined = true;
	for (const FProcMeshSection& Level : AcNarrowPassage::Build(Run, 1))
	{
		TestTrue(TEXT("Joined mouth has a raised roof"), Level.ProcVertexBuffer.ContainsByPredicate([](const FProcMeshVertex& Vertex)
		{
			return Vertex.Position.Equals(FVector(0., 500., 316.), .001);
		}));
		TestTrue(TEXT("Back closes and faces into the lane"), Level.ProcVertexBuffer.ContainsByPredicate([](const FProcMeshVertex& Vertex)
		{
			return FMath::Abs(Vertex.Position.X) < 1. && Vertex.Position.Y < 230. &&
				FMath::Abs(Vertex.Position.Z - 150.) < 1. && Vertex.Normal.Y > .95;
		}));
	}

	// Two branches meet at a point opposite a full-width entry. Supply
	// them in reverse order to exercise the perimeter walk.
	Cell.Patches.Reset();
	Cell.Portals.Reset();
	Face(0, FVector::UpVector, 0., 1.6, -3., -1.);
	Cell.Patches.Last().Outline.Insert(FVector2D(0., 1.8), 3);
	Face(1, -FVector::UpVector, -3., 1.6, 1., 3.);
	Cell.Patches.Last().Outline.Insert(FVector2D(0., -1.8), 1);
	FAcEnvCellPortal& Entry = Cell.Portals.AddDefaulted_GetRef();
	Entry.bHasBounds = true;
	Entry.Min = FVector(-1.6, -3., 0.);
	Entry.Max = FVector(1.6, -3., 3.);
	for (const double Side : {-1., 1.})
	{
		Face(2, FVector(Side, 0., 0.), -1.6, 1., 1.5, 3.);
		Face(3, FVector(Side, 0., 0.), -1.6, 1., 0., 1.5);
		for (int32 Index = 0; Index < 2; ++Index)
		{
			for (FVector2D& Point : Cell.Patches.Last(Index).Outline) { Point.X -= Side * 2.; }
		}
		FAcEnvCellPortal& Branch = Cell.Portals.AddDefaulted_GetRef();
		Branch.bHasBounds = true;
		Branch.Min = FVector(Side < 0. ? -1.6 : 0., -1., 0.);
		Branch.Max = FVector(Side < 0. ? 0. : 1.6, 1.8, 3.);
	}
	if (!TestTrue(TEXT("Three openings with two banks"), AcNarrowPassage::Measure(Cell, Run))) { return false; }
	for (AcNarrowPassage::FOpening& Opening : Run.Ends) { Opening.bJoined = true; }
	const FProcMeshSection Fork = AcNarrowPassage::Build(Run, 0)[0];
	for (int32 Index = 0; Index < Fork.ProcIndexBuffer.Num(); Index += 3)
	{
		const FProcMeshVertex& A = Fork.ProcVertexBuffer[Fork.ProcIndexBuffer[Index]];
		const FProcMeshVertex& B = Fork.ProcVertexBuffer[Fork.ProcIndexBuffer[Index + 1]];
		const FProcMeshVertex& C = Fork.ProcVertexBuffer[Fork.ProcIndexBuffer[Index + 2]];
		const FVector Normal = FVector::CrossProduct(C.Position - A.Position, B.Position - A.Position);
		TestTrue(TEXT("Fork faces the interior"), FVector::DotProduct(Normal, A.Normal + B.Normal + C.Normal) > 0.);
	}

	// Make a square landing and open additional sides without changing
	// its floor. Test it below the local origin as on a turning descent.
	const double Half = 5. / 3.;
	for (int32 Count = 2; Count <= 4; ++Count)
	{
		Cell.Patches.Reset();
		Cell.Portals.Reset();
		Face(0, FVector::UpVector, -3., Half, -Half, Half);
		Face(1, -FVector::UpVector, 0., Half, -Half, Half);
		const FVector Directions[] = {FVector::ForwardVector, FVector::RightVector, -FVector::ForwardVector, -FVector::RightVector};
		for (int32 Side = 0; Side < 4; ++Side)
		{
			const FVector Axis = Directions[Side];
			if (Side < Count)
			{
				FAcEnvCellPortal& Door = Cell.Portals.AddDefaulted_GetRef();
				Door.bHasBounds = true;
				const FVector Span = FVector::CrossProduct(FVector::UpVector, Axis).GetAbs() * Half;
				Door.Min = Axis * Half - Span - FVector::UpVector * 3.;
				Door.Max = Axis * Half + Span;
			}
			else
			{
				Face(2, -Axis, -Half, Half, -1.5, 0.);
				Face(3, -Axis, -Half, Half, -3., -1.5);
			}
		}
		Cell.Portals.Swap(0, Count - 1);
		if (Count == 4)
		{
			TestFalse(TEXT("Unused wall slots cannot turn a room floor into a passage"), AcNarrowPassage::Measure(Cell, Run));
			continue;
		}
		if (!TestTrue(TEXT("Fit the landing from its openings"), AcNarrowPassage::Measure(Cell, Run) && Run.bHub))
		{
			return false;
		}
		for (int32 Index = 0; Index < Count; ++Index) { Run.Ends[Index].bJoined = true; }
		for (const FProcMeshSection& Hub : AcNarrowPassage::Build(Run, 2))
		{
			TestTrue(TEXT("Landing retains the walking plane"), FMath::IsNearlyEqual(Hub.SectionLocalBox.Min.Z, -300., .001));
			TestTrue(TEXT("Both rims, walls and crown use the landing elevation"),
				!Hub.ProcVertexBuffer.ContainsByPredicate([](const FProcMeshVertex& Vertex)
				{
					return !FMath::IsNearlyEqual(Vertex.UV1.X, -3., .001);
				}));
			for (int32 Index = 0; Index < Hub.ProcIndexBuffer.Num(); Index += 3)
			{
				const FProcMeshVertex& A = Hub.ProcVertexBuffer[Hub.ProcIndexBuffer[Index]];
				const FProcMeshVertex& B = Hub.ProcVertexBuffer[Hub.ProcIndexBuffer[Index + 1]];
				const FProcMeshVertex& C = Hub.ProcVertexBuffer[Hub.ProcIndexBuffer[Index + 2]];
				const FVector Normal = FVector::CrossProduct(C.Position - A.Position, B.Position - A.Position);
				if (!TestTrue(TEXT("Landing faces inward"), FVector::DotProduct(Normal, A.Normal + B.Normal + C.Normal) > 0.))
				{
					return false;
				}
			}
		}
		Cell.Patches.RemoveAt(1);
		TestFalse(TEXT("A shaft without a roof keeps its shell"), AcNarrowPassage::Measure(Cell, Run));
	}

	// The lower leg turns onto X and drops three metres. Build the
	// analytic planes independently of the opening order.
	Cell.Patches.Reset();
	Cell.Portals.Reset();
	const FVector Grade = FVector(.9, 0., 1.).GetSafeNormal();
	const double Plane = -1.5 * Grade.Z;
	const double Length = 2. * Half / Grade.Z;
	Face(0, Grade, Plane, Half, -Length * .5, Length * .5);
	Face(1, -Grade, -Plane - 3. * Grade.Z, Half, -Length * .5, Length * .5);
	for (int32 Index = 0; Index < 2; ++Index)
	{
		const FVector Mid(2. * Half, 0., -4.5 + 3. * Index);
		const FVector Axis = Index == 0 ? Grade : -Grade;
		const FVector Up = FVector::CrossProduct(Axis, FVector(0., Axis.X > 0. ? 1. : -1., 0.));
		for (FVector2D& Point : Cell.Patches[Index].Outline) { Point.Y += FVector::DotProduct(Up, Mid); }
	}
	for (const double Side : {-1., 1.})
	{
		FAcEnvCellPortal& Door = Cell.Portals.AddDefaulted_GetRef();
		Door.bHasBounds = true;
		Door.Min = FVector((2. + Side) * Half, -Half, -4.5 - Side * 1.5);
		Door.Max = Door.Min + FVector(0., 2. * Half, 3.);
		Face(2, FVector(0., Side, 0.), -Half, Half, -3., -1.5);
		Face(3, FVector(0., Side, 0.), -Half, Half, -4.5, -3.);
		for (int32 Index = 0; Index < 2; ++Index)
		{
			for (FVector2D& Point : Cell.Patches.Last(Index).Outline)
			{
				Point.Y += Side * Point.X * .9;
				Point.X -= Side * 2. * Half;
			}
		}
	}
	for (int32 Order = 0; Order < 2; ++Order)
	{
		if (Order) { Cell.Portals.Swap(0, 1); }
		if (!TestTrue(TEXT("Off-axis grade in either order"), AcNarrowPassage::Measure(Cell, Run) && Run.bGrade))
		{
			return false;
		}
		for (const FProcMeshSection& Section : AcNarrowPassage::Build(Run, 0))
		{
			bool bInterior = false;
			for (const FProcMeshVertex& Vertex : Section.ProcVertexBuffer)
			{
				if (Vertex.UV0.X > 20.) { continue; } // Loose stones.
				const double X = Vertex.Position.X / 100.;
				const double ToRim = FMath::Min(X - Half, 3. * Half - X);
				bInterior |= ToRim > 1.;
				if (!TestTrue(TEXT("Beds follow the tread and shale fades at each end"),
					FMath::IsNearlyEqual(Vertex.UV1.X, -1.5 - .9 * X, .001) &&
					FMath::IsNearlyEqual(Vertex.UV1.Y, ToRim, .001) &&
					FMath::IsNearlyEqual(-32. - Vertex.UV0.Y, X - Half, .001)))
				{
					return false;
				}
			}
			TestTrue(TEXT("Grade has an interior away from either rim"), bInterior);
		}
	}
	Cell.Patches[0].Distance += .08f;
	TestFalse(TEXT("Reject a tread above the openings"), AcNarrowPassage::Measure(Cell, Run));
	return true;
}
#endif
