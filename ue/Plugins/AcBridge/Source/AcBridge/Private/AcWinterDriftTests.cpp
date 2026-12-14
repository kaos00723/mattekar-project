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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcWinterDriftInteriorExclusionTest, "Mattekar.Seasons.Drifts.InteriorExclusion",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcWinterDriftInteriorExclusionTest::RunTest(const FString&)
{
	using namespace AcWinterDriftMesh;
	FPatch Patch;
	Patch.bRelief = true;
	for (int32 X = 0; X <= ControlSide; ++X)
	{
		for (int32 Y = 0; Y <= ControlSide; ++Y)
		{
			Patch.Load[X][Y] = 1.0f;
		}
	}
	const FVector2f Center(CellCm * 0.5f, CellCm * 0.5f);
	// A strong wall bank running straight across the rotated room boundary.
	Patch.Banks.Add({Center - FVector2f(300.0f, 0.0f), Center + FVector2f(300.0f, 0.0f), 220.0f, 44.0f, false, 18.0f});

	// Rotated 45-degree building room footprint centred on the patch.
	const FVector2f AxisX(0.70710678f, 0.70710678f);
	const FVector2f AxisY(-0.70710678f, 0.70710678f);
	const FVector2f HalfExtent(260.0f, 180.0f);
	FInteriorBox Room;
	Room.Center = Center;
	Room.AxisX = AxisX;
	Room.AxisY = AxisY;
	Room.HalfExtent = HalfExtent;
	const float Reach = (HalfExtent.X + HalfExtent.Y) * 0.70710678f + 1.0f;
	Room.Min = Center - FVector2f(Reach, Reach);
	Room.Max = Center + FVector2f(Reach, Reach);
	Patch.InteriorBoxes.Add(Room);

	FProcMeshSection Mesh;
	Build(Patch, Mesh);
	TestFalse(TEXT("outdoor drifts outside the room still build"), Mesh.ProcIndexBuffer.IsEmpty());

	auto IsStrictlyInside = [&](const FVector& Pos) -> bool
	{
		const FVector2f Delta(static_cast<float>(Pos.X) - Room.Center.X, static_cast<float>(-Pos.Y) - Room.Center.Y);
		return FMath::Abs(Delta | AxisX) < HalfExtent.X - 0.5f &&
			FMath::Abs(Delta | AxisY) < HalfExtent.Y - 0.5f;
	};
	for (int32 Tri = 0; Tri + 2 < Mesh.ProcIndexBuffer.Num(); Tri += 3)
	{
		const FVector& A = Mesh.ProcVertexBuffer[Mesh.ProcIndexBuffer[Tri]].Position;
		const FVector& B = Mesh.ProcVertexBuffer[Mesh.ProcIndexBuffer[Tri + 1]].Position;
		const FVector& C = Mesh.ProcVertexBuffer[Mesh.ProcIndexBuffer[Tri + 2]].Position;
		const FVector Centroid = (A + B + C) / 3.0;
		if (IsStrictlyInside(A) || IsStrictlyInside(B) || IsStrictlyInside(C) || IsStrictlyInside(Centroid))
		{
			AddError(TEXT("drift triangle intruded into the rotated interior room box"));
			return false;
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcWinterDriftSeamMarginTest, "Mattekar.Seasons.Drifts.SeamMargin",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcWinterDriftSeamMarginTest::RunTest(const FString&)
{
	using namespace AcWinterDriftMesh;
	constexpr int32 GridSide = ControlSide + 1 + 2 * SeamMargin;
	TArray<uint8> AllSnow;
	AllSnow.Init(1, GridSide * GridSide);
	TestEqual(TEXT("open full-cover terrain keeps full drift load"),
		SeamMarginFactor(AllSnow, GridSide, ControlSide / 2, ControlSide / 2), 1.0f);

	// Vertical terrain-type seam: left half (I < 6) is bare sand/rock, right half (I >= 6) is snowy grass.
	TArray<uint8> Seam;
	Seam.SetNumZeroed(GridSide * GridSide);
	for (int32 J = -SeamMargin; J <= ControlSide + SeamMargin; ++J)
	{
		for (int32 I = -SeamMargin; I <= ControlSide + SeamMargin; ++I)
		{
			if (I >= 6)
			{
				Seam[(I + SeamMargin) + (J + SeamMargin) * GridSide] = 1;
			}
		}
	}
	TestEqual(TEXT("bare side carries zero drift"), SeamMarginFactor(Seam, GridSide, 5, 8), 0.0f);
	TestEqual(TEXT("immediate seam rim suppresses opaque 3D drift"), SeamMarginFactor(Seam, GridSide, 6, 8), 0.0f);
	const float Mid = SeamMarginFactor(Seam, GridSide, 8, 8);
	TestTrue(FString::Printf(TEXT("mid-margin tapers smoothly into the terrain snow (%.2f)"), Mid),
		Mid > 0.1f && Mid < 0.9f);
	TestEqual(TEXT("interior past the margin restores full drift load"), SeamMarginFactor(Seam, GridSide, 10, 8), 1.0f);
	return true;
}

#endif
