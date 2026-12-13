#include "AcWinterRoofSnowMesh.h"

#if WITH_DEV_AUTOMATION_TESTS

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

#endif
