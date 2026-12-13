#include "AcNativeSessionWorker.h"

#if WITH_DEV_AUTOMATION_TESTS && PLATFORM_WINDOWS

#include "AcNativeDecalChannel.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeLock.h"
#include "SocketSubsystem.h"

// UtilityBelt asks for /myquests at login and eats the reply: one server line per quest flag, hundreds for an old
// character, all arriving at once. The sidecar answers them one by one, so the burst outlasts one pickup window.

using FAcNativeServerChatBurstTestAccess = TAcNativeSessionWorkerTestAccess<struct FAcNativeServerChatBurstTestAccessTag>;
template <>
struct TAcNativeSessionWorkerTestAccess<FAcNativeServerChatBurstTestAccessTag>
{
	static constexpr uint32 Player = 0x50000001;

	static TUniquePtr<FAcNativeSessionWorker> MakeInWorldWorker()
	{
		FString Password;
		TUniquePtr<FAcNativeSessionWorker> Worker = MakeUnique<FAcNativeSessionWorker>(
			*ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM), TEXT("127.0.0.1"), 9000,
			TEXT("fixture"), Password, FString());
		Worker->Decal = MakeUnique<FAcNativeDecalChannel>();
		if (!Worker->Decal->Open())
		{
			return nullptr;
		}
		Worker->SetDecalHostActive(true);
		Worker->PlayerId = Player;
		Worker->GameplayCommands.Open();
		Worker->ApplicationDeadline = 100.0;
		Worker->Publish(EAcNativeSessionPhase::InWorld);
		return Worker;
	}

	/** A TextboxString line offered to the plugins; returns its offer sequence. */
	static uint32 QueueServerText(FAcNativeSessionWorker& Worker, TCHAR Letter, double Now)
	{
		const uint32 Words[] = {0xF7E0, (static_cast<uint32>(Letter) << 16) | 1u, 3};
		FAcNativeGameplayText Text;
		Text.Text.AppendChar(Letter);
		FScopeLock Lock(&Worker.UpdateMutex);
		Worker.PublishServerChatLocked({MoveTemp(Text)}, reinterpret_cast<const uint8*>(Words), sizeof(Words), Now);
		return Worker.NextServerChatOfferSequence;
	}

	static AcDecal::EResult Answer(FAcNativeSessionWorker& Worker, uint32 Offer, bool bEaten, double Now)
	{
		AcDecal::FRequest Request{};
		Request.PlayerId = Player;
		Request.Action = AcDecal::EAction::ServerChatResult;
		Request.First = Offer;
		Request.Second = bEaten ? 1u : 0u;
		return Worker.AnswerServerChatOffer(Request, Now);
	}

	static void Tick(FAcNativeSessionWorker& Worker, double Now) { Worker.ReleaseServerChatOffers(Now); }

	static TArray<FString> ServerLines(const FAcNativeSessionWorker& Worker)
	{
		TArray<FString> Lines;
		for (const FAcNativeUiEvent& Event : Worker.UiEvents)
		{
			if (const FAcNativeGameplayText* Text = std::get_if<FAcNativeGameplayText>(&Event.Payload))
			{
				Lines.Add(Text->Text);
			}
		}
		return Lines;
	}
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcNativeDecalServerChatBurstTest,
	"Mattekar.NativeCore.Gameplay.DecalServerChatBurst", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcNativeDecalServerChatBurstTest::RunTest(const FString& Parameters)
{
	using Access = FAcNativeServerChatBurstTestAccess;
	using AcDecal::EResult;
	TUniquePtr<FAcNativeSessionWorker> Worker = Access::MakeInWorldWorker();
	if (!TestNotNull(TEXT("local endpoint"), Worker.Get()))
	{
		return false;
	}
	constexpr int32 QuestLines = 300; // more than the session once held
	TArray<uint32> Offers;
	for (int32 Line = 0; Line < QuestLines; ++Line)
	{
		Offers.Add(Access::QueueServerText(*Worker, 'q', 5.0));
	}
	const uint32 Allowed = Access::QueueServerText(*Worker, 'z', 5.0);
	TestTrue(TEXT("the burst waits for the plugins"), Access::ServerLines(*Worker).IsEmpty());
	double Now = 5.0;
	int32 Eaten = 0;
	for (const uint32 Offer : Offers)
	{
		Now += 0.01; // 3 s for the burst, ten pickup windows
		Eaten += Access::Answer(*Worker, Offer, true, Now) == EResult::Succeeded ? 1 : 0;
		Access::Tick(*Worker, Now);
	}
	TestEqual(TEXT("every quest line reaches its plugin in time"), Eaten, QuestLines);
	TestTrue(TEXT("no eaten quest line shows"), Access::ServerLines(*Worker).IsEmpty());
	TestEqual(TEXT("the line after the burst is answered"), Access::Answer(*Worker, Allowed, false, Now),
		EResult::Succeeded);
	Access::Tick(*Worker, Now);
	TestTrue(TEXT("only the uneaten line shows"), Access::ServerLines(*Worker) == TArray<FString>{TEXT("z")});

	// A sidecar that stops answering mid-burst releases the rest one pickup window after its last answer.
	const uint32 Answered = Access::QueueServerText(*Worker, 'a', 10.0);
	Access::QueueServerText(*Worker, 'b', 10.0);
	TestEqual(TEXT("the first line is answered late in its window"), Access::Answer(*Worker, Answered, true, 10.2),
		EResult::Succeeded);
	// The sidecar has been answering, so the window is the stall one (#8062).
	Access::Tick(*Worker, 13.1);
	TestEqual(TEXT("the next line still has its window"), Access::ServerLines(*Worker).Last(), FString(TEXT("z")));
	Access::Tick(*Worker, 13.21);
	TestEqual(TEXT("then it shows"), Access::ServerLines(*Worker).Last(), FString(TEXT("b")));
	// A restarted host has answered nothing yet, so it gets the short window even after its predecessor answered.
	const uint32 AnsweredBefore = Access::QueueServerText(*Worker, 'g', 14.0);
	TestEqual(TEXT("the host answers"), Access::Answer(*Worker, AnsweredBefore, false, 14.0), EResult::Succeeded);
	Access::Tick(*Worker, 14.0);
	Worker->SetDecalHostActive(false);
	Worker->SetDecalHostActive(true);
	Access::QueueServerText(*Worker, 'h', 15.0);
	Access::Tick(*Worker, 15.31);
	TestEqual(TEXT("a restarted host gets the short window"), Access::ServerLines(*Worker).Last(), FString(TEXT("h")));
	return true;
}

#endif
