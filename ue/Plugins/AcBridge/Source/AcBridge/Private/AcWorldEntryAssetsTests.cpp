#include "AcWorldEntryAssets.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/PackageName.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcWorldEntryAssetsTest,
	"Mattekar.Rendering.WorldEntryAssets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// A renamed or removed asset would leave its first in-world load synchronous again (#8327).
bool FAcWorldEntryAssetsTest::RunTest(const FString&)
{
	const TArray<FSoftObjectPath> Paths = AcWorldEntryAssets::Gather();
	TestTrue(TEXT("the world-entry set is not empty"), Paths.Num() > 0);
	for (const FSoftObjectPath& Path : Paths)
	{
		TestTrue(FString::Printf(TEXT("%s exists"), *Path.ToString()),
			FPackageName::DoesPackageExist(Path.GetLongPackageName()));
	}
	return true;
}
#endif
