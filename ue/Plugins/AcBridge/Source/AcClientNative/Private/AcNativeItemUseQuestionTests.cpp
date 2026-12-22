#include "AcNativeSessionWorker.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcCore/AcPlayerStateActions.h"
#include "AcNativeDecalSessionTestAccess.h"
#include "Misc/AutomationTest.h"
#include "SocketSubsystem.h"

// Confirm Volatile Rare Use (player option 45, #6484): ItemHolder::UseObject asks before a volatile rare's own use, as
// it asks before an altar's; the use goes ahead once the player says yes.

using FAcNativeItemUseQuestionTestAccess = TAcNativeSessionWorkerTestAccess<struct FAcNativeItemUseQuestionTestAccessTag>;
template <>
struct TAcNativeSessionWorkerTestAccess<FAcNativeItemUseQuestionTestAccessTag>
{
	static constexpr uint32 Player = 0x50001234;

	static TUniquePtr<FAcNativeSessionWorker> MakeWorker()
	{
		FString Password;
		TUniquePtr<FAcNativeSessionWorker> Worker = MakeUnique<FAcNativeSessionWorker>(
			*ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM), TEXT("127.0.0.1"), 9000,
			TEXT("fixture"), Password, FString());
		Worker->PlayerId = Player;
		Worker->Publish(EAcNativeSessionPhase::InWorld);
		return Worker;
	}

	static void Deliver(FAcNativeSessionWorker& Worker, std::initializer_list<uint32> Words)
	{
		Worker.HandleMessage(reinterpret_cast<const uint8*>(Words.begin()), Words.size() * sizeof(uint32), 0, 0.0);
	}

	static bool SetOption(FAcNativeSessionWorker& Worker, uint32 Option, bool bEnabled)
	{
		if (!Worker.PlayerState)
		{
			return false;
		}
		Worker.PlayerState->SetPlayerOption(Option, bEnabled, 0.0);
		return Worker.IsPlayerOptionEnabled(Option) == bEnabled;
	}

	static uint32 GetDescriptionFlags(const FAcNativeSessionWorker& Worker, uint32 Id)
	{
		const auto Found = Worker.WorldState.GetObjects().find(Id);
		return Found == Worker.WorldState.GetObjects().end() ? 0u : Found->second.Description.Weenie.DescriptionFlags;
	}

	/** The use as SendInventory reaches the question: planned as the item's own use, or as another action. */
	static bool Ask(FAcNativeSessionWorker& Worker, uint32 Id, AcCore::EInventoryActionType Planned,
		TOptional<uint16> ConfirmedInstance = {})
	{
		Worker.PendingInventory = {};
		Worker.PendingInventory.Type = Planned;
		Worker.ClientQuestion.Reset();
		FAcNativeInventoryCommand Command{{AcCore::EInventoryIntent::Use, Id}};
		Command.ConfirmedUseInstance = ConfirmedInstance;
		return Worker.ConfirmItemUse(Command);
	}

	/** The whole path of a player's use: planned from the world, then asked about or sent. */
	static void Use(FAcNativeSessionWorker& Worker, uint32 Id, double Now, TOptional<uint16> ConfirmedInstance = {})
	{
		Worker.ClientQuestion.Reset();
		FAcNativeInventoryCommand Command{{AcCore::EInventoryIntent::Use, Id}};
		Command.ConfirmedUseInstance = ConfirmedInstance;
		Worker.SendInventory(Command, Now);
	}

	static AcCore::EInventoryActionType Planned(const FAcNativeSessionWorker& Worker)
	{
		return Worker.PendingInventory.Type;
	}

	static bool AskedToUse(const FAcNativeSessionWorker& Worker, uint32 Id)
	{
		return Worker.ClientQuestion && Worker.ClientQuestion->Action == EAcNativeClientQuestionAction::UseConfirmedItem &&
			Worker.ClientQuestion->ObjectId == Id;
	}

	static uint16 AskedInstance(const FAcNativeSessionWorker& Worker)
	{
		return Worker.ClientQuestion ? Worker.ClientQuestion->Instance : 0;
	}
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcNativeVolatileRareQuestionTest,
	"Mattekar.NativeCore.Gameplay.VolatileRareQuestion", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcNativeVolatileRareQuestionTest::RunTest(const FString& Parameters)
{
	using Access = FAcNativeItemUseQuestionTestAccess;
	using AcCore::EInventoryActionType;
	constexpr uint32 Rare = 0x80001001;
	constexpr uint32 VolatileRareFlag = 0x10000000;
	TUniquePtr<FAcNativeSessionWorker> Worker = Access::MakeWorker();
	Access::Deliver(*Worker, {0xF7B0, Access::Player, 1, 0x13, 0, 1, 0, Access::Player, 0, 0, 0, 0, 0});
	Access::Deliver(*Worker, {0xF745, Rare, 0x11, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x10, VolatileRareFlag});
	if (!TestEqual(TEXT("the fixture rare carries the volatile rare flag"),
		Access::GetDescriptionFlags(*Worker, Rare) & VolatileRareFlag, VolatileRareFlag))
	{
		return false;
	}

	TestTrue(TEXT("the option is off"), Access::SetOption(*Worker, AcCore::ConfirmVolatileRareUseOptionId, false));
	TestFalse(TEXT("with the option off the rare is used without a question"),
		Access::Ask(*Worker, Rare, EInventoryActionType::Use));

	TestTrue(TEXT("the option is on"), Access::SetOption(*Worker, AcCore::ConfirmVolatileRareUseOptionId, true));
	TestTrue(TEXT("with the option on the use waits for the answer"), Access::Ask(*Worker, Rare, EInventoryActionType::Use));
	TestTrue(TEXT("the question names the rare"), Access::AskedToUse(*Worker, Rare));
	const uint16 Instance = Access::AskedInstance(*Worker);
	TestFalse(TEXT("yes re-issues the use, which goes ahead"),
		Access::Ask(*Worker, Rare, EInventoryActionType::Use, Instance));
	TestFalse(TEXT("a use that picks the rare up is not asked about"),
		Access::Ask(*Worker, Rare, EInventoryActionType::PutInContainer));
	return true;
}

