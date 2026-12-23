#include "AcCragstoneStructures.h"
#include "AcHoltburgPresentationComponent.h"
#include "AcTownDecorationAssets.h"
#include "AcWorldStreamer.h"
#include "AcWorldStreamerState.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "StaticMeshResources.h"
#include "AcSavedMeshSlotTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcFloatingSanctuaryTowerTest, "Mattekar.Cragstone.FloatingTower",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcFloatingSanctuaryTowerTest::RunTest(const FString& Parameters)
{
	using AcCragstoneStructures::EFamily;
	TestTrue(TEXT("Global preload for floating exterior"), AcTownDecorationAssets::RequiredSets(0x1234, 0x01001776)
		.Contains(AcTownDecorationAssets::ESet::FloatingSanctuaryTower));
	TestTrue(TEXT("Exterior carries weather"), AcCragstoneStructures::HasWeather(0x01001776));
	TestEqual(TEXT("Ground tower retains its family"), AcCragstoneStructures::FamilyFor(0x010014C3), EFamily::Tower);
	TestEqual(TEXT("Shared stairs retain their family"), AcCragstoneStructures::FamilyFor(0x020004C8), EFamily::Tower);
	TestEqual(TEXT("Room cells retain their existing owners"), AcCragstoneStructures::FamilyFor(0x04230000), EFamily::None);
	TestEqual(TEXT("Adjacent exterior is excluded"), AcCragstoneStructures::FamilyFor(0x01001775), EFamily::None);
	TArray<UStaticMesh*> Meshes;
	int32 Totals[4] = {0, 0, 0, 0};
	for (const FSoftObjectPath& Path : AcTownDecorationAssets::Paths(AcTownDecorationAssets::ESet::FloatingSanctuaryTower))
	{
		UStaticMesh* Mesh = Cast<UStaticMesh>(Path.TryLoad());
		if (!TestNotNull(*Path.ToString(), Mesh)) { return false; }
		Meshes.Add(Mesh);
		const FStaticMeshRenderData* Render = Mesh->GetRenderData();
		if (!TestNotNull(TEXT("Saved render data"), Render) ||
			!TestEqual(TEXT("Four authored levels"), Render->LODResources.Num(), 4)) { return false; }
		for (int32 Level = 0; Level < 4; ++Level)
		{
			Totals[Level] += Render->LODResources[Level].GetNumTriangles();
			TestEqual(TEXT("Single section"), Render->LODResources[Level].Sections.Num(), 1);
		}
	}
	if (!TestEqual(TEXT("Complete seven-mesh bundle"), Meshes.Num(), 7)) { return false; }
	TestTrue(TEXT("Close geometry stays within budget"), Totals[0] > 0 && Totals[0] < 190000);
	TestTrue(TEXT("Far geometry removes ninety percent"), Totals[3] > 0 && Totals[3] < Totals[0] / 10);
	for (int32 Level = 1; Level < 4; ++Level)
	{
		TestTrue(TEXT("Geometry decreases with distance"), Totals[Level] < Totals[Level - 1]);
	}
	UStaticMesh* Native = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (!TestNotNull(TEXT("Native stand-in"), Native)) { return false; }
	UWorld::InitializationValues Initialization;
	Initialization.AllowAudioPlayback(false).RequiresHitProxies(false).CreatePhysicsScene(false)
		.CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).SetTransactional(false).CreateFXSystem(false);
	UWorld* World = UWorld::CreateWorld(EWorldType::EditorPreview, false, NAME_None, nullptr,
		true, ERHIFeatureLevel::Num, &Initialization);
	if (!TestNotNull(TEXT("Isolated tower world"), World)) { return false; }
	GEngine->CreateNewWorldContext(World->WorldType).SetCurrentWorld(World);
	ON_SCOPE_EXIT { GEngine->DestroyWorldContext(World); World->DestroyWorld(false); };
	auto MakeSource = [&]()
	{
		AActor* Owner = World->SpawnActor<AActor>();
		UStaticMeshComponent* Source = NewObject<UStaticMeshComponent>(Owner);
		Owner->SetRootComponent(Source);
		Source->SetMobility(EComponentMobility::Movable);
		Source->SetStaticMesh(Native);
		Source->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		Source->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
		Source->RegisterComponent();
		Owner->SetActorTransform(FTransform(FRotator(0, 137, 0), FVector(3000000, -2300000, 2600)));
		return Source;
	};
	UStaticMeshComponent* Source = MakeSource();
	UMaterialInterface* Original = Source->GetMaterial(0);
	const TArray<UStaticMeshComponent*> Pieces = AcCragstoneStructures::Attach(*Source, 0x01001776);
	UAcHoltburgPresentationComponent* Presentation = Source->GetOwner()->FindComponentByClass<UAcHoltburgPresentationComponent>();
	if (!TestNotNull(TEXT("Presentation owner"), Presentation) ||
		!TestEqual(TEXT("Seven saved pieces replace the audition"), Pieces.Num(), 7)) { return false; }
	Presentation->Present(true);
	TestFalse(TEXT("Remastered hides the native shell"), Source->IsVisible());
	for (const UStaticMeshComponent* Piece : Pieces)
	{
		TestTrue(TEXT("Native pivot and rotation preserved"), Piece->GetComponentTransform().Equals(Source->GetComponentTransform()));
		TestTrue(TEXT("Saved geometry visible"), Piece->IsVisible());
		TestEqual(TEXT("Visual does not block the pawn"), Piece->GetCollisionResponseToChannel(ECC_Pawn), ECR_Ignore);
	}
	TestTrue(TEXT("Native collision and mesh preserved"), Source->GetStaticMesh() == Native &&
		Source->GetCollisionResponseToChannel(ECC_Pawn) == ECR_Block);
	TestTrue(TEXT("Repeat attachment is idempotent"), AcCragstoneStructures::Attach(*Source, 0x01001776).IsEmpty());
	Presentation->Present(false);
	TestTrue(TEXT("Classic restores the native shell"), Source->IsVisible() && Source->GetMaterial(0) == Original);
	for (const UStaticMeshComponent* Piece : Pieces)
	{
		TestFalse(TEXT("Classic hides saved geometry"), Piece->IsVisible());
	}
	UStaticMeshComponent* Room = MakeSource();
	TestTrue(TEXT("Room partition remains untouched"), AcCragstoneStructures::Attach(*Room, 0x04230000).IsEmpty() &&
		Room->IsVisible() && Room->GetStaticMesh() == Native && Room->GetMaterial(0) == Original);
	// The rear scroll gives way to furniture in its place, and to nothing else in the room (#9132).
	auto CountPieces = [&](const FVector& Furniture)
	{
		return AcCragstoneStructures::Attach(*MakeSource(), 0x01001776, nullptr, 0, MakeArrayView(&Furniture, 1)).Num();
	};
	TestEqual(TEXT("A table against the rear wall leaves the scroll out"), CountPieces(FVector(-3, -202, 1)), 6);
	TestEqual(TEXT("So does a picture hung there"), CountPieces(FVector(8, -230, 84)), 6);
	TestEqual(TEXT("A candle stand beside the scroll keeps it"), CountPieces(FVector(-90, -191, 1)), 7);
	TestEqual(TEXT("A table by another wall keeps it"), CountPieces(FVector(-3, 150, 1)), 7);
	// A missing finish must retain the entire native presentation, not a partial tower.
	UStaticMesh* Incomplete = Meshes.Last();
	UMaterialInterface* Finish = Incomplete->GetMaterial(0);
	ON_SCOPE_EXIT { SetSavedMeshSlot(*Incomplete, 0, Finish); };
	SetSavedMeshSlot(*Incomplete, 0, nullptr);
	UStaticMeshComponent* Fallback = MakeSource();
	TestTrue(TEXT("Incomplete bundle keeps the native shell"), AcCragstoneStructures::Attach(*Fallback, 0x01001776).IsEmpty() &&
		Fallback->IsVisible() && Fallback->GetMaterial(0) == Original);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcFloatingTowerRoomRetryTest, "Mattekar.Cragstone.FloatingTowerRoomRetry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// A tower whose rooms cannot be read when it streams in waits for them, and does not wait for ever (#9132).
