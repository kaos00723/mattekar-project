#include "AcSeasonDomain.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcHudLayoutTestViewport.h"
#include "AcSettingsModel.h"
#include "AcSettingsWidget.h"
#include "AcSettingsWidgetTestAccess.h"
#include "MattekarPlayerSettings.h"
#include "MattekarPlayerSettingsMigration.h"
#include "MattekarSeasonChoice.h"
#include "MattekarSettingsSubsystem.h"
#include "Util/AcConsoleVariableOverride.h"
#include "Util/AcSeasonTerrainCover.h"

#include "Blueprint/WidgetTree.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Misc/AutomationTest.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/ScopeExit.h"

// ADR 0062 / #7911: the seasons foundation -- the test-channel switch, the season resolver, the winter cover
// table and the persisted Winter setting.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSeasonAvailabilityTest,
	"Mattekar.Seasons.Availability.TestChannelAndEditor",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSeasonAvailabilityTest::RunTest(const FString&)
{
	IConsoleManager& Console = IConsoleManager::Get();
	const TCHAR* const FreshName = TEXT("Mattekar.Test.SeasonsAvailable.Fresh");
	const TCHAR* const PlayerName = TEXT("Mattekar.Test.SeasonsAvailable.Player");
	ON_SCOPE_EXIT
	{
		Console.UnregisterConsoleObject(FreshName, false);
		Console.UnregisterConsoleObject(PlayerName, false);
	};

	struct FCase
	{
		const TCHAR* Channel;
		bool bIsEditor;
		bool bExpectedOn;
	};
	const FCase Cases[] = {
		{TEXT("test"), false, true},
		{TEXT("beta"), false, false},
		{TEXT("stable"), false, false},
		{TEXT(""), false, false},
		{TEXT("Test"), false, false},
		{TEXT("stable"), true, true},
		{TEXT(""), true, true},
	};
	for (const FCase& Case : Cases)
	{
		const FString What = FString::Printf(TEXT("channel '%s' editor=%d"), Case.Channel, Case.bIsEditor ? 1 : 0);
		IConsoleVariable* Fresh = Console.RegisterConsoleVariable(FreshName, 0, TEXT("test only"), ECVF_Default);
		if (!TestNotNull(TEXT("registered"), Fresh))
		{
			return false;
		}
		TestEqual(What + TEXT(": the default applied"),
			AcSeason::ApplyAvailabilityDefault(*Fresh, Case.Channel, Case.bIsEditor), Case.bExpectedOn);
		TestEqual(What + TEXT(": the switch"), Fresh->GetInt() != 0, Case.bExpectedOn);
		Console.UnregisterConsoleObject(FreshName, false);

		// The player's own setting wins both ways: read before the default, and read after it.
		for (const int32 PlayerValue : {0, 1})
		{
			IConsoleVariable* Player =
				Console.RegisterConsoleVariable(PlayerName, 0, TEXT("test only"), ECVF_Default);
			Player->Set(*FString::FromInt(PlayerValue), ECVF_SetBySystemSettingsIni);
			TestFalse(What + TEXT(": not applied over the player's setting"),
				AcSeason::ApplyAvailabilityDefault(*Player, Case.Channel, Case.bIsEditor));
			TestEqual(What + TEXT(": the player's value kept"), Player->GetInt(), PlayerValue);
			Console.UnregisterConsoleObject(PlayerName, false);
		}
		IConsoleVariable* Later = Console.RegisterConsoleVariable(FreshName, 0, TEXT("test only"), ECVF_Default);
		AcSeason::ApplyAvailabilityDefault(*Later, Case.Channel, Case.bIsEditor);
		Later->Set(TEXT("0"), ECVF_SetByConsole);
		TestEqual(What + TEXT(": a console set after the default wins"), Later->GetInt(), 0);
		Console.UnregisterConsoleObject(FreshName, false);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSeasonResolveTest,
	"Mattekar.Seasons.Resolve.EffectiveSeason",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSeasonResolveTest::RunTest(const FString&)
{
	for (int32 Bits = 0; Bits < 16; ++Bits)
	{
		FAcSeasonInputs Inputs;
		Inputs.Setting = (Bits & 1) != 0 ? EAcSeason::Winter : EAcSeason::Default;
		Inputs.bAvailable = (Bits & 2) != 0;
		Inputs.bOriginalView = (Bits & 4) != 0;
		Inputs.bRemasteredWorldArt = (Bits & 8) != 0;
		const FString What = FString::Printf(TEXT("setting=%d available=%d ov=%d remastered=%d"),
			Inputs.Setting == EAcSeason::Winter ? 1 : 0, Inputs.bAvailable ? 1 : 0, Inputs.bOriginalView ? 1 : 0,
			Inputs.bRemasteredWorldArt ? 1 : 0);

		Inputs.ForceWinter = -1;
		const bool bAuthoredWinter = Inputs.Setting == EAcSeason::Winter && Inputs.bAvailable && !Inputs.bOriginalView &&
			Inputs.bRemasteredWorldArt;
		TestEqual(What + TEXT(": authored"), AcSeason::Resolve(Inputs),
			bAuthoredWinter ? EAcSeason::Winter : EAcSeason::Default);

		Inputs.ForceWinter = 1;
		TestEqual(What + TEXT(": forced on still honours Original View and the switch"), AcSeason::Resolve(Inputs),
			!Inputs.bOriginalView && Inputs.bAvailable ? EAcSeason::Winter : EAcSeason::Default);

		Inputs.ForceWinter = 0;
		TestEqual(What + TEXT(": forced off"), AcSeason::Resolve(Inputs), EAcSeason::Default);

		const EAcSeason Offered = !Inputs.bOriginalView && Inputs.bAvailable ? EAcSeason::Spring : EAcSeason::Default;
		Inputs.ForceSpring = 1;
		TestEqual(What + TEXT(": forced Spring honours Original View and the switch"), AcSeason::Resolve(Inputs),
			Offered);
		Inputs.ForceWinter = 1;
		TestEqual(What + TEXT(": forced Spring takes precedence over forced Winter"), AcSeason::Resolve(Inputs),
			Offered);
		Inputs.ForceWinter = -1;
		Inputs.ForceSpring = 0;
		TestEqual(What + TEXT(": ForceSpring 0 forces Default"), AcSeason::Resolve(Inputs), EAcSeason::Default);
		Inputs.ForceSpring = -1;
		Inputs.Setting = EAcSeason::Spring;
		TestEqual(What + TEXT(": a Spring setting resolves like Winter's"), AcSeason::Resolve(Inputs),
			Inputs.bAvailable && !Inputs.bOriginalView && Inputs.bRemasteredWorldArt ? EAcSeason::Spring
				: EAcSeason::Default);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSeasonWinterPreloadGateTest,
	"Mattekar.Seasons.Resolve.WinterPreloadGate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSeasonWinterPreloadGateTest::RunTest(const FString&)
{
	FAcSeasonInputs Inputs;
	Inputs.bRemasteredWorldArt = true;
	TestFalse(TEXT("seasons not offered: nothing preloads"), AcSeason::CanShowWinter(Inputs));
	Inputs.bAvailable = true;
	TestTrue(TEXT("offered on a Remastered world: Winter can be picked, so it preloads even while Default"),
		AcSeason::CanShowWinter(Inputs));
	Inputs.bOriginalView = true;
	TestTrue(TEXT("Original View is not gated: leaving it brings the chosen season back"),
		AcSeason::CanShowWinter(Inputs));
	Inputs.bRemasteredWorldArt = false;
	TestFalse(TEXT("retail world art never shows Winter"), AcSeason::CanShowWinter(Inputs));
	Inputs.ForceWinter = 1;
	TestTrue(TEXT("forced Winter shows on any world art"), AcSeason::CanShowWinter(Inputs));
	Inputs.bAvailable = false;
	TestFalse(TEXT("the availability switch wins over the force"), AcSeason::CanShowWinter(Inputs));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSeasonTerrainCoverTest,
	"Mattekar.Seasons.TerrainCover.WinterTable",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSeasonTerrainCoverTest::RunTest(const FString&)
{
	const TSet<int32> Full = {1, 3, 9, 14, 21};
	const TSet<int32> Partial = {4, 5, 7, 8};
	for (int32 Type = 0; Type < AcSeasonTerrainCover::TerrainTypeCount; ++Type)
	{
		const float Expected = Full.Contains(Type) ? 1.0f : Partial.Contains(Type) ? 0.5f : 0.0f;
		TestEqual(FString::Printf(TEXT("winter cover of terrain type %d"), Type),
			AcSeasonTerrainCover::Winter(static_cast<uint8>(Type)), Expected);
	}
	for (const int32 SnowOrIce : {2, 15, 27})
	{
		TestEqual(FString::Printf(TEXT("existing snow/ice type %d takes no added cover"), SnowOrIce),
			AcSeasonTerrainCover::Winter(static_cast<uint8>(SnowOrIce)), 0.0f);
	}
	TestEqual(TEXT("a type past the Region's 32 takes none"), AcSeasonTerrainCover::Winter(32), 0.0f);
	TestEqual(TEXT("nor does 255"), AcSeasonTerrainCover::Winter(255), 0.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSeasonDomainPublishTest,
	"Mattekar.Seasons.Domain.PublishesChanges",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSeasonDomainPublishTest::RunTest(const FString&)
{
	UAcSeasonDomain* Domain = NewObject<UAcSeasonDomain>();
	int32 Broadcasts = 0;
	EAcSeason Broadcast = EAcSeason::Default;
	Domain->OnSeasonChanged().AddLambda([&Broadcasts, &Broadcast](EAcSeason Season)
	{
		++Broadcasts;
		Broadcast = Season;
	});

	TestEqual(TEXT("starts Default"), Domain->GetEffectiveSeason(), EAcSeason::Default);
	TestEqual(TEXT("Default has no winter weight"), Domain->GetWinterWeight(), 0.0f);
	TestTrue(TEXT("Default leaves lighting alone"), Domain->GetLightingOverlay().IsIdentity());
	for (int32 Type = 0; Type < 256; ++Type)
	{
		if (Domain->GetTerrainCoverAffinity(static_cast<uint8>(Type)) != 0.0f)
		{
			AddError(FString::Printf(TEXT("Default gives terrain type %d cover"), Type));
		}
	}

	FAcSeasonInputs Winter;
	Winter.Setting = EAcSeason::Winter;
	Winter.bAvailable = true;
	Winter.bRemasteredWorldArt = true;
	Domain->PublishInputsForTesting(Winter);
	TestEqual(TEXT("Winter resolves"), Domain->GetEffectiveSeason(), EAcSeason::Winter);
	TestEqual(TEXT("the revision moves"), Domain->GetSeasonRevision(), 1u);
	TestEqual(TEXT("one broadcast"), Broadcasts, 1);
	TestEqual(TEXT("it names Winter"), Broadcast, EAcSeason::Winter);
	TestEqual(TEXT("full winter weight"), Domain->GetWinterWeight(), 1.0f);
	FAcConsoleVariableOverride Grade;
	if (!TestTrue(TEXT("winter lighting strength"), Grade.Apply(TEXT("ac.Seasons.Grade"), TEXT("1"))))
	{
		return false;
	}
	ON_SCOPE_EXIT { Grade.Restore(); };
	const FAcSeasonLightingOverlay Overlay = Domain->GetLightingOverlay();
	TestEqual(TEXT("winter grade is active"), Overlay.GradeStrength, 1.0f);
	TestTrue(TEXT("winter bounce is cool and stronger by day"), Overlay.AmbientTint.B > Overlay.AmbientTint.R &&
		Overlay.AmbientScale > Overlay.AmbientScaleNight && Overlay.AmbientScaleNight >= 1.0f);
	Grade.Set(TEXT("0"));
	TestTrue(TEXT("zero strength restores the entire lighting baseline"), Domain->GetLightingOverlay().IsIdentity());
	Grade.Set(TEXT("1"));
	TestEqual(TEXT("grassland takes the table's cover"), Domain->GetTerrainCoverAffinity(1),
		AcSeasonTerrainCover::Winter(1));
	TestEqual(TEXT("packed dirt takes partial cover"), Domain->GetTerrainCoverAffinity(7), 0.5f);
	TestEqual(TEXT("sand takes none"), Domain->GetTerrainCoverAffinity(10), 0.0f);

	Winter.ForceWinter = 1;
	Domain->PublishInputsForTesting(Winter);
	TestEqual(TEXT("an input change with the same result publishes nothing"), Domain->GetSeasonRevision(), 1u);
	TestEqual(TEXT("no second broadcast"), Broadcasts, 1);

	FAcSeasonInputs OriginalView = Winter;
	OriginalView.bOriginalView = true;
	Domain->PublishInputsForTesting(OriginalView);
	TestEqual(TEXT("Original View reads Default"), Domain->GetEffectiveSeason(), EAcSeason::Default);
	TestEqual(TEXT("the revision moves again"), Domain->GetSeasonRevision(), 2u);
	TestEqual(TEXT("a second broadcast"), Broadcasts, 2);
	TestEqual(TEXT("it names Default"), Broadcast, EAcSeason::Default);
	TestEqual(TEXT("no cover in Original View"), Domain->GetTerrainCoverAffinity(1), 0.0f);
	TestTrue(TEXT("Original View clears winter lighting"), Domain->GetLightingOverlay().IsIdentity());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSeasonEaseTest,
	"Mattekar.Seasons.Domain.EasesALiveToggle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSeasonEaseTest::RunTest(const FString&)
{
	IConsoleVariable* EaseSeconds = IConsoleManager::Get().FindConsoleVariable(TEXT("ac.Seasons.EaseSeconds"));
	if (!TestNotNull(TEXT("ac.Seasons.EaseSeconds"), EaseSeconds))
	{
		return false;
	}
	const float SavedEaseSeconds = EaseSeconds->GetFloat();
	EaseSeconds->Set(4.0f, ECVF_SetByCode);
	ON_SCOPE_EXIT
	{
		EaseSeconds->Set(SavedEaseSeconds, ECVF_SetByCode);
	};
	FAcConsoleVariableOverride Grade;
	if (!TestTrue(TEXT("winter lighting strength"), Grade.Apply(TEXT("ac.Seasons.Grade"), TEXT("1"))))
	{
		return false;
	}
	ON_SCOPE_EXIT { Grade.Restore(); };

	UAcSeasonDomain* Domain = NewObject<UAcSeasonDomain>();
	int32 Broadcasts = 0;
	Domain->OnSeasonChanged().AddLambda([&Broadcasts](EAcSeason) { ++Broadcasts; });
	Domain->ArmEaseForTesting();
	FAcSeasonInputs Winter;
	Winter.Setting = EAcSeason::Winter;
	Winter.bAvailable = true;
	Winter.bRemasteredWorldArt = true;
	FAcSeasonInputs Off = Winter;
	Off.Setting = EAcSeason::Default;

	// The first publish brings the switch and the rendition on, which snaps; the toggle after it eases.
	Domain->PublishInputsForTesting(Off);
	TestEqual(TEXT("no broadcast while Default stays Default"), Broadcasts, 0);
	Domain->PublishInputsForTesting(Winter);
	TestEqual(TEXT("Winter's content stands up as the ease starts"), Domain->GetEffectiveSeason(), EAcSeason::Winter);
	TestEqual(TEXT("one broadcast at the start"), Broadcasts, 1);
	TestEqual(TEXT("the weight starts at 0"), Domain->GetWinterWeight(), 0.0f);
	Domain->AdvanceEaseForTesting(1.0f);
	const float Quarter = Domain->GetWinterWeight();
	Domain->AdvanceEaseForTesting(1.0f);
	const float Half = Domain->GetWinterWeight();
	TestTrue(TEXT("the weight rises through the ease"), Quarter > 0.0f && Quarter < Half && Half < 1.0f);
	TestEqual(TEXT("winter's light follows the eased weight"), Domain->GetLightingOverlay().GradeStrength, Half);
	Domain->AdvanceEaseForTesting(2.0f);
	TestEqual(TEXT("full Winter is exactly 1"), Domain->GetWinterWeight(), 1.0f);
	TestEqual(TEXT("no broadcast while easing in"), Broadcasts, 1);

	Domain->PublishInputsForTesting(Off);
	TestEqual(TEXT("toggling off targets Default"), Domain->GetTargetSeason(), EAcSeason::Default);
	TestEqual(TEXT("Winter's content stays while it fades"), Domain->GetEffectiveSeason(), EAcSeason::Winter);
	TestEqual(TEXT("its cover stays while it fades"), Domain->GetTerrainCoverAffinity(1), AcSeasonTerrainCover::Winter(1));
	Domain->AdvanceEaseForTesting(2.0f);
	TestTrue(TEXT("the weight falls"), Domain->GetWinterWeight() > 0.0f && Domain->GetWinterWeight() < 1.0f);
	TestEqual(TEXT("still Winter mid-fade"), Domain->GetEffectiveSeason(), EAcSeason::Winter);
	Domain->AdvanceEaseForTesting(2.0f);
	TestEqual(TEXT("Default is exactly 0"), Domain->GetWinterWeight(), 0.0f);
	TestEqual(TEXT("Winter comes down once faded"), Domain->GetEffectiveSeason(), EAcSeason::Default);
	TestEqual(TEXT("one broadcast at the end"), Broadcasts, 2);

	// Turning back mid-ease continues from where the weight is; it never jumps.
	Domain->PublishInputsForTesting(Winter);
	Domain->AdvanceEaseForTesting(2.0f);
	const float Turned = Domain->GetWinterWeight();
	Domain->PublishInputsForTesting(Off);
	Domain->AdvanceEaseForTesting(0.1f);
	TestTrue(TEXT("a reversal falls from where it was"),
		Domain->GetWinterWeight() < Turned && Domain->GetWinterWeight() > Turned - 0.1f);

	Domain->AdvanceEaseForTesting(4.0f);
	TestEqual(TEXT("the reversal ends at Default"), Domain->GetEffectiveSeason(), EAcSeason::Default);

	// Turning back before the ease takes a step leaves nothing of Winter standing.
	Domain->PublishInputsForTesting(Winter);
	TestEqual(TEXT("Winter stands up at once"), Domain->GetEffectiveSeason(), EAcSeason::Winter);
	Domain->PublishInputsForTesting(Off);
	TestEqual(TEXT("an untaken ease reverses to Default at once"), Domain->GetEffectiveSeason(), EAcSeason::Default);
	TestEqual(TEXT("at no weight"), Domain->GetWinterWeight(), 0.0f);

	// Original View snaps: it is exact from its first frame, and so is Winter on leaving it.
	Domain->PublishInputsForTesting(Winter);
	FAcSeasonInputs OriginalView = Winter;
	OriginalView.bOriginalView = true;
	Domain->PublishInputsForTesting(OriginalView);
	TestEqual(TEXT("Original View is at 0 at once"), Domain->GetWinterWeight(), 0.0f);
	TestEqual(TEXT("Original View reads Default at once"), Domain->GetEffectiveSeason(), EAcSeason::Default);
	Domain->PublishInputsForTesting(Winter);
	TestEqual(TEXT("leaving Original View restores full Winter at once"), Domain->GetWinterWeight(), 1.0f);

	// Out of a world (unarmed) a toggle snaps, as at startup.
	UAcSeasonDomain* Startup = NewObject<UAcSeasonDomain>();
	Startup->PublishInputsForTesting(Winter);
	TestEqual(TEXT("an unarmed toggle is full Winter at once"), Startup->GetWinterWeight(), 1.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSeasonMaterialDriverTest,
	"Mattekar.Seasons.Domain.MaterialDriverSurvivesInstanceRecreation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSeasonMaterialDriverTest::RunTest(const FString&)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("world"), World))
	{
		return false;
	}
	ON_SCOPE_EXIT
	{
		World->DestroyWorld(false);
	};
	UMaterialParameterCollection* Collection = NewObject<UMaterialParameterCollection>(GetTransientPackage());
	FCollectionScalarParameter SeasonWinter;
	SeasonWinter.ParameterName = TEXT("SeasonWinter");
	SeasonWinter.DefaultValue = 0.0f;
	Collection->ScalarParameters.Add(SeasonWinter);
	FCollectionScalarParameter SeasonSpring;
	SeasonSpring.ParameterName = TEXT("SeasonSpring");
	SeasonSpring.DefaultValue = 0.0f;
	Collection->ScalarParameters.Add(SeasonSpring);
	World->AddParameterCollectionInstance(Collection, false);

	auto HeldValue = [World, Collection](const TCHAR* Parameter)
	{
		float Value = -1.0f;
		const UMaterialParameterCollectionInstance* Instance = World->GetParameterCollectionInstance(Collection);
		return Instance && Instance->GetScalarParameterValue(Parameter, Value) ? Value : -1.0f;
	};
	auto HeldWeight = [&HeldValue]() { return HeldValue(TEXT("SeasonWinter")); };

	UAcSeasonDomain* Domain = NewObject<UAcSeasonDomain>();
	FAcSeasonInputs Winter;
	Winter.Setting = EAcSeason::Winter;
	Winter.bAvailable = true;
	Winter.bRemasteredWorldArt = true;
	Domain->PublishInputsForTesting(Winter);
	Domain->WriteMaterialDriverForTesting(*World, *Collection);
	TestEqual(TEXT("Winter writes SeasonWinter"), HeldWeight(), 1.0f);

	// The world replaces the instance (a collection load or edit does this live); the new one holds the default.
	const UMaterialParameterCollectionInstance* Before = World->GetParameterCollectionInstance(Collection);
	World->AddParameterCollectionInstance(Collection, false);
	TestTrue(TEXT("the instance was recreated"), World->GetParameterCollectionInstance(Collection) != Before);
	TestEqual(TEXT("the recreated instance holds the default"), HeldWeight(), 0.0f);
	Domain->WriteMaterialDriverForTesting(*World, *Collection);
	TestEqual(TEXT("the next tick writes Winter again"), HeldWeight(), 1.0f);

	FAcSeasonInputs Spring = Winter;
	Spring.Setting = EAcSeason::Spring;
	Domain->PublishInputsForTesting(Spring);
	Domain->WriteMaterialDriverForTesting(*World, *Collection);
	TestEqual(TEXT("Spring writes SeasonSpring"), HeldValue(TEXT("SeasonSpring")), 1.0f);
	TestEqual(TEXT("and SeasonWinter goes back to 0"), HeldWeight(), 0.0f);

	Domain->PublishInputsForTesting(FAcSeasonInputs{});
	Domain->WriteMaterialDriverForTesting(*World, *Collection);
	TestEqual(TEXT("Default writes 0 back"), HeldWeight(), 0.0f);
	TestEqual(TEXT("to both"), HeldValue(TEXT("SeasonSpring")), 0.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSeasonSettingTest,
	"Mattekar.Seasons.Settings.TransactionAndPersistence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSeasonSettingTest::RunTest(const FString&)
{
	UMattekarPlayerSettings* Settings = NewObject<UMattekarPlayerSettings>();
	Settings->ResetPlayerFacingDefaults();
	TestEqual(TEXT("Season defaults to Off"), Settings->GetSeasonChoice(), EAcSeason::Default);
	UAcSettingsModel* Model = NewObject<UAcSettingsModel>();
	Model->SetCommitted(FMattekarLocalSettingsValues::FromSettings(*Settings));
	Model->EditDraft().Season = EAcSeason::Winter;
	Model->RefreshDirty();
	TestTrue(TEXT("a change marks the draft dirty"), Model->IsDirty());
	Model->RestoreDraft();
	TestEqual(TEXT("cancel restores Off"), Model->GetDraft().Season, EAcSeason::Default);

	Model->EditDraft().Season = EAcSeason::Spring;
	for (const int32 Preset : {0, 3})
	{
		Model->SetDraftOverallPreset(Preset);
		TestEqual(FString::Printf(TEXT("Overall Quality %d leaves the Season"), Preset), Model->GetDraft().Season,
			EAcSeason::Spring);
	}
	Model->GetDraft().ApplyTo(*Settings);
	TestEqual(TEXT("apply reaches the settings"), Settings->GetSeasonChoice(), EAcSeason::Spring);
	Settings->ApplyNamedPresentationProfile(EMattekarPresentationProfile::Classic);
	TestEqual(TEXT("a presentation profile leaves the Season"), Settings->GetSeasonChoice(), EAcSeason::Spring);

	// An unknown saved token presents Off and survives an Apply that leaves Season alone.
	Settings->SetSeasonChoice(EAcSeason::Default, TEXT("Autumn"));
	Model->SetCommitted(FMattekarLocalSettingsValues::FromSettings(*Settings));
	Model->RestoreDraft();
	TestEqual(TEXT("an unknown token presents Off"), Model->GetDraft().Season, EAcSeason::Default);
	Model->GetDraft().ApplyTo(*Settings);
	TestEqual(TEXT("an untouched Apply keeps the unknown token"), Settings->GetPreservedSeasonToken(),
		FString(TEXT("Autumn")));
	Model->SetDefaultsDraft();
	TestEqual(TEXT("Reset to defaults restores Off"), Model->GetDraft().Season, EAcSeason::Default);
	TestTrue(TEXT("and drops the unknown token"), Model->GetDraft().PreservedSeasonToken.IsEmpty());
	Model->RefreshDirty();
	TestTrue(TEXT("so the reset is a change to save"), Model->IsDirty());
	Settings->SetSeasonChoice(EAcSeason::Winter, TEXT("Autumn"));
	TestTrue(TEXT("choosing a season drops the unknown token"), Settings->GetPreservedSeasonToken().IsEmpty());

	// The switch off presents Default whatever is saved, and the saved choice is kept.
	FAcSeasonInputs Unavailable;
	Unavailable.Setting = Settings->GetSeasonChoice();
	Unavailable.bRemasteredWorldArt = true;
	TestEqual(TEXT("off the switch the world is Default"), AcSeason::Resolve(Unavailable), EAcSeason::Default);
	TestEqual(TEXT("and the saved choice is untouched"), Settings->GetSeasonChoice(), EAcSeason::Winter);
	return true;
}

/** A MattekarUser layer holding Lines (each "Key=Value") in the settings section, as read from disk. */
static FConfigFile SeasonProfile(std::initializer_list<const TCHAR*> Lines)
{
	FString Text = FString::Printf(TEXT("[%s]\n"), MattekarPlayerSettingsCodec::SettingsSection);
	for (const TCHAR* Line : Lines)
	{
		Text += Line;
		Text += TEXT("\n");
	}
	FConfigFile File;
	File.ProcessInputFileContents(Text, TEXT("SeasonProfile.ini"));
	return File;
}

/** Whether Profile's legacy checkbox reads true. */
static bool LegacyWinter(const FConfigFile& Profile)
{
	FString Value;
	return Profile.GetString(MattekarPlayerSettingsCodec::SettingsSection, TEXT("bWinterEnabled"), Value) &&
		FCString::ToBool(*Value);
}

/** Write Season (and PreservedToken) into Profile, serialize it as the settings commit does, and parse the bytes. */
static FConfigFile SaveAndReread(FAutomationTestBase& Test, FConfigFile Profile, EAcSeason Season,
	const FString& PreservedToken)
{
	MattekarSeasonChoice::Write(Profile, MattekarPlayerSettingsCodec::SettingsSection, Season, PreservedToken);
	TArray<uint8> Bytes;
	FString Error;
	Test.TestTrue(TEXT("the candidate serializes"), MattekarPlayerSettingsCodec::SerializeConfigCandidate(
		Profile, TEXT("SeasonProfile.ini"), nullptr, Bytes, Error));
	const FUTF8ToTCHAR Converted(reinterpret_cast<const ANSICHAR*>(Bytes.GetData()), Bytes.Num());
	const FString Text(Converted.Length(), Converted.Get());
	FConfigFile Reread;
	Reread.ProcessInputFileContents(Text, TEXT("SeasonProfile.ini"));
	return Reread;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSeasonChoiceProfileTest,
	"Mattekar.Seasons.Settings.SavedProfileCompatibility",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSeasonChoiceProfileTest::RunTest(const FString&)
{
	const TCHAR* Section = MattekarPlayerSettingsCodec::SettingsSection;
	auto Resolve = [Section](const FConfigFile& Profile)
	{
		return MattekarSeasonChoice::Resolve(Profile, Section, LegacyWinter(Profile));
	};

	// Profiles written before the Season choice: the old checkbox decides.
	TestEqual(TEXT("an old true is Winter"), Resolve(SeasonProfile({TEXT("bWinterEnabled=True")})).Season,
		EAcSeason::Winter);
	TestEqual(TEXT("an old false is Off"), Resolve(SeasonProfile({TEXT("bWinterEnabled=False")})).Season,
		EAcSeason::Default);
	TestEqual(TEXT("a profile without either key is Off"), Resolve(SeasonProfile({})).Season, EAcSeason::Default);

	// A valid token wins, including an explicit Off over an old true.
	TestEqual(TEXT("explicit Off beats an old true"),
		Resolve(SeasonProfile({TEXT("bWinterEnabled=True"), TEXT("SeasonChoice=Off")})).Season, EAcSeason::Default);
	TestEqual(TEXT("a token is read without regard to case"), Resolve(SeasonProfile({TEXT("SeasonChoice=spring")})).Season,
		EAcSeason::Spring);

	// Saving writes the explicit token and mirrors the old checkbox only for Winter, through the standalone file.
	const FConfigFile SpringSaved = SaveAndReread(*this, SeasonProfile({TEXT("bWinterEnabled=True")}), EAcSeason::Spring,
		FString());
	TestEqual(TEXT("Spring survives a restart"), Resolve(SpringSaved).Season, EAcSeason::Spring);
	TestFalse(TEXT("an older build reads Spring as its checkbox off"), LegacyWinter(SpringSaved));
	const FConfigFile WinterSaved = SaveAndReread(*this, SeasonProfile({}), EAcSeason::Winter, FString());
	TestEqual(TEXT("Winter survives a restart"), Resolve(WinterSaved).Season, EAcSeason::Winter);
	TestTrue(TEXT("an older build reads Winter as its checkbox on"), LegacyWinter(WinterSaved));
	const FConfigFile OffSaved = SaveAndReread(*this, SeasonProfile({TEXT("bWinterEnabled=True")}), EAcSeason::Default,
		FString());
	FString OffToken;
	TestTrue(TEXT("Off is written explicitly, never elided"), OffSaved.GetString(Section, TEXT("SeasonChoice"), OffToken) &&
		OffToken == TEXT("Off"));
	TestFalse(TEXT("and clears the old checkbox"), LegacyWinter(OffSaved));
	// An older build that turned its checkbox back on cannot supersede the token on re-upgrade.
	FConfigFile Downgraded = OffSaved;
	Downgraded.SetString(Section, TEXT("bWinterEnabled"), TEXT("True"));
	TestEqual(TEXT("the token outlives an older build's checkbox"), Resolve(Downgraded).Season, EAcSeason::Default);

	// An unknown token presents Off and is kept verbatim until the choice changes.
	const MattekarSeasonChoice::FResolved Unknown =
		Resolve(SeasonProfile({TEXT("bWinterEnabled=True"), TEXT("SeasonChoice=Autumn")}));
	TestEqual(TEXT("an unknown token presents Off"), Unknown.Season, EAcSeason::Default);
	TestEqual(TEXT("and is preserved"), Unknown.PreservedToken, FString(TEXT("Autumn")));
	const FConfigFile KeptUnknown = SaveAndReread(*this, SeasonProfile({TEXT("SeasonChoice=Autumn")}),
		Unknown.Season, Unknown.PreservedToken);
	FString KeptToken;
	TestTrue(TEXT("a save that leaves Season alone writes it back"),
		KeptUnknown.GetString(Section, TEXT("SeasonChoice"), KeptToken) && KeptToken == TEXT("Autumn"));
	const FConfigFile ChangedUnknown = SaveAndReread(*this, SeasonProfile({TEXT("SeasonChoice=Autumn")}),
		EAcSeason::Winter, Unknown.PreservedToken);
	TestEqual(TEXT("choosing a season replaces it"), Resolve(ChangedUnknown).Season, EAcSeason::Winter);

	// A legacy-only profile (a fresh object: no token, checkbox off) saves a token only while the choice differs
	// from its checkbox, so a failed Apply's rollback to the committed season leaves it token-free again.
	UMattekarPlayerSettings* Legacy = NewObject<UMattekarPlayerSettings>();
	TestFalse(TEXT("a legacy-only profile is not explicit"), Legacy->HasExplicitSeasonChoice());
	Legacy->SetSeasonChoice(EAcSeason::Spring);
	TestTrue(TEXT("a changed choice is explicit"), Legacy->HasExplicitSeasonChoice());
	Legacy->SetSeasonChoice(EAcSeason::Default);
	TestFalse(TEXT("rolled back to the checkbox's season, it is not"), Legacy->HasExplicitSeasonChoice());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSeasonSettingsRowTest,
	"Mattekar.UI.Settings.SeasonRowFollowsSwitch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSeasonSettingsRowTest::RunTest(const FString&)
{
	AddExpectedMessage(TEXT("is not a valid local player"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains,
		-1, false);
	FAcConsoleVariableOverride Available;
	if (!TestTrue(TEXT("the switch exists"), Available.Apply(TEXT("ac.Seasons.Available"), TEXT("0"))))
	{
		return false;
	}
	ON_SCOPE_EXIT { Available.Restore(); };

	FHudLayoutTestViewport Viewport;
	UAcSettingsWidget* Widget = CreateWidget<UAcSettingsWidget>(Viewport.World, UAcSettingsWidget::StaticClass());
	if (!TestNotNull(TEXT("the Settings shell is built"), Widget))
	{
		return false;
	}
	ON_SCOPE_EXIT { Widget->RemoveFromParent(); };
	FAcSettingsWidgetTestAccess::Initialize(*Widget);
	// A settings subsystem of the test's own, its preview held so nothing reaches this editor's settings.
	UGameInstance* GameInstance = NewObject<UGameInstance>();
	UMattekarSettingsSubsystem* Settings = NewObject<UMattekarSettingsSubsystem>(GameInstance);
	UAcSettingsModel* Model = NewObject<UAcSettingsModel>(Settings);
	FAcSettingsWidgetTestAccess::SetSubsystemModel(*Settings, Model);
	Settings->SetPreviewSuspended(true);
	Widget->SetSettingsSubsystem(Settings);
	ON_SCOPE_EXIT
	{
		Widget->SetSettingsSubsystem(nullptr);
		FAcSettingsWidgetTestAccess::SetSubsystemModel(*Settings, nullptr);
		Settings->SetPreviewSuspended(false);
	};

	Widget->ShowSettings(true, TEXT("Graphics"));
	UWidget* Row = Widget->WidgetTree->FindWidget(TEXT("Season"));
	if (!TestNotNull(TEXT("the Graphics page has the Season row"), Row))
	{
		return false;
	}
	TestEqual(TEXT("off the switch the row is collapsed"), Row->GetVisibility(), ESlateVisibility::Collapsed);
	Available.Set(TEXT("1"));
	FAcSettingsWidgetTestAccess::RefreshFromModel(*Widget);
	TestEqual(TEXT("on the switch it shows"), Row->GetVisibility(), ESlateVisibility::Visible);
	Settings->AdjustDraftChoice(TEXT("Season"), 1);
	TestEqual(TEXT("the first step from Off is Winter"), Model->GetDraft().Season, EAcSeason::Winter);
	Settings->AdjustDraftChoice(TEXT("Season"), 1);
	TestEqual(TEXT("Spring follows Winter"), Model->GetDraft().Season, EAcSeason::Spring);
	TestEqual(TEXT("stepping leaves the applied choice alone"), Model->GetCommitted().Season, EAcSeason::Default);

	Available.Set(TEXT("0"));
	FAcSettingsWidgetTestAccess::RefreshFromModel(*Widget);
	TestEqual(TEXT("turned off again it collapses on the next refresh"), Row->GetVisibility(),
		ESlateVisibility::Collapsed);
	Settings->AdjustDraftChoice(TEXT("Season"), -1);
	TestEqual(TEXT("a hidden row cannot change the draft"), Model->GetDraft().Season, EAcSeason::Spring);
	Available.Set(TEXT("1"));
	Settings->AdjustDraftChoice(TEXT("Season"), -1);
	TestEqual(TEXT("stepping back from Spring reaches Winter"), Model->GetDraft().Season, EAcSeason::Winter);
	return true;
}

#endif
