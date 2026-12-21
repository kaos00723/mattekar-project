#pragma once

#include "AcRuntimeSound.h" // FAcRuntimeSoundData
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Templates/SharedPointer.h"

// The prepared weather recordings (issue #2851): one looping rain bed and thunder takes in a near and
// a far range, read from the Weather folder of prepared sounds (AcPreparedSounds.h).

enum class EAcThunderRange : uint8
{
	Close,
	Near,
	Far,
};

class FAcWeatherSoundBank
{
public:
	// The editor reads the tracked folder; a packaged build reads the staged copy.
	static TSharedPtr<const FAcWeatherSoundBank, ESPMode::ThreadSafe> LoadShipped(FString& OutError);
	static TSharedPtr<const FAcWeatherSoundBank, ESPMode::ThreadSafe> Load(const FString& Directory, FString& OutError);

	const FAcRuntimeSoundData& GetRain() const { return Rain; }
	const TArray<FAcRuntimeSoundData>& GetThunder(EAcThunderRange Range) const
	{
		if (Range == EAcThunderRange::Close)
		{
			return ThunderClose;
		}
		return Range == EAcThunderRange::Near ? ThunderNear : ThunderFar;
	}

private:
	FAcRuntimeSoundData Rain;
	TArray<FAcRuntimeSoundData> ThunderClose;
	TArray<FAcRuntimeSoundData> ThunderNear;
	TArray<FAcRuntimeSoundData> ThunderFar;
};

// Pure presentation rules for the renderer, kept here so automation can test them directly.
namespace AcWeatherAudio
{
	// Bolts land 300-1400 m away (AcWeatherMath::LightningDistanceMeters):
	// < CloseThunderMaxMeters -> explosive very-close takes (with < RareCloseMaxMeters unlocking the rare mega-strike)
	// < NearThunderMaxMeters  -> snappy near/mid-distance cracks
	// >= NearThunderMaxMeters -> long-distance rolling rumbles
	constexpr float RareCloseMaxMeters = 385.0f;
	constexpr float CloseThunderMaxMeters = 520.0f;
	constexpr float NearThunderMaxMeters = 960.0f;

	EAcThunderRange ClassifyThunder(float DistanceMeters);

	// The take for one strike: deterministic per (epoch, seq), so a replayed strike sounds the same.
	// Falls back to neighboring ranges when the requested tier has no takes; INDEX_NONE when empty.
	// In the Close tier, takes beyond index 0 are reserved for rare ultra-close strikes (< RareCloseMaxMeters).
	int32 PickThunderTake(uint32 Epoch, uint32 Seq, int32 CloseCount, int32 NearCount, int32 FarCount,
		EAcThunderRange Range, float DistanceMeters, EAcThunderRange& OutRange);

	// How one strike sounds: matched directly to strike kind and distance (#8958).
	// Cloud-to-ground strikes crack sharply when close and roll deeper at range; intracloud sheets
	// stay warmer rolling sky rumbles.
	struct FAcThunderVoice
	{
		bool bAudible = false;
		EAcThunderRange Range = EAcThunderRange::Far;
		float Volume = 0.0f;
		float LowPassHz = 20000.0f;
		float Pitch = 1.0f;
	};

	// Exposure is the strike's max(0.18, 1 - shelter); shelter muffles thunder as it does the rain bed.
	FAcThunderVoice ShapeThunder(uint32 Epoch, uint32 Seq, float DistanceMeters, float Exposure, bool bReduced,
		bool bIntracloud = false);

	// Trim leading near-silence from a thunder recording (with a short fade-in) so the acoustic
	// onset lands right on the scheduled arrival beat.
	FAcRuntimeSoundData TrimThunderLeadIn(const FAcRuntimeSoundData& Source, float PeakThreshold = 0.14f,
		float MaxTrimSeconds = 0.35f);

	// True when Remastered must not voice a client-dispatched sound because the Weather bus owns it:
	// retail's storm-sky scripts play their own rain and thunder (ADR 0025 section 10). Original View
	// still replays them.
	bool IsReplacedRetailWeather(uint32 SoundId, bool bOriginalView);

	// Rain bed volume and its shelter low-pass.
	float RainVolume(float RainIntensity);
	float RainLowPassHz(float Shelter);
}
