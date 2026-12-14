#pragma once

#include "AcPreparedSounds.h"
#include "Async/Future.h"
#include "Math/Vector.h"
#include "Templates/Function.h"
#include "UObject/Object.h"
#include "AcWinterAudio.generated.h"

class UAudioComponent;
class USoundClass;
class UWorld;

struct FAcWinterWindMix
{
	float AirSpeedCmPerSecond = 0.0f;
	float Night = 0.0f;
	float Precipitation = 0.0f;
	float Shelter = 0.0f;

	float Level() const;
};

// Seasonal footfalls follow ground speed. Keep the cadence between leaf patches so
// crossing several small clumps in one stride can never trigger several sounds.
class FAcSeasonStride final
{
public:
	bool Advance(const FVector& BodyAbsoluteCm, bool bEnabled, float DeltaSeconds);
	float GetGain() const { return Gain; }

	// The speed a stride starts at and the speed it stops below (cm/s): small pose shifts stay quiet.
	static constexpr float StartSpeedCmPerSecond = 60.0f;
	static constexpr float StopSpeedCmPerSecond = 30.0f;

private:
	FVector LastBody = FVector::ZeroVector;
	float Speed = 0.0f;
	float Phase = 0.0f;
	float Gain = 0.0f;
	bool bHaveBody = false;
	bool bMoving = false;
};

// Seasonal steps on the World bus, plus the calm Winter bed on the Ambience bus.
UCLASS()
class UAcWinterAudio final : public UObject
{
	GENERATED_BODY()

public:
	using FSpawn = TFunctionRef<UAudioComponent*(USoundWave&, float)>;

	void BeginLoad();
	void UpdateSteps(const FVector& BodyAbsoluteCm, bool bOnSnow, bool bAutumn, float DeltaSeconds,
		TFunctionRef<float()> SampleLitter, FSpawn Spawn);
	// Fades the bed in on Winter ground and out off it; true while the bed owns the ambience.
	bool UpdateBed(UWorld& World, USoundClass& Bus, bool bWinterGround, const FAcWinterWindMix& Mix);
	bool IsBedActive() const { return bBedActive; }
	void Stop();

private:
#if WITH_DEV_AUTOMATION_TESTS
	friend class FAcWinterAudioTest;
	friend class FAcLeafScuffTest;
#endif
	struct FBank
	{
		TArray<AcPreparedSounds::FSound> Sounds;
		FString Error;
	};

	void ConsumeBank();
	void StopBed();

	TFuture<FBank> Pending;
	UPROPERTY(Transient) TArray<TObjectPtr<UAcRuntimeSoundWave>> Crunches;
	UPROPERTY(Transient) TArray<TObjectPtr<UAcRuntimeSoundWave>> Scuffs;
	UPROPERTY(Transient) TObjectPtr<UAcRuntimeSoundWave> Bed = nullptr;
	UPROPERTY(Transient) TObjectPtr<UAudioComponent> BedVoice = nullptr;
	TArray<TWeakObjectPtr<UAudioComponent>> Voices;
	FAcSeasonStride Stride;
	int32 LastCrunch = INDEX_NONE;
	int32 LastScuff = INDEX_NONE;
	bool bBedActive = false;
	float WindLevel = 0.0f;
};
