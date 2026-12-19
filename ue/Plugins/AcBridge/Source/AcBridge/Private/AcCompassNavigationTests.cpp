#include "AcCompassNavigation.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcUiHudZones.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcCompassParseCoordinatesTest,
	"Mattekar.UI.Radar.Compass.ParseCoordinates",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcCompassParseCoordinatesTest::RunTest(const FString& Parameters)
{
	double NorthSouth = 0.0;
	double EastWest = 0.0;
	TestTrue(TEXT("a retail pair"), AcCompassNavigation::ParseCoordinates(TEXT("42.1N, 33.6E"), NorthSouth, EastWest));
	TestEqual(TEXT("its north"), NorthSouth, 42.1);
	TestEqual(TEXT("its east"), EastWest, 33.6);
	TestTrue(TEXT("south and west, any case, a semicolon and spaces"),
		AcCompassNavigation::ParseCoordinates(TEXT("  12.345678 s ;  7 w "), NorthSouth, EastWest));
	TestEqual(TEXT("south is negative"), NorthSouth, -12.345678);
	TestEqual(TEXT("west is negative"), EastWest, -7.0);
	TestTrue(TEXT("a space alone separates"), AcCompassNavigation::ParseCoordinates(TEXT("0.5N 102E"), NorthSouth, EastWest));
	TestEqual(TEXT("102 is the edge"), EastWest, 102.0);

	const TCHAR* Refused[] = {
		TEXT(""), TEXT("42.1N"), TEXT("42.1N33.6E"), TEXT("33.6E, 42.1N"), TEXT("42.1N, 33.6N"),
		TEXT("102.1N, 0E"), TEXT("1234N, 0E"), TEXT("4.1234567N, 0E"), TEXT("42.N, 1E"), TEXT(".5N, 1E"),
		TEXT("-4N, 1E"), TEXT("42.1N, 33.6E, 1N"), TEXT("42.1N,, 33.6E"), TEXT("42.1 x, 33.6E")};
	for (const TCHAR* Text : Refused)
	{
		double Unchanged = 99.0;
		double UnchangedEast = 99.0;
		TestFalse(FString::Printf(TEXT("refuses '%s'"), Text), AcCompassNavigation::ParseCoordinates(Text, Unchanged, UnchangedEast));
		TestEqual(FString::Printf(TEXT("'%s' writes nothing"), Text), Unchanged, 99.0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcCompassGuidanceTest,
	"Mattekar.UI.Radar.Compass.DestinationGuidance",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcCompassGuidanceTest::RunTest(const FString& Parameters)
{
	AcCompassNavigation::FPlayerPlace Player;
	Player.bKnown = true;
	Player.bCoordinatesKnown = true;
	Player.NorthSouth = 42.0;
	Player.EastWest = 33.0;

	TestFalse(TEXT("no destination: nothing to show"), AcCompassNavigation::Evaluate(Player, 0.0f, AcCompassNavigation::FDestination()).bHasDestination);

	// One coordinate unit north and one east is 240 m each way: 339 m to the north-east.
	const AcCompassNavigation::FDestination NorthEast = AcCompassNavigation::MakeOutdoor(43.0, 34.0);
	AcCompassNavigation::FGuidance Guidance = AcCompassNavigation::Evaluate(Player, 0.0f, NorthEast);
	TestTrue(TEXT("outdoors, outdoor destination: pointable"), Guidance.bPointable);
	TestEqual(TEXT("straight map distance"), Guidance.DistanceMeters, FMath::Sqrt(2.0) * 240.0, 1e-6);
	TestEqual(TEXT("bearing north-east"), Guidance.BearingDegrees, 45.0f, 1e-3f);
	TestEqual(TEXT("facing north, it is 45 deg right"), Guidance.RelativeBearingDegrees, 45.0f, 1e-3f);
	TestEqual(TEXT("facing east, it is 45 deg left"), AcCompassNavigation::Evaluate(Player, 90.0f, NorthEast).RelativeBearingDegrees,
		315.0f, 1e-3f);
	TestEqual(TEXT("due south"), AcCompassNavigation::Evaluate(Player, 0.0f, AcCompassNavigation::MakeOutdoor(41.0, 33.0)).BearingDegrees, 180.0f, 1e-3f);
	TestEqual(TEXT("due west"), AcCompassNavigation::Evaluate(Player, 0.0f, AcCompassNavigation::MakeOutdoor(42.0, 32.0)).BearingDegrees, 270.0f, 1e-3f);
	TestFalse(TEXT("339 m away is no arrival"), Guidance.bArrived);

	// Arrival: within 3 m (0.0125 of a coordinate unit), height ignored.
	TestTrue(TEXT("2.9 m away arrives"), AcCompassNavigation::Evaluate(Player, 0.0f, AcCompassNavigation::MakeOutdoor(42.0 + 2.9 / 240.0, 33.0)).bArrived);
	TestTrue(TEXT("just under 3 m arrives"), AcCompassNavigation::Evaluate(Player, 0.0f, AcCompassNavigation::MakeOutdoor(42.0, 33.0 + 2.999 / 240.0)).bArrived);
	TestFalse(TEXT("3.1 m away does not"), AcCompassNavigation::Evaluate(Player, 0.0f, AcCompassNavigation::MakeOutdoor(42.0 + 3.1 / 240.0, 33.0)).bArrived);

	// Pointability: an outdoor destination only from outdoors; a dungeon's only from inside its landblock.
	AcCompassNavigation::FPlayerPlace InDungeon;
	InDungeon.bKnown = true;
	InDungeon.bInDungeon = true;
	InDungeon.Landblock = 0x01D9;
	InDungeon.LocalMeters = FVector2D(10.0, 20.0);
	Guidance = AcCompassNavigation::Evaluate(InDungeon, 0.0f, NorthEast);
	TestTrue(TEXT("indoors, outdoor destination: still a destination"), Guidance.bHasDestination);
	TestFalse(TEXT("but not pointable"), Guidance.bPointable);
	TestFalse(TEXT("and never arrived"), Guidance.bArrived);
	TestEqual(TEXT("with no distance"), Guidance.DistanceMeters, 0.0);

	const AcCompassNavigation::FDestination Altar = AcCompassNavigation::MakeDungeon(0x01D9, FVector2D(10.0, 30.0));
	Guidance = AcCompassNavigation::Evaluate(InDungeon, 0.0f, Altar);
	TestTrue(TEXT("same dungeon: pointable"), Guidance.bPointable);
	TestEqual(TEXT("10 m north"), Guidance.DistanceMeters, 10.0, 1e-9);
	TestEqual(TEXT("bearing north"), Guidance.BearingDegrees, 0.0f, 1e-3f);
	InDungeon.Landblock = 0x01DA;
	TestFalse(TEXT("another dungeon: not pointable"), AcCompassNavigation::Evaluate(InDungeon, 0.0f, Altar).bPointable);
	TestFalse(TEXT("a dungeon destination from outdoors: not pointable"), AcCompassNavigation::Evaluate(Player, 0.0f, Altar).bPointable);

	AcCompassNavigation::FPlayerPlace Unknown;
	Guidance = AcCompassNavigation::Evaluate(Unknown, 0.0f, NorthEast);
	TestTrue(TEXT("place unknown: destination kept"), Guidance.bHasDestination);
	TestFalse(TEXT("but no arrow yet"), Guidance.bPlayerKnown || Guidance.bPointable);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcCompassDistanceAndPersistenceTest,
	"Mattekar.UI.Radar.Compass.DistanceAndPersistence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcCompassDistanceAndPersistenceTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("whole meters"), AcCompassNavigation::FormatDistance(38.9), FString(TEXT("38 m")));
	TestEqual(TEXT("thousands"), AcCompassNavigation::FormatDistance(1234.5), FString(TEXT("1,234 m")));
	TestEqual(TEXT("millions"), AcCompassNavigation::FormatDistance(1234567.0), FString(TEXT("1,234,567 m")));
	TestEqual(TEXT("zero"), AcCompassNavigation::FormatDistance(0.4), FString(TEXT("0 m")));

	// The saved value round-trips and stays a valid layout option (<= 32 of [A-Za-z0-9_-]).
	const AcCompassNavigation::FDestination Outdoor = AcCompassNavigation::MakeOutdoor(-101.9, 102.0);
	const FString OutdoorValue = AcCompassNavigation::Encode(Outdoor);
	AcCompassNavigation::FDestination Decoded;
	TestTrue(TEXT("outdoor decodes"), AcCompassNavigation::Decode(OutdoorValue, Decoded));
	TestTrue(TEXT("outdoor round-trips"), Decoded == Outdoor);
	TestTrue(TEXT("outdoor fits an option"), OutdoorValue.Len() <= 32);
	const AcCompassNavigation::FDestination Dungeon = AcCompassNavigation::MakeDungeon(0xA9B4, FVector2D(191.99, 0.01));
	const FString DungeonValue = AcCompassNavigation::Encode(Dungeon);
	TestTrue(TEXT("dungeon decodes"), AcCompassNavigation::Decode(DungeonValue, Decoded));
	TestTrue(TEXT("dungeon round-trips"), Decoded == Dungeon);
	TestTrue(TEXT("dungeon fits an option"), DungeonValue.Len() <= 32);
	TestTrue(TEXT("none encodes empty"), AcCompassNavigation::Encode(AcCompassNavigation::FDestination()).IsEmpty());
	for (const TCHAR* Bad : {TEXT(""), TEXT("o_1"), TEXT("o_a_1"), TEXT("o_2000000_0"), TEXT("d_XYZW_1_2"), TEXT("x_1_2")})
	{
		TestFalse(FString::Printf(TEXT("refuses '%s'"), Bad), AcCompassNavigation::Decode(Bad, Decoded));
		TestFalse(FString::Printf(TEXT("'%s' leaves none"), Bad), Decoded.IsSet());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcCompassTargetFollowsRadarTest,
	"Mattekar.UI.Radar.Compass.TargetFollowsRadarBottom",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcCompassTargetFollowsRadarTest::RunTest(const FString& Parameters)
{
	// A destination's rows grow the radar down past its zone; the Target's zone moves down by as much, nothing else.
	const FVector2D Viewport(1920.0, 1080.0);
	FAcUiHudZoneSlot Before;
	FAcUiHudZoneSlot After;
	FAcUiHudZoneSlot RadarBefore;
	FAcUiHudZoneSlot RadarAfter;
	FAcUiHudZoneOptions Grown;
	Grown.RadarExtentBelow = 54.0;
	TestTrue(TEXT("the Target has a zone"), AcUiHudZones::FindSlot(TEXT("Target"), Viewport, Before));
	AcUiHudZones::FindSlot(TEXT("Target"), Viewport, After, Grown);
	TestEqual(TEXT("the Target follows the radar's bottom"), After.Offset.Y - Before.Offset.Y, 54.0);
	TestEqual(TEXT("and keeps its side"), After.Offset.X, Before.Offset.X);
	AcUiHudZones::FindSlot(TEXT("Radar"), Viewport, RadarBefore);
	AcUiHudZones::FindSlot(TEXT("Radar"), Viewport, RadarAfter, Grown);
	TestEqual(TEXT("the radar's own zone stays"), RadarAfter.Offset, RadarBefore.Offset);

	// A ring sized past the theme's reaches left too: beside the radar (a small screen), the Target moves left by as much.
	const FVector2D Small(960.8, 720.6);
	FAcUiHudZoneOptions Wide;
	Wide.RadarExtentLeft = 40.0;
	TestTrue(TEXT("a small screen puts the Target beside the radar"), AcUiHudZones::IsTargetBesideRadar(Small, Wide));
	AcUiHudZones::FindSlot(TEXT("Target"), Small, Before);
	AcUiHudZones::FindSlot(TEXT("Target"), Small, After, Wide);
	TestEqual(TEXT("beside, the Target moves left of the wider ring"), After.Offset.X - Before.Offset.X, -40.0);
	TestEqual(TEXT("and keeps its top"), After.Offset.Y, Before.Offset.Y);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcCompassPlayerPlaceTest,
	"Mattekar.UI.Radar.Compass.PlayerPlace",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcCompassPlayerPlaceTest::RunTest(const FString& Parameters)
{
	// Holtburg's landblock, mid-block: a place with map coordinates.
	AcCompassNavigation::FPlaceSignals Outdoors;
	Outdoors.bHavePlayerLandblock = true;
	Outdoors.bHavePlayerPose = true;
	Outdoors.PlayerLandblock = 0xA9B4;
	Outdoors.LocalMeters = FVector2D(96.0, 96.0);
	const AcCompassNavigation::FPlayerPlace Open = AcCompassNavigation::MakePlayerPlace(Outdoors);
	TestTrue(TEXT("outdoors with a pose: known"), Open.bKnown);
	TestTrue(TEXT("and has map coordinates"), Open.bCoordinatesKnown);
	TestFalse(TEXT("and is no dungeon"), Open.bInDungeon);

	AcCompassNavigation::FPlaceSignals NoPose = Outdoors;
	NoPose.bHavePlayerPose = false;
	const AcCompassNavigation::FPlayerPlace Unposed = AcCompassNavigation::MakePlayerPlace(NoPose);
	TestFalse(TEXT("a landblock without a pose is not a place"), Unposed.bKnown);
	TestFalse(TEXT("nor has coordinates"), Unposed.bCoordinatesKnown);
	TestFalse(TEXT("so nothing points"), AcCompassNavigation::Evaluate(Unposed, 0.0f,
		AcCompassNavigation::MakeOutdoor(Open.NorthSouth, Open.EastWest)).bPointable);

	AcCompassNavigation::FPlaceSignals Building = Outdoors;
	Building.bInEnvCell = true;
	const AcCompassNavigation::FPlayerPlace InBuilding = AcCompassNavigation::MakePlayerPlace(Building);
	TestTrue(TEXT("a building seen outside keeps its coordinates"), InBuilding.bCoordinatesKnown);
	TestFalse(TEXT("and is no dungeon"), InBuilding.bInDungeon);

	AcCompassNavigation::FPlaceSignals Unclassified = Building;
	Unclassified.bSuppressOverworld = true;
	const AcCompassNavigation::FPlayerPlace Unknown = AcCompassNavigation::MakePlayerPlace(Unclassified);
	TestFalse(TEXT("an unclassified cell has no coordinates"), Unknown.bCoordinatesKnown);
	TestFalse(TEXT("and is not taken for a dungeon"), Unknown.bInDungeon);
	TestFalse(TEXT("so a dungeon destination there does not point"), AcCompassNavigation::Evaluate(Unknown, 0.0f,
		AcCompassNavigation::MakeDungeon(0xA9B4, FVector2D(100.0, 100.0))).bPointable);

	AcCompassNavigation::FPlaceSignals Enclosed = Unclassified;
	Enclosed.bEnclosedInteriorKnown = true;
	const AcCompassNavigation::FPlayerPlace Dungeon = AcCompassNavigation::MakePlayerPlace(Enclosed);
	TestTrue(TEXT("a cell known enclosed is a dungeon"), Dungeon.bInDungeon);
	TestFalse(TEXT("with no coordinates"), Dungeon.bCoordinatesKnown);
	TestTrue(TEXT("and its dungeon destination points"), AcCompassNavigation::Evaluate(Dungeon, 0.0f,
		AcCompassNavigation::MakeDungeon(0xA9B4, FVector2D(100.0, 100.0))).bPointable);
	return true;
}

#endif
