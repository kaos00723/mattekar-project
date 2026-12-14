#include "AcNativeSessionWorker.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"
#include "Sockets.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcNativeQuitCloseTest,
	"Mattekar.Native.Session.QuitClose",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

template <>
struct TAcNativeSessionWorkerTestAccess<FAcNativeQuitCloseTest>
{
	static bool Run(FAcNativeQuitCloseTest& Test);
	static bool EnterWorld(FAcNativeQuitCloseTest& Test, FAcNativeSessionWorker& Worker, ISocketSubsystem& Sockets,
		FInternetAddr& Destination, uint16 Port);
};

bool FAcNativeQuitCloseTest::RunTest(const FString&)
{
	return TAcNativeSessionWorkerTestAccess<FAcNativeQuitCloseTest>::Run(*this);
}

static constexpr uint32 QuitTestCharacter = 0x50000456;

// A recorded handshake on loopback, then the character's entry through the real session reducer.
bool TAcNativeSessionWorkerTestAccess<FAcNativeQuitCloseTest>::EnterWorld(FAcNativeQuitCloseTest& Test,
	FAcNativeSessionWorker& Worker, ISocketSubsystem& Sockets, FInternetAddr& Destination, uint16 Port)
{
	Worker.Socket = Sockets.CreateUniqueSocket(NAME_DGram, TEXT("Quit close client"), FNetworkProtocolTypes::IPv4);
	Worker.SendAddress = &Destination;
	constexpr uint8 Challenge[] = {
		0, 0, 0, 0, 0, 0, 4, 0, 0x80, 0x96, 0xEC, 0x22, 11, 0, 5, 0, 32, 0, 7, 0,
		0, 0, 0, 0, 0, 0, 0x50, 0x40, 0x88, 0x77, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11,
		0x33, 0x22, 0xBB, 0xAA, 0x78, 0x56, 0x34, 0x12, 0, 0, 0, 0, 1, 2, 3, 4
	};
	constexpr uint8 Confirm[] = {1, 0, 0, 0, 0, 0, 0, 0, 0xE9, 0x70, 0xFD, 0xBA, 11, 0, 5, 0, 0, 0, 7, 0};
	const AcCore::FTransportEndpoint Endpoint{{127, 0, 0, 1}, Port};
	const double Now = FPlatformTime::Seconds();
	if (!Test.TestTrue(TEXT("recorded challenge and confirmation connect"), Worker.Socket &&
		Worker.Connection.BeginLogin(Endpoint, {}, Now).State == AcCore::ETransportState::AwaitingConnect &&
		Worker.Connection.Receive(Endpoint, Challenge, sizeof(Challenge), Now).State == AcCore::ETransportState::AwaitingConfirmation &&
		Worker.Connection.Receive(Endpoint, Confirm, sizeof(Confirm), Now).State == AcCore::ETransportState::Connected))
	{
		return false;
	}
	Worker.State = AcCore::ETransportState::Connected;
	Worker.bSentDatEnd = true;
	const auto Receive = [&Worker](std::initializer_list<uint32> Words)
	{
		Worker.HandleMessage(reinterpret_cast<const uint8*>(Words.begin()), Words.size() * sizeof(uint32), 0,
			FPlatformTime::Seconds());
	};
	std::vector<uint8> Roster = FAcNativeSessionWorker::Words({0xF658, 0, 1, QuitTestCharacter, 0x65420003, 0x61, 0, 0, 20});
	const std::string CanonicalAccount = "quitter";
	Roster.push_back(static_cast<uint8>(CanonicalAccount.size()));
	Roster.push_back(0);
	Roster.insert(Roster.end(), CanonicalAccount.begin(), CanonicalAccount.end());
	Roster.resize((Roster.size() + 3) & ~size_t{3});
	const std::vector<uint8> Trailer = FAcNativeSessionWorker::Words({1, 1});
	Roster.insert(Roster.end(), Trailer.begin(), Trailer.end());
	Worker.HandleMessage(Roster.data(), Roster.size(), 0, FPlatformTime::Seconds());
	if (!Test.TestTrue(TEXT("the roster admits entry"), Worker.RequestEnter(QuitTestCharacter)))
	{
		return false;
	}
	Worker.PumpRequests(FPlatformTime::Seconds());
	Receive({0xF7DF});
	Receive({0xF7B0, QuitTestCharacter, 1, 0x13, 0, 1, 0, QuitTestCharacter, 0, 0, 0, 0, 0});
	Receive({0xF745, QuitTestCharacter, 0x11, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x10, 0});
	FAcNativeSessionUpdate Update;
	Worker.Poll(Update);
	return Test.TestTrue(TEXT("the character is in the world"), Update.Phase == EAcNativeSessionPhase::InWorld);
}

