#include "AcWinterAudio.h"

#include "AcBridgeLog.h"
#include "Async/Async.h"
#include "AudioDevice.h"
#include "Components/AudioComponent.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Sound/SoundClass.h"
#include "Util/AcWindGust.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif

static TAutoConsoleVariable<float> CVarSnowCrunchVolume(TEXT("ac.audio.SnowCrunchVolume"), 1.0f,
	TEXT("Footsteps on settled Winter snow on the World bus. Zero silences them."));
static TAutoConsoleVariable<float> CVarWinterBedVolume(TEXT("ac.audio.WinterBedVolume"), 1.0f,
	TEXT("The Winter ambience bed on the Ambience bus. Zero silences it and gives the ambience back to the region."));

// A teleport or a portal moves the body farther than any stride in one frame.
static constexpr float MaxStrideTravelCm = 600.0f;
static constexpr float BedFadeSeconds = 3.0f;
static constexpr float BedLevel = 0.234f; // -3.5 dB at full wind, before the Ambience bus.
static constexpr float CrunchLevel = 0.17782794f; // -15 dB on the Winter crunch set, matched to shallow wading.
static constexpr int32 MaxCrunchVoices = 3;

bool FAcSnowStride::Advance(const FVector& BodyAbsoluteCm, bool bOnSnow, float DeltaSeconds)
{
	if (DeltaSeconds <= 0.0f)
	{
		return false;
	}
	const float Travel = bHaveBody ? FVector::Dist2D(BodyAbsoluteCm, LastBody) : 0.0f;
	LastBody = BodyAbsoluteCm;
	bHaveBody = true;
	if (Travel > MaxStrideTravelCm)
	{
		Speed = 0.0f;
		Phase = 0.0f;
		bMoving = false;
		return false;
	}
	Speed = FMath::Lerp(Speed, Travel / DeltaSeconds, FMath::Min(1.0f, DeltaSeconds * 8.0f));
	if (!bOnSnow || Speed <= (bMoving ? StopSpeedCmPerSecond : StartSpeedCmPerSecond))
	{
		// Standing still or stepping off the snow lets the last crunch finish; the next stride starts fresh.
		Phase = 0.0f;
		bMoving = false;
		return false;
	}
	// A longer stride as the pace rises, so a run is quicker than a walk but never a drum roll.
	const float Effort = FMath::Min(Speed / 700.0f, 1.0f);
	const float StepsPerSecond = FMath::Clamp(Speed / FMath::Lerp(130.0f, 200.0f, Effort), 0.8f, 3.0f);
	// Shape each stride by speed before the Winter bank trim.
	Gain = FMath::Lerp(1.4f, 2.2f, FMath::Sqrt(Effort));
	if (!bMoving)
	{
		bMoving = true;
		Phase = 0.0f;
		return true;
	}
	Phase += StepsPerSecond * FMath::Min(DeltaSeconds, 0.1f);
	if (Phase < 1.0f)
	{
		return false;
	}
	Phase -= 1.0f;
	return true;
}

void UAcWinterAudio::BeginLoad()
{
	Pending = Async(EAsyncExecution::ThreadPool, []()
	{
		FBank Bank;
		AcPreparedSounds::Load(AcPreparedSounds::ShippedDirectory(TEXT("Winter")), Bank.Sounds, Bank.Error);
		return Bank;
	});
}

void UAcWinterAudio::ConsumeBank()
{
	if (!Pending.IsValid() || !Pending.IsReady())
	{
		return;
	}
	const FBank Bank = Pending.Consume();
	for (const AcPreparedSounds::FSound& Sound : Bank.Sounds)
	{
		UAcRuntimeSoundWave* Wave = NewObject<UAcRuntimeSoundWave>(this);
		if (Sound.Role == TEXT("bed"))
		{
			Wave->InitializeFromRuntimeData(Sound.Data, EAcRuntimeSoundPlayback::Loop);
			Bed = Wave;
		}
		else if (Sound.Role == TEXT("crunch"))
		{
			Wave->InitializeFromRuntimeData(Sound.Data);
			Crunches.Add(Wave);
		}
	}
	if (!Bed || Crunches.IsEmpty())
	{
		UE_LOG(LogAcAudio, Warning, TEXT("[audio] incomplete Winter bank: %s"), *Bank.Error);
	}
}

