#include "AcSettingsModel.h"
#include "AcUiPresentation.h"
#include "AcUiTheme.h"
#include "AcUiThemeLegibility.h"
#include "MattekarPlayerSettings.h"

#include "Dom/JsonObject.h"
#include "HAL/IConsoleManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

#if WITH_DEV_AUTOMATION_TESTS

// Themes are available to every player; the saved choice applies without a feature switch.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcUiThemePlayerChoiceTest,
	"Mattekar.UI.Theme.PlayerChoice",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcUiThemePlayerChoiceTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	IConsoleVariable* Forced = IConsoleManager::Get().FindConsoleVariable(TEXT("ac.Ui.Style"));
	if (!TestNotNull(TEXT("the developer capture override exists"), Forced))
	{
		return false;
	}
	UMattekarPlayerSettings* Settings = UMattekarPlayerSettings::Get();
	const int32 SavedForced = Forced->GetInt();
	const EAcUiStyle SavedStyle = Settings->GetUiStyle();
	const TOptional<EAcUiStyle> SavedOverride = AcUiPresentation::GetUiStyleOverride();
	ON_SCOPE_EXIT
	{
		const AcUiPresentation::FSnapshot Previous = AcUiPresentation::Capture();
		Settings->SetUiStyle(SavedStyle);
		AcUiPresentation::SetUiStyleOverride(SavedOverride);
		Forced->Set(SavedForced, ECVF_SetByConsole);
		AcUiPresentation::RefreshIfChanged(Previous);
	};
	Forced->Set(-1, ECVF_SetByConsole);
	AcUiPresentation::SetUiStyleOverride(TOptional<EAcUiStyle>());
	// In memory only: the saved settings file is never written.
	Settings->SetUiStyle(EAcUiStyle::Classic);
	TestEqual(TEXT("the player's Classic choice is available"), AcUiTheme::GetStyle(), EAcUiStyle::Classic);
	Settings->SetUiStyle(EAcUiStyle::Mattekar);
	TestEqual(TEXT("the player's Mattekar choice is available"), AcUiTheme::GetStyle(), EAcUiStyle::Mattekar);
	return true;
}

// #8689: gvbz's ACUI is test-channel only. Its default is decided at run time from the install's channel (a test build
// is promoted to beta byte for byte): offered on test and with no install (the editor, a development build), not on
// beta, stable or an install that names no channel.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcUiThemeAcuiDefaultTest,
	"Mattekar.UI.Theme.Acui.DefaultByChannel",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcUiThemeAcuiDefaultTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	TestTrue(TEXT("offered with no install"), AcUiTheme::IsAcuiOnByDefault(false, FString()));
	TestTrue(TEXT("offered on the test channel"), AcUiTheme::IsAcuiOnByDefault(true, TEXT("test")));
	TestFalse(TEXT("not on beta"), AcUiTheme::IsAcuiOnByDefault(true, TEXT("beta")));
	TestFalse(TEXT("not on stable"), AcUiTheme::IsAcuiOnByDefault(true, TEXT("stable")));
	TestFalse(TEXT("not for an install that names no channel"), AcUiTheme::IsAcuiOnByDefault(true, FString()));
	TestFalse(TEXT("the channel is matched exactly"), AcUiTheme::IsAcuiOnByDefault(true, TEXT("Test")));
	return true;
}

