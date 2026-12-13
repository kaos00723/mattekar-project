#pragma once

#include "AcDomain.h"
#include "Delegates/Delegate.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "AcSeasonDomain.generated.h"

class IConsoleVariable;
class UAcAssetLibrary;
class UAcBridgeSubsystem;
class UAcLegacyViewDomain;
class UMaterialParameterCollection;
class UWorld;

/** The season the world presents (ADR 0062). Default is today's world; later seasons append, never renumber. */
enum class EAcSeason : uint8
{
	Default,
	Winter,
};

/** What the effective season resolves from. Each is cheap to read, so the domain compares them every tick. */
struct FAcSeasonInputs
{
	/** The applied Winter setting (bWinterEnabled). */
	bool bWinterSetting = false;
	/** ac.Seasons.Available: the test-channel switch. */
	bool bAvailable = false;
	/** Original View is presenting (or entering): it always reads Default. */
	bool bOriginalView = false;
	/** The requested World Art terrain rendition is Remastered. */
	bool bRemasteredWorldArt = false;
	/** ac.Seasons.ForceWinter: -1 authored, 0 off, 1 on (lookdev; the switch and Original View still win). */
	int32 ForceWinter = -1;

	bool operator==(const FAcSeasonInputs& Other) const
	{
		return bWinterSetting == Other.bWinterSetting && bAvailable == Other.bAvailable &&
			bOriginalView == Other.bOriginalView && bRemasteredWorldArt == Other.bRemasteredWorldArt &&
			ForceWinter == Other.ForceWinter;
	}
	bool operator!=(const FAcSeasonInputs& Other) const { return !(*this == Other); }
};

DECLARE_MULTICAST_DELEGATE_OneParam(FAcSeasonChanged, EAcSeason /*EffectiveSeason*/);

/**
 * The season's light (ADR 0062 section 9, #7939): what the effective season asks of the world's light, published by
 * UAcSeasonDomain and applied by the lighting domain, which stays the one writer of the sky light and the grade
 * volumes (as it applies the weather's overlay). The default is the identity: Default (and Original View) changes
 * nothing.
 */
struct FAcSeasonLightingOverlay
{
	/** The winter grade's strength, 0..1 (M_AcWinterGrade): cooler shadows, muted greens, a paler cool horizon. */
	float GradeStrength = 0.0f;
	/** Multiplies the world's flat sky ambient outdoors: snow bounce under a clear winter sky reads blue. */
	FLinearColor AmbientTint = FLinearColor::White;
	/** Multiplies the outdoor sky ambient's intensity by day: the lift of light thrown back by sunlit snow. */
	float AmbientScale = 1.0f;
	/** The same lift at night (the lighting controller's night blend): moonlit snow throws back far less. */
	float AmbientScaleNight = 1.0f;

	bool IsIdentity() const
	{
		return GradeStrength <= 0.0f && AmbientTint == FLinearColor::White && AmbientScale == 1.0f &&
			AmbientScaleNight == 1.0f;
	}
};

namespace AcSeason
{
	/** Whether seasons are offered at all (ac.Seasons.Available): off hides the Winter row and reads Default. */
	bool IsAvailable();
	/** The effective season for Inputs. */
	EAcSeason Resolve(const FAcSeasonInputs& Inputs);
	/**
	 * ac.Seasons.Available's startup default: on for the test channel and in the editor, unless something (the
	 * player's ini, command line or console) has already set it; their setting also wins when read later. Returns
	 * whether it turned Variable on.
	 */
	bool ApplyAvailabilityDefault(IConsoleVariable& Variable, const FString& Channel, bool bIsEditor);
	/** Applies ApplyAvailabilityDefault to ac.Seasons.Available for this process (AcBridge module startup). */
	void ApplyAvailabilityStartupDefault();
	const TCHAR* LexToString(EAcSeason Season);
}

/**
 * The seasonal presentation layer's one owner (ADR 0062, #7911): resolves the effective season from the Winter
 * setting, the test-channel switch, Original View and the World Art rendition, and publishes it -- a C++ API the
 * presentation domains read, a change delegate, and the zero-default MPC_AcWorld.SeasonWinter scalar the materials
 * read (Default writes 0, so every consumer reduces to today's output). Cosmetic and local: nothing reaches the
 * client. It reads only settings and presentation state, so it registers before every reader (the streamer, far
 * terrain, weather, surface response, biome dressing). The settings owner pushes the applied setting
 * (SetWinterSetting); the other inputs are polled each tick and a change is published only when the result moves.
 */
UCLASS()
class ACBRIDGE_API UAcSeasonDomain final : public UAcDomain
{
	GENERATED_BODY()

public:
	//~ UAcDomain
	virtual void Initialize(UAcBridgeSubsystem& Owner) override;
	virtual void Deinitialize() override;
	virtual void TickDomain(const FAcFrameContextV2& Ctx, float Dt) override;

