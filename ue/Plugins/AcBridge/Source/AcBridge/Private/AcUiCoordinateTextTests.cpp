#include "AcUiCoordinateText.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcMapCoordinates.h"
#include "AcMapRetailLayout.h"
#include "AcUiPresentation.h"
#include "AcUiTheme.h"

#include "HAL/IConsoleManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

// #8689: coordinate readouts show two decimals under ACUI (as #8769's compass rows) and one under every other theme.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcUiCoordinateTextDecimalsTest,
	"Mattekar.UI.Theme.CoordinateDecimals",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcUiCoordinateTextDecimalsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	IConsoleVariable* SkinVariable = IConsoleManager::Get().FindConsoleVariable(TEXT("ac.Ui.Skin"));
	IConsoleVariable* Forced = IConsoleManager::Get().FindConsoleVariable(TEXT("ac.Ui.Style"));
	IConsoleVariable* Acui = IConsoleManager::Get().FindConsoleVariable(TEXT("ac.Ui.Acui"));
	if (!TestNotNull(TEXT("ac.Ui.Skin exists"), SkinVariable) || !TestNotNull(TEXT("ac.Ui.Style exists"), Forced) ||
		!TestNotNull(TEXT("ac.Ui.Acui exists"), Acui))
	{
		return false;
	}
	// Set and restore each at its own source priority, so the test leaves none of them raised to SetByConsole.
	const auto SetByOf = [](const IConsoleVariable& Variable)
	{
		return static_cast<EConsoleVariableFlags>(Variable.GetFlags() & ECVF_SetByMask);
	};
	const FString SkinBefore = SkinVariable->GetString();
	const int32 ForcedBefore = Forced->GetInt();
	const int32 AcuiBefore = Acui->GetInt();
	const EConsoleVariableFlags SkinSetBy = SetByOf(*SkinVariable);
	const EConsoleVariableFlags ForcedSetBy = SetByOf(*Forced);
	const EConsoleVariableFlags AcuiSetBy = SetByOf(*Acui);
	const TOptional<EAcUiStyle> OverrideBefore = AcUiPresentation::GetUiStyleOverride();
	ON_SCOPE_EXIT
	{
		Forced->Set(ForcedBefore, ForcedSetBy);
		Acui->Set(AcuiBefore, AcuiSetBy);
		SkinVariable->Set(*SkinBefore, SkinSetBy);
		AcUiPresentation::SetUiStyleOverride(OverrideBefore);
		AcUiTheme::Reload();
	};
	Forced->Set(-1, ForcedSetBy);
	Acui->Set(1, AcuiSetBy);
	SkinVariable->Set(TEXT(""), SkinSetBy);

	const auto UseStyle = [](EAcUiStyle Style)
	{
		AcUiPresentation::SetUiStyleOverride(Style);
		AcUiTheme::Reload();
	};
	UseStyle(EAcUiStyle::Mattekar);
	TestEqual(TEXT("Mattekar keeps one decimal"), AcMapCoordinates::Format(12.3456, -45.6789),
		FString(TEXT("12.3N, 45.7W")));
	UseStyle(EAcUiStyle::Classic);
	TestEqual(TEXT("Classic keeps one decimal"), AcMapRetail::FormatCoordinates(-45.6789, 12.3456),
		FString(TEXT("12.3N, 45.7W")));
	UseStyle(EAcUiStyle::Acui);
	if (AcUiCoordinateText::Decimals() != 2)
	{
		AddWarning(TEXT("ACUI's theme is not imported here: the two-decimal checks are skipped"));
		return true;
	}
	TestEqual(TEXT("ACUI shows two decimals on the Map"), AcMapCoordinates::Format(12.3456, -45.6789),
		FString(TEXT("12.35N, 45.68W")));
	TestEqual(TEXT("and on the retail layouts' readouts"), AcMapRetail::FormatCoordinates(-45.6789, 12.3456),
		FString(TEXT("12.35N, 45.68W")));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