void UAcWinterAudio::UpdateCrunch(const FVector& BodyAbsoluteCm, bool bOnSnow, float DeltaSeconds, FSpawn Spawn)
{
	ConsumeBank();
	const float Volume = CrunchLevel * CVarSnowCrunchVolume.GetValueOnGameThread();
	if (!Stride.Advance(BodyAbsoluteCm, bOnSnow && Volume > 0.0f, DeltaSeconds) || Crunches.IsEmpty())
	{
		return;
	}
	Voices.RemoveAll([](const TWeakObjectPtr<UAudioComponent>& Voice)
	{
		return !Voice.IsValid() || !Voice->IsPlaying();
	});
	if (Voices.Num() >= MaxCrunchVoices)
	{
		if (UAudioComponent* Oldest = Voices[0].Get())
		{
			Oldest->Stop();
			Oldest->DestroyComponent();
		}
		Voices.RemoveAt(0, 1, EAllowShrinking::No);
	}
	// Never the same take twice in a row.
	LastCrunch = LastCrunch == INDEX_NONE ? FMath::RandHelper(Crunches.Num()) :
		(LastCrunch + FMath::RandRange(1, FMath::Max(1, Crunches.Num() - 1))) % Crunches.Num();
	if (UAudioComponent* Voice = Spawn(*Crunches[LastCrunch], Volume * Stride.GetGain()))
	{
		Voices.Add(Voice);
	}
}

float FAcWinterWindMix::Level() const
{
	constexpr float PeakSpeed = AcWindGust::SteadyAirCmPerSecond + AcWindGust::GustAirCmPerSecond;
	const float Pressure = FMath::Clamp(AirSpeedCmPerSecond / PeakSpeed, 0.0f, 1.0f);
	const float Storm = FMath::SmoothStep(0.4f, 0.8f, Pressure);
	const float Fullness = FMath::Clamp(FMath::Max3(Night, Precipitation, Storm), 0.0f, 1.0f);
	const float Exposure = FMath::Lerp(1.0f, 0.18f, FMath::Clamp(Shelter, 0.0f, 1.0f));
	return BedLevel * FMath::Lerp(0.02f, 1.0f, Pressure) * FMath::Lerp(0.7f, 1.0f, Fullness) * Exposure;
}

bool UAcWinterAudio::UpdateBed(UWorld& World, USoundClass& Bus, bool bWinterGround, const FAcWinterWindMix& Mix)
{
	ConsumeBank();
	const float Volume = CVarWinterBedVolume.GetValueOnGameThread();
	const bool bWasActive = bBedActive;
	bBedActive = bWinterGround && Bed && Volume > 0.0f;
	if (!bBedActive)
	{
		if (bWasActive && BedVoice)
		{
			BedVoice->FadeOut(BedFadeSeconds, 0.0f);
		}
		return false;
	}
	if (BedVoice && BedVoice->GetWorld() != &World)
	{
		StopBed();
		bBedActive = true;
	}
	if (!BedVoice)
	{
		FAudioDevice::FCreateComponentParams Params(&World);
		Params.bAutoDestroy = false;
		BedVoice = FAudioDevice::CreateComponent(Bed, Params);
		if (!BedVoice)
		{
			bBedActive = false;
			return false;
		}
		BedVoice->SoundClassOverride = &Bus;
		BedVoice->bAllowSpatialization = false;
	}
	// Keep the loop and its region ownership through lulls. Modulate the voice
	// independently so a gust never restarts or interrupts the season fade.
	const bool bStart = !bWasActive || !BedVoice->IsPlaying();
	const float Target = Mix.Level();
	WindLevel = bStart ? Target : FMath::FInterpTo(WindLevel, Target, World.GetDeltaSeconds(),
		Target > WindLevel ? 4.0f : 1.25f);
	BedVoice->SetVolumeMultiplier(Volume * WindLevel);
	if (bStart)
	{
		BedVoice->FadeIn(BedFadeSeconds, 1.0f);
	}
	return true;
}

void UAcWinterAudio::StopBed()
{
	if (BedVoice)
	{
		BedVoice->Stop();
		BedVoice->DestroyComponent();
		BedVoice = nullptr;
	}
	bBedActive = false;
}

