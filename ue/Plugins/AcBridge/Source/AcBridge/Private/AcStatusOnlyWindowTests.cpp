#if WITH_DEV_AUTOMATION_TESTS

#include "AcStatusOnlyWindow.h"

#include "GenericPlatform/GenericApplication.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcStatusOnlyWindowPlacementTest,
	"Mattekar.StatusOnly.WindowPlacement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcStatusOnlyWindowPlacementTest::RunTest(const FString&)
{
	const FString Folder = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Automation"),
		TEXT("StatusOnly-") + FGuid::NewGuid().ToString());
	const FString FirstPath = FPaths::Combine(Folder, TEXT("first.txt"));
	const FString SecondPath = FPaths::Combine(Folder, TEXT("second.txt"));
	ON_SCOPE_EXIT
	{
		IFileManager::Get().DeleteDirectory(*Folder, false, true);
	};

	const FIntRect FirstTile(-820, 66, -320, 586);
	const FIntRect SecondTile(1010, 66, 1530, 566);
	TestFalse(TEXT("no saved tile on the first park"), FAcStatusOnlyWindow::LoadTile(FirstPath).IsSet());
	TestTrue(TEXT("save first client's moved tile"), FAcStatusOnlyWindow::SaveTile(FirstPath, FirstTile));
	TestTrue(TEXT("save second client's resized tile"), FAcStatusOnlyWindow::SaveTile(SecondPath, SecondTile));
	TestTrue(TEXT("first client restores its position and size on a monitor left of primary"),
		FAcStatusOnlyWindow::LoadTile(FirstPath) == FirstTile);
	TestTrue(TEXT("second client restores its own geometry"),
		FAcStatusOnlyWindow::LoadTile(SecondPath) == SecondTile);

	const FIntRect PrimaryWorkArea(12, 42, 1908, 1028);
	const FIntRect LeftWorkArea(-1908, 42, -12, 1028);
	TestTrue(TEXT("a tile on an available monitor keeps its geometry"),
		FAcStatusOnlyWindow::FitTile(FirstTile, LeftWorkArea) == FirstTile);
	TestTrue(TEXT("a tile from a missing monitor comes back into view at the same size"),
		FAcStatusOnlyWindow::FitTile(FirstTile, PrimaryWorkArea) == FIntRect(12, 66, 512, 586));
	TestTrue(TEXT("write malformed geometry"), FFileHelper::SaveStringToFile(TEXT("1 2 0 0"), *FirstPath));
	TestFalse(TEXT("invalid saved geometry falls back to the default"), FAcStatusOnlyWindow::LoadTile(FirstPath).IsSet());

	FAcStatusOnlyWindow::FOriginalPlacement Original;
	Original.ClientRect = FIntRect(-1800, 8, -520, 808);
	Original.MonitorId = TEXT("left");
	Original.MonitorOrigin = FIntPoint(-1920, 0);
	FDisplayMetrics Displays;
	Displays.PrimaryDisplayWorkAreaRect = FPlatformRect(0, 0, 1920, 1040);
	FMonitorInfo& Primary = Displays.MonitorInfo.AddDefaulted_GetRef();
	Primary.ID = TEXT("primary");
	Primary.DisplayRect = FPlatformRect(0, 0, 1920, 1080);
	FMonitorInfo& Left = Displays.MonitorInfo.AddDefaulted_GetRef();
	Left.ID = TEXT("left");
	Left.DisplayRect = FPlatformRect(-2560, 0, 0, 1440);
	TestEqual(TEXT("restoration follows the original monitor after its desktop coordinates change"),
		Original.FindMonitor(Displays), 1);
	TestTrue(TEXT("an available original monitor preserves size and monitor-relative position"),
		Original.ResolveRestoreRect(Original.ClientRect, Displays, Original.FindMonitor(Displays))
		== FIntRect(-2440, 8, -1160, 808));
	Displays.MonitorInfo.Pop();
	TestTrue(TEXT("a removed monitor restores the window and title bar on the primary display"),
		Original.ResolveRestoreRect(Original.ClientRect, Displays, Original.FindMonitor(Displays))
		== FIntRect(12, 42, 1292, 842));
	TestTrue(TEXT("oversized bounds fit on the remaining display"),
		Original.ResolveRestoreRect(FIntRect(-2560, 0, 0, 1440), Displays, Original.FindMonitor(Displays))
		== PrimaryWorkArea);
	return true;
}

#endif
