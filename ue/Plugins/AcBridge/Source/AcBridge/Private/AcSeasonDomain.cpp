#include "AcSeasonDomain.h"

#include "AcAssetLibrary.h"
#include "AcBridgeLog.h"
#include "AcBridgeSubsystem.h"
#include "AcInstallRelease.h"
#include "AcLegacyViewDomain.h"
#include "AcWorldStreamerHelpers.h"
#include "MattekarGpuCrashDiagnostics.h"
#include "MattekarPlayerSettings.h"
#include "Util/AcClimateWeather.h"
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

static TAutoConsoleVariable<float> CVarSeasonsGrade(
	TEXT("ac.Seasons.Grade"), 1.0f,
	TEXT("How much of winter's light applies while Winter is effective (#7939): the winter grade and the cool, ")
	TEXT("lifted sky ambient. 1 is the authored look, 0 leaves the light as in Default (lookdev A/B)."),
	ECVF_Default);

static TAutoConsoleVariable<float> CVarSeasonsEaseSeconds(
	TEXT("ac.Seasons.EaseSeconds"), 4.0f,
	TEXT("How long the world takes to ease into or out of Winter after a live toggle (ADR 0062 section 8); 0 snaps."),
	ECVF_Default);

static const FName SeasonWinterParameter(TEXT("SeasonWinter"));

// Winter's light at full grade: the sky ambient turned to the blue of a clear winter sky and lifted for the light
// snow throws back, so snow in a cast shadow reads blue and bright rather than grey. Far less at night, when moonlit
// snow throws back little. The tint's largest channel is 1 (the sky light's colour clamps); the lift is the scale.
// Tuned by eye at Holtburg against season-holtburg-winter-v1 (#7939).
static const FLinearColor WinterAmbientTint(0.55f, 0.69f, 1.0f);
static constexpr float WinterAmbientScale = 2.2f;
static constexpr float WinterAmbientScaleNight = 1.3f;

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
	bEaseArmed = Ctx.bInWorld;
	RefreshInputs();
	// Out of a world nobody watches the ease, so an unfinished one completes at once.
	AdvanceEase(bEaseArmed ? Dt : 1.0e6f);
	WriteMaterialDriver();
}

float UAcSeasonDomain::GetTerrainCoverAffinity(uint8 TerrainType) const
{
	return EffectiveSeason == EAcSeason::Winter ? AcSeasonTerrainCover::Winter(TerrainType) : 0.0f;
}

FAcSeasonLightingOverlay UAcSeasonDomain::GetLightingOverlay() const
{
	FAcSeasonLightingOverlay Overlay;
	const float Grade = GetWinterWeight() * FMath::Clamp(CVarSeasonsGrade.GetValueOnGameThread(), 0.0f, 1.0f);
	if (Grade <= 0.0f)
	{
		return Overlay;
	}
	Overlay.GradeStrength = Grade;
	Overlay.AmbientTint = FMath::Lerp(FLinearColor::White, WinterAmbientTint, Grade);
	Overlay.AmbientScale = FMath::Lerp(1.0f, WinterAmbientScale, Grade);
	Overlay.AmbientScaleNight = FMath::Lerp(1.0f, WinterAmbientScaleNight, Grade);
	return Overlay;
}

bool UAcSeasonDomain::IsSeasonalSnowClimate(uint8 TerrainType, uint32 LandblockWord) const
{
	return EffectiveSeason != EAcSeason::Default && AcSeasonTerrainCover::IsSeasonalSnowClimate(false,
		GetTerrainCoverAffinity(TerrainType), IsClimateProtectedLandblock(LandblockWord));
}

