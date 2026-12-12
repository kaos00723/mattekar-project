#include "AcSeasonDomain.h"

#include "AcAssetLibrary.h"
#include "AcBridgeLog.h"
#include "AcBridgeSubsystem.h"
#include "AcInstallRelease.h"
#include "AcLegacyViewDomain.h"
#include "MattekarGpuCrashDiagnostics.h"
#include "MattekarPlayerSettings.h"
#include "Util/AcSeasonTerrainCover.h"

#include "CoreGlobals.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformProcess.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"

// ADR 0062 / release-runbook "Risky features behind a switch": seasons are in development, so they are offered on
// the test channel and in the editor only. AcSeason::ApplyAvailabilityStartupDefault turns this on there at startup;
// a player's own setting (ini, command line, console) always wins.
static TAutoConsoleVariable<int32> CVarSeasonsAvailable(
	TEXT("ac.Seasons.Available"), 0,
	TEXT("Offer seasons (ADR 0062): 1 shows the Winter option and lets it apply, 0 hides it and presents Default ")
	TEXT("whatever is saved. On by default for the test channel and in the editor."),
	ECVF_Default);

static TAutoConsoleVariable<int32> CVarSeasonsForceWinter(
	TEXT("ac.Seasons.ForceWinter"), -1,
	TEXT("Lookdev override of the effective season: -1 follows the setting, 0 forces Default, 1 forces Winter ")
	TEXT("(ignores the setting and World Art; ac.Seasons.Available 0 and Original View still present Default)."),
	ECVF_Default);

static const FName SeasonWinterParameter(TEXT("SeasonWinter"));

bool AcSeason::IsAvailable()
{
	return CVarSeasonsAvailable.GetValueOnGameThread() != 0;
}

EAcSeason AcSeason::Resolve(const FAcSeasonInputs& Inputs)
{
	if (Inputs.bOriginalView || Inputs.ForceWinter == 0)
	{
		return EAcSeason::Default;
	}
	if (Inputs.ForceWinter > 0)
	{
		// A lookdev override of the setting and World Art, never of the availability switch.
		return Inputs.bAvailable ? EAcSeason::Winter : EAcSeason::Default;
	}
	return Inputs.bAvailable && Inputs.bWinterSetting && Inputs.bRemasteredWorldArt
		? EAcSeason::Winter : EAcSeason::Default;
}

bool AcSeason::ApplyAvailabilityDefault(IConsoleVariable& Variable, const FString& Channel, bool bIsEditor)
{
	// The editor is a development surface, so it takes the test channel's default.
	return MattekarGpuCrashDiagnostics::ApplyTestChannelDefault(
		Variable, bIsEditor ? FString(TEXT("test")) : Channel);
}

void AcSeason::ApplyAvailabilityStartupDefault()
{
	const TOptional<FAcInstallRelease> Release =
		AcInstallRelease::Find(FPlatformProcess::ExecutablePath(), GIsEditor);
	const FString Channel = Release.IsSet() ? Release->Channel : FString();
	if (ApplyAvailabilityDefault(*CVarSeasonsAvailable.AsVariable(), Channel, GIsEditor))
	{
		UE_LOG(LogAcBridge, Log, TEXT("Seasons are available (%s; ADR 0062)"),
			GIsEditor ? TEXT("editor") : TEXT("test channel"));
	}
}

const TCHAR* AcSeason::LexToString(EAcSeason Season)
{
	switch (Season)
	{
	case EAcSeason::Winter: return TEXT("Winter");
	default: return TEXT("Default");
	}
}

void UAcSeasonDomain::Initialize(UAcBridgeSubsystem& Owner)
{
	Subsystem = &Owner;
	AssetLibrary = Owner.GetDomain<UAcAssetLibrary>();
	// Registered later (Original View follows the presentation suffix); only its mode is read here.
	LegacyView = Owner.GetDomain<UAcLegacyViewDomain>();
	bWinterSetting = UMattekarPlayerSettings::Get()->GetWinterEnabled();
	Publish(GatherInputs());
	WriteMaterialDriver();
}

void UAcSeasonDomain::Deinitialize()
{
	SeasonChanged.Clear();
	Subsystem = nullptr;
	AssetLibrary = nullptr;
	LegacyView = nullptr;
	WrittenCollection.Reset();
	bDriverWritten = false;
}

void UAcSeasonDomain::TickDomain(const FAcFrameContextV2& Ctx, float Dt)
{
	RefreshInputs();
}

float UAcSeasonDomain::GetTerrainCoverAffinity(uint8 TerrainType) const
{
	return EffectiveSeason == EAcSeason::Winter ? AcSeasonTerrainCover::Winter(TerrainType) : 0.0f;
}

