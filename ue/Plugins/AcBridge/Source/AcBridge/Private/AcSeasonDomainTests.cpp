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
		Inputs.ForceAutumn = 1;
		TestEqual(What + TEXT(": Autumn preview wins only when available and outside Original View"),
			AcSeason::Resolve(Inputs), Inputs.bAvailable && !Inputs.bOriginalView ? EAcSeason::Autumn : EAcSeason::Default);
		Inputs.ForceAutumn = -1;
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
	FCollectionScalarParameter SeasonAutumn;
	SeasonAutumn.ParameterName = TEXT("SeasonAutumn");
	SeasonAutumn.DefaultValue = 0.0f;
	Collection->ScalarParameters.Add(SeasonAutumn);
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

	FAcSeasonInputs Preview = Spring;
	Preview.ForceAutumn = 1;
	Domain->PublishInputsForTesting(Preview);
	Domain->WriteMaterialDriverForTesting(*World, *Collection);
	TestEqual(TEXT("Autumn writes its own weight"), HeldValue(TEXT("SeasonAutumn")), 1.0f);
	TestEqual(TEXT("Autumn clears Spring"), HeldValue(TEXT("SeasonSpring")), 0.0f);
	TestEqual(TEXT("Autumn leaves Winter off"), HeldWeight(), 0.0f);
	TestEqual(TEXT("Autumn keeps the default climate"), Domain->GetSnowClimateSeason(), EAcSeason::Default);
	TestTrue(TEXT("Autumn adds no light or snow"), Domain->GetLightingOverlay().IsIdentity() &&
		Domain->GetTerrainCoverAffinity(1) == 0.0f);

	Domain->PublishInputsForTesting(FAcSeasonInputs{});
	Domain->WriteMaterialDriverForTesting(*World, *Collection);
	TestEqual(TEXT("Default writes 0 back"), HeldWeight(), 0.0f);
	TestEqual(TEXT("Default clears Spring"), HeldValue(TEXT("SeasonSpring")), 0.0f);
	TestEqual(TEXT("Default clears Autumn"), HeldValue(TEXT("SeasonAutumn")), 0.0f);
	return true;
}

static FAcSeasonSetting SeasonOf(EAcSeasonMode Mode, EAcCalendarSeason Chosen = EAcCalendarSeason::Winter)
{
	FAcSeasonSetting Setting;
	Setting.Mode = Mode;
	Setting.Chosen = Chosen;
	return Setting;
}

