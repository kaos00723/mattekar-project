#include "AcDarkDestinyScenery.h"

#include "AcCore/AcClientRuleProfile.h"
#include "AcWorldSet.h"

#include "Misc/CString.h"

// Dark Destiny numbers its copy of retail Setup 0x02000xxx / 0x02001xxx as 0x02002xxx / 0x02003xxx.
static constexpr uint32 DarkDestinySetupOffset = 0x2000;

uint32 AcDarkDestinyScenery::FindRetailSetup(uint32 SetupId)
{
	switch (SetupId)
	{
	// Firs and saplings: the earlier low-poly cards of the same trees, so the retail remasters keep their winter
	// response.
	case 0x02002256: case 0x02002257: case 0x02002258: case 0x020022D3: case 0x020022D8:
	case 0x020022D9: case 0x020022DA: case 0x020022DB: case 0x020023A1:
	case 0x020023A2: case 0x020023A3: case 0x020023A4: case 0x020023A7:
	case 0x020024C7:
	// The earlier art of the same green plant at a similar size: the open, round and wide broadleafs, the cattails,
	// the two cacti, the apple tree and the giant desert shrub; and the two rock vignettes (ferns, and a shrub).
	case 0x020022F2: case 0x020022F5: case 0x020022F4: case 0x020023D3: case 0x02002247:
	case 0x0200232C: case 0x02002322: case 0x020022F6:
	case 0x02003065: case 0x0200235F:
	// Same geometry as retail (five retextured: the sparse grass, the world fern, the cave boulder, the palm and
	// the yellow wildflower).
	case 0x02002241: case 0x0200243F: case 0x020023D1: case 0x020023D2: case 0x020023E3:
	case 0x020023F7: case 0x020023F8: case 0x020024B1: case 0x020024B2: case 0x020024BB:
	case 0x020024BC: case 0x02002586: case 0x020025C9: case 0x020025CE: case 0x0200268B:
	case 0x020026C8: case 0x020026C9: case 0x0200271F: case 0x020027A6: case 0x02002847:
	case 0x02002A38: case 0x02002B38: case 0x02002B39: case 0x02002B3A: case 0x02002B3B:
	case 0x02002C68: case 0x02002C69: case 0x02002C6A: case 0x02002C6B: case 0x02002CA4:
	case 0x02002CA5: case 0x02002CA6: case 0x02002D66: case 0x02002D67: case 0x02002D68:
	case 0x02003063: case 0x02003064:
		return SetupId - DarkDestinySetupOffset;
	default:
		return 0;
	}
}

bool AcDarkDestinyScenery::IsDarkDestinySource(const FString& SourceIdentity)
{
	const int32 Separator = SourceIdentity.Find(TEXT("-"));
	const FString Portal = Separator == INDEX_NONE ? SourceIdentity : SourceIdentity.Left(Separator);
	return !Portal.IsEmpty() && Portal.IsNumeric() &&
		FCString::Strtoui64(*Portal, nullptr, 10) >= AcCore::DarkDestinyFirstPortalIteration;
}

uint32 AcDarkDestinyScenery::FindRetailSetupForWorld(uint32 SetupId)
{
	const uint32 RetailSetup = FindRetailSetup(SetupId);
	return RetailSetup != 0 && IsDarkDestinySource(AcWorldSet::GetSourceIdentity()) ? RetailSetup : 0;
}

uint32 AcDarkDestinyScenery::PresentationSetup(uint32 SetupId)
{
	const uint32 RetailSetup = FindRetailSetupForWorld(SetupId);
	return RetailSetup != 0 ? RetailSetup : SetupId;
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Util/AcSeasonVegetation.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcDarkDestinySceneryTest, "Mattekar.WorldArt.DarkDestinyScenery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcDarkDestinySceneryTest::RunTest(const FString&)
{
	using namespace AcDarkDestinyScenery;
	TestEqual(TEXT("fir maps to retail"), FindRetailSetup(0x020022D3), 0x020002D3u);
	TestEqual(TEXT("second Setup page maps to retail"), FindRetailSetup(0x02003063), 0x02001063u);
	TestEqual(TEXT("recoloured broadleaf keeps its own art"), FindRetailSetup(0x02002246), 0u);
	TestEqual(TEXT("flowering bush keeps its own art"), FindRetailSetup(0x020027A3), 0u);
	TestEqual(TEXT("retail Setup is not remapped"), FindRetailSetup(0x020002D3), 0u);
	TestTrue(TEXT("mapped fir keeps the winter response"),
		AcSeasonVegetation::IsWinterResponsiveScenery(FindRetailSetup(0x020022D3)));
	TestTrue(TEXT("mapped green broadleaf gains the winter response"),
		AcSeasonVegetation::IsWinterResponsiveScenery(FindRetailSetup(0x020022F2)));

	TestTrue(TEXT("Dark Destiny 1.3"), IsDarkDestinySource(TEXT("10086-10009-10002")));
	TestFalse(TEXT("retail"), IsDarkDestinySource(TEXT("2072-982-994")));
	TestFalse(TEXT("unknown"), IsDarkDestinySource(FString()));
	TestFalse(TEXT("malformed"), IsDarkDestinySource(TEXT("x10086-1-1")));
	return true;
}
#endif
