#include "AcNativeDecalSessionTestAccess.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcNativeRynthTestHost.h"

// #9330: what a plugin prints between two reads of the UI events never costs the player's own.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcNativePluginOutputEventsTest,
	"Mattekar.NativeCore.UiEvents.PluginOutput", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

template <>
struct TAcNativeSessionWorkerTestAccess<FAcNativePluginOutputEventsTest>
{
	static bool Run(FAcNativePluginOutputEventsTest& Test);
};

bool FAcNativePluginOutputEventsTest::RunTest(const FString& Parameters)
{
	return TAcNativeSessionWorkerTestAccess<FAcNativePluginOutputEventsTest>::Run(*this);
}

bool TAcNativeSessionWorkerTestAccess<FAcNativePluginOutputEventsTest>::Run(FAcNativePluginOutputEventsTest& Test)
{
	using Fixture = FAcNativeDecalSessionTestAccess;
	constexpr uint32 Player = Fixture::Player;
	constexpr uint32 Item = 0x80001240;
	ISocketSubsystem& Sockets = *ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
	FFakeRynth Rynth(Sockets);
	TUniquePtr<FAcNativeSessionWorker> Session = Fixture::MakeWorker(false);
	FAcNativeSessionWorker& Worker = *Session;
	Worker.RynthLink = MakeUnique<FAcNativeRynthLink>(Sockets, FAcRynthLinkHello{}, Rynth.DiscoveryPath);
	FAcRynthLinkRequests Requests;
	if (!Test.TestTrue(TEXT("The fake Rynth accepts"), Rynth.IsListening() && Rynth.Accept(*Worker.RynthLink, 1.0, Requests)))
	{
		return false;
	}
	Rynth.SendText(RynthFrames::HelloAck, TEXT("{\"protocol\":1,\"commandPrefixes\":[],\"features\":[]}"));

	// One PRINT of many lines, ended by a selection so the pump knows it has read it.
	uint32 Marker = 0x80009000;
	const auto Print = [&](int32 Count)
	{
		std::vector<uint8_t> Body = RynthTestWords({0});
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const FTCHARToUTF8 Line(*FString::Printf(TEXT("line %d\n"), Index));
			Body.insert(Body.end(), Line.Get(), Line.Get() + Line.Length());
		}
		Rynth.Send(RynthFrames::Print, Body);
		const uint32 First = Worker.UiEventSequence;
		const double Deadline = FPlatformTime::Seconds() + 3.0;
		while (Worker.UiEventSequence - First < static_cast<uint32>(Count) && FPlatformTime::Seconds() < Deadline)
		{
			Worker.PumpRynthLink(FPlatformTime::Seconds());
			FPlatformProcess::Sleep(0.002f);
		}
	};
	// The player's own: a tell, an appraisal reply and a request the game acts on once.
	const auto AppendPlayers = [&]
	{
		Fixture::SalvageInbound(Worker, {0xF7B0, Player, 1, 0x02BD, 0x69680002, 0x6E410002, 0x50000099, Player, 3, 0});
		Fixture::SalvageInbound(Worker, {0xF7B0, Player, 2, 0x00C9, Item, 0, 0});
		FScopeLock Lock(&Worker.UpdateMutex);
		Worker.AppendUiEvent({FAcNativeFrameRateToggle{}});
	};
	const auto StartsWithPlayers = [](const TArray<FAcNativeUiEvent>& Events)
	{
		const FAcNativeGameplayText* Tell = Events.Num() >= 3 ? std::get_if<FAcNativeGameplayText>(&Events[0].Payload) : nullptr;
		const FAcNativeAppraisalRef* Reply = Tell ? std::get_if<FAcNativeAppraisalRef>(&Events[1].Payload) : nullptr;
		return Tell && Tell->Text.Contains(TEXT("hi")) && Reply && (*Reply)->ObjectId == Item
			&& std::holds_alternative<FAcNativeFrameRateToggle>(Events[2].Payload);
	};
	const auto IsLine = [](const FAcNativeUiEvent& Event, int32 Index)
	{
		const FAcNativeGameplayText* Text = std::get_if<FAcNativeGameplayText>(&Event.Payload);
		return Text && Text->Text == FString::Printf(TEXT("line %d"), Index);
	};

	uint32 Cursor = ~0u;
	uint32 Dropped = 0;
	TArray<FAcNativeUiEvent> Events;
	Worker.ReadUiEvents(Cursor, Events, Dropped);
	Events.Reset();

	AppendPlayers();
	Print(200);
	Worker.ReadUiEvents(Cursor, Events, Dropped);
	Test.TestTrue(TEXT("The tell, the reply and the request come first"), StartsWithPlayers(Events));
	bool bInOrder = Events.Num() == 203;
	for (int32 Index = 0; bInOrder && Index < 200; ++Index)
	{
		bInOrder = IsLine(Events[Index + 3], Index);
	}
	Test.TestTrue(TEXT("then all 200 lines, in order"), bInOrder);
	Test.TestEqual(TEXT("Nothing is lost"), Dropped, 0u);
	Events.Reset();
	Worker.ReadUiEvents(Cursor, Events, Dropped);
	Test.TestTrue(TEXT("Each is read once"), Events.IsEmpty() && Dropped == 0);

	// More than the list holds: plugin lines go, oldest first, and the reader hears how many.
	AppendPlayers();
	Print(5000);
	Worker.ReadUiEvents(Cursor, Events, Dropped);
	Test.TestTrue(TEXT("The player's own survive a flood"), StartsWithPlayers(Events));
	Test.TestTrue(TEXT("with the newest line last"), !Events.IsEmpty() && IsLine(Events.Last(), 4999));
	Test.TestTrue(TEXT("Lines were lost"), Dropped > 0);
	Test.TestEqual(TEXT("and every one is counted"), Events.Num() + static_cast<int32>(Dropped), 5003);
	Events.Reset();

	// A flood of the player's own text costs the oldest text, never a request.
	AppendPlayers();
	for (int32 Index = 0; Index < 5000; ++Index)
	{
		Worker.PostGameplayNotice(TEXT("notice"));
	}
	Worker.ReadUiEvents(Cursor, Events, Dropped);
	Test.TestTrue(TEXT("The request survives any text"), !Events.IsEmpty()
		&& std::holds_alternative<FAcNativeFrameRateToggle>(Events[0].Payload));
	Test.TestEqual(TEXT("The lost text is counted"), Events.Num() + static_cast<int32>(Dropped), 5003);
	return true;
}

#endif