void UAcSeasonDomain::SetWinterSetting(bool bEnabled)
{
	bWinterSetting = bEnabled;
	RefreshInputs();
}

void UAcSeasonDomain::RefreshInputs()
{
	const FAcSeasonInputs Gathered = GatherInputs();
	if (Gathered != LastInputs)
	{
		Publish(Gathered);
	}
	WriteMaterialDriver();
}

FString UAcSeasonDomain::DescribeStatus() const
{
	const FAcSeasonInputs Current = GatherInputs();
	return FString::Printf(
		TEXT("seasons setting_winter=%d available=%d original_view=%d remastered_world_art=%d force_winter=%d ")
		TEXT("effective=%s winter_weight=%.1f revision=%u mpc=%s"),
		Current.bWinterSetting ? 1 : 0, Current.bAvailable ? 1 : 0, Current.bOriginalView ? 1 : 0,
		Current.bRemasteredWorldArt ? 1 : 0, Current.ForceWinter, AcSeason::LexToString(EffectiveSeason),
		GetWinterWeight(), SeasonRevision,
		!bDriverWritten ? TEXT("unwritten") : !bDriverParameterFound ? TEXT("missing_parameter")
			: WrittenCollection.IsValid() ? TEXT("written") : TEXT("stale"));
}

FAcSeasonInputs UAcSeasonDomain::GatherInputs() const
{
	FAcSeasonInputs Gathered;
	Gathered.bWinterSetting = bWinterSetting;
	Gathered.bAvailable = AcSeason::IsAvailable();
	Gathered.bOriginalView = LegacyView && LegacyView->GetNativePresentationMode() != EAcLegacyViewMode::Remastered;
	Gathered.bRemasteredWorldArt = AssetLibrary && AssetLibrary->GetRequestedWorldArtTerrainRendition() == 2;
	Gathered.ForceWinter = FMath::Clamp(CVarSeasonsForceWinter.GetValueOnGameThread(), -1, 1);
	return Gathered;
}

void UAcSeasonDomain::Publish(const FAcSeasonInputs& Gathered)
{
	LastInputs = Gathered;
	const EAcSeason Resolved = AcSeason::Resolve(Gathered);
	if (Resolved == EffectiveSeason)
	{
		return;
	}
	EffectiveSeason = Resolved;
	++SeasonRevision;
	UE_LOG(LogAcBridge, Log, TEXT("Season -> %s (revision %u)"), AcSeason::LexToString(EffectiveSeason),
		SeasonRevision);
	SeasonChanged.Broadcast(EffectiveSeason);
}

void UAcSeasonDomain::WriteMaterialDriver()
{
	// MPC_AcWorld rather than MPC_AcWeather or MPC_AcLighting: the terrain and shared masters already read it, and a
	// material may read only two collections. This domain is the one writer of SeasonWinter; the subsystem's
	// origin rebase owns WorldOriginCm.
	UWorld* World = Subsystem ? Subsystem->GetWorld() : nullptr;
	UMaterialParameterCollection* Collection = AssetLibrary ? AssetLibrary->WorldOriginMPC.Get() : nullptr;
	if (!World || !Collection)
	{
		return;
	}
	const float Weight = GetWinterWeight();
	if (bDriverWritten && WrittenCollection.Get() == Collection && WrittenWinterWeight == Weight)
	{
		return;
	}
	if (UMaterialParameterCollectionInstance* Instance = World->GetParameterCollectionInstance(Collection))
	{
		bDriverParameterFound = Instance->SetScalarParameterValue(SeasonWinterParameter, Weight);
		if (!bDriverParameterFound && Weight != 0.0f)
		{
			UE_LOG(LogAcBridge, Warning, TEXT("Season: MPC_AcWorld has no SeasonWinter; rebuild it "
				"(import_assets_authored.build_world_origin_mpc)"));
		}
		WrittenCollection = Collection;
		WrittenWinterWeight = Weight;
		bDriverWritten = true;
	}
}

static FAutoConsoleCommandWithWorldArgsAndOutputDevice GSeasonsStatusCommand(
	TEXT("ac.Seasons.Status"),
	TEXT("Print the season inputs (setting, ac.Seasons.Available, Original View, World Art, ForceWinter), the ")
	TEXT("effective season and its revision (ADR 0062)."),
	FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateLambda(
		[](const TArray<FString>& Args, UWorld* World, FOutputDevice& Output)
		{
			UAcBridgeSubsystem* Bridge = World ? World->GetSubsystem<UAcBridgeSubsystem>() : nullptr;
			const UAcSeasonDomain* Season = Bridge ? Bridge->GetDomain<UAcSeasonDomain>() : nullptr;
			Output.Log(Season ? *Season->DescribeStatus() : TEXT("seasons unavailable (no bridge world)"));
		}));
