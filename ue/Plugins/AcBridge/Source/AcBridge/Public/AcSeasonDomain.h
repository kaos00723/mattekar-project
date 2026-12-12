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

	EAcSeason GetEffectiveSeason() const { return EffectiveSeason; }
	/** Winter's weight in the presented world: 0 or 1 for now. */
	float GetWinterWeight() const { return EffectiveSeason == EAcSeason::Winter ? 1.0f : 0.0f; }
	/** Increments on every change of the effective season. */
	uint32 GetSeasonRevision() const { return SeasonRevision; }
	/** How much seasonal cover TerrainType takes in the effective season, 0..1; 0 everywhere for Default. */
	float GetTerrainCoverAffinity(uint8 TerrainType) const;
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
#endif

private:
	FAcSeasonInputs GatherInputs() const;
	/** Resolve Gathered and publish the result when it changed. */
	void Publish(const FAcSeasonInputs& Gathered);
	/** Write SeasonWinter to this world's MPC_AcWorld instance when it differs from what was written. */
	void WriteMaterialDriver();

	UPROPERTY(Transient)
	TObjectPtr<UAcBridgeSubsystem> Subsystem = nullptr;
	UPROPERTY(Transient)
	TObjectPtr<UAcAssetLibrary> AssetLibrary = nullptr;
	UPROPERTY(Transient)
	TObjectPtr<UAcLegacyViewDomain> LegacyView = nullptr;

	FAcSeasonInputs LastInputs;
	bool bWinterSetting = false;
	EAcSeason EffectiveSeason = EAcSeason::Default;
	uint32 SeasonRevision = 0;
	FAcSeasonChanged SeasonChanged;

	TWeakObjectPtr<UMaterialParameterCollection> WrittenCollection;
	float WrittenWinterWeight = 0.0f;
	bool bDriverWritten = false;
	bool bDriverParameterFound = false;
};
