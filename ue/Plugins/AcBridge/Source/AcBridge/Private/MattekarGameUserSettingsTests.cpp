#include "MattekarGameUserSettings.h"

#include "AcSettingsModel.h"
#include "Engine/Engine.h"
#include "HAL/IConsoleManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/ScopeExit.h"
#include "Scalability.h"
#include "Util/AcConsoleVariableOverride.h"

#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMattekarEditorPairScalabilityTest,
	"Mattekar.Settings.EditorPairScalability",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMattekarEditorPairScalabilityTest::RunTest(const FString&)
{
	// The editor started every session from EditorSettings.ini's groups, so a resolution
	// scale chosen in PIE was saved to the pair and came back as 100% next launch.
	UMattekarGameUserSettings* Settings = GEngine != nullptr
		? Cast<UMattekarGameUserSettings>(GEngine->GetGameUserSettings()) : nullptr;
	FConfigFile* PairFile = GConfig != nullptr ? GConfig->Find(GGameUserSettingsIni) : nullptr;
	if (!TestNotNull(TEXT("Mattekar owns GameUserSettings"), Settings) ||
		!TestNotNull(TEXT("the pair's GameUserSettings.ini is loaded"), PairFile))
	{
		return false;
	}
	if (Scalability::IsTemporaryQualityLevelActive())
	{
		// LoadState then writes the backup levels, which the forced restore below cannot
		// reach; a temporary override ending later would apply the test's value.
		AddInfo(TEXT("skipped: temporary scalability levels are active"));
		return true;
	}
	const TCHAR* Section = TEXT("ScalabilityGroups");
	const TCHAR* Key = TEXT("sg.ResolutionQuality");
	FString OriginalValue;
	const bool bHadValue = GConfig->GetString(Section, Key, OriginalValue, GGameUserSettingsIni);
	const bool bWasDirty = PairFile->Dirty;
	const Scalability::FQualityLevels OriginalLive = Scalability::GetQualityLevels();
	const Scalability::FQualityLevels OriginalCached = Settings->ScalabilityQuality;
	ON_SCOPE_EXIT
	{
		if (bHadValue)
		{
			GConfig->SetString(Section, Key, *OriginalValue, GGameUserSettingsIni);
		}
		else
		{
			GConfig->RemoveKey(Section, Key, GGameUserSettingsIni);
		}
		PairFile->Dirty = bWasDirty;
		Scalability::SetQualityLevels(OriginalLive, true);
		Settings->ScalabilityQuality = OriginalCached;
	};

	Scalability::FQualityLevels EditorStart = OriginalLive;
	EditorStart.ResolutionQuality = 100.0f;
	Scalability::SetQualityLevels(EditorStart, true);
	Settings->ScalabilityQuality = EditorStart;
	GConfig->SetFloat(Section, Key, 70.0f, GGameUserSettingsIni);

	Settings->AdoptPairScalabilityInEditor();

	float Normalized = 0.0f;
	float Value = 0.0f;
	float Min = 0.0f;
	float Max = 0.0f;
	Settings->GetResolutionScaleInformationEx(Normalized, Value, Min, Max);
	TestEqual(TEXT("the settings read the pair's resolution scale"), Value, 70.0f, 0.01f);
	TestEqual(TEXT("the live scalability state takes the pair's resolution scale"),
		Scalability::GetQualityLevels().ResolutionQuality, 70.0f, 0.01f);
	return true;
}