// Header flags of each datagram the peer has received since the last call.
static TArray<uint32> DrainPeerFlags(FSocket& Peer)
{
	TArray<uint32> Flags;
	uint8 Buffer[1024] = {};
	uint32 Pending = 0;
	while (Peer.HasPendingData(Pending))
	{
		int32 Read = 0;
		if (!Peer.Recv(Buffer, sizeof(Buffer), Read) || Read < 8)
		{
			break;
		}
		Flags.Add(uint32{Buffer[4]} | (uint32{Buffer[5]} << 8) | (uint32{Buffer[6]} << 16) | (uint32{Buffer[7]} << 24));
	}
	return Flags;
}

bool TAcNativeSessionWorkerTestAccess<FAcNativeQuitCloseTest>::Run(FAcNativeQuitCloseTest& Test)
{
	ISocketSubsystem& Sockets = *ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
	FUniqueSocket Peer = Sockets.CreateUniqueSocket(NAME_DGram, TEXT("Quit close peer"), FNetworkProtocolTypes::IPv4);
	const TSharedRef<FInternetAddr> Address = Sockets.CreateInternetAddr(FNetworkProtocolTypes::IPv4);
	Address->SetIp(0x7F000001u);
	Address->SetPort(0);
	if (!Test.TestTrue(TEXT("private loopback peer binds"), Peer && Peer->Bind(*Address) && Peer->SetNonBlocking(true)))
	{
		return false;
	}
	Peer->GetAddress(*Address);
	const uint16 Port = static_cast<uint16>(Address->GetPort());
	const TSharedRef<FInternetAddr> Destination = Sockets.CreateInternetAddr(FNetworkProtocolTypes::IPv4);

	// Leaving the game: the logoff goes out at once, goes again while the server has not acknowledged it, and the
	// connection closes after the bounded flush with nothing from the server.
	FString Password;
	FAcNativeSessionWorker Quitting(Sockets, TEXT("127.0.0.1"), Port, TEXT("quitter"), Password, FString());
	if (!EnterWorld(Test, Quitting, Sockets, Destination.Get(), Port))
	{
		return false;
	}
	DrainPeerFlags(*Peer);
	const double Start = FPlatformTime::Seconds();
	Quitting.RequestQuitClose();
	Quitting.PumpRequests(FPlatformTime::Seconds());
	FAcNativeSessionUpdate Update;
	Quitting.Poll(Update);
	Test.TestTrue(TEXT("the exit closes at once"), Update.Phase == EAcNativeSessionPhase::Closing);
	while (Quitting.State == AcCore::ETransportState::Connected && FPlatformTime::Seconds() - Start < 2.0)
	{
		FPlatformProcess::Sleep(0.01f);
		Quitting.PumpRequests(FPlatformTime::Seconds());
	}
	const double Elapsed = FPlatformTime::Seconds() - Start;
	Test.TestTrue(TEXT("the connection closes after the bounded flush, without the server's answer"),
		Quitting.State == AcCore::ETransportState::Closed && !Quitting.Deadline &&
		Elapsed >= FAcNativeSessionWorker::QuitFlushSeconds && Elapsed < 1.0);
	FPlatformProcess::Sleep(0.05f);
	const TArray<uint32> Sent = DrainPeerFlags(*Peer);
	int32 Keyed = 0;
	int32 Retransmitted = 0;
	int32 Closes = 0;
	for (const uint32 Flags : Sent)
	{
		Keyed += (Flags & 0x2) != 0 && (Flags & 0x1) == 0 ? 1 : 0;
		Retransmitted += (Flags & 0x1) != 0 ? 1 : 0;
		Closes += (Flags & 0x8000) != 0 ? 1 : 0;
	}
	Test.TestTrue(TEXT("the logoff went out"), Keyed >= 1);
	Test.TestTrue(TEXT("the unacknowledged logoff was repeated as a retransmission"), Retransmitted >= 1);
	Test.TestEqual(TEXT("the close went out more than once"), Closes, int32{FAcNativeSessionWorker::QuitDisconnectCopies});
	Quitting.Finish(Quitting.Error);
	Quitting.Poll(Update);
	Test.TestTrue(TEXT("an exit without the server's answer is a clean close, not a lost connection"),
		Update.Phase == EAcNativeSessionPhase::Closed && Update.Error == EAcNativeSessionError::None);

	// Any other close still waits for the server's answer to the logoff.
	FString OtherPassword;
	FAcNativeSessionWorker Closing(Sockets, TEXT("127.0.0.1"), Port, TEXT("quitter"), OtherPassword, FString());
	if (!EnterWorld(Test, Closing, Sockets, Destination.Get(), Port))
	{
		return false;
	}
	Closing.Stop();
	Closing.PumpRequests(FPlatformTime::Seconds());
	FPlatformProcess::Sleep(static_cast<float>(FAcNativeSessionWorker::QuitFlushSeconds) + 0.05f);
	Closing.PumpRequests(FPlatformTime::Seconds());
	Test.TestTrue(TEXT("a close that is not the exit waits for the logoff answer"),
		Closing.State == AcCore::ETransportState::Connected && Closing.bAwaitingLogoff);
	return true;
}

#endif
