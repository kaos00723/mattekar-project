#include "AcNativeSessionWorker.h"

// Native session tests for a Decal plugin's salvage panel (Windows only).
#if WITH_DEV_AUTOMATION_TESTS && PLATFORM_WINDOWS

#include "AcNativeDecalSessionTestAccess.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcNativeDecalSalvageTest,
	"Mattekar.NativeCore.Gameplay.DecalSalvage", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcNativeDecalSalvageTest::RunTest(const FString&)
{
	using Access = FAcNativeDecalSessionTestAccess;
	using AcDecal::EAction;
	using AcDecal::EResult;
	Access::FLoopbackSession Session;
	if (!TestTrue(TEXT("native transport and pipe open"), Access::OpenLoopbackSession(Session)))
	{
		return false;
	}
	const FUniqueSocket& Peer = Session.Peer;
	const TUniquePtr<FAcNativeSessionWorker>& Worker = Session.Worker;
	Access::SalvageInbound(*Worker, {AcCore::CreatePlayerMessageType, Access::Player});
	// Settle the startup ownership query before measuring gameplay sends.
	Access::SalvageInbound(*Worker, {0xF7B0, Access::Player, 1, 0x0226, 0});
	constexpr uint32 Tool = 0x80001230;
	constexpr uint32 First = 0x80001231;
	constexpr uint32 Second = 0x80001232;
	Access::SalvageInbound(*Worker, {AcCore::CreateObjectMessageType, Tool, 0x11, 0, 0, 0, 0, 0, 0, 0,
		0, 0, 0, 0x20000000, 0});
	uint32 PlacementSequence = 2;
	Access::SalvageInbound(*Worker, {0xF7B0, Access::Player, PlacementSequence++, 0x0022, Tool, Access::Player, 0, 0});
	for (uint32 Item : {First, Second})
	{
		// The material and workmanship fields describe an eligible bronze item.
		Access::SalvageInbound(*Worker, {AcCore::CreateObjectMessageType, Item, 0x11, 0, 0, 0, 0, 0, 0, 0,
			0x81000000, 0, 0, 1, 0, 0x40A00000, 58});
		Access::SalvageInbound(*Worker, {0xF7B0, Access::Player, PlacementSequence++, 0x0022, Item, Access::Player, 0, 0});
	}
	const auto Call = [&](EAction Action, uint32 Item = 0)
	{
		return Access::Exchange(*Worker, Action, Access::Player, Item);
	};
	TestTrue(TEXT("closed add is acknowledged"), Call(EAction::SalvagePanelAdd, First) == EResult::Succeeded);
	TestTrue(TEXT("closed submit is acknowledged"), Call(EAction::SalvagePanelSalvage) == EResult::Succeeded);
	TestTrue(TEXT("SDK UseItem opens the current player's Ust"), Call(EAction::UseItem, Tool) == EResult::Succeeded
		&& Worker->CopySalvagePanel().ToolId == Tool);
	TestTrue(TEXT("empty submit is acknowledged"), Call(EAction::SalvagePanelSalvage) == EResult::Succeeded);
	TestTrue(TEXT("closed add did not fill the newly opened strip"), Worker->CopySalvagePanel().StagedItems.IsEmpty());
	TestTrue(TEXT("zero add is acknowledged"), Call(EAction::SalvagePanelAdd) == EResult::Succeeded);
	TestTrue(TEXT("first item stages"), Call(EAction::SalvagePanelAdd, First) == EResult::Succeeded);
	TestTrue(TEXT("duplicate add is acknowledged"), Call(EAction::SalvagePanelAdd, First) == EResult::Succeeded);
	TestTrue(TEXT("second item stages"), Call(EAction::SalvagePanelAdd, Second) == EResult::Succeeded);
	TestEqual(TEXT("only the two owned leaves were staged"), Worker->CopySalvagePanel().StagedItems.Num(), 2);
	Access::PumpGameplay(*Worker);
	TestEqual(TEXT("opening and staging sent nothing"), Worker->GetGameplayStatus().LastActionSequence, 0u);

	TestTrue(TEXT("populated submit is acknowledged"), Call(EAction::SalvagePanelSalvage) == EResult::Succeeded);
	TestTrue(TEXT("overlapping submit is acknowledged"), Call(EAction::SalvagePanelSalvage) == EResult::Succeeded);
	Access::PumpGameplay(*Worker);
	uint8 Datagram[512]{};
	int32 Read = 0;
	const uint32 Expected[] = {0xF7B1, 1, 0x027D, Tool, 2, Second, First};
	TestTrue(TEXT("the peer receives one reverse-order salvage batch"),
		Peer->Wait(ESocketWaitConditions::WaitForRead, FTimespan::FromSeconds(1))
		&& Peer->Recv(Datagram, sizeof(Datagram), Read) && Read >= static_cast<int32>(sizeof(Expected))
		&& FMemory::Memcmp(Datagram + Read - sizeof(Expected), Expected, sizeof(Expected)) == 0);
	Access::SalvageInbound(*Worker, {0xF7B0, Access::Player, PlacementSequence, 0x02B4, 18, 0, 1,
		58, 0, 0x40140000, 2, 0});
	AcCraftingOperationResult Result{};
	TestFalse(TEXT("SDK salvage completion does not publish a UI request result"), Worker->TakeSalvageResult(Result));
	TestTrue(TEXT("the same Ust stays open with an empty strip"), Worker->CopySalvagePanel().ToolId == Tool
		&& Worker->CopySalvagePanel().StagedItems.IsEmpty());
	TestTrue(TEXT("repeat submit is acknowledged"), Call(EAction::SalvagePanelSalvage) == EResult::Succeeded);
	Access::PumpGameplay(*Worker);
	TestEqual(TEXT("empty and duplicate submits never send another batch"), Worker->GetGameplayStatus().LastActionSequence, 1u);
	return true;
}