// #9046: the planner refused every item the question is asked about, so an altar or a volatile rare was never usable.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcNativeConfirmedUsePlanTest,
	"Mattekar.NativeCore.Gameplay.ConfirmedUsePlan", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcNativeConfirmedUsePlanTest::RunTest(const FString& Parameters)
{
	using Access = FAcNativeItemUseQuestionTestAccess;
	using AcCore::EInventoryActionType;
	constexpr uint32 Altar = 0x80002001;
	constexpr uint32 FreeAltar = 0x80002002;
	constexpr uint32 Rare = 0x80002003;
	constexpr uint32 HasUseability = 0x10;
	constexpr uint32 UsableRemote = 0x20;
	constexpr uint32 MiscType = 0x80;
	constexpr uint32 CannotPickUp = 0x4;
	FAcNativeDecalSessionTestAccess::FLoopbackSession Session;
	if (!TestTrue(TEXT("native transport opens"), FAcNativeDecalSessionTestAccess::OpenLoopbackSession(Session)))
	{
		return false;
	}
	const TUniquePtr<FAcNativeSessionWorker>& Worker = Session.Worker;
	Access::Deliver(*Worker, {0xF7B0, Access::Player, 1, 0x13, 0, 1, 0, Access::Player, 0, 0, 0, 0, 0});
	const auto Place = [&Worker](uint32 Id, uint32 Flags)
	{
		Access::Deliver(*Worker, {0xF745, Id, 0x11, 0, 0, 0, 0, 0, 0, 0, HasUseability, 0, 0x03450321, MiscType,
			Flags | CannotPickUp, UsableRemote});
	};
	Place(Altar, 0x400);
	Place(FreeAltar, 0x800);
	Place(Rare, 0x10000000);
	Access::SetOption(*Worker, AcCore::ConfirmVolatileRareUseOptionId, true);
	double Now = 10.0;
	for (const uint32 Id : {Altar, FreeAltar, Rare})
	{
		Access::Use(*Worker, Id, Now += 1.0);
		TestTrue(FString::Printf(TEXT("0x%08x asks first"), Id), Access::AskedToUse(*Worker, Id));
		const uint16 Instance = Access::AskedInstance(*Worker);
		Access::Use(*Worker, Id, Now += 1.0, Instance);
		TestFalse(FString::Printf(TEXT("0x%08x is not asked about again after yes"), Id), Access::AskedToUse(*Worker, Id));
		TestEqual(FString::Printf(TEXT("0x%08x is used after yes"), Id), Access::Planned(*Worker), EInventoryActionType::Use);
	}
	Access::SetOption(*Worker, AcCore::ConfirmVolatileRareUseOptionId, false);
	Access::Use(*Worker, Rare, Now += 1.0);
	TestFalse(TEXT("with the option off the rare is used at once"), Access::AskedToUse(*Worker, Rare));
	TestEqual(TEXT("as its own use"), Access::Planned(*Worker), EInventoryActionType::Use);
	return true;
}

#endif
