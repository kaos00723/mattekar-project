#include "AcNativeDecalSessionTestAccess.h"
#include "AcNativeCharacterData.h"
#include "AcNativeRynthLink.h"
#include "AcCore/AcRynthLink.h"

#if WITH_DEV_AUTOMATION_TESTS

// Rynth's actions that draft 0.5 of its spec does not list (#9128, #9234), up to the datagram the server gets.

// #9128: Rynth's raises and trains take the sheet's one slot and are answered when sent.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcNativeRynthAdvanceTest,
	"Mattekar.NativeCore.RynthLink.Advance", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

template <>
struct TAcNativeSessionWorkerTestAccess<FAcNativeRynthAdvanceTest>
{
	static bool Run(FAcNativeRynthAdvanceTest& Test);
};

bool FAcNativeRynthAdvanceTest::RunTest(const FString& Parameters)
{
	return TAcNativeSessionWorkerTestAccess<FAcNativeRynthAdvanceTest>::Run(*this);
}

bool TAcNativeSessionWorkerTestAccess<FAcNativeRynthAdvanceTest>::Run(FAcNativeRynthAdvanceTest& Test)
{
	using Fixture = FAcNativeDecalSessionTestAccess;
	using AcCore::RynthLink::EActionStatus;
	namespace Types = AcCore::RynthLink::ActionType;
	Fixture::FLoopbackSession Session;
	if (!Test.TestTrue(TEXT("The loopback session opens"), Fixture::OpenLoopbackSession(Session)))
	{
		return false;
	}
	FAcNativeSessionWorker& Worker = *Session.Worker;
	const double Now = FPlatformTime::Seconds();
	const auto Run = [&](uint32 Type, uint32 Target, uint32 Amount)
	{
		AcCore::RynthLink::FAction Action{};
		Action.Type = Type;
		Action.Object = Target;
		Action.Second = Amount;
		return Worker.RunRynthAction(Action, Now);
	};
	const auto WasSent = [&](uint32 Type, uint32 Target, uint32 Amount)
	{
		const uint32 Expected[] = {0xF7B1, Worker.LastActionSequence.load(), Type, Target, Amount};
		uint8 Datagram[512]{};
		int32 Read = 0;
		return Session.Peer->Wait(ESocketWaitConditions::WaitForRead, FTimespan::FromSeconds(1))
			&& Session.Peer->Recv(Datagram, sizeof(Datagram), Read) && Read >= static_cast<int32>(sizeof(Expected))
			&& FMemory::Memcmp(Datagram + Read - sizeof(Expected), Expected, sizeof(Expected)) == 0;
	};
	const auto Update = [&](uint32 Opcode, std::initializer_list<uint32> Words)
	{
		TArray<uint8> Packet;
		Packet.Append(reinterpret_cast<const uint8*>(&Opcode), sizeof(Opcode));
		Packet.Add(1);
		Packet.Append(reinterpret_cast<const uint8*>(Words.begin()), Words.size() * sizeof(uint32));
		Worker.HandleMessage(Packet.GetData(), Packet.Num(), 0, Now);
		Worker.PumpCharacterAdvance(Now);
	};

	Test.TestEqual(TEXT("Nothing is raised before the character is known"), Run(Types::RaiseAttribute, 1, 110), EActionStatus::Refused);
	AcCore::FQualityTables& Tables = Worker.QualityTables.emplace();
	Tables.AttributeExperience = {0, 110, 277, 500};
	Tables.Skills.emplace(7, AcCore::FSkillFormula{});
	// Strength at no ranks, and 1100 XP to spend.
	const uint32 Login[] = {0xF7B0, Fixture::Player, 1, 0x13, 0x80, 1, 0x00080001, 2, 1100, 0,
		1, Fixture::Player, 1, 0, 90, 0, 0, 0, 0, 0, 0};
	Worker.HandleMessage(reinterpret_cast<const uint8*>(Login), sizeof(Login), 0, Now);

	Test.TestEqual(TEXT("More XP than there is"), Run(Types::RaiseAttribute, 1, 1101), EActionStatus::Refused);
	Test.TestEqual(TEXT("An unknown attribute"), Run(Types::RaiseAttribute, 9, 110), EActionStatus::Refused);
	Test.TestEqual(TEXT("An untrained skill"), Run(Types::RaiseSkill, 7, 110), EActionStatus::Refused);
	Test.TestEqual(TEXT("More credits than there are"), Run(Types::TrainSkill, 7, 4), EActionStatus::Refused);
	Test.TestFalse(TEXT("A refusal holds no slot"), Worker.PendingCharacterAdvance.IsSet());

	// Two ranks' worth and some over, more than any one quote: it goes as asked.
	Test.TestEqual(TEXT("A raise of any amount"), Run(Types::RaiseAttribute, 1, 300), EActionStatus::Accepted);
	Test.TestTrue(TEXT("The raise reaches the server"), WasSent(Types::RaiseAttribute, 1, 300));
	Test.TestEqual(TEXT("A second one waits for the first"), Run(Types::RaiseAttribute, 1, 100), EActionStatus::Busy);
	FAcNativeCharacterAdvanceRequest Sheet{1, 1, Fixture::Player, Worker.CharacterRevision,
		AC_CHARACTER_OPERATION_RAISE_ATTRIBUTE_1, 1, 200};
	uint32 Sequence = 0;
	Test.TestFalse(TEXT("So does the sheet's"), Worker.RequestCharacterAdvance(Sheet, Sequence));
	Update(0x02CF, {2, 800, 0});
	Update(0x02E3, {1, 2, 90, 300});
	uint32 Cursor = 0;
	FAcNativeCharacterAdvanceResult Result;
	Test.TestFalse(TEXT("Rynth's raise is no result of the sheet's"), Worker.CopyCharacterAdvanceResult(Cursor, Result));

	// A Decal raise of the same stat, still in flight when the sheet's goes, is not the sheet's raise.
	AcDecal::FRequest Decal{};
	Decal.Action = AcDecal::EAction::AddAttributeExp;
	Decal.First = 1;
	Decal.Second = 30;
	Test.TestEqual(TEXT("A Decal raise goes"), Worker.SendDecalExperience(Decal), AcDecal::EResult::Succeeded);
	Test.TestTrue(TEXT("It reaches the server"), WasSent(Types::RaiseAttribute, 1, 30));
	Sheet.Revision = Worker.CharacterRevision;
	Test.TestTrue(TEXT("The sheet raises again once it landed"), Worker.RequestCharacterAdvance(Sheet, Sequence));
	Test.TestEqual(TEXT("Rynth waits for the sheet's raise"), Run(Types::RaiseAttribute, 1, 100), EActionStatus::Busy);
	Worker.PumpCharacterAdvance(Now);
	Test.TestTrue(TEXT("The sheet's raise reaches the server"), WasSent(Types::RaiseAttribute, 1, 200));
	Update(0x02E3, {1, 2, 90, 330});
	Test.TestFalse(TEXT("The earlier Decal raise does not confirm the sheet's"), Worker.CopyCharacterAdvanceResult(Cursor, Result));
	// Nor is one sent during the wait.
	Decal.Second = 50;
	Test.TestEqual(TEXT("A Decal raise still goes"), Worker.SendDecalExperience(Decal), AcDecal::EResult::Succeeded);
	Test.TestTrue(TEXT("It reaches the server too"), WasSent(Types::RaiseAttribute, 1, 50));
	Update(0x02E3, {1, 2, 90, 380});
	Test.TestFalse(TEXT("The Decal raise does not confirm the sheet's"), Worker.CopyCharacterAdvanceResult(Cursor, Result));
	Update(0x02E3, {1, 3, 90, 580});
	Test.TestTrue(TEXT("The sheet gets its own result"), Worker.CopyCharacterAdvanceResult(Cursor, Result)
		&& Result.Request.RequestId == Sheet.RequestId && Result.State == AC_CHARACTER_TERMINAL_SUCCEEDED);
	Test.TestEqual(TEXT("A capped attribute"), Run(Types::RaiseAttribute, 1, 100), EActionStatus::Refused);

	// A server whose raises are free: the Decal raise landed as a rank alone, so the sheet's own rank is its raise.
	Update(0x02E3, {1, 0, 90, 0});
	Test.TestEqual(TEXT("A free Decal raise goes"), Worker.SendDecalExperience(Decal), AcDecal::EResult::Succeeded);
	Test.TestTrue(TEXT("It reaches the server as well"), WasSent(Types::RaiseAttribute, 1, 50));
	Update(0x02E3, {1, 1, 90, 0});
	const std::optional<AcCore::FCharacterAdvanceQuote> Quote = AcCore::QuoteCharacterAdvance(
		*Worker.WorldState.GetQualities(), Tables, AcCore::ECharacterAdvanceAction::RaiseAttribute, 1, 1);
	if (!Test.TestTrue(TEXT("The next rank has a quote"), Quote.has_value()))
	{
		return false;
	}
	Sheet = {2, 1, Fixture::Player, Worker.CharacterRevision, AC_CHARACTER_OPERATION_RAISE_ATTRIBUTE_1, 1, Quote->Cost};
	Test.TestTrue(TEXT("The sheet raises after it"), Worker.RequestCharacterAdvance(Sheet, Sequence));
	Worker.PumpCharacterAdvance(Now);
	Test.TestTrue(TEXT("The sheet's free raise reaches the server"), WasSent(Types::RaiseAttribute, 1, Quote->Cost));
	Test.TestFalse(TEXT("It is not done yet"), Worker.CopyCharacterAdvanceResult(Cursor, Result));
	Update(0x02E3, {1, 2, 90, 0});
	Test.TestTrue(TEXT("The sheet's free raise is confirmed"), Worker.CopyCharacterAdvanceResult(Cursor, Result)
		&& Result.Request.RequestId == Sheet.RequestId && Result.State == AC_CHARACTER_TERMINAL_SUCCEEDED);

	Test.TestEqual(TEXT("A free train"), Run(Types::TrainSkill, 7, 0), EActionStatus::Accepted);
	Test.TestTrue(TEXT("The train reaches the server"), WasSent(Types::TrainSkill, 7, 0));
	// The server never answers: the slot frees at its deadline.
	Worker.PumpCharacterAdvance(Now + 11.0);
	Test.TestFalse(TEXT("An unanswered train frees the slot"), Worker.PendingCharacterAdvance.IsSet());
	Update(0x02DD, {7, 0x00010000, AC_CHARACTER_CLASS_TRAINED, 0, 0, 0, 0, 0});
	Test.TestEqual(TEXT("A trained skill is not trained again"), Run(Types::TrainSkill, 7, 0), EActionStatus::Refused);
	Test.TestEqual(TEXT("But it can be raised"), Run(Types::RaiseSkill, 7, 100), EActionStatus::Accepted);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcNativeRynthDropTest,
	"Mattekar.NativeCore.RynthLink.Drop", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

template <>
struct TAcNativeSessionWorkerTestAccess<FAcNativeRynthDropTest>
{
	static bool Run(FAcNativeRynthDropTest& Test);
};

bool FAcNativeRynthDropTest::RunTest(const FString& Parameters)
{
	return TAcNativeSessionWorkerTestAccess<FAcNativeRynthDropTest>::Run(*this);
}

bool TAcNativeSessionWorkerTestAccess<FAcNativeRynthDropTest>::Run(FAcNativeRynthDropTest& Test)
{
	using Fixture = FAcNativeDecalSessionTestAccess;
	using AcCore::RynthLink::EActionStatus;
	constexpr uint32 Stack = 0x80001230;
	constexpr uint32 Grounded = 0x80001231;
	Fixture::FLoopbackSession Session;
	if (!Test.TestTrue(TEXT("The loopback session opens"), Fixture::OpenLoopbackSession(Session)))
	{
		return false;
	}
	FAcNativeSessionWorker& Worker = *Session.Worker;
	// An inventory action is answered by what the session's link saw it send, as RunRynthActions sets it up.
	Worker.RynthLink = MakeUnique<FAcNativeRynthLink>(*ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM),
		FAcRynthLinkHello{}, FString());
	const auto Drop = [&](uint32 Item)
	{
		Worker.RynthSend = {};
		Worker.RynthSend.bActive = true;
		AcCore::RynthLink::FAction Action{};
		Action.Type = AcCore::RynthLink::ActionType::Drop;
		Action.Object = Item;
		return Worker.RunRynthAction(Action, FPlatformTime::Seconds());
	};
	Fixture::SalvageInbound(Worker, {AcCore::CreatePlayerMessageType, Fixture::Player});
	for (const uint32 Item : {Stack, Grounded})
	{
		// A stack of 5 of 10 (weenie flags 0x1000 and 0x2000).
		Fixture::SalvageInbound(Worker, {AcCore::CreateObjectMessageType, Item, 0x11, 0, 0, 0, 0, 0, 0, 0,
			0x3000, 0, 0, 0x20, 0, (10u << 16) | 5u});
	}
	Fixture::SalvageInbound(Worker, {0xF7B0, Fixture::Player, 1, 0x0022, Stack, Fixture::Player, 0, 0});

	Test.TestEqual(TEXT("An item the player does not hold"), Drop(Grounded), EActionStatus::Refused);
	Test.TestEqual(TEXT("An unknown item"), Drop(0x80001239), EActionStatus::Refused);
	Test.TestEqual(TEXT("A held stack"), Drop(Stack), EActionStatus::Accepted);
	const uint32 Expected[] = {0xF7B1, Worker.LastActionSequence.load(), 0x001B, Stack};
	uint8 Datagram[512]{};
	int32 Read = 0;
	Test.TestTrue(TEXT("The whole stack goes to the server as one drop"),
		Session.Peer->Wait(ESocketWaitConditions::WaitForRead, FTimespan::FromSeconds(1))
		&& Session.Peer->Recv(Datagram, sizeof(Datagram), Read) && Read >= static_cast<int32>(sizeof(Expected))
		&& FMemory::Memcmp(Datagram + Read - sizeof(Expected), Expected, sizeof(Expected)) == 0);
	Test.TestEqual(TEXT("A second drop waits for the first"), Drop(Stack), EActionStatus::Busy);
	return true;
}