void UAcWinterAudio::Stop()
{
	StopBed();
	Stride = FAcSnowStride();
	for (const TWeakObjectPtr<UAudioComponent>& Weak : Voices)
	{
		if (UAudioComponent* Voice = Weak.Get())
		{
			Voice->Stop();
			Voice->DestroyComponent();
		}
	}
	Voices.Reset();
}

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcWinterWindTest, "Mattekar.Audio.WinterWind",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcWinterWindTest::RunTest(const FString&)
{
	FAcWinterWindMix Mix;
	const float Calm = Mix.Level();
	Mix.AirSpeedCmPerSecond = 70.0f;
	const float Breeze = Mix.Level();
	TestTrue(TEXT("Calm nearly subsides"), Calm < 0.005f && Calm < Breeze);
	Mix.AirSpeedCmPerSecond = 160.0f;
	const float Gust = Mix.Level();
	TestTrue(TEXT("Wind rises with the passing front"), Gust > Breeze * 2.0f);
	Mix.Night = 1.0f;
	TestTrue(TEXT("Night fills out the same gust"), Mix.Level() > Gust);
	Mix.Night = 0.0f;
	Mix.Precipitation = 0.6f;
	TestTrue(TEXT("Snow fills out the same gust"), Mix.Level() > Gust);
	Mix.Shelter = 1.0f;
	TestTrue(TEXT("Under an eave the wind recedes"), Mix.Level() < Breeze);
	Mix.Shelter = 0.0f;
	Mix.AirSpeedCmPerSecond = 600.0f;
	TestTrue(TEXT("Storm peaks are capped at the reduced base"), FMath::IsNearlyEqual(Mix.Level(), BedLevel));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcWinterAudioTest, "Mattekar.Audio.WinterCrunch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcWinterAudioTest::RunTest(const FString& Parameters)
{
	FAcSnowStride Stride;
	FVector Body = FVector::ZeroVector;
	constexpr float Dt = 0.02f;
	const auto Tick = [&](float SpeedCmPerSecond, bool bOnSnow)
	{
		Body.X += SpeedCmPerSecond * Dt;
		return Stride.Advance(Body, bOnSnow, Dt);
	};
	const auto CountSteps = [&](float SpeedCmPerSecond, bool bOnSnow, float Seconds)
	{
		int32 Steps = 0;
		for (float Time = 0.0f; Time < Seconds; Time += Dt)
		{
			Steps += Tick(SpeedCmPerSecond, bOnSnow) ? 1 : 0;
		}
		return Steps;
	};

	TestEqual(TEXT("Standing on snow is quiet"), CountSteps(0.0f, true, 2.0f), 0);
	TestEqual(TEXT("Small pose shifts are quiet"), CountSteps(20.0f, true, 2.0f), 0);
	// Leaves the smoothed pace high, as walking off a road onto snow would; the off-snow case below covers that.
	TestEqual(TEXT("Bare ground is quiet"), CountSteps(400.0f, false, 2.0f), 0);
	const int32 Walk = CountSteps(250.0f, true, 4.0f);
	const float WalkGain = Stride.GetGain();
	TestTrue(TEXT("Walking crunches at a walking pace"), Walk >= 6 && Walk <= 10);
	CountSteps(0.0f, true, 1.0f);
	const int32 Run = CountSteps(800.0f, true, 4.0f);
	TestTrue(TEXT("Running crunches faster than walking"), Run > Walk && Run <= 13);
	TestTrue(TEXT("Running is louder than walking"), Stride.GetGain() > WalkGain);
	TestEqual(TEXT("Stepping off the snow stops the crunch"), CountSteps(800.0f, false, 1.0f), 0);
	TestTrue(TEXT("Stepping back on crunches at once"), Tick(800.0f, true));

	// A teleport is not a stride: no crunch, and the next real stride starts from rest.
	Body.X += 50000.0f;
	TestFalse(TEXT("A teleport makes no crunch"), Stride.Advance(Body, true, Dt));
	TestEqual(TEXT("Standing after a teleport is quiet"), CountSteps(0.0f, true, 1.0f), 0);
	return true;
}
#endif
