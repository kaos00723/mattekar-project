#include "AcSeasonDomain.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcHudLayoutTestViewport.h"
#include "AcSettingsModel.h"
#include "AcSettingsWidget.h"
#include "AcSettingsWidgetTestAccess.h"
#include "MattekarPlayerSettings.h"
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
		Inputs.bWinterSetting = (Bits & 1) != 0;
		Inputs.bAvailable = (Bits & 2) != 0;
		Inputs.bOriginalView = (Bits & 4) != 0;
		Inputs.bRemasteredWorldArt = (Bits & 8) != 0;
		const FString What = FString::Printf(TEXT("setting=%d available=%d ov=%d remastered=%d"),
			Inputs.bWinterSetting ? 1 : 0, Inputs.bAvailable ? 1 : 0, Inputs.bOriginalView ? 1 : 0,
			Inputs.bRemasteredWorldArt ? 1 : 0);

		Inputs.ForceWinter = -1;
		const bool bAuthoredWinter = Inputs.bWinterSetting && Inputs.bAvailable && !Inputs.bOriginalView &&
			Inputs.bRemasteredWorldArt;
		TestEqual(What + TEXT(": authored"), AcSeason::Resolve(Inputs),
			bAuthoredWinter ? EAcSeason::Winter : EAcSeason::Default);

		Inputs.ForceWinter = 1;
		TestEqual(What + TEXT(": forced on still honours Original View and the switch"), AcSeason::Resolve(Inputs),
			!Inputs.bOriginalView && Inputs.bAvailable ? EAcSeason::Winter : EAcSeason::Default);

		Inputs.ForceWinter = 0;
		TestEqual(What + TEXT(": forced off"), AcSeason::Resolve(Inputs), EAcSeason::Default);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSeasonTerrainCoverTest,
	"Mattekar.Seasons.TerrainCover.WinterTable",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSeasonTerrainCoverTest::RunTest(const FString&)
{
	const TSet<int32> Full = {1, 3, 9, 14, 21};
	const TSet<int32> Partial = {5, 7, 8};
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
	Winter.bWinterSetting = true;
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
	Winter.bWinterSetting = true;
	Winter.bAvailable = true;
	Winter.bRemasteredWorldArt = true;
	FAcSeasonInputs Off = Winter;
	Off.bWinterSetting = false;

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
	World->AddParameterCollectionInstance(Collection, false);

	auto HeldWeight = [World, Collection]()
	{
		float Value = -1.0f;
		const UMaterialParameterCollectionInstance* Instance = World->GetParameterCollectionInstance(Collection);
		return Instance && Instance->GetScalarParameterValue(TEXT("SeasonWinter"), Value) ? Value : -1.0f;
	};

	UAcSeasonDomain* Domain = NewObject<UAcSeasonDomain>();
	FAcSeasonInputs Winter;
	Winter.bWinterSetting = true;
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

	Domain->PublishInputsForTesting(FAcSeasonInputs{});
	Domain->WriteMaterialDriverForTesting(*World, *Collection);
	TestEqual(TEXT("Default writes 0 back"), HeldWeight(), 0.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSeasonSettingTest,
	"Mattekar.Seasons.Settings.TransactionAndPersistence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSeasonSettingTest::RunTest(const FString&)
{
	UMattekarPlayerSettings* Settings = NewObject<UMattekarPlayerSettings>();
	Settings->ResetPlayerFacingDefaults();
	TestFalse(TEXT("Winter defaults to Off"), Settings->GetWinterEnabled());
	UAcSettingsModel* Model = NewObject<UAcSettingsModel>();
	Model->SetCommitted(FMattekarLocalSettingsValues::FromSettings(*Settings));
	Model->EditDraft().bWinterEnabled = true;
	Model->RefreshDirty();
	TestTrue(TEXT("a change marks the draft dirty"), Model->IsDirty());
	Model->RestoreDraft();
	TestFalse(TEXT("cancel restores Off"), Model->GetDraft().bWinterEnabled);

	Model->EditDraft().bWinterEnabled = true;
	for (const int32 Preset : {0, 3})
	{
		Model->SetDraftOverallPreset(Preset);
		TestTrue(FString::Printf(TEXT("Overall Quality %d leaves Winter"), Preset), Model->GetDraft().bWinterEnabled);
	}
	Model->GetDraft().ApplyTo(*Settings);
	TestTrue(TEXT("apply reaches the settings"), Settings->GetWinterEnabled());
	Settings->ApplyNamedPresentationProfile(EMattekarPresentationProfile::Classic);
	TestTrue(TEXT("a presentation profile leaves Winter"), Settings->GetWinterEnabled());

	// The same UObject config serialization as the settings commit, in an isolated temporary cache.
	FConfigCacheIni Cache(EConfigCacheType::Temporary);
	const FString Filename(TEXT("SeasonSettingTest.ini"));
	FConfigFile Empty;
	Cache.SetFile(Filename, &Empty);
	Settings->SaveConfig(CPF_Config, *Filename, &Cache, false);
	UObject::FLoadConfigParams Load;
	Load.ConfigSystem = &Cache;
	Load.Filename = Filename;
	Settings->ResetPlayerFacingDefaults();
	Settings->LoadConfig(Load);
	TestTrue(TEXT("Winter On round-trips"), Settings->GetWinterEnabled());
	Settings->SetWinterEnabled(false);
	Settings->SaveConfig(CPF_Config, *Filename, &Cache, false);
	Settings->SetWinterEnabled(true);
	Settings->LoadConfig(Load);
	TestFalse(TEXT("Winter Off round-trips"), Settings->GetWinterEnabled());
	Settings->SetWinterEnabled(true);
	Cache.SetFile(Filename, &Empty);
	Settings->ResetPlayerFacingDefaults();
	Settings->LoadConfig(Load);
	TestFalse(TEXT("a profile written before the key reads Off"), Settings->GetWinterEnabled());

	Model->SetDefaultsDraft();
	TestFalse(TEXT("Reset to defaults restores Off"), Model->GetDraft().bWinterEnabled);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSeasonSettingsRowTest,
	"Mattekar.UI.Settings.WinterRowFollowsSwitch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSeasonSettingsRowTest::RunTest(const FString&)
{
	AddExpectedMessage(TEXT("is not a valid local player"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains,
		-1, false);
	IConsoleVariable* Available = IConsoleManager::Get().FindConsoleVariable(TEXT("ac.Seasons.Available"));
	if (!TestNotNull(TEXT("the switch exists"), Available))
	{
		return false;
	}
	const int32 OriginalAvailable = Available->GetInt();
	ON_SCOPE_EXIT { Available->Set(*FString::FromInt(OriginalAvailable), ECVF_SetByCode); };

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

	Available->Set(TEXT("0"), ECVF_SetByCode);
	Widget->ShowSettings(true, TEXT("Graphics"));
	UWidget* Row = Widget->WidgetTree->FindWidget(TEXT("Winter"));
	if (!TestNotNull(TEXT("the Graphics page has the Winter row"), Row))
	{
		return false;
	}
	TestEqual(TEXT("off the switch the row is collapsed"), Row->GetVisibility(), ESlateVisibility::Collapsed);
	Available->Set(TEXT("1"), ECVF_SetByCode);
	FAcSettingsWidgetTestAccess::RefreshFromModel(*Widget);
	TestEqual(TEXT("on the switch it shows"), Row->GetVisibility(), ESlateVisibility::Visible);
	Available->Set(TEXT("0"), ECVF_SetByCode);
	FAcSettingsWidgetTestAccess::RefreshFromModel(*Widget);
	TestEqual(TEXT("turned off again it collapses on the next refresh"), Row->GetVisibility(),
		ESlateVisibility::Collapsed);
	return true;
}

#endif