// #8689: ac.Ui.Acui forces the theme on or off; off, a saved ACUI shows as Mattekar and is kept (the Settings values
// read and validate it unchanged), and on again it shows. Negative takes the install's default (the editor: offered).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcUiThemeAcuiSwitchTest,
	"Mattekar.UI.Theme.Acui.Switch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcUiThemeAcuiSwitchTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	IConsoleManager& Console = IConsoleManager::Get();
	IConsoleVariable* Switch = Console.FindConsoleVariable(TEXT("ac.Ui.Acui"));
	IConsoleVariable* Forced = Console.FindConsoleVariable(TEXT("ac.Ui.Style"));
	if (!TestNotNull(TEXT("ac.Ui.Acui exists"), Switch) || !TestNotNull(TEXT("ac.Ui.Style exists"), Forced))
	{
		return false;
	}
	UMattekarPlayerSettings* Settings = UMattekarPlayerSettings::Get();
	const int32 SavedSwitch = Switch->GetInt();
	const int32 SavedForced = Forced->GetInt();
	const EAcUiStyle SavedStyle = Settings->GetUiStyle();
	const TOptional<EAcUiStyle> SavedOverride = AcUiPresentation::GetUiStyleOverride();
	ON_SCOPE_EXIT
	{
		const AcUiPresentation::FSnapshot Previous = AcUiPresentation::Capture();
		Settings->SetUiStyle(SavedStyle);
		AcUiPresentation::SetUiStyleOverride(SavedOverride);
		Switch->Set(SavedSwitch, ECVF_SetByConsole);
		Forced->Set(SavedForced, ECVF_SetByConsole);
		AcUiPresentation::RefreshIfChanged(Previous);
	};
	Forced->Set(-1, ECVF_SetByConsole);
	AcUiPresentation::SetUiStyleOverride(TOptional<EAcUiStyle>());
	// In memory only: the saved settings file is never written.
	Settings->SetUiStyle(EAcUiStyle::Acui);

	Switch->Set(0, ECVF_SetByConsole);
	TestFalse(TEXT("off"), AcUiTheme::IsAcuiAvailable());
	TestFalse(TEXT("off: ACUI is not offered"), AcUiTheme::IsStyleAvailable(EAcUiStyle::Acui));
	TestTrue(TEXT("off: Classic still is"), AcUiTheme::IsStyleAvailable(EAcUiStyle::Classic));
	TestEqual(TEXT("off: a saved ACUI shows as Mattekar"), AcUiTheme::GetStyle(), EAcUiStyle::Mattekar);
	TestEqual(TEXT("off: the saved choice is kept"), Settings->GetUiStyle(), EAcUiStyle::Acui);
	FMattekarLocalSettingsValues Values = FMattekarLocalSettingsValues::FromSettings(*Settings);
	Values.Validate();
	TestEqual(TEXT("off: Settings reads and validates it unchanged"), Values.UiStyle, EAcUiStyle::Acui);
	AcUiPresentation::SetUiStyleOverride(EAcUiStyle::Acui);
	TestEqual(TEXT("off: no preview shows it either"), AcUiTheme::GetStyle(), EAcUiStyle::Mattekar);
	AcUiPresentation::SetUiStyleOverride(TOptional<EAcUiStyle>());
	Forced->Set(3, ECVF_SetByConsole);
	TestEqual(TEXT("off: nor the capture switch"), AcUiTheme::GetStyle(), EAcUiStyle::Mattekar);
	Forced->Set(-1, ECVF_SetByConsole);

	Switch->Set(1, ECVF_SetByConsole);
	TestTrue(TEXT("on"), AcUiTheme::IsAcuiAvailable());
	TestEqual(TEXT("on: the saved choice shows"), AcUiTheme::GetStyle(), EAcUiStyle::Acui);

	Switch->Set(-1, ECVF_SetByConsole);
	TestTrue(TEXT("default in the editor (no install): offered"), AcUiTheme::IsAcuiAvailable());
	return true;
}

