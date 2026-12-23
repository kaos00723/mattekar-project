#if WITH_DEV_AUTOMATION_TESTS
#include "AcObjectMirror.h"
#include "AcPresentationFrame.h"
#include "AcWorldStreamer.h"
#include "AcWorldStreamerState.h"
#include "AcCore/AcPhysicsDat.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcRoomsSeenFromOutsideTest, "Mattekar.Streaming.WorldStreamer.RoomsSeenFromOutside",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// A room stands in the open when its building was removed and its SeenOutside flag was not (#9343).
bool FAcRoomsSeenFromOutsideTest::RunTest(const FString&)
{
	constexpr uint32 Block = 0xC5A9;
	constexpr uint32 BackRoom = 0xC5A90103;
	const TArray<uint16> SeenOutside{0x100, 0x101, 0x103};
	AcCore::FDatBuilding Hall;
	AcCore::FDatBuildingEntrance& Door = Hall.Entrances.emplace_back();
	Door.OtherCellId = 0x100;
	Door.VisibleCells = {0x101, 0x102};
	TArray<uint16> Rooms;
	UAcWorldStreamer::CollectRoomsSeenFromOutside(SeenOutside, {Hall}, Rooms);
	TestEqual(TEXT("an entrance shows its own room and the SeenOutside rooms it lists"), Rooms, TArray<uint16>{0x100, 0x101});
	TArray<uint16> WithoutBuildings;
	UAcWorldStreamer::CollectRoomsSeenFromOutside(SeenOutside, {}, WithoutBuildings);
	TestTrue(TEXT("a block without buildings shows no room"), WithoutBuildings.IsEmpty());

	UAcWorldStreamer* Streamer = NewObject<UAcWorldStreamer>();
	Streamer->State().BuildingCellsByBlock.Add(Block, SeenOutside);
	TestEqual(TEXT("without DATs every SeenOutside room shows"), Streamer->FindRoomsSeenFromOutside(Block), SeenOutside);
	TestFalse(TEXT("and none is unseen"), Streamer->IsRoomUnseenFromOutside(BackRoom));
	Streamer->State().RoomsSeenFromOutside.Add(Block, Rooms);
	TestTrue(TEXT("the room no entrance lists is unseen"), Streamer->IsRoomUnseenFromOutside(BackRoom));
	TestFalse(TEXT("a listed room is not"), Streamer->IsRoomUnseenFromOutside(0xC5A90101));
	TestFalse(TEXT("nor is a room without the SeenOutside flag"), Streamer->IsRoomUnseenFromOutside(0xC5A90102));
	Streamer->State().EnvCellActors.FindOrAdd(BackRoom);
	TestFalse(TEXT("a room built for a player inside is seen"), Streamer->IsRoomUnseenFromOutside(BackRoom));
	Streamer->State().EnvCellActors.Remove(BackRoom);
	Streamer->SetWorldDatEnvCell(BackRoom, {});
	TestFalse(TEXT("a patched cell makes the block ask again"), Streamer->State().RoomsSeenFromOutside.Contains(Block));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcObjectsInUnseenRoomsTest, "AcBridge.ObjectMirror.ObjectsInUnseenRooms",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// The removed Arwic hall left its portal behind (#9343): gone from outside, back as soon as its room exists.
bool FAcObjectsInUnseenRoomsTest::RunTest(const FString&)
{
	constexpr uint32 Block = 0xC5A9;
	constexpr uint32 BackRoom = 0xC5A90101;
	constexpr uint32 PortalId = 0x7C5A9000;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("world"), World))
	{
		return false;
	}
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	AActor* Portal = World->SpawnActor<AActor>();
	UAcObjectMirror* Mirror = NewObject<UAcObjectMirror>();
	Mirror->Actors.Add(PortalId, Portal);
	UAcWorldStreamer* Streamer = NewObject<UAcWorldStreamer>();
	Streamer->State().BuildingCellsByBlock.Add(Block, {0x101});
	Streamer->State().RoomsSeenFromOutside.Add(Block);
	FAcCoherentPresentationFrameV1 Frame;
	AcObject& Object = Frame.Objects.AddDefaulted_GetRef().Object;
	Object.object_id = PortalId;
	Object.cell_id = BackRoom;
	const auto Check = [&](const TCHAR* What, bool bHidden)
	{
		Mirror->HideObjectsInUnseenRooms(Frame, Streamer);
		TestEqual(FString::Printf(TEXT("%s: hidden"), What), Portal->IsHidden(), bHidden);
		TestEqual(FString::Printf(TEXT("%s: collides"), What), Portal->GetActorEnableCollision(), !bHidden);
		TestEqual(FString::Printf(TEXT("%s: off the compass"), What), Mirror->IsInUnseenRoom(PortalId), bHidden);
	};
	Check(TEXT("from outside"), true);
	Check(TEXT("a frame later"), true);
	Streamer->State().EnvCellActors.FindOrAdd(BackRoom);
	Check(TEXT("the player is inside"), false);
	Streamer->State().EnvCellActors.Remove(BackRoom);
	Check(TEXT("the player left"), true);
	Object.cell_id = 0xC5A9000C;
	Check(TEXT("moved outdoors"), false);
	Object.cell_id = BackRoom;
	Frame.PlayerGuid = PortalId;
	Check(TEXT("the player's own body"), false);
	Frame.PlayerGuid = 0;
	Portal->SetActorHiddenInGame(true);
	Mirror->HideObjectsInUnseenRooms(Frame, Streamer);
	Object.cell_id = 0xC5A9000C;
	Mirror->HideObjectsInUnseenRooms(Frame, Streamer);
	TestTrue(TEXT("what another owner hides stays hidden"), Portal->IsHidden());

	Object.cell_id = BackRoom;
	Mirror->HideObjectsInUnseenRooms(Frame, Streamer);
	Mirror->ShowMirroredActor(Object.object_id);
	TestTrue(TEXT("another owner's show waits for the room"), Portal->IsHidden());
	Object.cell_id = 0xC5A9000C;
	Mirror->HideObjectsInUnseenRooms(Frame, Streamer);
	TestFalse(TEXT("and takes effect once the object leaves it"), Portal->IsHidden());

	constexpr uint32 DrudgeId = 0x80000001;
	AActor* Drudge = World->SpawnActor<AActor>();
	Drudge->SetActorEnableCollision(false);
	Mirror->DyingCreatureActors.Add(DrudgeId, Drudge);
	AcObject& Body = Frame.DyingCreatures.Add(DrudgeId).Object;
	Body.object_id = DrudgeId;
	Body.cell_id = BackRoom;
	Mirror->HideObjectsInUnseenRooms(Frame, Streamer);
	TestTrue(TEXT("a creature dying in the room is hidden too"), Drudge->IsHidden());
	Streamer->State().EnvCellActors.FindOrAdd(BackRoom);
	Mirror->HideObjectsInUnseenRooms(Frame, Streamer);
	TestFalse(TEXT("and shows when the room does"), Drudge->IsHidden());
	TestFalse(TEXT("still without collision"), Drudge->GetActorEnableCollision());
	return true;
}
#endif
