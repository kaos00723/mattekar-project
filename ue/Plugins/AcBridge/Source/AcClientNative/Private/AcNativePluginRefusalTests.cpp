#include "AcNativeDecalSessionTestAccess.h"

#if WITH_DEV_AUTOMATION_TESTS && PLATFORM_WINDOWS

#include "AcNativeRynthLink.h"

// #9333: a plugin repeats a refused or busy action many times. It gets every answer; the screen notice and the log say it once.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcNativePluginRefusalTest,
	"Mattekar.NativeCore.RynthLink.RepeatedRefusals", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

template <>
struct TAcNativeSessionWorkerTestAccess<FAcNativePluginRefusalTest>
{
	static bool Run(FAcNativePluginRefusalTest& Test);
};

bool FAcNativePluginRefusalTest::RunTest(const FString& Parameters)
{
	return TAcNativeSessionWorkerTestAccess<FAcNativePluginRefusalTest>::Run(*this);
}

bool TAcNativeSessionWorkerTestAccess<FAcNativePluginRefusalTest>::Run(FAcNativePluginRefusalTest& Test)
{
	using Fixture = FAcNativeDecalSessionTestAccess;
	using EStatus = AcCore::RynthLink::EActionStatus;
	using AcCore::EInventoryIntent;
	namespace Types = AcCore::RynthLink::ActionType;
	constexpr uint32 Player = Fixture::Player;
	constexpr uint32 Gone = 0x80077314;
	constexpr uint32 OtherGone = 0x80077315;
	constexpr uint32 Loot = 0x80001242;
	constexpr uint32 KnownSpell = 33;
	constexpr uint32 UnknownSpell = 34;
	constexpr int32 Burst = 50;
	Fixture::FLoopbackSession Session;
	if (!Test.TestTrue(TEXT("The loopback session opens"), Fixture::OpenLoopbackSession(Session)))
	{
		return false;
	}
	FAcNativeSessionWorker& Worker = *Session.Worker;
	Worker.RynthLink = MakeUnique<FAcNativeRynthLink>(*ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM),
		FAcRynthLinkHello{}, FString());
	Fixture::LoadSelfSpell(Worker, KnownSpell);
	const auto Inbound = [&](std::initializer_list<uint32> Words) { Fixture::SalvageInbound(Worker, Words); };
	Inbound({AcCore::CreatePlayerMessageType, Player});
	Inbound({AcCore::CreateObjectMessageType, Player, 0x11, 0, 0, 0, 0, 0, 0, 0, 0x0002, 0, 0, 0x10, 8, 0x10});
	// The player description: components not required (0x44 = 0) and the spell in the spellbook.
	Inbound({0xF7B0, Player, 1, 0x13, 2, 1, 0x00010001, 0x44, 0, 0x100, Player, 0x00010001, KnownSpell, 0x40000000, 0, 0, 0, 0, 0});
	Inbound({AcCore::CreateObjectMessageType, Loot, 0x11, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0});

	double Now = FPlatformTime::Seconds();
	const auto Run = [&](uint32 Type, uint32 Object, uint32 Second = 0)
	{
		AcCore::RynthLink::FAction Action;
		Action.Type = Type;
		Action.Object = Object;
		Action.Second = Second;
		Worker.RynthSend = {};
		Worker.RynthSend.bActive = true;
		const EStatus Status = Worker.RunRynthAction(Action, Now);
		Worker.RynthSend = {};
		return Status;
	};
	const auto Lines = [&] { return Fixture::ServerLines(Worker).Num(); };

	// One log line starts each run below; the counts of the runs come at the end.
	Test.AddExpectedMessagePlain(FString::Printf(TEXT("RynthLink: use, item 0x%08x, target 0x00000000, refused"), Gone),
		ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	Test.AddExpectedMessagePlain(FString::Printf(TEXT("RynthLink: use, item 0x%08x, target 0x00000000, refused"), OtherGone),
		ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	Test.AddExpectedMessagePlain(FString::Printf(TEXT("RynthLink: cast of spell %u"), UnknownSpell),
		ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	Test.AddExpectedMessagePlain(FString::Printf(TEXT("Decal: cast of spell %u"), UnknownSpell),
		ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);

	// A plugin goes round two vanished items.
	int32 Before = Lines();
	int32 Refused = 0;
	for (int32 Index = 0; Index < Burst; ++Index)
	{
		Refused += Run(Types::Use, Gone) == EStatus::Refused ? 1 : 0;
		Refused += Run(Types::Use, OtherGone) == EStatus::Refused ? 1 : 0;
		Now += 0.1;
	}
	Test.TestEqual(TEXT("Every use is refused"), Refused, 2 * Burst);
	Test.TestEqual(TEXT("and the screen says it once for each item"), Lines() - Before, 2);

	Before = Lines();
	for (int32 Index = 0; Index < 3; ++Index)
	{
		{
			FScopeLock Lock(&Worker.UpdateMutex);
			Worker.HoldInventoryLocked();
		}
		Now += 0.5;
		Worker.SendInventory({{EInventoryIntent::Use, Gone}, 0}, Now);
	}
	Test.TestEqual(TEXT("The player's own refused use says so each time"), Lines() - Before, 3);

	Before = Lines();
	Refused = 0;
	for (int32 Index = 0; Index < Burst; ++Index)
	{
		Refused += Run(Types::CastTargeted, Player, UnknownSpell) == EStatus::Refused ? 1 : 0;
	}
	Test.TestEqual(TEXT("Every cast is refused"), Refused, Burst);
	Test.TestEqual(TEXT("and the screen says it once"), Lines() - Before, 1);
	Before = Lines();
	Refused = 0;
	for (int32 Index = 0; Index < Burst; ++Index)
	{
		Refused += Fixture::Exchange(Worker, AcDecal::EAction::CastSpell, Player, UnknownSpell, Player, Now)
			== AcDecal::EResult::Refused ? 1 : 0;
	}
	Test.TestEqual(TEXT("Every Decal cast is refused"), Refused, Burst);
	Test.TestEqual(TEXT("and the screen says it once too"), Lines() - Before, 1);
	Before = Lines();
	Worker.SendSpellCast(UnknownSpell, Player);
	Worker.SendSpellCast(UnknownSpell, Player);
	Test.TestEqual(TEXT("The player's own refused cast says so each time"), Lines() - Before, 2);

	// A spell the player knows, while an item action is in flight: busy, and logged as such.
	Before = Lines();
	{
		FScopeLock Lock(&Worker.UpdateMutex);
		Worker.HoldInventoryLocked();
	}
	int32 Busy = 0;
	for (int32 Index = 0; Index < Burst; ++Index)
	{
		Busy += Fixture::Exchange(Worker, AcDecal::EAction::CastSpell, Player, KnownSpell, Player, Now)
			== AcDecal::EResult::Busy ? 1 : 0;
	}
	Test.TestEqual(TEXT("Every cast behind an item action is busy"), Busy, Burst);
	const FAcNativeSessionWorker::FPluginRefusalRun& CastRun = Worker.PluginRefusalRuns.Last();
	Test.TestTrue(TEXT("and logged as one busy run"), CastRun.Refusal.bBusy && CastRun.Refusal.Plugin == EAcNativePlugin::Decal &&
		CastRun.Refusal.Action.EndsWith(FString::FromInt(KnownSpell)) && CastRun.Repeats == Burst - 1);
	Test.TestEqual(TEXT("and the screen says nothing"), Lines() - Before, 0);
	{
		FScopeLock Lock(&Worker.UpdateMutex);
		Worker.bInventoryQueued = false;
	}

	// The server says a swing began (CombatCommenceAttack).
	Inbound({0xF7B0, Player, 2, 0x01B8});
	if (!Test.TestTrue(TEXT("The player is attacking"), Worker.Combat.IsAttacking()))
	{
		return false;
	}
	Before = Lines();
	Busy = 0;
	for (int32 Index = 0; Index < Burst; ++Index)
	{
		Busy += Run(Types::PutItemInContainer, Loot, Player) == EStatus::Busy ? 1 : 0;
		Now += 0.1;
	}
	Test.TestEqual(TEXT("Every move while attacking is busy"), Busy, Burst);
	Test.TestEqual(TEXT("and the screen says nothing: the player did not act"), Lines() - Before, 0);
	return true;
}

#endif
