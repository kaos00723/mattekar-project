#if WITH_DEV_AUTOMATION_TESTS

#include "AcRynthWorldGeometry.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Math/InverseRotationMatrix.h"
#include "Math/PerspectiveMatrix.h"
#include "Math/TranslationMatrix.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "ProceduralMeshComponent.h"

// RynthLink "draw3d" (re/wire/native-rynthlink.md "Shapes in the world"): Rynth's shapes placed in UE, and the camera
// Rynth projects with.

namespace RynthShapes = AcCore::RynthLink::Shapes;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcRynthWorldShapesTest, "Mattekar.NativeCore.RynthLink.WorldShapes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcRynthWorldShapesTest::RunTest(const FString&)
{
	// Landblock 0xA9B4: 0xA9 * 192 m east, 0xB4 * 192 m north. D3D's Y is up and Z north.
	const FIntVector Origin(1000, -2000, 0);
	const FVector Point = AcRynthWorld::ToUe(0xA9B40000, 10.0f, 2.0f, 20.0f, Origin);
	TestEqual(TEXT("east is UE x, metres to cm, less the origin"), Point.X, (0xA9 * 192.0 + 10.0) * 100.0 - 1000.0, 0.01);
	TestEqual(TEXT("north is UE -y"), Point.Y, -(0xB4 * 192.0 + 20.0) * 100.0 + 2000.0, 0.01);
	TestEqual(TEXT("up is UE z"), Point.Z, 200.0, 0.01);

	AcCore::RynthLink::FDraw3D Shapes;
	Shapes.Landblock = 0xA9B40000;
	Shapes.Shapes.push_back({RynthShapes::Line, 0x80FF0000, {0, 0, 0, 10, 0, 0, 0.5f}});
	Shapes.Shapes.push_back({RynthShapes::Ring, 0x80FF0000, {5, 0, 5, 2, 0.1f, 0.5f}});
	Shapes.Shapes.push_back({RynthShapes::Triangle, 0x4000FF00, {0, 0, 0, 1, 0, 0, 0, 0, 1}});
	// A line with no length draws nothing.
	Shapes.Shapes.push_back({RynthShapes::Line, 0x400000FF, {1, 1, 1, 1, 1, 1, 0.5f}});
	// A vertical line draws: an east-west strip standing up.
	Shapes.Shapes.push_back({RynthShapes::Line, 0x40FFFF00, {2, 0, 2, 2, 5, 2, 0.5f}});
	const TArray<AcRynthWorld::FMesh> Meshes = AcRynthWorld::BuildMeshes(Shapes, FIntVector::ZeroValue);
	if (!TestEqual(TEXT("one mesh per colour that draws something"), Meshes.Num(), 3))
	{
		return false;
	}
	const FVector VerticalStart = AcRynthWorld::ToUe(Shapes.Landblock, 2, 0, 2, FIntVector::ZeroValue);
	TestTrue(TEXT("a vertical line's strip runs east-west"),
		Meshes[2].Vertices[0].Equals(VerticalStart - FVector(50.0, 0.0, 0.0), 0.01));
	TestEqual(TEXT("a vertical line's strip reaches its top"), Meshes[2].Vertices[2].Z, VerticalStart.Z + 500.0, 0.01);
	TestEqual(TEXT("its colour, from ARGB"), Meshes[0].Color, FColor(0xFF, 0, 0, 0x80));
	// A line: its strip and wall; a ring: a wall and a band per segment. Two quads of 12 indices each way round.
	TestEqual(TEXT("the line's and ring's quads, both ways round"), Meshes[0].Indices.Num(), (2 + 2 * AcRynthWorld::RingSegments) * 12);
	TestEqual(TEXT("the triangle, both ways round"), Meshes[1].Indices.Num(), 6);
	// The line's strip is half a metre either side of it: its first corner is 0.5 m south of the start.
	const FVector Start = AcRynthWorld::ToUe(Shapes.Landblock, 0, 0, 0, FIntVector::ZeroValue);
	TestTrue(TEXT("the strip's width is the line's thickness either side"),
		Meshes[0].Vertices[0].Equals(Start + FVector(0.0, 50.0, 0.0), 0.01) || Meshes[0].Vertices[0].Equals(Start - FVector(0.0, 50.0, 0.0), 0.01));