bool FAcFloatingTowerRoomRetryTest::RunTest(const FString& Parameters)
{
	AddExpectedMessagePlain(TEXT("failed to read block"), ELogVerbosity::Warning, EAutomationExpectedErrorFlags::Contains, 0);
	for (const FSoftObjectPath& Path : AcTownDecorationAssets::Paths(AcTownDecorationAssets::ESet::FloatingSanctuaryTower))
	{
		if (!TestNotNull(*Path.ToString(), Path.TryLoad())) { return false; }
	}
	UWorld* World = UWorld::CreateWorld(EWorldType::EditorPreview, false);
	if (!TestNotNull(TEXT("Tower world"), World)) { return false; }
	const FString RoomsPath = FPaths::CreateTempFilename(*FPaths::ProjectIntermediateDir(), TEXT("TowerRooms"), TEXT(".bin"));
	ON_SCOPE_EXIT
	{
		World->DestroyWorld(false);
		IFileManager::Get().Delete(*RoomsPath, false, true, true);
	};
	constexpr uint32 Landblock = 0x0101;
	constexpr double BlockSize = 19200.0;
	const FVector TowerLocation(BlockSize + 9600, -BlockSize - 9600, 2600);
	// One chamber with a table where the scroll hangs, as landblock_envcells.bin stores it.
	const FVector Table = TowerLocation + FVector(-3, -202, 1);
	TArray<uint8> Rooms;
	auto Write = [&Rooms](auto Value) { Rooms.Append(reinterpret_cast<const uint8*>(&Value), sizeof(Value)); };
	auto WriteFloats = [&Write](std::initializer_list<double> Values) { for (double Value : Values) { Write(static_cast<float>(Value)); } };
	Write(uint16(0x100));
	Write(AcCragstoneStructures::FloatingTowerChamber);
	WriteFloats({96, 96, 26, 1, 0, 0, 0});
	Write(uint16(1)); // statics
	Write(uint16(0)); // visible cells
	Write(uint8(0));
	Write(uint32(1)); // placement id
	Write(uint32(0x02000001));
	WriteFloats({(Table.X - BlockSize) / 100, (-Table.Y - BlockSize) / 100, Table.Z / 100, 1, 0, 0, 0, 1});
	Write(uint16(0)); // surfaces
	UStaticMesh* Native = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	auto CountPieces = [](const UStaticMeshComponent& Source)
	{
		return TInlineComponentArray<UStaticMeshComponent*>(Source.GetOwner()).Num() - 1;
	};
	for (const bool bRoomsReturn : {true, false})
	{
		IFileManager::Get().Delete(*RoomsPath, false, true, true);
		UAcWorldStreamer* Streamer = NewObject<UAcWorldStreamer>(World);
		FAcPlacementBin& Bin = Streamer->State().EnvCellsBin;
		Bin.Path = RoomsPath;
		Bin.PlacementRecordBytes = 40;
		Bin.bHasPlacementIds = true;
		FAcPlacementBin::FSpan& Span = Bin.Table.Add(Landblock);
		Span.Count = 1;
		Span.Bytes = Rooms.Num();
		AActor* Actor = World->SpawnActor<AActor>();
		UStaticMeshComponent* Source = NewObject<UStaticMeshComponent>(Actor);
		Actor->SetRootComponent(Source);
		Source->SetStaticMesh(Native);
		Source->SetWorldLocation(TowerLocation);
		Source->RegisterComponent();
		Streamer->FinishHoltburgBuilding(*Source, AcCragstoneStructures::FloatingTowerExterior, Landblock);
		TestEqual(TEXT("A tower waits for rooms it cannot read"), CountPieces(*Source), 0);
		if (bRoomsReturn && !TestTrue(TEXT("Rooms written"), FFileHelper::SaveArrayToFile(Rooms, *RoomsPath))) { return false; }
		int32 Ticks = 0;
		while (CountPieces(*Source) == 0 && Ticks < 2000)
		{
			// As the streamer's tick holds it. The next pass deletes the file, so no hold may outlive its tick.
			const FAcPlacementHold Hold(Bin);
			Streamer->TickHoltburgDetail();
			++Ticks;
		}
		if (bRoomsReturn)
		{
			TestEqual(TEXT("The table read later leaves the scroll out"), CountPieces(*Source), 6);
			TestTrue(TEXT("The next retry decides"), Ticks <= 60);
		}
		else
		{
			TestEqual(TEXT("Rooms that never return leave the whole tower"), CountPieces(*Source), 7);
		}
		TestTrue(TEXT("Nothing is left waiting"), Streamer->State().WaitingTowers.IsEmpty());
	}
	return true;
}

#endif