bool UAcSeasonDomain::IsClimateProtectedLandblock(uint32 LandblockWord)
{
	return AcWorldStreamerPrivate::IsVolcanicStudyLandblock(LandblockWord) ||
		AcClimateWeather::IsDesertWeatherArea(LandblockWord);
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
		TEXT("target=%s effective=%s winter_weight=%.3f revision=%u mpc=%s"),
		Current.bWinterSetting ? 1 : 0, Current.bAvailable ? 1 : 0, Current.bOriginalView ? 1 : 0,
		Current.bRemasteredWorldArt ? 1 : 0, Current.ForceWinter, AcSeason::LexToString(TargetSeason),
		AcSeason::LexToString(EffectiveSeason), GetWinterWeight(), SeasonRevision,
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
	// Only the player's own toggle (the setting, or its lookdev stand-in) eases, and only in a world. Original View,
	// the availability switch and the World Art rendition swap the whole presentation, so the season snaps with them:
	// Original View and Default stay exact from their first frame.
	const bool bSnap = !bEaseArmed || CVarSeasonsEaseSeconds.GetValueOnGameThread() <= 0.0f ||
		Gathered.bOriginalView != LastInputs.bOriginalView || Gathered.bAvailable != LastInputs.bAvailable ||
		Gathered.bRemasteredWorldArt != LastInputs.bRemasteredWorldArt;
	LastInputs = Gathered;
	TargetSeason = AcSeason::Resolve(Gathered);
	if (bSnap)
	{
		EaseProgress = TargetSeason == EAcSeason::Winter ? 1.0f : 0.0f;
		WinterWeight = EaseProgress;
		SetEffectiveSeason(TargetSeason);
		return;
	}
	if (TargetSeason == EAcSeason::Winter)
	{
		// Winter's content stands up as the ease starts, so the materials have something to fade in.
		SetEffectiveSeason(EAcSeason::Winter);
	}
	else if (EaseProgress == 0.0f)
	{
		// Turned back before the ease took a step: nothing has faded in, so Winter's content comes down at once.
		SetEffectiveSeason(EAcSeason::Default);
	}
}

void UAcSeasonDomain::AdvanceEase(float DeltaSeconds)
{
	const float Goal = TargetSeason == EAcSeason::Winter ? 1.0f : 0.0f;
	if (EaseProgress == Goal || DeltaSeconds <= 0.0f)
	{
		return;
	}
	const float Step = DeltaSeconds / FMath::Max(CVarSeasonsEaseSeconds.GetValueOnGameThread(), UE_KINDA_SMALL_NUMBER);
	EaseProgress = Goal > EaseProgress ? FMath::Min(EaseProgress + Step, Goal) : FMath::Max(EaseProgress - Step, Goal);
	// Exactly 0 and 1 at the ends, so Default and full Winter are the snapped values.
	WinterWeight = EaseProgress * EaseProgress * (3.0f - 2.0f * EaseProgress);
	if (EaseProgress == 0.0f)
	{
		// Winter's content comes down only once its materials have faded out.
		SetEffectiveSeason(EAcSeason::Default);
	}
}

void UAcSeasonDomain::SetEffectiveSeason(EAcSeason Season)
{
	if (Season == EffectiveSeason)
	{
		return;
	}
	EffectiveSeason = Season;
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
	WriteMaterialDriverTo(*World, *Collection);
}

void UAcSeasonDomain::WriteMaterialDriverTo(UWorld& World, UMaterialParameterCollection& Collection)
{
	UMaterialParameterCollectionInstance* Instance = World.GetParameterCollectionInstance(&Collection);
	if (!Instance)
	{
		return;
	}
	const float Weight = GetWinterWeight();
	// The world recreates a collection's instance when the collection is loaded, reloaded or edited, and the new
	// instance holds the asset's default 0. Compare the value the instance holds, not the one last written, so
	// Winter survives that (it once left a live Winter world with SeasonWinter 0 in every material).
	float HeldWeight = 0.0f;
	bDriverParameterFound = Instance->GetScalarParameterValue(SeasonWinterParameter, HeldWeight);
	if (bDriverParameterFound)
	{
		if (HeldWeight != Weight)
		{
			Instance->SetScalarParameterValue(SeasonWinterParameter, Weight);
		}
	}
	else if (Weight != 0.0f &&
		(!bDriverWritten || WrittenCollection.Get() != &Collection || WrittenWinterWeight == 0.0f))
	{
		UE_LOG(LogAcBridge, Warning, TEXT("Season: MPC_AcWorld has no SeasonWinter; rebuild it "
			"(import_assets_authored.build_world_origin_mpc)"));
	}
	WrittenCollection = &Collection;
	WrittenWinterWeight = Weight;
	bDriverWritten = true;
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
