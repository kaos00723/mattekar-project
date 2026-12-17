#pragma once

#include "AcFootfallClock.h"
#include "AcPreparedSounds.h"
#include "Async/Future.h"
#include "Math/Vector.h"
#include "Templates/Function.h"
#include "UObject/Object.h"
#include "AcWadingAudio.generated.h"

class FAcWaterWadingWakeV1;
class UAudioComponent;

// The moving body displaces water continuously. Only the lighter surface
// accents follow individual strides.
class FAcWadingStride final
{
public:
	// Advances the swish envelope every frame. Returns true when a splash is due: when the drawn animation puts a
	// foot down (#8649), else on a stride timer, and never in the air.
	bool Advance(const FAcWaterWadingWakeV1& Wake, float DeltaSeconds, const FAcFootfall& Footfall = {});
	float GetSplashGain() const { return Splash; }
	float GetPushGain() const { return Push; }
	bool IsPushing() const { return bMoving && SinceTravel < TravelGraceSeconds; }

private:
	static constexpr float TravelGraceSeconds = 0.10f;
	FVector MotionAnchor = FVector::ZeroVector;
	float SinceTravel = 0.0f;
	float Phase = 0.0f;
	float Splash = 0.0f;
	float Push = 0.0f;
	bool bMoving = false;
};

UCLASS()
class UAcWadingAudio final : public UObject
{
	GENERATED_BODY()

public:
	using FSpawn = TFunctionRef<UAudioComponent*(USoundWave&, float)>;
	void BeginLoad();
	void Update(const FAcWaterWadingWakeV1& Wake, const FVector& Location, float DeltaSeconds,
		const FAcFootfall& Footfall, FSpawn Spawn);
	void Stop();

private:
	struct FBank
	{
		TArray<AcPreparedSounds::FSound> Sounds;
		FString Error;
	};

	void ConsumeBank();

	TFuture<FBank> Pending;
	UPROPERTY(Transient) TArray<TObjectPtr<UAcRuntimeSoundWave>> Steps;
	UPROPERTY(Transient) TArray<TObjectPtr<UAcRuntimeSoundWave>> Pushes;
	TWeakObjectPtr<UAudioComponent> StepVoice;
	TWeakObjectPtr<UAudioComponent> PushVoice;
	FAcWadingStride Stride;
	int32 LastStep = INDEX_NONE;
	int32 LastPush = INDEX_NONE;
};
