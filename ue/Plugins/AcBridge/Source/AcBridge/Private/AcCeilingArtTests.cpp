#if WITH_DEV_AUTOMATION_TESTS
#include "AcVegetationWindDomain.h"
#include "AcWorldStreamer.h"
#include "AcWorldStreamerState.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Util/AcFrameMath.h"
#include "Util/AcMeshCollision.h"
#include <cmath>
#include "AcSilkIdle.ush"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcCeilingArtTest, "Mattekar.Biome.VegetationWind.CeilingArt",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// #9010: a web hung across a cottage's open porch drifts by itself, out of the wind; whatever grows from the ground, hangs clear of the
// roof or has only another object over it keeps the weather's wind.
bool FAcCeilingArtTest::RunTest(const FString&)
{
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	UStaticMesh* Web = LoadObject<UStaticMesh>(nullptr,
		TEXT("/Game/Mattekar/Rendition/WorldArt/SilkWebs/silk-veil/StaticMeshes/silk-veil.silk-veil"));
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("cube mesh"), Cube) || !TestNotNull(TEXT("silk web"), Web) ||
		!TestNotNull(TEXT("world"), World))
	{
		return false;
	}
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	constexpr uint32 Word = 0;
	constexpr int32 Dimension = 9;
	UAcWorldStreamer* Streamer = NewObject<UAcWorldStreamer>();
	UAcVegetationWindDomain* Wind = NewObject<UAcVegetationWindDomain>();
	Streamer->VegetationWind = Wind;
	Streamer->State().WorldVertexDim = Dimension;
	Streamer->State().WorldCellSizeM = 24.0f;
	Streamer->State().WorldHeightTable.Init(0.0f, 256);
	FAcLandblockTerrain Terrain;
	Terrain.Terrain.Init(0, Dimension * Dimension);
	Terrain.Height.Init(0, Dimension * Dimension);
	Streamer->State().WorldTerrain.Add(Word, Terrain);

	constexpr uint32 BuildingId = 1;
	constexpr uint32 ObjectId = (1u << 30) | 1;
	FAcPendingSceneBuild Pending;
	const auto Place = [&](UStaticMesh* Mesh, uint32 PlacementId, const FVector& AcPos, const FVector& Scale)
	{
		FAcScenePlacement Placement;
		Placement.PlacementId = PlacementId;
		Placement.AcPos = AcPos;
		AActor* Actor = World->SpawnActor<AActor>();
		UStaticMeshComponent* Component = NewObject<UStaticMeshComponent>(Actor);
		Actor->SetRootComponent(Component);
		Actor->SetActorTransform(FTransform(FQuat::Identity, AcUtil::AcWorldToUe(AcPos, World), Scale));
		Component->SetStaticMesh(Mesh);
		AcUtil::EnableCameraCollision(Component);
		Component->RegisterComponent();
		Wind->AddWorldArt(*Component, false);
		Streamer->ShelterCeilingArt(Pending, Word, Placement, *Component);
		return Component;
	};
	const auto PlaceWeb = [&](double X, double Z)
	{
		return Place(Web, ObjectId, FVector(X, 20.0, Z), FVector::OneVector);
	};
	const FVector Slab(8.0, 8.0, 0.2);
	// The web is about 1 m tall around its origin; each slab's underside is 0.1 m below its centre.
	Place(Cube, BuildingId, FVector(20.0, 20.0, 3.1), Slab);
	Place(Cube, BuildingId, FVector(40.0, 20.0, 9.1), Slab);
	Place(Cube, BuildingId, FVector(60.0, 20.0, 1.1), Slab);
	Place(Cube, ObjectId, FVector(80.0, 20.0, 3.1), Slab);
	Place(Cube, /*PlacementId=*/0, FVector(120.0, 20.0, 3.1), Slab);

	const auto IdleCm = [](const UStaticMeshComponent& Component)
	{
		const int32 Index = Component.GetCustomPrimitiveDataIndexForScalarParameter(TEXT("CeilingIdleCm"));
		const TArray<float>& Data = Component.GetCustomPrimitiveData().Data;
		return Data.IsValidIndex(Index) ? Data[Index] : 0.0f;
	};
	const UStaticMeshComponent* Hung = PlaceWeb(20.0, 2.4);
	TestTrue(TEXT("a web at a building's ceiling still moves"), Hung->bEvaluateWorldPositionOffset);
	TestTrue(TEXT("it drifts by itself, not with the wind"), IdleCm(*Hung) > 0.0f);
	TestFalse(TEXT("the wind budget leaves it alone"), Wind->Tracked.Contains(Hung));
	const auto TestInWind = [&](const TCHAR* What, double X, double Z)
	{
		const UStaticMeshComponent* Open = PlaceWeb(X, Z);
		TestTrue(What, Open->bEvaluateWorldPositionOffset && IdleCm(*Open) == 0.0f && Wind->Tracked.Contains(Open));
	};
	TestInWind(TEXT("a web well below a high roof sways in the wind"), 40.0, 2.4);
	TestInWind(TEXT("art standing on the ground under a low eave sways in the wind"), 60.0, 0.5);
	TestInWind(TEXT("a web under another object, not a building, sways in the wind"), 80.0, 2.4);
	TestInWind(TEXT("a web under a legacy placement without an id sways in the wind"), 120.0, 2.4);
	TestInWind(TEXT("a web in the open sways in the wind"), 100.0, 2.4);

	// The drift itself: always moving, never past its strength, and slow.
	const auto Drift = [](float Time) { return FVector(AcSilkIdleX(Time, 1.0f), AcSilkIdleY(Time, 1.0f), AcSilkIdleZ(Time, 1.0f)); };
	double Furthest = 0.0;
	double Fastest = 0.0;
	double Slowest = TNumericLimits<double>::Max();
	for (int32 Second = 0; Second < 120; ++Second)
	{
		double Path = 0.0;
		for (int32 Step = 0; Step < 10; ++Step)
		{
			const FVector From = Drift(Second + Step * 0.1f);
			Furthest = FMath::Max(Furthest, From.Size());
			Path += FVector::Dist(From, Drift(Second + (Step + 1) * 0.1f));
		}
		Fastest = FMath::Max(Fastest, Path);
		Slowest = FMath::Min(Slowest, Path);
	}
	TestTrue(TEXT("the drift stays within its strength"), Furthest <= 1.0);
	TestTrue(TEXT("the drift never stops"), Slowest > 0.05);
	TestTrue(TEXT("the drift is slow"), Fastest < 1.0);
	return true;
}
#endif