// #4556: the editor validates its own EditorSettings.ini groups at startup, where the resolution
// scale is the unset sentinel, so a scalability repair was pending before the pair's groups were
// adopted. The first settings owner then committed it and republished an untouched pair.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMattekarEditorPairScalabilityVoidsStartupRepairTest,
	"Mattekar.Settings.EditorPairScalabilityVoidsStartupRepair",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMattekarEditorPairScalabilityVoidsStartupRepairTest::RunTest(const FString&)
{
	UMattekarGameUserSettings* Settings = GEngine != nullptr
		? Cast<UMattekarGameUserSettings>(GEngine->GetGameUserSettings()) : nullptr;
	FConfigFile* PairFile = GConfig != nullptr ? GConfig->Find(GGameUserSettingsIni) : nullptr;
	if (!TestNotNull(TEXT("Mattekar owns GameUserSettings"), Settings) ||
		!TestNotNull(TEXT("the pair's GameUserSettings.ini is loaded"), PairFile))
	{
		return false;
	}
	if (Scalability::IsTemporaryQualityLevelActive())
	{
		AddInfo(TEXT("skipped: temporary scalability levels are active"));
		return true;
	}
	const TCHAR* Section = TEXT("ScalabilityGroups");
	const TCHAR* Key = TEXT("sg.ResolutionQuality");
	FString OriginalValue;
	const bool bHadValue = GConfig->GetString(Section, Key, OriginalValue, GGameUserSettingsIni);
	const bool bWasDirty = PairFile->Dirty;
	const Scalability::FQualityLevels OriginalLive = Scalability::GetQualityLevels();
	const Scalability::FQualityLevels OriginalCached = Settings->ScalabilityQuality;
	ON_SCOPE_EXIT
	{
		if (bHadValue)
		{
			GConfig->SetString(Section, Key, *OriginalValue, GGameUserSettingsIni);
		}
		else
		{
			GConfig->RemoveKey(Section, Key, GGameUserSettingsIni);
		}
		PairFile->Dirty = bWasDirty;
		Scalability::SetQualityLevels(OriginalLive, true);
		Settings->ScalabilityQuality = OriginalCached;
	};
	GConfig->SetFloat(Section, Key, 70.0f, GGameUserSettingsIni);
	Settings->AdoptPairScalabilityInEditor();
	Settings->ValidateSettings();
	if (Settings->HasValidationRepairsPendingForProof() || Settings->DidRecoverSafeMode())
	{
		AddInfo(TEXT("skipped: the pair itself needs a repair, so a commit is due regardless"));
		return true;
	}

	// The editor's startup groups: the resolution scale is the unset sentinel, and a tier is
	// out of range (EditorSettings.ini may carry Cine).
	Scalability::FQualityLevels EditorStart = Scalability::GetQualityLevels();
	EditorStart.ResolutionQuality = 0.0f;
	Settings->ScalabilityQuality = EditorStart;
	Settings->ScalabilityQuality.ShadowQuality = 4;
	Settings->ValidateSettings();
	TestTrue(TEXT("the editor's groups validate as a pending repair"),
		Settings->HasValidationRepairsPendingForProof());
	TestTrue(TEXT("the editor's out-of-range tier reports a recovery"), Settings->DidRecoverSafeMode());

	Settings->AdoptPairScalabilityInEditor();
	Settings->ValidateSettings();
	TestFalse(TEXT("adopting the pair's valid groups leaves nothing to commit"),
		Settings->HasValidationRepairsPendingForProof());
	TestFalse(TEXT("adopting the pair's valid groups leaves no recovery to report"),
		Settings->DidRecoverSafeMode());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMattekarFrameRateLimitValuesTest,
	"Mattekar.Settings.FrameRateLimitValues",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMattekarFrameRateLimitValuesTest::RunTest(const FString&)
{
	TestEqual(TEXT("zero stays no limit"), MattekarFrameRate::Normalize(0.0f), 0.0f);
	TestEqual(TEXT("a negative value is no limit"), MattekarFrameRate::Normalize(-5.0f), 0.0f);
	TestEqual(TEXT("a value that is not finite is no limit"),
		MattekarFrameRate::Normalize(std::numeric_limits<float>::quiet_NaN()), 0.0f);
	TestEqual(TEXT("a slider value under the floor takes the floor"), MattekarFrameRate::Normalize(3.0f), 10.0f);
	TestEqual(TEXT("the floor itself is kept"), MattekarFrameRate::Normalize(10.0f), 10.0f);
	TestEqual(TEXT("a value over the ceiling takes the ceiling"), MattekarFrameRate::Normalize(300.0f), 240.0f);
	TestEqual(TEXT("a value saved by a drag becomes a whole limit"), MattekarFrameRate::Normalize(117.073135f), 117.0f);

	// #9358: the foreground limit's own default.
	const float Match = MattekarFrameRate::MatchDisplay;
	TestEqual(TEXT("the foreground limit keeps Match display"), MattekarFrameRate::NormalizeForeground(Match), Match);
	TestEqual(TEXT("the background limit has no Match display"), MattekarFrameRate::Normalize(Match), 0.0f);
	TestEqual(TEXT("Match display runs at the display's rate"),
		MattekarFrameRate::ResolveEffective(Match, 0.0f, true, {}, {}, 144.0f), 144.0f);
	TestEqual(TEXT("a display faster than the highest number is matched"),
		MattekarFrameRate::ResolveEffective(Match, 0.0f, true, {}, {}, 360.0f), 360.0f);
	TestEqual(TEXT("Match display falls back to 60"),
		MattekarFrameRate::ResolveEffective(Match, 0.0f, true, {}, {}, 0.0f), 60.0f);
	for (const auto& [RefreshRate, Expected] : { TPair<float, float>(32.0f, 60.0f), TPair<float, float>(59.0f, 60.0f),
		TPair<float, float>(60.0f, 60.0f), TPair<float, float>(61.0f, 61.0f) })
	{
		TestEqual(FString::Printf(TEXT("Match display never caps below 60: %.0f Hz"), RefreshRate),
			MattekarFrameRate::ResolveEffective(Match, 0.0f, true, {}, {}, RefreshRate), Expected);
	}
	TestEqual(TEXT("a number under 60 still runs"),
		MattekarFrameRate::ResolveEffective(30.0f, 0.0f, true, {}, {}, 32.0f), 30.0f);
	TestEqual(TEXT("with no game window Match display is no limit"),
		MattekarFrameRate::ResolveEffective(Match, 0.0f, true), 0.0f);
	TestEqual(TEXT("the background limit lowers Match display"),
		MattekarFrameRate::ResolveEffective(Match, 15.0f, false, {}, {}, 144.0f), 15.0f);
	TestEqual(TEXT("the unfocused cap lowers Match display"),
		MattekarFrameRate::ResolveEffective(Match, 0.0f, false, {}, 15.0f, 144.0f), 15.0f);
	TestEqual(TEXT("Match display is the pre-world cap too"),
		MattekarFrameRate::ResolveEffective(Match, 0.0f, true, 144.0f, {}, 144.0f), 144.0f);
	TestEqual(TEXT("Unlimited ignores the display"),
		MattekarFrameRate::ResolveEffective(0.0f, 0.0f, true, {}, {}, 144.0f), 0.0f);
	TestEqual(TEXT("a number ignores the display"),
		MattekarFrameRate::ResolveEffective(200.0f, 0.0f, true, {}, {}, 144.0f), 200.0f);

	TestEqual(TEXT("in focus the player's limit runs"),
		MattekarFrameRate::ResolveEffective(60.0f, 15.0f, true), 60.0f);
	TestEqual(TEXT("with no background limit nothing changes out of focus"),
		MattekarFrameRate::ResolveEffective(60.0f, 0.0f, false), 60.0f);
	TestEqual(TEXT("the background limit lowers the player's limit"),
		MattekarFrameRate::ResolveEffective(60.0f, 15.0f, false), 15.0f);
	TestEqual(TEXT("the background limit never raises the player's limit"),
		MattekarFrameRate::ResolveEffective(30.0f, 120.0f, false), 30.0f);
	TestEqual(TEXT("the background limit caps an unlimited player"),
		MattekarFrameRate::ResolveEffective(0.0f, 15.0f, false), 15.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMattekarPreWorldFrameRateLimitTest,
	"Mattekar.Settings.PreWorldFrameRateLimit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMattekarPreWorldFrameRateLimitTest::RunTest(const FString&)
{
	TestEqual(TEXT("a pre-world screen caps Unlimited at the display refresh rate"),
		MattekarFrameRate::ResolveEffective(0.0f, 0.0f, true, 144.0f), 144.0f);
	TestEqual(TEXT("an unknown display refresh rate falls back to 60"),
		MattekarFrameRate::ResolveEffective(0.0f, 0.0f, true, 0.0f), 60.0f);
	TestEqual(TEXT("a lower player limit wins on a pre-world screen"),
		MattekarFrameRate::ResolveEffective(30.0f, 0.0f, true, 144.0f), 30.0f);
	TestEqual(TEXT("a lower background limit wins on an unfocused pre-world screen"),
		MattekarFrameRate::ResolveEffective(120.0f, 20.0f, false, 144.0f), 20.0f);
	TestEqual(TEXT("higher limits cannot raise the pre-world cap"),
		MattekarFrameRate::ResolveEffective(144.0f, 120.0f, false, 75.0f), 75.0f);
	TestEqual(TEXT("Unlimited stays Unlimited in world"),
		MattekarFrameRate::ResolveEffective(0.0f, 0.0f, true), 0.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMattekarFrameRateLimitValidationTest,
	"Mattekar.Settings.FrameRateLimitValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMattekarFrameRateLimitValidationTest::RunTest(const FString&)
{
	UMattekarGameUserSettings* Settings = NewObject<UMattekarGameUserSettings>();
	// The first validation stamps the version, which would otherwise reset the values below.
	Settings->ValidateSettings();

	Settings->SetFrameRateLimit(10.0f);
	Settings->SetBackgroundFrameRateLimit(10.0f);
	Settings->ValidateSettings();
	TestEqual(TEXT("the floor survives validation"), Settings->GetFrameRateLimit(), 10.0f);
	TestEqual(TEXT("the background floor survives validation"), Settings->GetBackgroundFrameRateLimit(), 10.0f);
	TestEqual(TEXT("the settings values read the background limit"),
		FMattekarEngineSettingsValues::FromSettings(*Settings).BackgroundFrameRateLimit, 10.0f);

	Settings->SetFrameRateLimit(5.0f);
	Settings->SetBackgroundFrameRateLimit(500.0f);
	Settings->ValidateSettings();
	TestEqual(TEXT("a limit under the floor is repaired to the default"), Settings->GetForegroundFrameRateLimit(),
		MattekarFrameRate::MatchDisplay);
	TestEqual(TEXT("whose saved number an older build reads"), Settings->GetFrameRateLimit(), 0.0f);
	TestEqual(TEXT("a malformed background limit is repaired to off"), Settings->GetBackgroundFrameRateLimit(), 0.0f);
	TestTrue(TEXT("a malformed limit reports recovery"), Settings->DidRecoverSafeMode());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMattekarRuntimeFrameRatePublishTest,
	"Mattekar.Settings.RuntimeFrameRatePublish",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMattekarRuntimeFrameRatePublishTest::RunTest(const FString&)
{
	if (!TestNotNull(TEXT("the engine is up"), GEngine))
	{
		return false;
	}
	const float OriginalMaxFps = GEngine->GetMaxFPS();
	ON_SCOPE_EXIT
	{
		GEngine->SetMaxFPS(OriginalMaxFps);
	};
	// A new object starts from this machine's saved limits; set the ones the test assumes.
	UMattekarGameUserSettings* Settings = NewObject<UMattekarGameUserSettings>();
	Settings->SetFrameRateLimit(120.0f);
	Settings->SetBackgroundFrameRateLimit(0.0f);

	// A value someone set by hand stays while there is no background limit to apply.
	GEngine->SetMaxFPS(77.0f);
	Settings->UpdateRuntimeFrameRateLimit(false, {});
	TestEqual(TEXT("with no background limit t.MaxFPS is left alone"), GEngine->GetMaxFPS(), 77.0f);
	Settings->EndRuntimeFrameRateLimit();
	TestEqual(TEXT("with no background limit teardown leaves t.MaxFPS alone"), GEngine->GetMaxFPS(), 77.0f);

	Settings->SetBackgroundFrameRateLimit(20.0f);
	Settings->UpdateRuntimeFrameRateLimit(false, {});
	TestEqual(TEXT("losing focus applies the background limit"), GEngine->GetMaxFPS(), 20.0f);
	Settings->UpdateRuntimeFrameRateLimit(true, {});
	TestEqual(TEXT("gaining focus restores the player's limit"), GEngine->GetMaxFPS(), 120.0f);

	Settings->UpdateRuntimeFrameRateLimit(false, {});
	Settings->EndRuntimeFrameRateLimit();
	TestEqual(TEXT("teardown lifts an active background limit"), GEngine->GetMaxFPS(), 120.0f);

	// An apply publishes the limit for the current focus without the poll having seen it yet.
	GEngine->SetMaxFPS(20.0f);
	Settings->EndRuntimeFrameRateLimit();
	TestEqual(TEXT("teardown lifts a limit the poll has not seen"), GEngine->GetMaxFPS(), 120.0f);

	Settings->UpdateRuntimeFrameRateLimit(false, {});
	TestEqual(TEXT("a later session republishes the background limit"), GEngine->GetMaxFPS(), 20.0f);

	Settings->SetForegroundFrameRateLimit(0.0f);
	Settings->SetBackgroundFrameRateLimit(0.0f);
	Settings->UpdateRuntimeFrameRateLimit(true, 144.0f);
	TestEqual(TEXT("showing a pre-world screen publishes the refresh rate"), GEngine->GetMaxFPS(), 144.0f);
	TestEqual(TEXT("applying settings during pre-world uses the same cap"), Settings->GetEffectiveFrameRateLimit(), 144.0f);
	Settings->UpdateRuntimeFrameRateLimit(true, 75.0f);
	TestEqual(TEXT("changing to another refresh rate updates the cap"), GEngine->GetMaxFPS(), 75.0f);
	Settings->UpdateRuntimeFrameRateLimit(true, {});
	TestEqual(TEXT("entering the world restores Unlimited"), GEngine->GetMaxFPS(), 0.0f);
	Settings->UpdateRuntimeFrameRateLimit(true, 75.0f);
	Settings->EndRuntimeFrameRateLimit();
	TestEqual(TEXT("ending PIE from the pre-world screen restores Unlimited"), GEngine->GetMaxFPS(), 0.0f);

	// #9358: Match display follows the window's display in the world.
	Settings->SetForegroundFrameRateLimit(MattekarFrameRate::MatchDisplay);
	Settings->UpdateRuntimeFrameRateLimit(true, 144.0f, {}, 144.0f);
	Settings->UpdateRuntimeFrameRateLimit(true, {}, {}, 144.0f);
	TestEqual(TEXT("Match display keeps the display's rate in the world"), GEngine->GetMaxFPS(), 144.0f);
	Settings->UpdateRuntimeFrameRateLimit(true, {}, {}, 75.0f);
	TestEqual(TEXT("another display's rate follows"), GEngine->GetMaxFPS(), 75.0f);
	GEngine->SetMaxFPS(77.0f);
	Settings->UpdateRuntimeFrameRateLimit(true, {}, {}, 75.0f);
	TestEqual(TEXT("a value set by hand stays while the display does"), GEngine->GetMaxFPS(), 77.0f);

	IConsoleVariable* Uncapped = IConsoleManager::Get().FindConsoleVariable(TEXT("ac.FrameRateUncapped"));
	if (TestNotNull(TEXT("ac.FrameRateUncapped"), Uncapped))
	{
		FAcConsoleVariableOverride Lift;
		Lift.Apply(TEXT("ac.FrameRateUncapped"), TEXT("1"));
		Settings->UpdateRuntimeFrameRateLimit(true, {}, {}, 75.0f);
		TestEqual(TEXT("a performance run lifts the cap"), GEngine->GetMaxFPS(), 0.0f);
		Settings->UpdateRuntimeFrameRateLimit(true, 60.0f, {}, 60.0f);
		TestEqual(TEXT("and no later cap comes back"), GEngine->GetMaxFPS(), 0.0f);
		Lift.Restore();
		Settings->UpdateRuntimeFrameRateLimit(true, {}, {}, 75.0f);
		TestEqual(TEXT("ending the run puts the cap back"), GEngine->GetMaxFPS(), 75.0f);
	}
	Settings->SetForegroundFrameRateLimit(0.0f);
	GEngine->SetMaxFPS(0.0f);
	Settings->UpdateRuntimeFrameRateLimit(true, {}, {}, 144.0f);
	TestEqual(TEXT("Unlimited stays uncapped on another display"), GEngine->GetMaxFPS(), 0.0f);
	Settings->SetForegroundFrameRateLimit(MattekarFrameRate::MatchDisplay);
	TestEqual(TEXT("applying Match display uses the display already seen"), Settings->GetEffectiveFrameRateLimit(), 144.0f);
	GEngine->SetMaxFPS(144.0f);
	Settings->EndRuntimeFrameRateLimit();
	TestEqual(TEXT("teardown leaves an editor uncapped"), GEngine->GetMaxFPS(), 0.0f);
	return true;
}

// #9358: how the saved limit reads across builds. bFrameRateUnlimited is the additive key; a file from before it has
// FrameRateLimit alone.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMattekarFrameRateLimitFileTest,
	"Mattekar.Settings.FrameRateLimitFile",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMattekarFrameRateLimitFileTest::RunTest(const FString&)
{
	const FString Section = UMattekarGameUserSettings::StaticClass()->GetPathName();
	const FString Filename(TEXT("FrameRateLimitFileTest.ini"));
	const TCHAR* const LimitKey = TEXT("FrameRateLimit");
	const TCHAR* const UnlimitedKey = TEXT("bFrameRateUnlimited");
	FConfigCacheIni Cache(EConfigCacheType::Temporary);
	FConfigFile Empty;
	const auto Open = [&](const TCHAR* SavedLimit)
	{
		Cache.SetFile(Filename, &Empty);
		Cache.SetString(*Section, LimitKey, SavedLimit, Filename);
	};
	const auto Load = [&]()
	{
		UMattekarGameUserSettings* Settings = NewObject<UMattekarGameUserSettings>();
		Settings->SetToDefaults();
		UObject::FLoadConfigParams Params;
		Params.ConfigSystem = &Cache;
		Params.Filename = Filename;
		Settings->LoadConfig(Params);
		return Settings;
	};
	const auto Save = [&](UMattekarGameUserSettings& Settings)
	{
		// The same UObject config serialization as CommitCurrentPair.
		Settings.SaveConfig(CPF_Config, *Filename, &Cache, false);
	};
	const auto SavedLimit = [&]()
	{
		float Value = -100.0f;
		Cache.GetFloat(*Section, LimitKey, Value, Filename);
		return Value;
	};

	Open(TEXT("60.000000"));
	TestEqual(TEXT("an older file's number is kept"), Load()->GetForegroundFrameRateLimit(), 60.0f);

	Open(TEXT("0.000000"));
	UMattekarGameUserSettings* Settings = Load();
	TestEqual(TEXT("an older file's Unlimited moves to Match display"), Settings->GetForegroundFrameRateLimit(),
		MattekarFrameRate::MatchDisplay);
	Save(*Settings);
	TestEqual(TEXT("an older build reads the moved file as Unlimited"), SavedLimit(), 0.0f);
	TestEqual(TEXT("Match display survives a restart"), Load()->GetForegroundFrameRateLimit(),
		MattekarFrameRate::MatchDisplay);

	FMattekarEngineSettingsValues Values = FMattekarEngineSettingsValues::FromSettings(*Settings);
	Values.FrameRateLimit = 0.0f;
	Values.Validate();
	Settings->SetForegroundFrameRateLimit(Values.FrameRateLimit);
	Save(*Settings);
	TestEqual(TEXT("an older build reads the player's Unlimited"), SavedLimit(), 0.0f);
	Settings = Load();
	TestEqual(TEXT("an Unlimited picked since stays"), Settings->GetForegroundFrameRateLimit(), 0.0f);
	TestEqual(TEXT("and the settings values read it"),
		FMattekarEngineSettingsValues::FromSettings(*Settings).FrameRateLimit, 0.0f);

	// A rollback: the older build saves a number and leaves the key it does not know in the file.
	Cache.SetString(*Section, LimitKey, TEXT("90.000000"), Filename);
	FString Kept;
	TestTrue(TEXT("the player's Unlimited is marked in the file"),
		Cache.GetString(*Section, UnlimitedKey, Kept, Filename) && Kept.ToBool());
	TestEqual(TEXT("a number an older build saved wins"), Load()->GetForegroundFrameRateLimit(), 90.0f);

	Settings->SetForegroundFrameRateLimit(MattekarFrameRate::MatchDisplay);
	Save(*Settings);
	TestEqual(TEXT("back to Match display"), Load()->GetForegroundFrameRateLimit(), MattekarFrameRate::MatchDisplay);
	Settings->SetForegroundFrameRateLimit(144.0f);
	Save(*Settings);
	TestEqual(TEXT("an older build reads the player's number"), SavedLimit(), 144.0f);
	TestEqual(TEXT("and so does this one"), Load()->GetForegroundFrameRateLimit(), 144.0f);
	return true;
}

#endif
