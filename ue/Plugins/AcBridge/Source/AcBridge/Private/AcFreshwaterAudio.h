#pragma once

#include "AcPreparedSounds.h"
#include "Async/Future.h"
#include "Templates/Function.h"
#include "UObject/Object.h"
#include "AcFreshwaterAudio.generated.h"

class UAudioComponent;
class UAcWorldStreamer;
class UMaterialParameterCollection;
class UWorld;

UCLASS()
class UAcFreshwaterAudio final : public UObject
{
	GENERATED_BODY()

public:
	using FSpawn = TFunctionRef<UAudioComponent*(USoundWave&, const FVector&, float)>;

	void Update(UWorld& World, const UAcWorldStreamer& Terrain, UMaterialParameterCollection& Weather,
		const FVector& Listener, FSpawn Spawn);
	void Stop();

private:
	struct FBank
	{
		TArray<AcPreparedSounds::FSound> Sounds;
		FString Error;
	};

	struct FVoice
	{
		TWeakObjectPtr<UAudioComponent> Component;
		FVector Position = FVector::ZeroVector;
		float Gain = 0.0f;
	};

	bool EnsureSounds();

	TFuture<FBank> Pending;
	bool bLoadStarted = false;
	UPROPERTY(Transient) TArray<TObjectPtr<UAcRuntimeSoundWave>> Sounds;
	TArray<FVoice> Voices;
	TOptional<FVector> LastListener;
	float LastUpdate = -1.0f;
};
