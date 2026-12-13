#include "AcWinterRoofSnowMesh.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcWinterRoofSnow.h"
#include "Misc/AutomationTest.h"
#include "ProceduralMeshComponent.h"

// ADR 0062 / #7940: winter's lying snow slab, built on a gable roof over a floor, with a chimney on the south
// pitch and a steep panel beside it.

static void AddRoofSnowQuad(TArray<AcWinterRoofSnowMesh::FTriangle>& Out, const FVector3f& A, const FVector3f& B,
	const FVector3f& C, const FVector3f& D, bool bTakesSnow = true)
{
	Out.Add({A, B, C, bTakesSnow});
	Out.Add({A, C, D, bTakesSnow});
}

static void AddRoofSnowBox(TArray<AcWinterRoofSnowMesh::FTriangle>& Out, const FVector3f& Min, const FVector3f& Max)
{
	AddRoofSnowQuad(Out, {Min.X, Min.Y, Max.Z}, {Max.X, Min.Y, Max.Z}, {Max.X, Max.Y, Max.Z}, {Min.X, Max.Y, Max.Z});
	AddRoofSnowQuad(Out, {Min.X, Min.Y, Min.Z}, {Max.X, Min.Y, Min.Z}, {Max.X, Min.Y, Max.Z}, {Min.X, Min.Y, Max.Z});
	AddRoofSnowQuad(Out, {Min.X, Max.Y, Min.Z}, {Max.X, Max.Y, Min.Z}, {Max.X, Max.Y, Max.Z}, {Min.X, Max.Y, Max.Z});
	AddRoofSnowQuad(Out, {Min.X, Min.Y, Min.Z}, {Min.X, Max.Y, Min.Z}, {Min.X, Max.Y, Max.Z}, {Min.X, Min.Y, Max.Z});
	AddRoofSnowQuad(Out, {Max.X, Min.Y, Min.Z}, {Max.X, Max.Y, Min.Z}, {Max.X, Max.Y, Max.Z}, {Max.X, Min.Y, Max.Z});
}

// The gable roof's surface height: eaves at Y = +-200 (z 300), the ridge along Y = 0 (z 450).
static float RoofSnowGableZ(float Y)
{
	return 450.0f - 150.0f * FMath::Abs(Y) / 200.0f;
}

