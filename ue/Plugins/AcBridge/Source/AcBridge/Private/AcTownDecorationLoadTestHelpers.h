#pragma once

#if WITH_DEV_AUTOMATION_TESTS
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Misc/AutomationTest.h"
#include "Templates/SharedPointer.h"

// #8660: a town-decoration owner only resolves an already-loaded set (AcTownDecorationAssets::Resolve) and quietly
// presents nothing without it, so a test that outran its load used to fail on downstream asserts instead. Request
// the set, wait generously (a long headless batch is busy with shader compiles and other tests' loads; 10 s was not
// always enough, #8599) and fail here, naming What, when it did not finish. Keep the returned handle alive for the
// rest of the test: it holds the loaded assets. Returns null after recording the error.
inline TSharedPtr<FStreamableHandle> LoadTownDecorationForTest(FAutomationTestBase& Test,
	const TArray<FSoftObjectPath>& Paths, const TCHAR* What)
{
	constexpr float TimeoutSeconds = 120.0f;
	TSharedPtr<FStreamableHandle> Handle = UAssetManager::GetStreamableManager().RequestAsyncLoad(Paths);
	if (Handle.IsValid())
	{
		Handle->WaitUntilComplete(TimeoutSeconds);
	}
	if (!Test.TestTrue(*FString::Printf(TEXT("%s load within %.0f s"), What, TimeoutSeconds),
		Handle.IsValid() && Handle->HasLoadCompleted()))
	{
		return nullptr;
	}
	return Handle;
}
#endif