	// The camera: a view somewhere over landblock 0xA9B4, looking north-east and a little down.
	const FIntVector Rebased(0xA9 * 19200, -0xB4 * 19200, 0);
	const FVector ViewOrigin(5000.0, -3000.0, 4000.0);
	const FRotator ViewRotation(-20.0, -40.0, 0.0);
	const FMatrix ViewRotationMatrix = FInverseRotationMatrix(ViewRotation)
		* FMatrix(FPlane(0, 0, 1, 0), FPlane(1, 0, 0, 0), FPlane(0, 1, 0, 0), FPlane(0, 0, 0, 1));
	const FMatrix Projection = FReversedZPerspectiveMatrix(FMath::DegreesToRadians(45.0f), 1920.0f, 1080.0f, 10.0f);
	const FMatrix UeViewProjection = FTranslationMatrix(-ViewOrigin) * ViewRotationMatrix * Projection;
	const FAcNativeRynthCamera Camera = AcRynthWorld::MakeCamera(UeViewProjection, ViewOrigin, Rebased, 1920.0f, 1080.0f);
	TestEqual(TEXT("the landblock under the camera"), Camera.Landblock, 0xA9B40000u);
	TestTrue(TEXT("and the view's size"), Camera.Width == 1920.0f && Camera.Height == 1080.0f);
	// A point dead ahead of the camera, in the camera's landblock's frame.
	const FVector Ahead = ViewOrigin + ViewRotation.Vector() * 3000.0;
	const FVector AcWorld((Ahead.X + Rebased.X) / 100.0, -(Ahead.Y + Rebased.Y) / 100.0, Ahead.Z / 100.0);
	const float X = static_cast<float>(AcWorld.X - 0xA9 * 192.0);
	const float Y = static_cast<float>(AcWorld.Z);
	const float Z = static_cast<float>(AcWorld.Y - 0xB4 * 192.0);
	const FVector4 Expected = UeViewProjection.TransformFVector4(FVector4(AcRynthWorld::ToUe(0xA9B40000, X, Y, Z, Rebased), 1.0));
	const float* M = Camera.ViewProjection;
	const double ClipX = X * M[0] + Y * M[4] + Z * M[8] + M[12];
	const double ClipY = X * M[1] + Y * M[5] + Z * M[9] + M[13];
	const double ClipZ = X * M[2] + Y * M[6] + Z * M[10] + M[14];
	const double ClipW = X * M[3] + Y * M[7] + Z * M[11] + M[15];
	TestTrue(TEXT("the point is in front"), ClipW > 0.0 && Expected.W > 0.0);
	TestEqual(TEXT("it lands where UE's camera puts it (x)"), ClipX / ClipW, Expected.X / Expected.W, 1e-3);
	TestEqual(TEXT("it lands where UE's camera puts it (y)"), ClipY / ClipW, Expected.Y / Expected.W, 1e-3);
	TestEqual(TEXT("depth runs 0 at the near plane to w far away"), ClipZ / ClipW, 1.0 - Expected.Z / Expected.W, 1e-3);
	TestTrue(TEXT("dead ahead is the middle of the view"), FMath::Abs(ClipX / ClipW) < 1e-3 && FMath::Abs(ClipY / ClipW) < 1e-3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcRynthWorldShapesRebaseTest, "Mattekar.NativeCore.RynthLink.WorldShapesRebase",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcRynthWorldShapesRebaseTest::RunTest(const FString&)
{
	// #8906: a world origin rebase moves the shape mesh (an owner-less component of the world), and a set drawn after
	// it, placed for the new origin, landed the rebase's distance away: a portal into a dungeon lost every shape.
	UWorld::InitializationValues Initialization;
	Initialization.AllowAudioPlayback(false).RequiresHitProxies(false).CreatePhysicsScene(false)
		.CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false)
		.SetTransactional(false).CreateFXSystem(false);
	UWorld* World = UWorld::CreateWorld(EWorldType::EditorPreview, false, NAME_None, nullptr,
		true, ERHIFeatureLevel::Num, &Initialization);
	GEngine->CreateNewWorldContext(EWorldType::EditorPreview).SetCurrentWorld(World);
	ON_SCOPE_EXIT
	{
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
	};
	UProceduralMeshComponent* ShapeMesh = NewObject<UProceduralMeshComponent>(World, NAME_None, RF_Transient);
	ShapeMesh->RegisterComponentWithWorld(World);

	// A ring around a point of landblock 0x8C04 (an Olthoi dungeon's), first in Holtburg's rebased frame.
	AcCore::RynthLink::FDraw3D Shapes;
	Shapes.Landblock = 0x8C040000;
	Shapes.Shapes.push_back({RynthShapes::Ring, 0xC000FFFF, {180.0f, -6.0f, -210.0f, 2.0f, 0.15f, 0.5f}});
	auto RingCenter = [&]()
	{
		return AcRynthWorld::ToUe(Shapes.Landblock, 180.0f, -6.0f, -210.0f, World->OriginLocation);
	};
	auto DrawnCenter = [&]()
	{
		const FBox Box = ShapeMesh->Bounds.GetBox();
		return FVector(Box.GetCenter().X, Box.GetCenter().Y, Box.Min.Z);
	};
	TestTrue(TEXT("a rebase away from the shapes"), World->SetNewWorldOrigin(FIntVector(3253200, -3456710, 0)));
	AcRynthWorld::FillShapeMesh(*ShapeMesh, Shapes, World->OriginLocation);
	TestTrue(TEXT("the ring is drawn where it is"), DrawnCenter().Equals(RingCenter(), 1.0));

	// The portal: the view moves to the dungeon and the origin follows it.
	TestTrue(TEXT("a rebase to the dungeon"), World->SetNewWorldOrigin(FIntVector(2692000, -65800, 0)));
	TestTrue(TEXT("the rebase carries the drawn ring with it"), DrawnCenter().Equals(RingCenter(), 1.0));
	AcRynthWorld::FillShapeMesh(*ShapeMesh, Shapes, World->OriginLocation);
	TestTrue(TEXT("the set drawn after the rebase is where it is, not shifted by the rebase again"),
		DrawnCenter().Equals(RingCenter(), 1.0));
	return true;
}

#endif
