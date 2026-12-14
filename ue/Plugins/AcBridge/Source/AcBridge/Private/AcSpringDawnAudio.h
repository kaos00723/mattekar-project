#pragma once

#include "AcPreparedSounds.h"
#include "Async/Future.h"
#include "UObject/Object.h"
#include "AcSpringDawnAudio.generated.h"

class UAcAssetLibrary;
class UAcSeasonDomain;
class UAcWeatherDomain;
class UAcWorldStreamer;
class UAudioComponent;
class USoundClass;
struct FAcFrameContextV2;

// One quiet stereo exchange at a time, over the usual region ambience.
UCLASS()
class UAcSpringDawnAudio final : public UObject
{
	GENERATED_BODY()

public:
	void Update(const FAcFrameContextV2& Context, USoundClass* Bus, const UAcSeasonDomain* Season,
		const UAcWeatherDomain* Weather, const UAcWorldStreamer* Streamer, const UAcAssetLibrary* Assets);
	void Stop();

private:
	void LoadPhrases();

	TFuture<TArray<AcPreparedSounds::FSound>> Pending;
	UPROPERTY(Transient) TArray<TObjectPtr<UAcRuntimeSoundWave>> Phrases;
	UPROPERTY(Transient) TObjectPtr<UAudioComponent> Voice = nullptr;
	bool bRequested = false;
	int32 LastPhrase = INDEX_NONE;
	float PauseSeconds = 0.8f;
};
