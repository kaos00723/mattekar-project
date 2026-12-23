#include "AcNativeDecalSessionTestAccess.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcNativeRynthTestHost.h"

// Rynth's item actions behind one another, up to the datagram the server gets and the frames Rynth gets.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcNativeRynthItemActionsTest,
	"Mattekar.NativeCore.RynthLink.ItemActions", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

template <>
struct TAcNativeSessionWorkerTestAccess<FAcNativeRynthItemActionsTest>
{
	static bool Run(FAcNativeRynthItemActionsTest& Test);
};

bool FAcNativeRynthItemActionsTest::RunTest(const FString& Parameters)
{
	return TAcNativeSessionWorkerTestAccess<FAcNativeRynthItemActionsTest>::Run(*this);
}

bool TAcNativeSessionWorkerTestAccess<FAcNativeRynthItemActionsTest>::Run(FAcNativeRynthItemActionsTest& Test)
{
	using Fixture = FAcNativeDecalSessionTestAccess;
	namespace Types = AcCore::RynthLink::ActionType;
	constexpr uint32 Player = Fixture::Player;
	constexpr uint32 Tool = 0x80001240;
	constexpr uint32 Junk = 0x80001241;
	constexpr uint32 Loot = 0x80001242;
	constexpr uint32 Kit = 0x80001243;
	constexpr uint32 UseDone = 0x01C7;
	constexpr uint32 Accepted = 0;
	constexpr uint32 Busy = 1;
	constexpr uint32 Refused = 2;
	Fixture::FLoopbackSession Session;
	ISocketSubsystem& Sockets = *ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
	FFakeRynth Rynth(Sockets);
	if (!Test.TestTrue(TEXT("The loopback session opens"), Fixture::OpenLoopbackSession(Session) && Rynth.IsListening()))
	{
		return false;
	}
	FAcNativeSessionWorker& Worker = *Session.Worker;
	Worker.RynthLink = MakeUnique<FAcNativeRynthLink>(Sockets, FAcRynthLinkHello{}, Rynth.DiscoveryPath);
	FAcRynthLinkRequests Requests;
	if (!Test.TestTrue(TEXT("The fake Rynth accepts"), Rynth.Accept(*Worker.RynthLink, 1.0, Requests)))
	{
		return false;
	}
	Rynth.SendText(RynthFrames::HelloAck, TEXT("{\"protocol\":1,\"commandPrefixes\":[],\"features\":[\"action_results\"]}"));
	const double ReadyDeadline = FPlatformTime::Seconds() + 3.0;
	while (!Worker.RynthLink->IsReady() && FPlatformTime::Seconds() < ReadyDeadline)
	{
		Worker.RynthLink->Pump(1.0, Requests);
		FPlatformProcess::Sleep(0.005f);
	}

	const double Now = FPlatformTime::Seconds();
	const auto Inbound = [&](std::initializer_list<uint32> Words) { Fixture::SalvageInbound(Worker, Words); };
	const auto Request = [&](uint32 Id, uint32 Type, uint32 Object, std::vector<uint32_t> Items = {})
	{
		FAcRynthLinkAction Action;
		Action.bTracked = true;
		Action.Id = Id;
		Action.bValid = true;
		Action.Action.Type = Type;
		Action.Action.Object = Object;
		Action.Action.Second = Type == Types::PutItemInContainer ? Player : 0;
		Action.Action.Items = MoveTemp(Items);
		return Action;
	};
	// The game action types the server got since the last call.
	const auto Sent = [&]
	{
		TArray<uint32> SentTypes;
		uint8 Datagram[512]{};
		int32 Read = 0;
		while (Session.Peer->Wait(ESocketWaitConditions::WaitForRead, FTimespan::FromMilliseconds(50))
			&& Session.Peer->Recv(Datagram, sizeof(Datagram), Read))
		{
			for (int32 Offset = 0; Offset + 12 <= Read; Offset += 4)
			{
				uint32 Words[3]{};
				FMemory::Memcpy(Words, Datagram + Offset, sizeof(Words));
				if (Words[0] == 0xF7B1)
				{
					SentTypes.Add(Words[2]);
				}
			}
		}
		return SentTypes;
	};
	// What Rynth heard since the last call: action results as {id, status} and the UseDones, up to a marker selection.
	uint32 Marker = 0x80009000;
	const auto Heard = [&](TArray<TPair<uint32, uint32>>& OutResults)
	{
		int32 UseDones = 0;
		OutResults.Reset();
		Worker.RynthLink->SendSelection(++Marker);
		RynthFrames::FFrame Frame;
		while (Rynth.Read(*Worker.RynthLink, 1.0, Requests, Frame))
		{
			if (Frame.Type == RynthFrames::Selection && Frame.Body == RynthTestWords({Marker}))
			{
				break;
			}
			if (Frame.Type == RynthFrames::ActionResult && Frame.Body.size() == 9)
			{
				uint32 Id = 0;
				FMemory::Memcpy(&Id, Frame.Body.data(), 4);
				OutResults.Emplace(Id, Frame.Body[4]);
			}
			if (Frame.Type == RynthFrames::ServerMessage && Frame.Body == RynthTestWords({0xF7B0, Player, 0, UseDone, 0}))
			{
				++UseDones;
			}
		}
		return UseDones;
	};
	using FResults = TArray<TPair<uint32, uint32>>;
	const auto Result = [](uint32 Id, uint32 Status) { return FResults{TPair<uint32, uint32>(Id, Status)}; };
	FResults Results;

	Inbound({AcCore::CreatePlayerMessageType, Player});
	// A pack with room (weenie flag 0x02).
	Inbound({AcCore::CreateObjectMessageType, Player, 0x11, 0, 0, 0, 0, 0, 0, 0, 0x0002, 0, 0, 0x10, 8, 0x10});
	const auto Describe = [&](uint32 Item, uint32 ItemType)
	{
		Inbound({AcCore::CreateObjectMessageType, Item, 0x11, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, ItemType, 0});
	};
	const auto Own = [&](uint32 Item) { Inbound({0xF7B0, Player, 1, 0x0022, Item, Player, 0, 0}); };
	// A salvageable item needs a material and a workmanship (weenie flags 0x01000000 and 0x80000000).
	const auto DescribeSalvage = [&](uint32 Item)
	{
		Inbound({AcCore::CreateObjectMessageType, Item, 0x11, 0, 0, 0, 0, 0, 0, 0, 0x81000000u, 0, 0, 1, 0, 0x40A00000u, 60});
	};
	Describe(Tool, AcCore::SalvageToolItemType);
	Own(Tool);
	DescribeSalvage(Junk);
	Own(Junk);
	Describe(Loot, 1);
	Sent();
	Heard(Results);

	// #9335: a salvage in the same instant as a pickup goes out when the pickup settles.
	Worker.RunRynthActions({Request(1, Types::PutItemInContainer, Loot), Request(2, Types::Salvage, Tool, {Junk})}, Now);
	Test.TestTrue(TEXT("Only the pickup goes at once"), Sent() == TArray<uint32>{0x0019});
	Heard(Results);
	Test.TestTrue(TEXT("and only it is answered"), Results == Result(1, Accepted));
	Worker.RunRynthActions({Request(3, Types::Salvage, Tool, {Junk})}, Now + 0.5);
	Heard(Results);
	Test.TestTrue(TEXT("A second salvage does not wait behind the first"), Results == Result(3, Busy));
	Own(Loot);
	// An action in the same pump comes after the salvage that waited.
	Worker.RunRynthActions({Request(4, Types::Drop, Loot)}, Now + 1.0);
	Test.TestTrue(TEXT("The salvage goes first, then the drop"), Sent() == TArray<uint32>{0x027D, 0x001B});
	Test.TestEqual(TEXT("A pickup Rynth asked for as a move ends with no UseDone"), Heard(Results), 0);
	Test.TestTrue(TEXT("Each gets one answer"), Results.Num() == 2 && Results[0] == TPair<uint32, uint32>(2, Accepted)
		&& Results[1] == TPair<uint32, uint32>(4, Accepted));

	// The server never answers the drop: the salvage is given up before Rynth opens the panel (3 s).
	Worker.RunRynthActions({Request(5, Types::Salvage, Tool, {Junk})}, Now + 2.0);
	Worker.RunRynthActions({}, Now + 4.4);
	Heard(Results);
	Test.TestTrue(TEXT("Still waiting"), Results.IsEmpty());
	// The route is free again, but too late for it.
	Inbound({0xF7B0, Player, 1, 0x019A, Loot});
	Worker.RunRynthActions({}, Now + 4.6);
	Worker.RunRynthActions({}, Now + 4.7);
	Heard(Results);
	Test.TestTrue(TEXT("Then busy, once"), Results == Result(5, Busy));
	Test.TestTrue(TEXT("and nothing was sent"), Sent().IsEmpty());

	// Behind the player's own salvage the item route is free: an item action does not pass the held salvage.
	const TOptional<uint64> EarlierSalvage = Worker.SalvageRequest;
	Worker.SalvageRequest = 7;
	Worker.RunRynthActions({Request(10, Types::Salvage, Tool, {Junk}), Request(11, Types::Drop, Junk)}, Now + 4.8);
	Heard(Results);
	Test.TestTrue(TEXT("The drop after a held salvage is busy"), Results == Result(11, Busy));
	Test.TestTrue(TEXT("and not sent"), Sent().IsEmpty());
	Worker.SalvageRequest = EarlierSalvage;
	Worker.RunRynthActions({}, Now + 4.9);
	Test.TestTrue(TEXT("The salvage keeps its item"), Sent() == TArray<uint32>{0x027D});
	Heard(Results);
	Test.TestTrue(TEXT("and is accepted"), Results == Result(10, Accepted));

	// A tool the player does not own is refused at once, not held.
	Worker.RunRynthActions({Request(6, Types::Salvage, Loot, {Junk})}, Now + 5.0);
	Heard(Results);
	Test.TestTrue(TEXT("A refusal does not wait"), Results == Result(6, Refused));

	// #9334: a use of an item on the ground goes out as a move, which the server ends with no UseDone.
	Inbound({AcCore::DeleteObjectMessageType, Loot, 0});
	Describe(Loot, 1);
	Worker.RunRynthActions({Request(7, Types::Use, Loot)}, Now + 6.0);
	Test.TestTrue(TEXT("The use picks the item up"), Sent() == TArray<uint32>{0x0019});
	Test.TestEqual(TEXT("It has not ended yet"), Heard(Results), 0);
	Test.TestTrue(TEXT("It is accepted"), Results == Result(7, Accepted));
	Own(Loot);
	Test.TestEqual(TEXT("Rynth hears that its use ended"), Heard(Results), 1);
	Worker.ExpireInventory(FPlatformTime::Seconds() + 60.0);
	Test.TestEqual(TEXT("once"), Heard(Results), 0);

	// The same when the server never answers the move.
	Inbound({AcCore::DeleteObjectMessageType, Loot, 0});
	Describe(Loot, 1);
	Worker.RunRynthActions({Request(8, Types::Use, Loot)}, Now + 7.0);
	Heard(Results);
	Worker.ExpireInventory(Now + 60.0);
	Test.TestEqual(TEXT("Rynth hears that a lost pickup ended"), Heard(Results), 1);

	// A use the server ends itself gets no second UseDone.
	// Usable from the pack (weenie flag 0x10).
	Inbound({AcCore::CreateObjectMessageType, Kit, 0x11, 0, 0, 0, 0, 0, 0, 0, 0x10, 0, 0, 0x80, 0, 0x8});
	Own(Kit);
	Sent();
	Heard(Results);
	Worker.RunRynthActions({Request(9, Types::Use, Kit)}, Now + 8.0);
	Test.TestTrue(TEXT("A plain use goes as a use"), Sent() == TArray<uint32>{0x0036});
	Inbound({0xF7B0, Player, 1, UseDone, 0});
	Test.TestEqual(TEXT("Its end is the server's alone"), Heard(Results), 0);
	return true;
}

#endif
