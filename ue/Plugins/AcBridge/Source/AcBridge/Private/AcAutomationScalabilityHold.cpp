#include "AcAutomationScalabilityHold.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcBridgeLog.h"
#include "Engine/Engine.h"
#include "MattekarGameUserSettings.h"
#include "Misc/AutomationTest.h"
#include "Scalability.h"

static FDelegateHandle ScalabilityHoldStartHandle;
static FDelegateHandle ScalabilityHoldEndHandle;
static bool bScalabilityHeld = false;
static Scalability::FQualityLevels LiveScalabilityAtTestStart;
static Scalability::FQualityLevels CachedScalabilityAtTestStart;

static UMattekarGameUserSettings* GetScalabilityHoldSettings()
{
	return GEngine ? Cast<UMattekarGameUserSettings>(GEngine->GetGameUserSettings()) : nullptr;
}

static void HoldScalabilityAtTestStart(FAutomationTestBase*)
{
	LiveScalabilityAtTestStart = Scalability::GetQualityLevels();
	const UMattekarGameUserSettings* Settings = GetScalabilityHoldSettings();
	CachedScalabilityAtTestStart = Settings ? Settings->ScalabilityQuality : LiveScalabilityAtTestStart;
	bScalabilityHeld = true;
}

static void RestoreScalabilityAtTestEnd(FAutomationTestBase* Test)
{
	if (!bScalabilityHeld)
	{
		return;
	}
	bScalabilityHeld = false;
	if (!(Scalability::GetQualityLevels() == LiveScalabilityAtTestStart))
	{
		UE_LOG(LogAcBridge, Log, TEXT("[test-scalability-hold] %s changed the editor's quality levels; "
			"putting them back"), Test ? *Test->GetTestFullName() : TEXT("a test"));
		// While temporary levels are active, GetQualityLevels reads the backup levels, and only an
		// unforced set writes them: a forced one would leave the test's levels to return when the
		// temporary override ends.
		Scalability::SetQualityLevels(LiveScalabilityAtTestStart, !Scalability::IsTemporaryQualityLevelActive());
	}
	if (UMattekarGameUserSettings* Settings = GetScalabilityHoldSettings())
	{
		Settings->ScalabilityQuality = CachedScalabilityAtTestStart;
	}
}

void AcAutomationScalabilityHold::Startup()
{
	FAutomationTestFramework& Framework = FAutomationTestFramework::Get();
	ScalabilityHoldStartHandle = Framework.OnTestStartEvent.AddStatic(&HoldScalabilityAtTestStart);
	ScalabilityHoldEndHandle = Framework.OnTestEndEvent.AddStatic(&RestoreScalabilityAtTestEnd);
}

void AcAutomationScalabilityHold::Shutdown()
{
	FAutomationTestFramework& Framework = FAutomationTestFramework::Get();
	Framework.OnTestStartEvent.Remove(ScalabilityHoldStartHandle);
	Framework.OnTestEndEvent.Remove(ScalabilityHoldEndHandle);
	ScalabilityHoldStartHandle.Reset();
	ScalabilityHoldEndHandle.Reset();
	bScalabilityHeld = false;
}

#else

void AcAutomationScalabilityHold::Startup()
{
}

void AcAutomationScalabilityHold::Shutdown()
{
}

#endif
