#if WITH_DEV_AUTOMATION_TESTS
#include "AcWorldStreamerHelpers.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcWorldStreamerRoomStaticTest,
	"Mattekar.Streaming.WorldStreamer.SkyScaleBuildingRoomStatic",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// A building room's sky dome (GfxObj 0x010015EF, 1050.8 m radius) is not drawn; furniture and a large hall
// piece are, and a dungeon cell keeps even a dome (#8302).
bool FAcWorldStreamerRoomStaticTest::RunTest(const FString&)
{
	using AcWorldStreamerPrivate::IsSkyScaleBuildingRoomStatic;
	TestTrue(TEXT("the 0xBC11 star dome in a building room"), IsSkyScaleBuildingRoomStatic(true, 105080.0f * UE_SQRT_2));
	TestFalse(TEXT("a table"), IsSkyScaleBuildingRoomStatic(true, 150.0f));
	TestFalse(TEXT("a 60 m hall piece"), IsSkyScaleBuildingRoomStatic(true, 6000.0f));
	TestFalse(TEXT("the dome in a dungeon cell"), IsSkyScaleBuildingRoomStatic(false, 105080.0f * UE_SQRT_2));
	return true;
}
#endif
