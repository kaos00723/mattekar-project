#pragma once

#include "AcPreparedSounds.h"
#include "Async/Future.h"
#include "Templates/Function.h"
#include "UObject/Object.h"
#include "AcSurfAudio.generated.h"

class UAcWorldStreamer;
class UAudioComponent;
class UMaterialParameterCollection;
class USoundClass;
class UWorld;

// The distant wash is continuous. Close voices go through the audio domain's
// spatial mixer and share its Ambience voice budget and distance falloff.
UCLASS()
class UAcSurfAudio final : public UObject
{
	GENERATED_BODY()

public:
	using FSpawn = TFunctionRef<UAudioComponent*(USoundWave&, const FVector&, float)>;

	void Update(UWorld& World, const UAcWorldStreamer& Terrain, UMaterialParameterCollection& Weather,
		USoundClass& Bus, const FVector& Listener, FSpawn Spawn);
	void Stop();

private:
#if WITH_DEV_AUTOMATION_TESTS
	friend class FAcSurfCoastTest;
#endif
	struct FBank
	{
		TArray<AcPreparedSounds::FSound> Sounds;
		FString Error;
	};

	struct FSection
	{
		FVector Break = FVector::ZeroVector;
		FVector Shore = FVector::ZeroVector;
		float Exposure = 1.0f;
		int32 BreakCycle = MIN_int32;
		int32 WashCycle = MIN_int32;
	};

	bool EnsureSounds();
	void FindCoast(const UAcWorldStreamer& Terrain, const FVector& Listener);
	void PlayTake(const TArray<TObjectPtr<UAcRuntimeSoundWave>>& Takes, int32& Last,
		const FVector& Position, float Gain, FSpawn Spawn);

	TFuture<FBank> Pending;
	bool bLoadStarted = false;
	UPROPERTY(Transient) TObjectPtr<UAcRuntimeSoundWave> Bed = nullptr;
	UPROPERTY(Transient) TArray<TObjectPtr<UAcRuntimeSoundWave>> Breaks;
	UPROPERTY(Transient) TArray<TObjectPtr<UAcRuntimeSoundWave>> Laps;
	UPROPERTY(Transient) TArray<TObjectPtr<UAcRuntimeSoundWave>> Washes;
	UPROPERTY(Transient) TObjectPtr<UAudioComponent> BedVoice = nullptr;
	TArray<TWeakObjectPtr<UAudioComponent>> Voices;
	int32 LastBreak = INDEX_NONE;
	int32 LastLap = INDEX_NONE;
	int32 LastWash = INDEX_NONE;
	TArray<FSection> Sections;
	TOptional<FVector> SearchCentre;
	uint64 SearchResidencyRevision = 0;
	float CoastDistance = 0.0f;
	float BedGain = 0.0f;
	float LastClock = -1.0f;
	float LastUpdate = -1.0f;
};