static FAcSeasonSetting Chose(EAcCalendarSeason Season)
{
	return SeasonOf(EAcSeasonMode::Choose, Season);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSeasonSettingTest,
	"Mattekar.Seasons.Settings.TransactionAndPersistence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSeasonSettingTest::RunTest(const FString&)
{
	UMattekarPlayerSettings* Settings = NewObject<UMattekarPlayerSettings>();
	Settings->ResetPlayerFacingDefaults();
	TestTrue(TEXT("Season defaults to Automatic at the real seasons' pace"),
		Settings->GetSeasonSetting() == FAcSeasonSetting{});
	UAcSettingsModel* Model = NewObject<UAcSettingsModel>();
	Model->SetCommitted(FMattekarLocalSettingsValues::FromSettings(*Settings));
	Model->EditDraft().Season = Chose(EAcCalendarSeason::Winter);
	Model->RefreshDirty();
	TestTrue(TEXT("a change marks the draft dirty"), Model->IsDirty());
	Model->RestoreDraft();
	TestTrue(TEXT("cancel restores Automatic"), Model->GetDraft().Season == FAcSeasonSetting{});

	Model->EditDraft().Season = Chose(EAcCalendarSeason::Spring);
	for (const int32 Preset : {0, 3})
	{
		Model->SetDraftOverallPreset(Preset);
		TestTrue(FString::Printf(TEXT("Overall Quality %d leaves the Season"), Preset),
			Model->GetDraft().Season == Chose(EAcCalendarSeason::Spring));
	}
	Model->GetDraft().ApplyTo(*Settings);
	TestTrue(TEXT("apply reaches the settings"), Settings->GetSeasonSetting() == Chose(EAcCalendarSeason::Spring));
	Settings->ApplyNamedPresentationProfile(EMattekarPresentationProfile::Classic);
	TestTrue(TEXT("a presentation profile leaves the Season"),
		Settings->GetSeasonSetting() == Chose(EAcCalendarSeason::Spring));

	// An unknown saved choice presents Off and survives an Apply that leaves Season alone.
	FAcSeasonPreservedTokens Unknown;
	Unknown.Choice = TEXT("Monsoon");
	Settings->SetSeasonSetting(SeasonOf(EAcSeasonMode::Off), Unknown);
	Model->SetCommitted(FMattekarLocalSettingsValues::FromSettings(*Settings));
	Model->RestoreDraft();
	TestTrue(TEXT("an unknown token presents Off"), Model->GetDraft().Season == SeasonOf(EAcSeasonMode::Off));
	Model->GetDraft().ApplyTo(*Settings);
	TestEqual(TEXT("an untouched Apply keeps the unknown token"), Settings->GetPreservedSeasonTokens().Choice,
		FString(TEXT("Monsoon")));
	Model->SetDefaultsDraft();
	TestTrue(TEXT("Reset to defaults restores Automatic"), Model->GetDraft().Season == FAcSeasonSetting{});
	TestTrue(TEXT("and drops the unknown token"), Model->GetDraft().PreservedSeasonTokens.IsEmpty());
	Model->RefreshDirty();
	TestTrue(TEXT("so the reset is a change to save"), Model->IsDirty());
	Settings->SetSeasonSetting(Chose(EAcCalendarSeason::Winter), Unknown);
	TestTrue(TEXT("choosing a season drops the unknown token"), Settings->GetPreservedSeasonTokens().IsEmpty());

	// The switch off presents Default whatever is saved, and the saved choice is kept.
	FAcSeasonInputs Unavailable;
	Unavailable.Setting = EAcSeason::Winter;
	Unavailable.bRemasteredWorldArt = true;
	TestEqual(TEXT("off the switch the world is Default"), AcSeason::Resolve(Unavailable), EAcSeason::Default);
	TestTrue(TEXT("and the saved choice is untouched"), Settings->GetSeasonSetting() == Chose(EAcCalendarSeason::Winter));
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

/** Write Setting (and Preserved) into Profile, serialize it as the settings commit does, and parse the bytes. */
static FConfigFile SaveAndReread(FAutomationTestBase& Test, FConfigFile Profile, const FAcSeasonSetting& Setting,
	const FAcSeasonPreservedTokens& Preserved = {})
{
	MattekarSeasonChoice::Write(Profile, MattekarPlayerSettingsCodec::SettingsSection, Setting, Preserved);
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
	auto SettingOf = [&Resolve](std::initializer_list<const TCHAR*> Lines)
	{
		return Resolve(SeasonProfile(Lines)).Setting;
	};
	auto Token = [Section](const FConfigFile& Profile, const TCHAR* Key)
	{
		FString Value;
		return Profile.GetString(Section, Key, Value) ? Value : FString(TEXT("<absent>"));
	};
	const FAcSeasonSetting Automatic{};
	const FAcSeasonSetting Off = SeasonOf(EAcSeasonMode::Off);

	// Profiles written before the schedule (ADR 0062 section 11): the old checkbox, then SeasonChoice.
	TestTrue(TEXT("an old true is Choose Winter"),
		SettingOf({TEXT("bWinterEnabled=True")}) == Chose(EAcCalendarSeason::Winter));
	TestTrue(TEXT("an old false is Automatic"), SettingOf({TEXT("bWinterEnabled=False")}) == Automatic);
	TestTrue(TEXT("a profile without any key is Automatic"), SettingOf({}) == Automatic);
	TestFalse(TEXT("and is not explicit"), Resolve(SeasonProfile({})).bExplicit);
	TestTrue(TEXT("an explicit Off stays Off, over an old true"),
		SettingOf({TEXT("bWinterEnabled=True"), TEXT("SeasonChoice=Off")}) == Off);
	TestTrue(TEXT("a chosen Spring is Choose Spring, without regard to case"),
		SettingOf({TEXT("SeasonChoice=spring")}) == Chose(EAcCalendarSeason::Spring));

	// Saving writes all three tokens; SeasonChoice and the checkbox speak only for Choose, so an older build falls back.
	const FConfigFile SpringSaved = SaveAndReread(*this, SeasonProfile({TEXT("bWinterEnabled=True")}),
		Chose(EAcCalendarSeason::Spring));
	TestTrue(TEXT("Choose Spring survives a restart"), Resolve(SpringSaved).Setting == Chose(EAcCalendarSeason::Spring));
	TestEqual(TEXT("as Manual"), Token(SpringSaved, TEXT("SeasonSchedule")), FString(TEXT("Manual")));
	TestFalse(TEXT("an older build reads Spring as its checkbox off"), LegacyWinter(SpringSaved));
	const FConfigFile WinterSaved = SaveAndReread(*this, SeasonProfile({}), Chose(EAcCalendarSeason::Winter));
	TestTrue(TEXT("an older build reads a chosen Winter as its checkbox on"), LegacyWinter(WinterSaved));
	FAcSeasonSetting Daily = Automatic;
	Daily.Pace = EAcSeasonPace::Day;
	const FConfigFile DailySaved = SaveAndReread(*this, SeasonProfile({TEXT("bWinterEnabled=True")}), Daily);
	TestTrue(TEXT("Automatic every day survives a restart"), Resolve(DailySaved).Setting == Daily);
	TestEqual(TEXT("an older build reads it as an unknown choice, so Off"), Token(DailySaved, TEXT("SeasonChoice")),
		FString(TEXT("Auto")));
	TestFalse(TEXT("with its checkbox off"), LegacyWinter(DailySaved));
	const FConfigFile OffSaved = SaveAndReread(*this, SeasonProfile({TEXT("bWinterEnabled=True")}), Off);
	TestTrue(TEXT("Off survives a restart"), Resolve(OffSaved).Setting == Off);

	// An older build's later edit wins over the schedule it does not know.
	FConfigFile OlderChose = DailySaved;
	OlderChose.SetString(Section, TEXT("SeasonChoice"), TEXT("Winter"));
	OlderChose.SetString(Section, TEXT("bWinterEnabled"), TEXT("True"));
	TestTrue(TEXT("an older build's Winter is Choose Winter"), Resolve(OlderChose).Setting.Mode == EAcSeasonMode::Choose);
	TestEqual(TEXT("and keeps the pace for Automatic"), Resolve(OlderChose).Setting.Pace, EAcSeasonPace::Day);
	FConfigFile OlderOff = SpringSaved;
	OlderOff.SetString(Section, TEXT("SeasonChoice"), TEXT("Off"));
	TestTrue(TEXT("an older build's Off beside Manual is Off"), Resolve(OlderOff).Setting.Mode == EAcSeasonMode::Off);
	FConfigFile OlderOffAutomatic = DailySaved;
	OlderOffAutomatic.SetString(Section, TEXT("SeasonChoice"), TEXT("Off"));
	TestTrue(TEXT("an older build's explicit Off beside Auto is Off"),
		Resolve(OlderOffAutomatic).Setting.Mode == EAcSeasonMode::Off);
	FConfigFile OlderCheckbox = OffSaved;
	OlderCheckbox.SetString(Section, TEXT("bWinterEnabled"), TEXT("True"));
	TestTrue(TEXT("the tokens outlive an older build's checkbox"), Resolve(OlderCheckbox).Setting == Off);

	// Unknown tokens present their part's fallback and are kept verbatim until the player changes that part.
	const MattekarSeasonChoice::FResolved UnknownChoice = Resolve(SeasonProfile({TEXT("SeasonChoice=Monsoon")}));
	TestTrue(TEXT("an unknown choice presents Off"), UnknownChoice.Setting == Off);
	const FConfigFile KeptChoice = SaveAndReread(*this, SeasonProfile({TEXT("SeasonChoice=Monsoon")}),
		UnknownChoice.Setting, UnknownChoice.Preserved);
	TestEqual(TEXT("a save that leaves Season alone writes it back"), Token(KeptChoice, TEXT("SeasonChoice")),
		FString(TEXT("Monsoon")));
	const FConfigFile ChangedChoice = SaveAndReread(*this, SeasonProfile({TEXT("SeasonChoice=Monsoon")}),
		Chose(EAcCalendarSeason::Winter), UnknownChoice.Preserved);
	TestTrue(TEXT("choosing a season replaces it"), Resolve(ChangedChoice).Setting == Chose(EAcCalendarSeason::Winter));
	const MattekarSeasonChoice::FResolved UnknownSchedule = Resolve(SeasonProfile(
		{TEXT("SeasonSchedule=Festival"), TEXT("SeasonPace=Tidal"), TEXT("SeasonChoice=Auto")}));
	TestTrue(TEXT("an unknown schedule and pace present Automatic at the real seasons"),
		UnknownSchedule.Setting == Automatic);
	const FConfigFile KeptSchedule = SaveAndReread(*this, SeasonProfile({}), UnknownSchedule.Setting,
		UnknownSchedule.Preserved);
	TestEqual(TEXT("both are written back"), Token(KeptSchedule, TEXT("SeasonSchedule")) + Token(KeptSchedule,
		TEXT("SeasonPace")), FString(TEXT("FestivalTidal")));
	const MattekarSeasonChoice::FResolved NoChoice = Resolve(SeasonProfile({TEXT("SeasonSchedule=Festival")}));
	TestTrue(TEXT("without SeasonChoice an unknown schedule presents Automatic"), NoChoice.Setting == Automatic);
	TestEqual(TEXT("and is kept"), NoChoice.Preserved.Schedule, FString(TEXT("Festival")));

	// A legacy-only profile (a fresh object: no token, checkbox off) saves tokens only while the setting differs
	// from its checkbox, so a failed Apply's rollback to the committed setting leaves it token-free again.
	UMattekarPlayerSettings* Legacy = NewObject<UMattekarPlayerSettings>();
	TestFalse(TEXT("a legacy-only profile is not explicit"), Legacy->HasExplicitSeasonChoice());
	Legacy->SetSeasonSetting(Chose(EAcCalendarSeason::Spring));
	TestTrue(TEXT("a changed setting is explicit"), Legacy->HasExplicitSeasonChoice());
	Legacy->SetSeasonSetting(Automatic);
	TestFalse(TEXT("rolled back to the checkbox's setting, it is not"), Legacy->HasExplicitSeasonChoice());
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
	UWidget* Pace = Widget->WidgetTree->FindWidget(TEXT("SeasonPace"));
	UWidget* Status = Widget->WidgetTree->FindWidget(TEXT("SeasonStatus"));
	if (!TestNotNull(TEXT("the Graphics page has the Season row"), Row) ||
		!TestNotNull(TEXT("its pace row"), Pace) || !TestNotNull(TEXT("and its status line"), Status))
	{
		return false;
	}
	TestTrue(TEXT("off the switch every Season row is collapsed"), Row->GetVisibility() == ESlateVisibility::Collapsed &&
		Pace->GetVisibility() == ESlateVisibility::Collapsed && Status->GetVisibility() == ESlateVisibility::Collapsed);
	Available.Set(TEXT("1"));
	FAcSettingsWidgetTestAccess::FollowSeasonAvailability(*Widget);
	TestEqual(TEXT("on the switch it shows, while the page is open"), Row->GetVisibility(), ESlateVisibility::Visible);
	TestTrue(TEXT("with Automatic's pace and the status line"), Pace->GetVisibility() == ESlateVisibility::Visible &&
		Status->GetVisibility() == ESlateVisibility::Visible);
	Model->EditDraft().PreservedSeasonTokens.Pace = TEXT("Tidal");
	Settings->AdjustDraftChoice(TEXT("Season"), 1);
	TestTrue(TEXT("the first step from Automatic is Winter"), Model->GetDraft().Season == Chose(EAcCalendarSeason::Winter));
	TestEqual(TEXT("a step that leaves the pace alone keeps its unknown token"),
		Model->GetDraft().PreservedSeasonTokens.Pace, FString(TEXT("Tidal")));
	Settings->AdjustDraftChoice(TEXT("Season"), 1);
	TestTrue(TEXT("Spring follows Winter"), Model->GetDraft().Season == Chose(EAcCalendarSeason::Spring));
	TestTrue(TEXT("stepping leaves the applied setting alone"), Model->GetCommitted().Season == FAcSeasonSetting{});

	Available.Set(TEXT("0"));
	FAcSettingsWidgetTestAccess::FollowSeasonAvailability(*Widget);
	TestTrue(TEXT("turned off again it collapses while the page is open"), Row->GetVisibility() ==
		ESlateVisibility::Collapsed && Status->GetVisibility() == ESlateVisibility::Collapsed);
	Settings->AdjustDraftChoice(TEXT("Season"), -1);
	TestTrue(TEXT("a hidden row cannot change the draft"), Model->GetDraft().Season == Chose(EAcCalendarSeason::Spring));
	Available.Set(TEXT("1"));
	Settings->AdjustDraftChoice(TEXT("Season"), -1);
	TestTrue(TEXT("stepping back from Spring reaches Winter"), Model->GetDraft().Season == Chose(EAcCalendarSeason::Winter));
	Settings->AdjustDraftChoice(TEXT("Season"), -1);
	TestTrue(TEXT("then Automatic"), Model->GetDraft().Season == FAcSeasonSetting{});
	Settings->AdjustDraftChoice(TEXT("Season"), -1);
	TestTrue(TEXT("and then Off"), Model->GetDraft().Season == SeasonOf(EAcSeasonMode::Off));
	return true;
}

#endif
