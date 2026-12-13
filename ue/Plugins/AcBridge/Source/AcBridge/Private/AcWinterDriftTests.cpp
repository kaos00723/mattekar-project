#if WITH_DEV_AUTOMATION_TESTS

#include "AcWinterDriftMesh.h"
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
	for (int32 X = 0; X <= ControlSide; ++X)
	{
		for (int32 Y = 0; Y <= ControlSide; ++Y)
		{
			Patch.Cover[X][Y] = 1.0f;
			Patch.Exposure[X][Y] = 1.0f;
		}
	}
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
	Patch.Banks[0].bRail = false;
	Patch.Banks[0].ProtectedCrest = 18.0f;
	Build(Patch, Mesh);
	TestTrue(TEXT("wall falls to ankle depth"), DepthAt(0, 0) > 15.0 && DepthAt(0, 40) <= 15.0);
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
