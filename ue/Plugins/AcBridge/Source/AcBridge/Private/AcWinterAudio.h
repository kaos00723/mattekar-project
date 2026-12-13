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

// Footfalls on settled Winter snow (ADR 0062, #7941). The cadence follows the player's ground speed, as the
// wading strokes do; a crunch sounds only while the ground under the player holds Winter cover.
class FAcSnowStride final
{
public:
	bool Advance(const FVector& BodyAbsoluteCm, bool bOnSnow, float DeltaSeconds);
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

// The Winter bank: snow crunches on the World bus and a calm winter bed that stands in for the region's
// terrain ambience while the player is on Winter ground. Default never reaches it: no Winter ground.
UCLASS()
class UAcWinterAudio final : public UObject
{
	GENERATED_BODY()

public:
	using FSpawn = TFunctionRef<UAudioComponent*(USoundWave&, float)>;

	void BeginLoad();
	void UpdateCrunch(const FVector& BodyAbsoluteCm, bool bOnSnow, float DeltaSeconds, FSpawn Spawn);
	// Fades the bed in on Winter ground and out off it; true while the bed owns the ambience.
	bool UpdateBed(UWorld& World, USoundClass& Bus, bool bWinterGround, const FAcWinterWindMix& Mix);
	bool IsBedActive() const { return bBedActive; }
	void Stop();

private:
#if WITH_DEV_AUTOMATION_TESTS
	friend class FAcWinterAudioTest;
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
	UPROPERTY(Transient) TObjectPtr<UAcRuntimeSoundWave> Bed = nullptr;
	UPROPERTY(Transient) TObjectPtr<UAudioComponent> BedVoice = nullptr;
	TArray<TWeakObjectPtr<UAudioComponent>> Voices;
	FAcSnowStride Stride;
	int32 LastCrunch = INDEX_NONE;
	bool bBedActive = false;
	float WindLevel = 0.0f;
};
