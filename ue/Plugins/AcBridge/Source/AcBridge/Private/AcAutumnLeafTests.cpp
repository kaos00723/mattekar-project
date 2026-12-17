#if WITH_DEV_AUTOMATION_TESTS

#include "AcAutumnLeafMesh.h"
#include "Containers/Map.h"
#include "Misc/AutomationTest.h"
#include "ProceduralMeshComponent.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcAutumnLeafDriftTest, "Mattekar.Seasons.Drifts.Leaves",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcAutumnLeafDriftTest::RunTest(const FString&)
{
	using namespace AcAutumnLeafMesh;
	// Neighbouring green and copper crowns at the broadleaf forest edge.
	const FCrownSeason Wind = FCrownSeason::ForTree(TEXT("temperate-wind-broadleaf"));
	TestEqual(TEXT("a late green crown holds its leaves"),
		Wind.LeafSupply(FVector2f(3872900.0f, 2750100.0f), 400.0f, 0.5f), 0.0f);
	TestTrue(TEXT("a turned crown nearby supplies a full mat"),
		Wind.LeafSupply(FVector2f(3874400.0f, 2747400.0f), 418.0f, 0.5f) > 0.9f);

	const FCrownSeason Wetland = FCrownSeason::ForTree(TEXT("temperate-short-green-wetland"));
	const FVector2f South(1900.0f, 1200.0f);
	TestTrue(TEXT("the mixed stand turns before the wetland at the same southern site"),
		Wind.LeafSupply(South, 400.0f, 0.5f) > 0.9f && Wetland.LeafSupply(South, 400.0f, 0.5f) == 0.0f);
	TestTrue(TEXT("early wetland instances start shedding first"),
		Wetland.UsesInstanceVariation() && Wetland.LeafSupply(South, 400.0f, 0.98f) > 0.0f);
	TestTrue(TEXT("northern wetland trees can shed a full mat"),
		Wetland.LeafSupply(FVector2f(1900.0f, 4100000.0f), 400.0f, 0.5f) > 0.9f);

	FPatch Patch;
	Patch.Heights[1] = 140.0f;
	Patch.Heights[2] = -40.0f;
	Patch.Heights[3] = 80.0f;
	for (int32 X = 0; X <= FPatch::ControlSide; ++X)
	{
		for (FSample& Ground : Patch.Samples[X])
		{
			Ground.bLand = true;
			Ground.Path = X > 11 ? 1.0f : 0.0f;
		}
	}
	FProcMeshSection Empty;
	Build(Patch, Empty);
	TestTrue(TEXT("a path through open grass stays clear"), Empty.ProcIndexBuffer.IsEmpty());

	Patch.Trees.Add({FVector2f(900.0f, 1200.0f), 185.0f});
	FPatch Orchard = Patch;
	Orchard.bOrchard = true;
	Orchard.OrchardTrees.Add(FTransform(FVector(900.0, -1200.0, 0.0)));
	Orchard.Trees[0].Supply = 0.035f;
	FProcMeshSection Harvest;
	Build(Orchard, Harvest);
	const auto IsWindfall = [](const FProcMeshVertex& Vertex)
	{
		return Vertex.UV1.X > 7.5 && Vertex.Position.Z < 200.0;
	};
	TestTrue(TEXT("fruit on the lower branches and windfalls below"),
		Harvest.SectionLocalBox.Max.Z > 400.0 && Harvest.ProcVertexBuffer.ContainsByPredicate(IsWindfall));
	for (auto& Column : Orchard.Samples)
	{
		for (FSample& Ground : Column)
		{
			Ground.Path = 1.0f;
		}
	}
	FProcMeshSection Paved;
	Build(Orchard, Paved);
	TestFalse(TEXT("no apples on the paving"), Paved.ProcVertexBuffer.ContainsByPredicate(IsWindfall));
	FProcMeshSection Mesh;
	const TArray<FContact> Contacts = Build(Patch, Mesh);
	if (TestTrue(TEXT("Drifts retain their own footstep contacts"), !Contacts.IsEmpty()))
	{
		const FVector3f Feet = Contacts[0].Centre;
		TestTrue(TEXT("Visible litter scuffs"), ScuffLevel(Contacts, Feet, 1.0f) > 0.0f);
		TestEqual(TEXT("Unrevealed litter stays silent"), ScuffLevel(Contacts, Feet, 0.0f), 0.0f);
		TestEqual(TEXT("A deck above the litter stays silent"),
			ScuffLevel(Contacts, Feet + FVector3f(0, 0, 140), 1.0f), 0.0f);
		TestEqual(TEXT("Bare ground away from the trees stays silent"),
			ScuffLevel(Contacts, FVector3f(100, -100, 0), 1.0f), 0.0f);
		float Turn = 0.0f;
		TestTrue(TEXT("Litter query reads density and turn on a drift"),
			LitterLevel(Contacts, Feet, 150.0f, 1.0f, Turn) > 0.0f && Turn >= 0.0f && Turn <= 1.0f);
		TestEqual(TEXT("Unrevealed litter returns zero"), LitterLevel(Contacts, Feet, 150.0f, 0.0f, Turn), 0.0f);
		TestEqual(TEXT("Bare ground outside radius returns zero"),
			LitterLevel(Contacts, FVector3f(100, -100, 0), 80.0f, 1.0f, Turn), 0.0f);
	}
	int32 Skirt = 0;
	int32 Edge = 0;
	int32 Center = 0;
	int32 Bed = 0;
	int32 Strays = 0;
	bool bFollowsGround = true;
	for (const FProcMeshVertex& Vertex : Mesh.ProcVertexBuffer)
	{
		const FVector& Point = Vertex.Position;
		const float Height = Patch.Ground(Point.X / FPatch::CellCm, -Point.Y / FPatch::CellCm);
		bFollowsGround &= Point.Z > Height && Point.Z < Height + 4.0;
		Skirt += Point.X < 1400.0;
		Edge += Point.X > 1600.0 && Point.X < 1850.0;
		Center += Point.X > 2000.0;
		Bed += Vertex.UV1.X > 1.5 && Point.X < 1400.0 && Point.Z < Height + 0.85;
		Strays += Vertex.UV1.X < 1.5 && Point.Z > Height + 0.85;
	}
	TestTrue(TEXT("the crown sheds a skirt"), Skirt > 0);
	TestTrue(TEXT("fallen leaves rest above a low litter bed"), Bed > 0 && Strays > 0);
	TestTrue(TEXT("the verge collects more than the path centre"), Edge > Center);
	TestTrue(TEXT("folded leaves follow both triangles"), bFollowsGround);

	for (auto& Column : Patch.Samples)
	{
		for (FSample& Ground : Column)
		{
			Ground.bTurf = true;
		}
	}
	FProcMeshSection Turf;
	Build(Patch, Turf);
	bool bSeedHeads = false;
	bool bTwigs = false;
	bool bClearPath = true;
	for (const FProcMeshVertex& Vertex : Turf.ProcVertexBuffer)
	{
		const FVector& Point = Vertex.Position;
		const float Height = Point.Z - Patch.Ground(Point.X / FPatch::CellCm, -Point.Y / FPatch::CellCm);
		bSeedHeads |= Height > 10.0;
		bTwigs |= Vertex.UV1.X >= 6.0 && Height > 0.0 && Height < 2.0;
		bClearPath &= Vertex.UV1.X < 3.5 || Point.X < 1800.0;
	}
	TestTrue(TEXT("seed heads rise above dry twigs on turf"), bSeedHeads && bTwigs);
	TestTrue(TEXT("seed heads and twigs skip the worn path"), bClearPath);

	// A tree beyond the cell can reach its turf and verge but cannot drop
	// a mat here. Both kinds of distant litter should start sparse.
	Patch.Trees[0] = {FVector2f(1500.0f, 2700.0f), 90.0f};
	FProcMeshSection Full;
	const int32 FullVerge = Build(Patch, Full).Num();
	const int32 FullTurf = Full.ProcVertexBuffer.Num() - FullVerge * 6;
	Patch.Trees[0].Supply = 0.05f;
	FProcMeshSection Early;
	const int32 EarlyVerge = Build(Patch, Early).Num();
	const int32 EarlyTurf = Early.ProcVertexBuffer.Num() - EarlyVerge * 6;
	TestTrue(TEXT("a barely turning tree contributes few verge leaves"), EarlyVerge * 4 < FullVerge);
	TestTrue(TEXT("a barely turning tree contributes little turf litter"), EarlyTurf * 4 < FullTurf);

	// Reverse the grade under the same crown. The exposed edge should move
	// with the fall line, leaving a gap of bare turf on the high side.
	Patch.Trees.Reset();
	Patch.Trees.Add({FVector2f(1200.0f, 1200.0f), 185.0f});
	for (auto& Column : Patch.Samples)
	{
		for (FSample& Ground : Column)
		{
			Ground.Path = 0.0f;
		}
	}
	for (float Direction : {-1.0f, 1.0f})
	{
		Patch.Trees[0].Downhill = FVector2f(Direction * 0.2f, 0.0f);
		FProcMeshSection Slope;
		const TArray<FContact> Leaves = Build(Patch, Slope);
		int32 Downhill = 0;
		int32 Uphill = 0;
		for (const FContact& Leaf : Leaves)
		{
			const float Run = (Leaf.Centre.X - Patch.Trees[0].Root.X) * Direction;
			Downhill += Run > Patch.Trees[0].Radius;
			Uphill += Run < -Patch.Trees[0].Radius;
		}
		TestTrue(TEXT("the litter extends past the crown mainly downhill"), Downhill > 4 * Uphill);
	}
	// Each of these crowns can fill a patch on its own. Both sides must
	// still have litter after the worker applies its per-cell budget.
	Patch.Trees.Reset();
	Patch.Trees.Add({FVector2f(500.0f, 1200.0f), 360.0f});
	Patch.Trees.Add({FVector2f(1900.0f, 1200.0f), 360.0f});
	FProcMeshSection Dense;
	Build(Patch, Dense);
	bool bFirstBed = false;
	bool bLastBed = false;
	for (const FProcMeshVertex& Vertex : Dense.ProcVertexBuffer)
	{
		if (Vertex.UV1.X >= 2.0 && Vertex.UV1.X <= 3.0)
		{
			bFirstBed |= Vertex.Position.X < 600.0;
			bLastBed |= Vertex.Position.X > 1800.0;
		}
	}
	TestTrue(TEXT("both crowns retain their litter beds alongside ground detail"), bFirstBed && bLastBed);
	TestTrue(TEXT("crowded patches respect the triangle limit"), Dense.ProcIndexBuffer.Num() <= 4000 * 3);

	// Small crowns drop a smaller, sparser bed than mature broadleaves (#8537).
	for (auto& Column : Patch.Samples)
	{
		for (FSample& Ground : Column)
		{
			Ground.bLand = true;
			Ground.bTurf = false;
			Ground.Path = 0.0f;
		}
	}
	const FVector2f CrownRoot(1200.0f, 1200.0f);
	auto MeasureBed = [&](float CrownRadius, float& OutBedReach, float& OutMaxBedLength,
		int32& OutBedCards, float& OutAreaDensity, float& OutBedDensity)
	{
		Patch.Trees.Reset();
		Patch.Trees.Add({CrownRoot, CrownRadius});
		FProcMeshSection Section;
		const TArray<FContact> Leaves = Build(Patch, Section);
		OutBedReach = 0.0f;
		OutMaxBedLength = 0.0f;
		OutBedCards = 0;
		const TArray<FProcMeshVertex>& Vertices = Section.ProcVertexBuffer;
		for (int32 Base = 0; Base + 5 < Vertices.Num(); Base += 6)
		{
			if (Vertices[Base].UV1.X < 2.0 || Vertices[Base].UV1.X > 3.0)
			{
				continue;
			}
			++OutBedCards;
			const float CardLength = static_cast<float>((Vertices[Base + 3].Position - Vertices[Base].Position).Size2D());
			OutMaxBedLength = FMath::Max(OutMaxBedLength, CardLength);
			for (int32 Corner = 0; Corner < 6; ++Corner)
			{
				const FVector& Point = Vertices[Base + Corner].Position;
				const float Distance = FVector2f(static_cast<float>(Point.X) - CrownRoot.X,
					static_cast<float>(-Point.Y) - CrownRoot.Y).Size();
				OutBedReach = FMath::Max(OutBedReach, Distance);
			}
		}
		const float AreaSqM = UE_PI * FMath::Square(CrownRadius * 0.01f);
		OutAreaDensity = AreaSqM > 0.0f ? static_cast<float>(Leaves.Num()) / AreaSqM : 0.0f;
		OutBedDensity = AreaSqM > 0.0f ? static_cast<float>(OutBedCards) / AreaSqM : 0.0f;
		return Leaves.Num();
	};
	float SaplingBedReach = 0.0f;
	float SaplingMaxBedLength = 0.0f;
	int32 SaplingBeds = 0;
	float SaplingDensity = 0.0f;
	float SaplingBedDensity = 0.0f;
	const int32 SaplingCards = MeasureBed(140.0f, SaplingBedReach, SaplingMaxBedLength,
		SaplingBeds, SaplingDensity, SaplingBedDensity);
	float MatureBedReach = 0.0f;
	float MatureMaxBedLength = 0.0f;
	int32 MatureBeds = 0;
	float MatureDensity = 0.0f;
	float MatureBedDensity = 0.0f;
	const int32 MatureCards = MeasureBed(320.0f, MatureBedReach, MatureMaxBedLength,
		MatureBeds, MatureDensity, MatureBedDensity);
	TestTrue(TEXT("a small crown keeps a visible scatter and light bed"), SaplingCards > 0 && SaplingBeds > 0);
	TestTrue(TEXT("a small crown produces a smaller bed footprint than a mature broadleaf"),
		SaplingBedReach < MatureBedReach * 0.55f);
	TestTrue(TEXT("a small crown shrinks its compressed bed cards"),
		SaplingMaxBedLength < MatureMaxBedLength * 0.85f);
	TestTrue(TEXT("a small crown produces far fewer bed cards than a mature broadleaf"),
		SaplingBeds * 4 < MatureBeds);
	TestTrue(TEXT("a small crown drops a sparser scatter per area than a mature broadleaf"),
		SaplingDensity < MatureDensity * 0.75f);
	TestTrue(TEXT("a small crown drops a sparser compressed bed per area than a mature broadleaf"),
		SaplingBedDensity < MatureBedDensity * 0.5f);

	// A stand of great broadleaves lays one even leaf floor (#8636): its overlapping crowns are never denser than a
	// lone tree's bed, the ground between the trunks is covered, and the far ring's beds-only build keeps exactly the
	// same beds. Bed cards per metre square, by card centre (the middle column of a card runs through it).
	const auto BedsPerMetre = [](const FProcMeshSection& Section, TArray<FVector>* OutBeds)
	{
		TMap<FIntPoint, int32> Metres;
		const TArray<FProcMeshVertex>& Vertices = Section.ProcVertexBuffer;
		for (int32 Base = 0; Base + 5 < Vertices.Num(); Base += 6)
		{
			if (Vertices[Base].UV1.X < 2.0 || Vertices[Base].UV1.X >= 3.0)
			{
				continue;
			}
			for (int32 Corner = 0; OutBeds && Corner < 6; ++Corner)
			{
				OutBeds->Add(Vertices[Base + Corner].Position);
			}
			const FVector Centre = (Vertices[Base + 1].Position + Vertices[Base + 4].Position) * 0.5;
			++Metres.FindOrAdd(FIntPoint(FMath::FloorToInt32(Centre.X / 100.0), FMath::FloorToInt32(-Centre.Y / 100.0)));
		}
		return Metres;
	};
	const auto Densest = [](const TMap<FIntPoint, int32>& Metres)
	{
		int32 Most = 0;
		for (const TPair<FIntPoint, int32>& Metre : Metres)
		{
			Most = FMath::Max(Most, Metre.Value);
		}
		return Most;
	};
	Patch.Trees.Reset();
	Patch.Trees.Add({FVector2f(1200, 1200), 560.0f});
	FProcMeshSection Lone;
	Build(Patch, Lone);
	const int32 LoneDensest = Densest(BedsPerMetre(Lone, nullptr));
	Patch.Trees.Reset();
	for (const FVector2f Root : {FVector2f(800, 800), FVector2f(1600, 850), FVector2f(850, 1600), FVector2f(1650, 1650)})
	{
		Patch.Trees.Add({Root, 560.0f});
	}
	FProcMeshSection Stand;
	Build(Patch, Stand);
	TArray<FVector> StandBeds;
	const TMap<FIntPoint, int32> StandMetres = BedsPerMetre(Stand, &StandBeds);
	int32 Covered = 0;
	for (int32 X = 9; X < 15; ++X)
	{
		for (int32 Y = 9; Y < 15; ++Y)
		{
			Covered += StandMetres.Contains(FIntPoint(X, Y));
		}
	}
	TestTrue(TEXT("overlapping crowns never stack denser than a lone tree's bed"),
		LoneDensest > 0 && Densest(StandMetres) <= LoneDensest);
	// A bed card is about a metre long, so one in each metre square closes the floor.
	TestTrue(TEXT("the ground between the trunks reads as a mostly continuous floor"), Covered >= 6 * 6 * 85 / 100);
	TestTrue(TEXT("the stand's floor and leaves respect the triangle limit"), Stand.ProcIndexBuffer.Num() <= 4000 * 3);
	FProcMeshSection BedsOnly;
	const int32 BedsOnlyCards = Build(Patch, BedsOnly, true).Num();
	TArray<FVector> FarBeds;
	for (const FProcMeshVertex& Vertex : BedsOnly.ProcVertexBuffer)
	{
		FarBeds.Add(Vertex.Position);
	}
	TestTrue(TEXT("the beds-only build keeps exactly the full build's beds"),
		BedsOnlyCards * 6 == FarBeds.Num() && FarBeds == StandBeds);

	for (int32 X = 0; X <= FPatch::ControlSide; ++X)
	{
		for (FSample& Ground : Patch.Samples[X])
		{
			Ground.bLand = false;
			Ground.bTurf = false;
		}
	}
	FProcMeshSection Water;
	Build(Patch, Water);
	TestTrue(TEXT("water and missing control stay clear"), Water.ProcIndexBuffer.IsEmpty());
	return true;
}

#endif