// #8689: theme.acui.json loads whole (no rejected value, its face Quattrocento in every slot, its `skin` and `grounds`
// keys read as no colour), each Background Color changes the ground, and every ground passes the legibility rules in
// both variants.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcUiThemeAcuiLoadTest,
	"Mattekar.UI.Theme.Acui.Load",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcUiThemeAcuiLoadTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UMattekarPlayerSettings* Settings = UMattekarPlayerSettings::Get();
	const EAcUiGround SavedGround = Settings->GetAcuiGround();
	ON_SCOPE_EXIT { Settings->SetAcuiGround(SavedGround); };
	const TSharedRef<const FAcUiResolvedTheme> Mattekar = AcUiTheme::LoadFromDisk(EAcUiStyle::Mattekar);
	TArray<FLinearColor> Panels;
	for (int32 Index = 0; Index < AcUiTheme::GroundCount; ++Index)
	{
		const EAcUiGround Ground = static_cast<EAcUiGround>(Index);
		// In memory only: the saved settings file is never written.
		Settings->SetAcuiGround(Ground);
		const TSharedRef<const FAcUiResolvedTheme> Acui = AcUiTheme::LoadFromDisk(EAcUiStyle::Acui);
		const FString Label = AcUiTheme::GroundKey(Ground);
		TestEqual(FString::Printf(TEXT("%s: no rejected value"), *Label), Acui->Rejected.Num(), 0);
		TestEqual(FString::Printf(TEXT("%s: the display face"), *Label), Acui->Refs.Face.Display, FString(TEXT("quattrocento")));
		TestEqual(FString::Printf(TEXT("%s: the prose face"), *Label), Acui->Refs.Face.Prose, FString(TEXT("quattrocento")));
		TestEqual(FString::Printf(TEXT("%s: the functional face"), *Label), Acui->Refs.Face.Functional,
			FString(TEXT("quattrocento")));
		TestNotEqual(FString::Printf(TEXT("%s: its own gold"), *Label), Acui->Get(TEXT("color.accent"), false),
			Mattekar->Get(TEXT("color.accent"), false));
		Panels.AddUnique(Acui->Get(TEXT("color.panel"), false));
		for (const AcUiThemeLegibility::FShortfall& Shortfall : AcUiThemeLegibility::Find(*Acui))
		{
			AddError(FString::Printf(TEXT("%s: %s"), *Label, *AcUiThemeLegibility::Describe(Shortfall)));
		}
	}
	TestEqual(TEXT("each Background Color is its own ground"), Panels.Num(), AcUiTheme::GroundCount);
	return true;
}

// #8689: picking a ground lays its partial theme over the document's groups and drops `grounds`; a ground the document
// lacks leaves the rest unchanged.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcUiThemeApplyGroundTest,
	"Mattekar.UI.Theme.Acui.ApplyGround",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcUiThemeApplyGroundTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	const FString Document = TEXT("{\"schema\":\"mattekar.ui.theme\",\"version\":13,\"skin\":\"acui\","
		"\"color\":{\"panel\":\"#111111\",\"text\":\"#eeeeee\"},"
		"\"grounds\":{\"moss\":{\"color\":{\"panel\":\"#101610\"},\"control\":{\"trackFill\":\"#0b0f0b\"}}}}");
	const auto Parse = [](const FString& Json)
	{
		TSharedPtr<FJsonObject> Root;
		FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root);
		return Root;
	};
	const TSharedPtr<FJsonObject> Moss = Parse(AcUiTheme::ApplyGround(Document, TEXT("moss")));
	if (!TestTrue(TEXT("still a JSON object"), Moss.IsValid()))
	{
		return false;
	}
	TestFalse(TEXT("grounds is dropped"), Moss->HasField(TEXT("grounds")));
	TestEqual(TEXT("the skin key is kept"), Moss->GetStringField(TEXT("skin")), FString(TEXT("acui")));
	const TSharedPtr<FJsonObject> Color = Moss->GetObjectField(TEXT("color"));
	TestEqual(TEXT("the ground's panel wins"), Color->GetStringField(TEXT("panel")), FString(TEXT("#101610")));
	TestEqual(TEXT("the document's other fields stay"), Color->GetStringField(TEXT("text")), FString(TEXT("#eeeeee")));
	TestEqual(TEXT("a group only the ground has is added"),
		Moss->GetObjectField(TEXT("control"))->GetStringField(TEXT("trackFill")), FString(TEXT("#0b0f0b")));

	AddExpectedError(TEXT("no ground 'violetDusk'"), EAutomationExpectedErrorFlags::Contains, 1);
	const TSharedPtr<FJsonObject> Missing = Parse(AcUiTheme::ApplyGround(Document, TEXT("violetDusk")));
	TestTrue(TEXT("an unknown ground still parses"), Missing.IsValid());
	if (Missing.IsValid())
	{
		TestFalse(TEXT("without grounds"), Missing->HasField(TEXT("grounds")));
		TestEqual(TEXT("and its own panel"), Missing->GetObjectField(TEXT("color"))->GetStringField(TEXT("panel")),
			FString(TEXT("#111111")));
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
