#include "AcNativeSessionWorker.h"
#include "AcNativeDecalChannel.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "HAL/PlatformTime.h"
#include "HAL/UnrealMemory.h"
#include "Misc/AutomationTest.h"
#include "SocketSubsystem.h"
#include "Sockets.h"

THIRD_PARTY_INCLUDES_START
#include "ac_bridge_protocol.h"
THIRD_PARTY_INCLUDES_END

// #8878: a use of another object inside ItemUseInterval is sent once the interval passes, not dropped. A plugin was
// told its dropped use went (#5643), so a summon followed at once by a corpse open lost the corpse open.

using FAcNativeItemUsePacingTestAccess = TAcNativeSessionWorkerTestAccess<struct FAcNativeItemUsePacingTestAccessTag>;
template <>
struct TAcNativeSessionWorkerTestAccess<FAcNativeItemUsePacingTestAccessTag>
{
	static constexpr uint32 Player = 0x50001234;
	static constexpr double Interval = FAcNativeSessionWorker::ItemUseInterval;

	static TUniquePtr<FAcNativeSessionWorker> MakeWorker()
	{
		FString Password;
		TUniquePtr<FAcNativeSessionWorker> Worker = MakeUnique<FAcNativeSessionWorker>(
			*ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM), TEXT("127.0.0.1"), 9000,
			TEXT("fixture"), Password, FString());
		Worker->PlayerId = Player;
		return Worker;
	}

	/** A connected loopback transport, so sent game actions are accepted and counted. */
	static bool ConnectLoopback(FAcNativeSessionWorker& Worker, FUniqueSocket& OutPeer,
		TSharedRef<FInternetAddr>& OutDestination)
	{
		ISocketSubsystem& Sockets = *ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
		OutPeer = Sockets.CreateUniqueSocket(NAME_DGram, TEXT("Item use pacing peer"), FNetworkProtocolTypes::IPv4);
		const TSharedRef<FInternetAddr> PeerAddress = Sockets.CreateInternetAddr(FNetworkProtocolTypes::IPv4);
		PeerAddress->SetIp(0x7F000001u);
		PeerAddress->SetPort(0);
		Worker.Socket = Sockets.CreateUniqueSocket(NAME_DGram, TEXT("Item use pacing client"), FNetworkProtocolTypes::IPv4);
		Worker.SendAddress = &OutDestination.Get();
		if (!OutPeer || !OutPeer->Bind(*PeerAddress) || !Worker.Socket)
		{
			return false;
		}
		PeerAddress->SetPort(OutPeer->GetPortNo());
		constexpr uint8 Challenge[] = {
			0, 0, 0, 0, 0, 0, 4, 0, 0x80, 0x96, 0xEC, 0x22, 11, 0, 5, 0, 32, 0, 7, 0,
			0, 0, 0, 0, 0, 0, 0x50, 0x40, 0x88, 0x77, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11,
			0x33, 0x22, 0xBB, 0xAA, 0x78, 0x56, 0x34, 0x12, 0, 0, 0, 0, 1, 2, 3, 4
		};
		constexpr uint8 Confirm[] = {1, 0, 0, 0, 0, 0, 0, 0, 0xE9, 0x70, 0xFD, 0xBA, 11, 0, 5, 0, 0, 0, 7, 0};
		const AcCore::FTransportEndpoint Endpoint{{127, 0, 0, 1}, static_cast<uint16>(PeerAddress->GetPort())};
		const double Now = FPlatformTime::Seconds();
		Worker.Connection.BeginLogin(Endpoint, {}, Now);
		Worker.Connection.Receive(Endpoint, Challenge, sizeof(Challenge), Now);
		return Worker.Connection.Receive(Endpoint, Confirm, sizeof(Confirm), Now).State == AcCore::ETransportState::Connected;
	}

	static void Deliver(FAcNativeSessionWorker& Worker, std::initializer_list<uint32> Words)
	{
		Worker.HandleMessage(reinterpret_cast<const uint8*>(Words.begin()), Words.size() * sizeof(uint32), 0, 0.0);
	}

	/** A remotely useable object on the ground near the player: a corpse, or (bCorpse false) an object that opens nothing. */
	static void Place(FAcNativeSessionWorker& Worker, uint32 Id, bool bCorpse)
	{
		constexpr uint32 HasPosition = 1u << 15;
		constexpr uint32 HasUseability = 1u << 4;
		constexpr uint32 Ten = 0x41200000u;
		constexpr uint32 Fifteen = 0x41700000u;
		constexpr uint32 One = 0x3F800000u;
		constexpr uint32 ContainerType = 0x200u;
		constexpr uint32 MiscType = 0x80u;
		constexpr uint32 OpenableStuckCorpse = 0x2005u;
		constexpr uint32 CannotPickUp = 0x4u;
		constexpr uint32 UsableRemote = 0x20u;
		Deliver(Worker, {0xF745, Id, 0x11, HasPosition, 0, 0xDA55001D, Fifteen, Ten, 0, One, 0, 0, 0,
			0, 0, 0, 0, 0, HasUseability, 0, 0x03450321, bCorpse ? ContainerType : MiscType,
			bCorpse ? OpenableStuckCorpse : CannotPickUp, UsableRemote});
	}

	/** The player in world, with a useable object and a corpse near it. */
	static void EnterWorld(FAcNativeSessionWorker& Worker, uint32 Object, uint32 Corpse)
	{
		Worker.Publish(EAcNativeSessionPhase::InWorld);
		Worker.GameplayCommands.Open();
		Deliver(Worker, {AcCore::CreatePlayerMessageType, Player});
		Place(Worker, Object, false);
		Place(Worker, Corpse, true);
	}

	/** The gameplay pump's dispatch of the queued item action, without its other ticks. */
	static bool SendQueued(FAcNativeSessionWorker& Worker, double Now)
	{
		FAcNativeGameplayCommand Command;
		if (!Worker.GameplayCommands.Dequeue(Command))
		{
			return false;
		}
		const FAcNativeInventoryCommand* Inventory = std::get_if<FAcNativeInventoryCommand>(&Command);
		if (Inventory)
		{
			Worker.SendInventory(*Inventory, Now);
		}
		return Inventory != nullptr;
	}

	static void PumpDeferred(FAcNativeSessionWorker& Worker, double Now) { Worker.PumpDeferredItemUse(Now); }
	static void SendDecalUse(FAcNativeSessionWorker& Worker, uint32 ItemId, uint64 Ticket, double Now)
	{
		Worker.SendDecalInventory(AcCore::FInventoryIntent{AcCore::EInventoryIntent::Use, ItemId}, Ticket, Now);
	}
	static void AttachDecal(FAcNativeSessionWorker& Worker) { Worker.Decal = MakeUnique<FAcNativeDecalChannel>(); }
	static uint32 Sent(const FAcNativeSessionWorker& Worker) { return Worker.LastActionSequence.load(); }
	static double LastUse(const FAcNativeSessionWorker& Worker) { return Worker.LastItemUse; }
	static uint64 DeferredTicket(const FAcNativeSessionWorker& Worker)
	{
		return Worker.DeferredItemUse ? Worker.DeferredItemUseTicket : 0;
	}
	static bool IsDeferred(const FAcNativeSessionWorker& Worker) { return Worker.DeferredItemUse.IsSet(); }
	static uint32 PendingItem(const FAcNativeSessionWorker& Worker) { return Worker.PendingInventoryItem; }
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcNativeItemUsePacingTest,
	"Mattekar.NativeCore.Gameplay.ItemUsePacing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcNativeItemUsePacingTest::RunTest(const FString& Parameters)
{
	using Access = FAcNativeItemUsePacingTestAccess;
	using Result = EAcNativeGameplayResult;
	constexpr uint32 First = 0x80002002u;
	constexpr uint32 Second = 0x80002003u;
	const AcCore::FInventoryIntent UseFirst{AcCore::EInventoryIntent::Use, First};
	const AcCore::FInventoryIntent UseSecond{AcCore::EInventoryIntent::Use, Second};
	const AcCore::FInventoryIntent MoveSecond{AcCore::EInventoryIntent::Move, Second};
	ISocketSubsystem& Sockets = *ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);

	// The player's (and a UI request's) path: two uses of different objects 10 ms apart.
	{
		TUniquePtr<FAcNativeSessionWorker> Worker = Access::MakeWorker();
		FUniqueSocket Peer;
		TSharedRef<FInternetAddr> Destination = Sockets.CreateInternetAddr(FNetworkProtocolTypes::IPv4);
		if (!TestTrue(TEXT("loopback transport connects"), Access::ConnectLoopback(*Worker, Peer, Destination)))
		{
			return false;
		}
		Access::EnterWorld(*Worker, First, Second);
		TestTrue(TEXT("the first use queues"), Worker->RequestInventory(UseFirst, 42) == Result::Queued);
		TestTrue(TEXT("and is dispatched"), Access::SendQueued(*Worker, 1.0));
		TestEqual(TEXT("the first use is sent"), Access::Sent(*Worker), 1u);
		TestTrue(TEXT("a use of another object queues behind it"), Worker->RequestInventory(UseSecond, 43) == Result::Queued);
		TestTrue(TEXT("and is dispatched 10 ms later"), Access::SendQueued(*Worker, 1.01));
		TestEqual(TEXT("inside the interval it is held, not sent"), Access::Sent(*Worker), 1u);
		TestTrue(TEXT("held, not refused"), Access::IsDeferred(*Worker));
		FAcNativeInventoryResult Settled{};
		TestTrue(TEXT("the released first use settles as sent"), Worker->TakeInventoryResult(Settled) &&
			Settled.RequestId == 42 && Settled.State == AC_INVENTORY_OPERATION_SUCCEEDED);
		TestFalse(TEXT("the held use has no result yet"), Worker->TakeInventoryResult(Settled));
		TestTrue(TEXT("the held use keeps the item route"), Worker->RequestInventory(MoveSecond, 44) == Result::Busy);
		Access::PumpDeferred(*Worker, 1.1);
		TestEqual(TEXT("not before the interval"), Access::Sent(*Worker), 1u);
		const double Due = Access::LastUse(*Worker) + Access::Interval;
		Access::PumpDeferred(*Worker, Due);
		TestEqual(TEXT("the second use is sent when the interval passes"), Access::Sent(*Worker), 2u);
		TestEqual(TEXT("and it is the second object's use"), Access::PendingItem(*Worker), Second);
		TestFalse(TEXT("nothing stays held"), Access::IsDeferred(*Worker));

		// A repeat on the same object inside the interval is still dropped, so a double use cannot open and close it.
		TestTrue(TEXT("a repeat use queues"), Worker->RequestInventory(UseSecond, 45) == Result::Queued);
		TestTrue(TEXT("and is dispatched"), Access::SendQueued(*Worker, Due + 0.01));
		TestFalse(TEXT("a same-object repeat is not held"), Access::IsDeferred(*Worker));
		Access::PumpDeferred(*Worker, Due + 1.0);
		TestEqual(TEXT("and never sent"), Access::Sent(*Worker), 2u);
		FAcNativeInventoryResult Refused{};
		while (Worker->TakeInventoryResult(Refused) && Refused.RequestId != 45)
		{
		}
		TestTrue(TEXT("it is refused as not ready"), Refused.RequestId == 45 &&
			Refused.State == AC_INVENTORY_OPERATION_FAILED && Refused.Error == AC_INVENTORY_ERROR_NATIVE_NOT_READY);
	}

	// A plugin's path (#8878's report): the summon, then the corpse a few ms later.
	{
		TUniquePtr<FAcNativeSessionWorker> Worker = Access::MakeWorker();
		FUniqueSocket Peer;
		TSharedRef<FInternetAddr> Destination = Sockets.CreateInternetAddr(FNetworkProtocolTypes::IPv4);
		if (!TestTrue(TEXT("loopback transport connects"), Access::ConnectLoopback(*Worker, Peer, Destination)))
		{
			return false;
		}
		Access::AttachDecal(*Worker);
		Access::EnterWorld(*Worker, First, Second);
		Access::SendDecalUse(*Worker, First, 7, 1.0);
		TestEqual(TEXT("the plugin's first use is sent"), Access::Sent(*Worker), 1u);
		Access::SendDecalUse(*Worker, Second, 8, 1.01);
		TestEqual(TEXT("the plugin's next use is held, not refused busy"), Access::DeferredTicket(*Worker), uint64{8});
		Access::PumpDeferred(*Worker, Access::LastUse(*Worker) + Access::Interval);
		TestEqual(TEXT("and sent when the interval passes"), Access::Sent(*Worker), 2u);
		TestEqual(TEXT("for the second object"), Access::PendingItem(*Worker), Second);

		// The corpse is still opening: another plugin use waits for it, so the tracker keeps the corpse's contents.
		constexpr uint32 Third = 0x80002004u;
		Access::Place(*Worker, Third, true);
		Access::SendDecalUse(*Worker, Third, 9, 2.0);
		TestEqual(TEXT("a plugin use behind an opening corpse is not held"), Access::DeferredTicket(*Worker), uint64{0});
		TestEqual(TEXT("nor sent"), Access::Sent(*Worker), 2u);
		TestEqual(TEXT("and the corpse is still the pending use"), Access::PendingItem(*Worker), Second);
	}
	return true;
}

#endif