// #9048: retail's salvage list has no limit; the bridge's request holds AC_CRAFTING_MAX_ITEMS.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcNativeSalvageLargeBatchTest,
	"Mattekar.NativeCore.Gameplay.SalvageLargeBatch", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcNativeSalvageLargeBatchTest::RunTest(const FString&)
{
	using Access = FAcNativeDecalSessionTestAccess;
	using AcDecal::EAction;
	using AcDecal::EResult;
	Access::FLoopbackSession Session;
	if (!TestTrue(TEXT("native transport and pipe open"), Access::OpenLoopbackSession(Session)))
	{
		return false;
	}
	const TUniquePtr<FAcNativeSessionWorker>& Worker = Session.Worker;
	Access::SalvageInbound(*Worker, {AcCore::CreatePlayerMessageType, Access::Player});
	Access::SalvageInbound(*Worker, {0xF7B0, Access::Player, 1, 0x0226, 0});
	constexpr uint32 Tool = 0x80001230;
	constexpr uint32 First = 0x80002000;
	constexpr uint32 Count = AC_CRAFTING_MAX_ITEMS + 6u;
	uint32 Sequence = 2;
	Access::SalvageInbound(*Worker, {AcCore::CreateObjectMessageType, Tool, 0x11, 0, 0, 0, 0, 0, 0, 0,
		0, 0, 0, 0x20000000, 0});
	Access::SalvageInbound(*Worker, {0xF7B0, Access::Player, Sequence++, 0x0022, Tool, Access::Player, 0, 0});
	TestTrue(TEXT("the Ust opens"), Access::Exchange(*Worker, EAction::UseItem, Access::Player, Tool) == EResult::Succeeded);
	const uint32 Generation = Worker->CopySalvagePanel().Generation;
	for (uint32 Item = First; Item < First + Count; ++Item)
	{
		Access::SalvageInbound(*Worker, {AcCore::CreateObjectMessageType, Item, 0x11, 0, 0, 0, 0, 0, 0, 0,
			0x81000000, 0, 0, 1, 0, 0x40A00000, 58});
		Access::SalvageInbound(*Worker, {0xF7B0, Access::Player, Sequence++, 0x0022, Item, Access::Player, 0, 0});
		FString Reason;
		if (!Worker->EditSalvage(Generation, Item, true, false, Reason))
		{
			AddError(FString::Printf(TEXT("item %u was refused: %s"), Item - First + 1u, *Reason));
			return false;
		}
	}
	TestEqual(TEXT("every item is staged"), Worker->CopySalvagePanel().StagedItems.Num(), static_cast<int32>(Count));
	Access::Exchange(*Worker, EAction::SalvagePanelSalvage, Access::Player, 0);
	Access::PumpGameplay(*Worker);
	TestEqual(TEXT("one salvage goes out"), Worker->GetGameplayStatus().LastActionSequence, 1u);
	TestTrue(TEXT("with all of them"), Worker->CopySalvagePanel().StagedItems.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcNativeDecalSalvageUnansweredTest,
	"Mattekar.NativeCore.Gameplay.DecalSalvageUnanswered", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// #8241: stock ACE may never answer a salvage (it skips an item silently; a bag combine past 100 units never matches the
// combination tracker). VTank presses Use Ust, Add and Salvage each tick until the item is gone, as retail Decal sends
// every press. An unanswered plugin salvage must not refuse the plugin's next salvage, nor the player's after it.
bool FAcNativeDecalSalvageUnansweredTest::RunTest(const FString&)
{
	using Access = FAcNativeDecalSessionTestAccess;
	using AcDecal::EAction;
	using AcDecal::EResult;
	Access::FLoopbackSession Session;
	if (!TestTrue(TEXT("native transport and pipe open"), Access::OpenLoopbackSession(Session)))
	{
		return false;
	}
	const FUniqueSocket& Peer = Session.Peer;
	const TUniquePtr<FAcNativeSessionWorker>& Worker = Session.Worker;
	Access::SalvageInbound(*Worker, {AcCore::CreatePlayerMessageType, Access::Player});
	Access::SalvageInbound(*Worker, {0xF7B0, Access::Player, 1, 0x0226, 0});
	constexpr uint32 Tool = 0x80001230;
	constexpr uint32 First = 0x80001231;
	constexpr uint32 Second = 0x80001232;
	Access::SalvageInbound(*Worker, {AcCore::CreateObjectMessageType, Tool, 0x11, 0, 0, 0, 0, 0, 0, 0,
		0, 0, 0, 0x20000000, 0});
	uint32 PlacementSequence = 2;
	Access::SalvageInbound(*Worker, {0xF7B0, Access::Player, PlacementSequence++, 0x0022, Tool, Access::Player, 0, 0});
	for (uint32 Item : {First, Second})
	{
		Access::SalvageInbound(*Worker, {AcCore::CreateObjectMessageType, Item, 0x11, 0, 0, 0, 0, 0, 0, 0,
			0x81000000, 0, 0, 1, 0, 0x40A00000, 58});
		Access::SalvageInbound(*Worker, {0xF7B0, Access::Player, PlacementSequence++, 0x0022, Item, Access::Player, 0, 0});
	}
	// One VTank tick: use the Ust, add the item, press Salvage; then the session sends it.
	const auto Press = [&](uint32 Item, double Now)
	{
		Access::Exchange(*Worker, EAction::UseItem, Access::Player, Tool, 0, Now);
		Access::Exchange(*Worker, EAction::SalvagePanelAdd, Access::Player, Item, 0, Now);
		Access::Exchange(*Worker, EAction::SalvagePanelSalvage, Access::Player, 0, 0, Now);
		Access::PumpGameplay(*Worker, Now);
	};
	const auto Sent = [&](uint32 Sequence, uint32 Item)
	{
		uint8 Datagram[512]{};
		int32 Read = 0;
		const uint32 Expected[] = {0xF7B1, Sequence, 0x027D, Tool, 1, Item};
		return Peer->Wait(ESocketWaitConditions::WaitForRead, FTimespan::FromSeconds(1))
			&& Peer->Recv(Datagram, sizeof(Datagram), Read) && Read >= static_cast<int32>(sizeof(Expected))
			&& FMemory::Memcmp(Datagram + Read - sizeof(Expected), Expected, sizeof(Expected)) == 0;
	};
	Press(First, 5.0);
	TestTrue(TEXT("the first salvage is sent"), Sent(1, First));
	// The server never answers it. The next tick salvages the next item, as retail Decal would send it.
	Press(Second, 6.0);
	TestTrue(TEXT("an unanswered plugin salvage does not hold the panel"), Sent(2, Second));

	// A late answer to the plugin's salvage would be taken for the player's, so the player waits past any real reply,
	// but not for the rest of the session. An answer to one plugin salvage does not end the wait for the other.
	Access::SalvageInbound(*Worker, {0xF7B0, Access::Player, PlacementSequence, 0x02B4, 18, 0, 1,
		58, 0, 0x40140000, 2, 0});
	TestTrue(TEXT("Rynth waits for the other plugin salvage too"),
		Access::RynthSalvage(*Worker, Tool, First, 7.0) == AcCore::RynthLink::EActionStatus::Busy);
	Access::PumpGameplay(*Worker, 30.0);
	FString Reason;
	TestFalse(TEXT("the player waits while the plugin's answer may still arrive"),
		Worker->EditSalvage(Worker->CopySalvagePanel().Generation, First, true, false, Reason));
	Reason.Reset();
	Access::PumpGameplay(*Worker, 70.0);
	TestTrue(TEXT("the player can stage once the plugin's salvage expires"),
		Worker->EditSalvage(Worker->CopySalvagePanel().Generation, First, true, false, Reason));
	TestEqual(TEXT("with no refusal"), Reason, FString());
	return true;
}

#endif
