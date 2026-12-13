#if WITH_DEV_AUTOMATION_TESTS

#include "AcWinterDriftMesh.h"
#include "AcSeasonCover.ush"
#include "Misc/AutomationTest.h"
#include "ProceduralMeshComponent.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcWinterDriftMeshTest, "Mattekar.Seasons.Drifts.Ground",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcWinterDriftMeshTest::RunTest(const FString&)
{
	using namespace AcWinterDriftMesh;
	FPatch Patch;
	Patch.Heights[1] = 300.0f;
	Patch.Heights[2] = 120.0f;
	Patch.Heights[3] = 50.0f;
	const FVector2f Center(CellCm * 0.5f);
	Patch.Banks.Add({Center, Center, 220.0f, 50.0f});
	FProcMeshSection Mesh;
	Build(Patch, Mesh);
	TestTrue(TEXT("no bank on cleared ground"), Mesh.ProcIndexBuffer.IsEmpty());
	auto SetLoad = [&](float Load)
	{
		for (int32 X = 0; X <= ControlSide; ++X)
		{
			for (int32 Y = 0; Y <= ControlSide; ++Y)
			{
				Patch.Load[X][Y] = Load;
			}
		}
	};
	SetLoad(1.0f);
	for (bool bSplit : {false, true})
	{
		Patch.bSplit = bSplit;
		Build(Patch, Mesh);
		TestFalse(TEXT("covered trunk builds a bank"), Mesh.ProcIndexBuffer.IsEmpty());
		bool bPeak = false;
		bool bBuriedEdge = false;
		for (const FProcMeshVertex& Vertex : Mesh.ProcVertexBuffer)
		{
			const FVector& Point = Vertex.Position;
			const float Depth = Point.Z - Patch.Ground(Point.X / CellCm, -Point.Y / CellCm);
			if (!FMath::IsNearlyEqual(Vertex.UV2.X * 100.0, Point.Z - Depth, 0.001))
			{
				AddError(TEXT("thaw elevation must match the ground"));
				return false;
			}
			bPeak |= Depth > 10.0f;
			bBuriedEdge |= Depth < 0.0f;
			if (!Vertex.Normal.IsNormalized() || Vertex.Normal.Z <= 0.0 || Depth > 15.001f)
			{
				AddError(TEXT("invalid bank vertex"));
				return false;
			}
		}
		TestTrue(TEXT("raised center and buried perimeter"), bPeak && bBuriedEdge);
	}
	Patch.Banks.Reset();
	Build(Patch, Mesh);
	TestTrue(TEXT("low tier leaves open terrain alone"), Mesh.ProcIndexBuffer.IsEmpty());
	Patch.Banks.Add({Center - FVector2f(120, 0), Center + FVector2f(120, 0), 164.0f, 31.0f, true, 13.0f});
	Build(Patch, Mesh);
	auto DepthAt = [&](int32 X, int32 Y)
	{
		for (const FProcMeshVertex& Vertex : Mesh.ProcVertexBuffer)
		{
			if (Vertex.Position.X == Center.X + X && -Vertex.Position.Y == Center.Y + Y)
			{
				return Vertex.UV1.X;
			}
		}
		return 0.0;
	};
	const double Crest = DepthAt(0, 0);
	const double Shoulder = DepthAt(0, -80);
	TestTrue(TEXT("bank falls away to lee"), Crest > Shoulder && Shoulder > DepthAt(0, -160));
	TestTrue(TEXT("windward side is scoured"), Shoulder > DepthAt(0, 80));
	TestTrue(TEXT("bank dips at posts"), Crest > DepthAt(120, 0));
	TestTrue(TEXT("rail crest stays behind the walking line"), Crest > 15.0 && DepthAt(0, -40) <= 15.0);
	Patch.TownWear.Init(0.0f, (Side + 1) * (Side + 1));
	const int32 Middle = Patch.TownWear.Num() / 2;
	Patch.TownWear[Middle] = 0.6f;
	Patch.TownWear[Middle - (Side + 1)] = 0.08f;
	const double Edge = DepthAt(0, -40);
	Build(Patch, Mesh);
	TestEqual(TEXT("packed path has no loose bank"), DepthAt(0, 0), 0.0);
	TestTrue(TEXT("bank tapers into traffic"), DepthAt(0, -40) > 0.0 && DepthAt(0, -40) < Edge);
	TestEqual(TEXT("unworn shoulder keeps its bank"), DepthAt(0, -80), Shoulder);
	Patch.TownWear.Reset();

	// The eave crosses the middle of a patch, between coverage texels. The
	// same bank runs out into the open and back under the roof.
	constexpr int32 Resolution = ControlSide * 8;
	TArray<uint8> Coverage;
	Coverage.SetNumZeroed(Resolution * Resolution * 4);
	for (int32 Y = 3 * ControlSide + ControlSide / 2; Y < Resolution; ++Y)
	{
		for (int32 X = 0; X < Resolution; ++X)
		{
			Coverage[(Y * Resolution + X) * 4] = 255;
		}
	}
	FPatch Porch = Patch;
	Porch.Banks[0] = {Center, Center, 300.0f, 30.0f};
	Porch.SetShelter(Coverage, Resolution, 1, 3);
	Build(Porch, Mesh);
	const double DripLine = DepthAt(0, 0);
	TestTrue(TEXT("a light drift at the drip line, full depth outside"), DripLine > 0.0 && DripLine < DepthAt(0, -80));
	TestEqual(TEXT("the bank stops inside the porch"), DepthAt(0, 80), 0.0);
	Porch.bRelief = true;
	Porch.SetShelter(Coverage, Resolution, 1, 7);
	Build(Porch, Mesh);
	TestTrue(TEXT("solid shelter clears both banks and relief"), Mesh.ProcIndexBuffer.IsEmpty());
	Porch.SetShelter(Coverage, Resolution, 1, 0);
	Build(Porch, Mesh);
	TestTrue(TEXT("the same bank in the open keeps its crest"), DepthAt(0, 0) > DripLine);

	SetLoad(AcSeasonSiteCover(1.0f, AcSeasonSouthM, 24.0f));
	Build(Patch, Mesh);
	TestTrue(TEXT("southern rail is shallower"), DepthAt(0, 0) < Crest && DepthAt(0, -80) < Shoulder);
	SetLoad(AcSeasonSiteCover(1.0f, AcSeasonNorthM, 66.0f));
	Build(Patch, Mesh);
	TestTrue(TEXT("northern rail fills below its limit"), DepthAt(0, 0) > Crest &&
		DepthAt(0, 0) <= 24.5 && DepthAt(0, -80) > Shoulder && DepthAt(0, -40) <= 11.5);
	SetLoad(AcSeasonSiteCover(1.0f, AcSeasonSouthM, AcSeasonAlpineHeightM));
	Patch.Banks[0].bRail = false;
	Patch.Banks[0].ProtectedCrest = 18.0f;
	Build(Patch, Mesh);
	TestTrue(TEXT("alpine wall falls to ankle depth"), DepthAt(0, 0) > 15.0 &&
		DepthAt(0, 0) <= 29.5 && DepthAt(0, 40) <= 11.5);
	SetLoad(1.0f);
	Patch.Banks.Reset();
	Patch.bRelief = true;
	Build(Patch, Mesh);
	TestFalse(TEXT("open snow relief"), Mesh.ProcIndexBuffer.IsEmpty());
	TestTrue(TEXT("bounded patch"), Mesh.ProcIndexBuffer.Num() <= Side * Side * 6);
	Patch.Cuts.Init(true, (Side + 1) * (Side + 1));
	Build(Patch, Mesh);
	TestTrue(TEXT("no relief on a cut floor"), Mesh.ProcIndexBuffer.IsEmpty());
	return true;
}

#endif
