#include "AcLobbyNativeStatus.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

// #8013: a server that boots a login because the player's DATs lack its locations (its data files updated) gets a
// sentence that says what to do, with the server's own words kept; any other boot reads as the server sent it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcLobbyNativeDatMismatchBootTest,
	"Mattekar.Lobby.Native.DatMismatchBootExplained",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcLobbyNativeDatMismatchBootTest::RunTest(const FString& Parameters)
{
	const FString Boot = TEXT("You have been booted from Asheron's Call because The location you are attempting to "
		"enter is not present in your data files.");
	const FString Custom = AcLobbyNativeStatus::DescribeServerEnd(Boot, TEXT("Dark Destiny")).ToString();
	TestTrue(TEXT("a custom folder is named"), Custom.Contains(TEXT("\"Dark Destiny\"")));
	TestTrue(TEXT("with what to do"), Custom.Contains(TEXT("Download the server's current data files")));
	TestTrue(TEXT("and the server's own words"), Custom.EndsWith(Boot));

	const FString Retail = AcLobbyNativeStatus::DescribeServerEnd(Boot, FString()).ToString();
	TestTrue(TEXT("the retail folder says the same without a folder name"),
		Retail.Contains(TEXT("your Asheron's Call data files")) && Retail.EndsWith(Boot));

	const FString Conduct = TEXT("You have been booted from Asheron's Call for Code of Conduct Violations.");
	TestEqual(TEXT("any other boot is the server's text"),
		AcLobbyNativeStatus::DescribeServerEnd(Conduct, TEXT("Dark Destiny")).ToString(), Conduct);
	return true;
}

#endif
