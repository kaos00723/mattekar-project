#include "AcWorldArtCoverage.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Containers/Map.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcWorldArtNearestUnremasteredTest, "Mattekar.WorldArt.NearestUnremastered",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcWorldArtNearestUnremasteredTest::RunTest(const FString&)
{
	using namespace AcWorldArtCoverage;
	constexpr uint32 Fern = 0x02000001;
	constexpr uint32 Rock = 0x02000002;
	constexpr uint32 Remastered = 0x02000003;
	constexpr uint32 Marker = 0x02000004;
	constexpr uint32 FarShrub = 0x02000005;
	// The origin stands in landblock 0x8080. Its own block holds only a remastered tree and an invisible marker;
	// the rock is placed twice, the nearer copy one block east; the only shrub is at the far corner of the map.
	TMap<uint32, TArray<FSceneryRecord>> World;
	World.Add(0x8080, {{Remastered, FVector(100.0, 100.0, 0.0)}, {Marker, FVector(96.0, 96.0, 0.0)}});
	World.Add(0x8180, {{Rock, FVector(10.0, 96.0, 0.0)}});
	World.Add(0x8380, {{Rock, FVector(10.0, 96.0, 0.0)}, {Fern, FVector(10.0, 96.0, 0.0)}});
	World.Add(0x0000, {{FarShrub, FVector(1.0, 1.0, 0.0)}});
	int32 Classified = 0;
	auto ReadBlock = [&World](uint32 Word, TArray<FSceneryRecord>& OutRecords)
	{
		const TArray<FSceneryRecord>* Records = World.Find(Word);
		if (Records)
		{
			OutRecords.Append(*Records);
		}
		return Records != nullptr;
	};
	auto Classify = [&Classified](uint32 SetupId)
	{
		++Classified;
		return SetupId == Remastered ? ESetupArt::Remastered
			: SetupId == Marker ? ESetupArt::Skip : ESetupArt::Original;
	};
	const FVector2D Origin(0x80 * 192.0 + 96.0, 0x80 * 192.0 + 96.0);

	const TArray<FNearestHit> Nearest = FindNearestOriginal(Origin, 2, ReadBlock, Classify);
	if (TestEqual(TEXT("two Setups"), Nearest.Num(), 2))
	{
		TestEqual(TEXT("the rock first"), Nearest[0].SetupId, Rock);
		TestEqual(TEXT("at its nearer copy"), Nearest[0].LandblockWord, 0x8180u);
		TestEqual(TEXT("distance"), Nearest[0].DistanceMeters, 106.0, 1e-6);
		TestEqual(TEXT("then the fern"), Nearest[1].SetupId, Fern);
	}
	TestEqual(TEXT("each Setup classified once, and the far corner never read"), Classified, 4);

	const TArray<FNearestHit> All = FindNearestOriginal(Origin, 5, ReadBlock, Classify);
	TestEqual(TEXT("nothing near: the search reaches the far corner"), All.Num(), 3);
	TestEqual(TEXT("the far shrub last"), All.Num() == 3 ? All[2].SetupId : 0u, FarShrub);

	TestEqual(TEXT("outdoor cell from the local position"),
		TeleportCommand(0xE04A, FVector(30.0, 50.0, 10.0)), FString(TEXT("@teleloc 0xE04A000B [30.000 50.000 11.000] 1 0 0 0")));
	TestEqual(TEXT("map coordinates"), MapCoordinates(0xB372, FVector(180.0, 60.0, 0.0)), FString(TEXT("10.5S 42.0E")));
	return true;
}
#endif