	/**
	 * The season whose content stands in the world (ADR 0062 section 8): Winter from the frame Winter starts easing in
	 * until it has fully eased out, so a consumer that can only be on or off (a placement, a climate gate, a history
	 * fence) stands up before its material fades in and comes down after it has faded out. Default exactly when the
	 * winter weight is 0.
	 */
	EAcSeason GetEffectiveSeason() const { return EffectiveSeason; }
	/** The season the inputs ask for; the effective season and the weight follow it through the ease. */
	EAcSeason GetTargetSeason() const { return TargetSeason; }
	/** Winter's weight in the presented world, 0..1: eased over ac.Seasons.EaseSeconds after a live toggle, else 0 or 1. */
	float GetWinterWeight() const { return WinterWeight; }
	/** Increments on every change of the effective season. */
	uint32 GetSeasonRevision() const { return SeasonRevision; }
	/** How much seasonal cover TerrainType takes in the effective season, 0..1; 0 everywhere for Default. */
	float GetTerrainCoverAffinity(uint8 TerrainType) const;
	/**
	 * Whether the season makes TerrainType in LandblockWord Snow climate for the weather paths (#7913): the weather's
	 * precipitation family, the surface snow gates and spatial samples. False for Default, for terrain the season
	 * leaves bare, and in a landblock that keeps its own climate (IsClimateProtectedLandblock). The caller keeps the
	 * terrain's exported climate; this only adds Snow over None.
	 */
	bool IsSeasonalSnowClimate(uint8 TerrainType, uint32 LandblockWord) const;
	/** The desert basin and the volcanic study keep their dust and ash in every season. */
	static bool IsClimateProtectedLandblock(uint32 LandblockWord);
	/** What the effective season asks of the light this frame; the identity in Default. */
	FAcSeasonLightingOverlay GetLightingOverlay() const;
	/** Broadcast after every change of the effective season. */
	FAcSeasonChanged& OnSeasonChanged() { return SeasonChanged; }

	/** The applied Winter setting, pushed by the settings owner on Apply. */
	void SetWinterSetting(bool bEnabled);
	/**
	 * Re-reads the polled inputs now. Original View ticks after this domain, so it calls this once its presentation
	 * mode has settled for the frame; leaving Original View then restores Winter (and the MPC) on that same frame.
	 */
	void RefreshInputs();
	/** The ac.Seasons.Status line. */
	FString DescribeStatus() const;

#if WITH_DEV_AUTOMATION_TESTS
	/** Publish Inputs as though they had been gathered, without a world. */
	void PublishInputsForTesting(const FAcSeasonInputs& Gathered) { Publish(Gathered); }
	/** Let a published change ease, as it does once the player is in a world. */
	void ArmEaseForTesting() { bEaseArmed = true; }
	/** Advance the ease by DeltaSeconds, as a tick does. */
	void AdvanceEaseForTesting(float DeltaSeconds) { AdvanceEase(DeltaSeconds); }
	/** Write the season's material driver to World's instance of Collection, as a tick does with MPC_AcWorld. */
	void WriteMaterialDriverForTesting(UWorld& World, UMaterialParameterCollection& Collection)
	{
		WriteMaterialDriverTo(World, Collection);
	}
#endif

private:
	FAcSeasonInputs GatherInputs() const;
	/** Resolve Gathered into the target season: a live toggle eases toward it, anything else snaps (ADR 0062 section 8). */
	void Publish(const FAcSeasonInputs& Gathered);
	/** Move the weight toward the target season; Winter leaves the world when its weight reaches 0. */
	void AdvanceEase(float DeltaSeconds);
	/** Make Season the effective season, publishing the change when it moved. */
	void SetEffectiveSeason(EAcSeason Season);
	/** Write SeasonWinter to this world's MPC_AcWorld instance. */
	void WriteMaterialDriver();
	/** Write SeasonWinter to World's instance of Collection whenever the value it holds differs from the season's. */
	void WriteMaterialDriverTo(UWorld& World, UMaterialParameterCollection& Collection);

	UPROPERTY(Transient)
	TObjectPtr<UAcBridgeSubsystem> Subsystem = nullptr;
	UPROPERTY(Transient)
	TObjectPtr<UAcAssetLibrary> AssetLibrary = nullptr;
	UPROPERTY(Transient)
	TObjectPtr<UAcLegacyViewDomain> LegacyView = nullptr;

	FAcSeasonInputs LastInputs;
	bool bWinterSetting = false;
	EAcSeason EffectiveSeason = EAcSeason::Default;
	EAcSeason TargetSeason = EAcSeason::Default;
	/** The ease's linear progress toward Winter, 0..1; the weight is its smoothstep. */
	float EaseProgress = 0.0f;
	float WinterWeight = 0.0f;
	/** Set while the player is in a world: only then does a toggle ease rather than snap. */
	bool bEaseArmed = false;
	uint32 SeasonRevision = 0;
	FAcSeasonChanged SeasonChanged;

	TWeakObjectPtr<UMaterialParameterCollection> WrittenCollection;
	float WrittenWinterWeight = 0.0f;
	bool bDriverWritten = false;
	bool bDriverParameterFound = false;
};