// The slab's depth over the roof at (X, Y): its highest top-surface vertex within 12 cm, less the roof there.
static float RoofSnowDepthAt(const FProcMeshSection& Section, float X, float Y)
{
	float Best = -1.0f;
	for (const FProcMeshVertex& Vertex : Section.ProcVertexBuffer)
	{
		if (Vertex.Color.G != 0 || FVector2D::Distance(FVector2D(Vertex.Position), FVector2D(X, Y)) > 12.0) { continue; }
		Best = FMath::Max(Best, static_cast<float>(Vertex.Position.Z) - RoofSnowGableZ(static_cast<float>(Vertex.Position.Y)));
	}
	return Best;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcWinterRoofMirroredWindTest,
	"Mattekar.Seasons.WinterRoofSnow.MirroredWind",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcWinterRoofMirroredWindTest::RunTest(const FString&)
{
	TArray<AcWinterRoofSnowMesh::FTriangle> Gable;
	AddRoofSnowQuad(Gable, {-300, -200, 300}, {300, -200, 300}, {300, 0, 450}, {-300, 0, 450});
	AddRoofSnowQuad(Gable, {-300, 0, 450}, {300, 0, 450}, {300, 200, 300}, {-300, 200, 300});
	AcWinterRoofSnowMesh::FSettings Settings;
	Settings.Variation = 0.0f;
	FTransform Placement = FTransform::Identity;
	Placement.SetScale3D(FVector(1.0, -2.0, 1.0));
	Settings.SetWorldWind(Placement, FVector(0.0, -1.0, 0.0));
	FProcMeshSection Section;
	if (!TestTrue(TEXT("mirrored gable holds snow"), AcWinterRoofSnowMesh::Build(Gable, Settings, Section)))
	{
		return false;
	}
	// World -Y is local +Y after reflection. The scale magnitude must not weaken the wind.
	const float Windward = RoofSnowDepthAt(Section, -150.0f, 100.0f);
	const float Lee = RoofSnowDepthAt(Section, -150.0f, -100.0f);
	TestTrue(TEXT("mirrored roof still scours the world-facing pitch"), Windward > 0.0f && Windward < Lee - 3.0f);
	TestTrue(TEXT("local wind stays normalized"), FMath::IsNearlyEqual(Settings.WindFrom.SizeSquared(), 1.0f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcWinterRoofDripTest, "Mattekar.Seasons.WinterRoofSnow.DripStrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcWinterRoofDripTest::RunTest(const FString&)
{
	TArray<AcWinterRoofSnowMesh::FTriangle> Roof;
	AddRoofSnowQuad(Roof, {-300, -200, 300}, {300, -200, 300}, {300, 200, 300}, {-300, 200, 300});
	AcWinterRoofSnowMesh::FSettings Settings;
	Settings.Variation = 0.0f;
	static const AcWinterRoofSnowMesh::FDripSite Sites[] = {{{100, -215, 295}}, {{-150, 215, 500}}};
	Settings.DripSites = Sites;
	FProcMeshSection Section;
	AcWinterRoofSnowMesh::Build(Roof, Settings, Section);
	int32 IceVertices = 0;
	double Lowest = 300.0;
	for (const FProcMeshVertex& Vertex : Section.ProcVertexBuffer)
	{
		if (!Vertex.Color.B) { continue; }
		++IceVertices;
		Lowest = FMath::Min(Lowest, Vertex.Position.Z);
		if (FMath::Abs(Vertex.Position.X - 100.0) > 55.0 || Vertex.Position.Y > -200.0)
		{
			AddError(TEXT("Ice extended beyond the fitted eave or attached to the wrong tier"));
			return false;
		}
	}
	TestTrue(TEXT("Short fringe below the overhang"), IceVertices > 0 && Lowest > 245.0 && Lowest < 285.0);
	// Twelve sites, each matching at least three edges on the 20 cm grid. A first-come
	// budget would spend all 24 strips before reaching the end of the second eave.
	TArray<AcWinterRoofSnowMesh::FDripSite> Runs;
	for (int32 X = -250; X <= 250; X += 100)
	{
		Runs.Add({{static_cast<float>(X), -215, 295}});
		Runs.Add({{static_cast<float>(X), 215, 295}});
	}
	Settings.DripSites = Runs;
	AcWinterRoofSnowMesh::Build(Roof, Settings, Section);
	for (const AcWinterRoofSnowMesh::FDripSite& Site : Runs)
	{
		TestTrue(TEXT("Every matched site gets ice even when the strip budget fills"),
			Section.ProcVertexBuffer.ContainsByPredicate([&Site](const FProcMeshVertex& Vertex)
			{
				return Vertex.Color.B && FVector::DistSquared(Vertex.Position, FVector(Site.Position)) < 50.0 * 50.0;
			}));
	}
	Settings.Affinity = 0.0f;
	TestFalse(TEXT("No fringe on a bare host"), AcWinterRoofSnowMesh::Build(Roof, Settings, Section));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcWinterRoofGateTest, "Mattekar.Seasons.WinterRoofSnow.Gate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcWinterRoofGateTest::RunTest(const FString&)
{
	TArray<AcWinterRoofSnowMesh::FTriangle> Gate;
	AddRoofSnowQuad(Gate, {-200, -10, 550}, {200, -10, 550}, {200, 10, 550}, {-200, 10, 550});
	AddRoofSnowQuad(Gate, {200, -10, 550}, {350, -10, 590}, {350, 10, 590}, {200, 10, 550});
	AcWinterRoofSnowMesh::FSettings Settings;
	Settings.Affinity = 0.68f;
	Settings.MeshStep = 10;
	Settings.bSweptEaves = true;
	FProcMeshSection Section;
	if (!TestTrue(TEXT("gate supports a cap"), AcWinterRoofSnowMesh::Build(Gate, Settings, Section))) { return false; }
	bool bOverhang = false;
	bool bUpturn = false;
	for (const FProcMeshVertex& Vertex : Section.ProcVertexBuffer)
	{
		const FVector& P = Vertex.Position;
		bOverhang |= FMath::Abs(P.X) < 150 && P.Y > 13 && P.Z < 550;
		bUpturn |= P.X > 340 && P.Z > 590;
	}
	TestTrue(TEXT("lip extends past the narrow crown"), bOverhang);
	TestTrue(TEXT("cap follows the raised end"), bUpturn);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcWinterRoofSnowSlabTest,
	"Mattekar.Seasons.WinterRoofSnow.Slab",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcWinterRoofSnowSlabTest::RunTest(const FString&)
{
	TArray<AcWinterRoofSnowMesh::FTriangle> Building;
	// The two pitches, the floor the roof covers, a chimney through the south pitch and a 75 degree panel.
	AddRoofSnowQuad(Building, {-300, -200, 300}, {300, -200, 300}, {300, 0, 450}, {-300, 0, 450});
	AddRoofSnowQuad(Building, {-300, 0, 450}, {300, 0, 450}, {300, 200, 300}, {-300, 200, 300});
	AddRoofSnowQuad(Building, {-290, -190, 100}, {290, -190, 100}, {290, 190, 100}, {-290, 190, 100});
	AddRoofSnowBox(Building, {120, -130, 300}, {180, -70, 560});
	AddRoofSnowQuad(Building, {500, -100, 200}, {700, -100, 200}, {700, -46, 400}, {500, -46, 400});
	// A 10 cm rail, its top at deck-rail height (45 cm).
	AddRoofSnowBox(Building, {900, -150, 35}, {1200, -140, 45});
	AcWinterRoofSnowMesh::FSettings Settings;
	Settings.WindFrom = FVector2f(0.0f, -1.0f); // from the south: the south pitch faces it
	Settings.Variation = 0.0f; // the shape checks below compare single points

	FProcMeshSection Section;
	AcWinterRoofSnowMesh::FStats Stats;
	if (!TestTrue(TEXT("the roof holds a slab"), AcWinterRoofSnowMesh::Build(Building, Settings, Section, &Stats)))
	{
		return false;
	}
	TestTrue(TEXT("the slab is indexed triangles"), Section.ProcIndexBuffer.Num() > 0 && Section.ProcIndexBuffer.Num() % 3 == 0);

	const float Lee = RoofSnowDepthAt(Section, -150.0f, 100.0f);
	const float Windward = RoofSnowDepthAt(Section, -150.0f, -100.0f);
	TestTrue(FString::Printf(TEXT("the lee pitch lies deep (%.1f cm)"), Lee), Lee > 12.0f && Lee < 32.0f);
	TestTrue(FString::Printf(TEXT("the pitch facing the wind is scoured (%.1f against %.1f cm)"), Windward, Lee),
		Windward > 0.0f && Windward < Lee - 3.0f);
	const float Drift = RoofSnowDepthAt(Section, 150.0f, -50.0f);
	const float Open = RoofSnowDepthAt(Section, -150.0f, -50.0f);
	TestTrue(FString::Printf(TEXT("snow drifts against the chimney (%.1f against %.1f cm)"), Drift, Open), Drift > Open + 4.0f);
	TestTrue(TEXT("the slab runs over the ridge"), RoofSnowDepthAt(Section, -150.0f, 0.0f) > 0.0f);

	bool bOverhangs = false;
	bool bUnderRoof = false;
	bool bOnSteepPanel = false;
	float RailTop = 0.0f;
	for (const FProcMeshVertex& Vertex : Section.ProcVertexBuffer)
	{
		const FVector& P = Vertex.Position;
		if (P.X > 880.0)
		{
			RailTop = FMath::Max(RailTop, static_cast<float>(P.Z));
		}
		bOverhangs |= FMath::Abs(P.Y) > 210.0 && P.Z < 300.0;
		bUnderRoof |= P.Z < 260.0 && FMath::Abs(P.Y) < 170.0 && FMath::Abs(P.X) < 280.0;
		bOnSteepPanel |= P.X > 480.0 && P.X < 880.0;
	}
	TestTrue(TEXT("the cornice overhangs the eave and hangs below it"), bOverhangs);
	TestFalse(TEXT("the floor under the roof stays bare"), bUnderRoof);
	TestFalse(TEXT("a 75 degree panel stays bare"), bOnSteepPanel);
	TestTrue(FString::Printf(TEXT("a rail wears a thin cap, no deeper than it is wide (top at %.1f cm)"), RailTop),
		RailTop > 47.0f && RailTop < 57.0f);

	// Drifts: the lee pitch no longer lies as one even sheet.
	Settings.Variation = AcWinterRoofSnowMesh::FSettings().Variation;
	if (TestTrue(TEXT("a drifted roof holds a slab"), AcWinterRoofSnowMesh::Build(Building, Settings, Section)))
	{
		float Least = TNumericLimits<float>::Max();
		float Most = 0.0f;
		for (float X = -270.0f; X <= 50.0f; X += 20.0f)
		{
			const float Depth = RoofSnowDepthAt(Section, X, 100.0f);
			if (Depth < 0.0f) { continue; }
			Least = FMath::Min(Least, Depth);
			Most = FMath::Max(Most, Depth);
		}
		TestTrue(FString::Printf(TEXT("drifts swell and thin the lee pitch (%.1f to %.1f cm)"), Least, Most), Most - Least > 4.0f);
	}

	Settings.Affinity = 0.0f;
	TestFalse(TEXT("no winter cover builds nothing"), AcWinterRoofSnowMesh::Build(Building, Settings, Section));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcWinterWalkableDeckTest, "Mattekar.Seasons.WinterRoofSnow.WalkableDeck",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcWinterWalkableDeckTest::RunTest(const FString&)
{
	using namespace AcWinterRoofSnowMesh;
	FSettings Settings;
	FProcMeshSection Section;
	TArray<FTriangle> Faces;
	AddRoofSnowQuad(Faces, {-600,-200,350}, {600,-200,450}, {600,200,450}, {-600,200,350});
	if (!TestTrue(TEXT("high shallow roof builds"), Build(Faces, Settings, Section))) { return false; }
	TestTrue(TEXT("roof retains its lip"), Section.SectionLocalBox.Max.X > 600.0);

	// A roof and an isolated span above the river can have identical parapets.
	for (const float Y : {-250.0f, 200.0f})
	{
		AddRoofSnowQuad(Faces, {-600,Y,440}, {600,Y,540}, {600,Y+50,540}, {-600,Y+50,440});
	}
	Settings.TownWear = [](const FVector3f& Point) { return Point.Y > 100.0f ? 1.0f : 0.0f; };
	if (!TestTrue(TEXT("parapeted roof builds"), Build(Faces, Settings, Section))) { return false; }
	TestFalse(TEXT("raised borders and traffic below do not make a roof walkable"),
		Section.ProcVertexBuffer.ContainsByPredicate([](const FProcMeshVertex& Vertex) { return Vertex.Color.A == 0; }));
	Settings.bBridge = true;
	if (!TestTrue(TEXT("span builds"), Build(Faces, Settings, Section))) { return false; }
	bool bRail = false;
	bool bLane = false;
	bool bSide = false;
	bool bTownPath = false;
	for (const FProcMeshVertex& Vertex : Section.ProcVertexBuffer)
	{
		const FVector& Point = Vertex.Position;
		const double Above = Point.Z - (400.0 + Point.X / 12.0);
		if (Vertex.Color.A == 0)
		{
			if (Above < 0.0 || Above > 2.0)
			{
				AddError(FString::Printf(TEXT("deck film %.2f cm above tread at %s"), Above, *Point.ToString()));
				return false;
			}
			bLane |= FMath::Abs(Point.Y) < 30.0 && Vertex.Color.R > 200;
			bSide |= Point.Y < -150.0 && Vertex.Color.R < 100;
			bTownPath |= Point.Y > 150.0 && Vertex.Color.R == 255;
		}
		else
		{
			bRail |= Above > 90.0;
		}
	}
	TestTrue(TEXT("rail holds a cap"), bRail);
	TestTrue(TEXT("through path with less traffic at the edge"), bLane && bSide);
	TestTrue(TEXT("town wear extends to the margin"), bTownPath);

	Settings.bBridge = false;
	Faces.Reset();
	AddRoofSnowBox(Faces, {-85,-115,0}, {85,115,84});
	Settings.Approaches.Add({85,0,0});
	if (!TestTrue(TEXT("low unrailed dock builds"), Build(Faces, Settings, Section))) { return false; }
	TestTrue(TEXT("dock wears only a film"), Section.SectionLocalBox.Max.Z <= 86.0);
	Settings.Approaches.Reset();
	Settings.TownWear = nullptr;
	Settings.DockDistanceM = 12.0f;
	if (!TestTrue(TEXT("offshore section builds"), Build(Faces, Settings, Section))) { return false; }
	const FColor Far = Section.ProcVertexBuffer[0].Color;
	Settings.DockDistanceM = 0.0f;
	if (!TestTrue(TEXT("shore section builds"), Build(Faces, Settings, Section))) { return false; }
	TestTrue(TEXT("film continues over water with less wear"), Far.A == 0 && Far.R < Section.ProcVertexBuffer[0].Color.R);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcWinterRailedBalconyTest, "Mattekar.Seasons.WinterRoofSnow.RailedBalcony",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// #8156: a raised balcony floor meets its roof's eave at the same height, and its rails are placements of their own.
bool FAcWinterRailedBalconyTest::RunTest(const FString&)
{
	using namespace AcWinterRoofSnowMesh;
	TArray<FTriangle> Faces;
	// The floor, 350 cm up, and a pitch rising from its far edge.
	AddRoofSnowQuad(Faces, {-600,-600,350}, {600,-600,350}, {600,0,350}, {-600,0,350});
	AddRoofSnowQuad(Faces, {-600,0,350}, {600,0,350}, {600,400,750}, {-600,400,750});
	FSettings Settings;
	Settings.Variation = 0.0f;
	auto FloorFilm = [](const FProcMeshSection& Section)
	{
		return Section.ProcVertexBuffer.ContainsByPredicate([](const FProcMeshVertex& Vertex)
		{
			return Vertex.Color.A == 0 && Vertex.Position.Y < -100.0 && Vertex.Position.Z < 352.0;
		});
	};
	FProcMeshSection Section;
	if (!TestTrue(TEXT("unrailed floor builds"), Build(Faces, Settings, Section))) { return false; }
	TestFalse(TEXT("a level top joined to a roof stays a roof without a railing"), FloorFilm(Section));

	// Posts and rail cards along the open sides, standing on the floor.
	auto Rail = [&Settings](const FVector2f& Center, const FVector2f& Axis, float HalfLength, float Bottom)
	{
		FBorder& Border = Settings.Borders.AddDefaulted_GetRef();
		Border.Center = Center;
		Border.Axis = Axis;
		Border.HalfExtent = FVector2f(HalfLength, 0.0f);
		Border.BottomZ = Bottom;
		Border.TopZ = 440.0f;
	};
	Rail({0, -570}, {1, 0}, 560.0f, 380.0f);
	Rail({-570, -300}, {0, 1}, 280.0f, 380.0f);
	Rail({570, -300}, {0, 1}, 280.0f, 380.0f);
	if (!TestTrue(TEXT("railed floor builds"), Build(Faces, Settings, Section))) { return false; }
	TestTrue(TEXT("the railed floor wears a film"), FloorFilm(Section));
	bool bDeepOnFloor = false;
	bool bRoofKept = false;
	for (const FProcMeshVertex& Vertex : Section.ProcVertexBuffer)
	{
		const FVector& Point = Vertex.Position;
		if (Vertex.Color.A == 0 && (Point.Z < 350.0 || Point.Z > 360.0))
		{
			AddError(FString::Printf(TEXT("the floor's film left the tread at %s"), *Point.ToString()));
			return false;
		}
		bDeepOnFloor |= Vertex.Color.A != 0 && Point.Y < -60.0 && Point.Z > 356.0;
		bRoofKept |= Vertex.Color.A != 0 && Point.Y > 100.0 && Point.Z > 500.0;
	}
	TestFalse(TEXT("no slab is left on the railed floor"), bDeepOnFloor);
	TestTrue(TEXT("the pitch keeps its slab"), bRoofKept);

	// Pieces too tall to be a railing change nothing.
	for (FBorder& Border : Settings.Borders)
	{
		Border.TopZ = 600.0f;
	}
	if (!TestTrue(TEXT("tall-bordered floor builds"), Build(Faces, Settings, Section))) { return false; }
	TestFalse(TEXT("walls are not a railing"), FloorFilm(Section));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcWinterRoofSnowSeasonCoverTest,
	"Mattekar.Seasons.WinterRoofSnow.SeasonCover",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcWinterRoofSnowSeasonCoverTest::RunTest(const FString&)
{
	// A slab built in the first second of the ease once appeared at full snow while the ground was still bare (#8097).
	TestEqual(TEXT("bare while the ground is still bare"), UAcWinterRoofSnow::SeasonCover(0.25f), 0.0f);
	const float Half = UAcWinterRoofSnow::SeasonCover(0.5f);
	TestTrue(TEXT("partial while the ground fills in"), Half > 0.0f && Half < 0.5f);
	TestEqual(TEXT("full in full Winter"), UAcWinterRoofSnow::SeasonCover(1.0f), 1.0f);
	return true;
}

#endif