// #9234: each recall goes out as the player's typed command does, through the gameplay queue.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcNativeRynthRecallTest,
	"Mattekar.NativeCore.RynthLink.Recall", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

template <>
struct TAcNativeSessionWorkerTestAccess<FAcNativeRynthRecallTest>
{
	static bool Run(FAcNativeRynthRecallTest& Test);
};

bool FAcNativeRynthRecallTest::RunTest(const FString& Parameters)
{
	return TAcNativeSessionWorkerTestAccess<FAcNativeRynthRecallTest>::Run(*this);
}

bool TAcNativeSessionWorkerTestAccess<FAcNativeRynthRecallTest>::Run(FAcNativeRynthRecallTest& Test)
{
	using Fixture = FAcNativeDecalSessionTestAccess;
	using AcCore::RynthLink::EActionStatus;
	Fixture::FLoopbackSession Session;
	if (!Test.TestTrue(TEXT("The loopback session opens"), Fixture::OpenLoopbackSession(Session)))
	{
		return false;
	}
	FAcNativeSessionWorker& Worker = *Session.Worker;
	const double Now = FPlatformTime::Seconds();
	// The first pump sends the session's own login queries: take those off the wire.
	Worker.PumpGameplay(Now);
	while (Session.Peer->Wait(ESocketWaitConditions::WaitForRead, FTimespan::FromMilliseconds(100)))
	{
		uint8 Login[512]{};
		int32 Read = 0;
		if (!Session.Peer->Recv(Login, sizeof(Login), Read))
		{
			break;
		}
	}
	AcCore::RynthLink::FAction Recall{};
	for (const uint32 Type : {0x0063u, 0x0262u, 0x0278u, 0x028Du, 0x02ABu})
	{
		Recall.Type = Type;
		Test.TestEqual(FString::Printf(TEXT("Recall 0x%04X is accepted"), Type), Worker.RunRynthAction(Recall, Now),
			EActionStatus::Accepted);
		Worker.PumpGameplay(Now);
		const uint32 Expected[] = {0xF7B1, Worker.LastActionSequence.load(), Type};
		uint8 Datagram[512]{};
		int32 Read = 0;
		Test.TestTrue(FString::Printf(TEXT("Recall 0x%04X reaches the server with no payload"), Type),
			Session.Peer->Wait(ESocketWaitConditions::WaitForRead, FTimespan::FromSeconds(1))
			&& Session.Peer->Recv(Datagram, sizeof(Datagram), Read) && Read >= static_cast<int32>(sizeof(Expected))
			&& FMemory::Memcmp(Datagram + Read - sizeof(Expected), Expected, sizeof(Expected)) == 0);
	}
	// A full command queue is the player's "busy" too.
	EActionStatus Status = EActionStatus::Accepted;
	for (int32 Index = 0; Index < 64 && Status == EActionStatus::Accepted; ++Index)
	{
		Status = Worker.RunRynthAction(Recall, Now);
	}
	Test.TestEqual(TEXT("A recall behind a full queue is busy"), Status, EActionStatus::Busy);
	return true;
}

#endif
