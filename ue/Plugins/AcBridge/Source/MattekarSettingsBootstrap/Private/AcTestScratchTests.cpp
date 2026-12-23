#include "AcTestScratch.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcTestScratchTest, "Mattekar.TestScratch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// #9339: a run that starts clears what dead runs left and nothing of a run still going.
bool FAcTestScratchTest::RunTest(const FString& Parameters)
{
	const FString& Scratch = AcTestScratch::Dir();
	TestFalse(TEXT("scratch is outside the folder the engine wipes"), FPaths::IsUnderDirectory(Scratch, FPaths::AutomationTransientDir()));

	const FString Base = FPaths::Combine(Scratch, TEXT("Runs"));
	const FString DeadFile = FPaths::Combine(Base, TEXT("dead"), TEXT("sub"), TEXT("left.txt"));
	const FString DeadLock = FPaths::Combine(Base, TEXT("dead.lock"));
	AcTestScratch::FRun Live(Base);
	const FString LiveFile = FPaths::Combine(Live.GetDirectory(), TEXT("bones.json"));
	if (!TestTrue(TEXT("fixture written"), FFileHelper::SaveStringToFile(TEXT("x"), *LiveFile) &&
		FFileHelper::SaveStringToFile(TEXT("x"), *DeadFile) && FFileHelper::SaveStringToFile(TEXT(""), *DeadLock)))
	{
		return false;
	}

	AcTestScratch::FRun Second(Base);
	TestNotEqual(TEXT("each run has its own folder"), Second.GetDirectory(), Live.GetDirectory());
	TestTrue(TEXT("a live run keeps its files"), FPaths::FileExists(LiveFile));
	TestFalse(TEXT("a dead run's folder is cleared"), FPaths::DirectoryExists(FPaths::GetPath(FPaths::GetPath(DeadFile))));
	TestFalse(TEXT("and its lock"), FPaths::FileExists(DeadLock));

	Live.Remove();
	TestFalse(TEXT("a finished run leaves no folder"), FPaths::DirectoryExists(Live.GetDirectory()));
	TestTrue(TEXT("and does not touch another's"), FPaths::DirectoryExists(Second.GetDirectory()));
	Second.Remove();
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
