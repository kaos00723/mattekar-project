#include "AcWinterAudio.h"

#include "AcBridgeLog.h"
#include "Components/AudioComponent.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif

// Dereth's noon is 0.5625. Count down at full speed around first and last light,
// a fifth as often at midday, and never at night.
static float AutumnPassRate(float DayFraction)
{
	const float Distance = FMath::Abs(DayFraction - 0.5625f);
	return (0.2f + 0.8f * FMath::SmoothStep(0.14f, 0.25f, Distance)) *
		(1.0f - FMath::SmoothStep(0.30f, 0.34f, Distance));
}

void UAcWinterAudio::StopGeese()
{
	if (UAudioComponent* Voice = GeeseVoice.Get())
	{
		Voice->Stop();
	}
	GeeseVoice.Reset();
	// Keep the interval across doors, season changes and teleports.
}

void UAcWinterAudio::UpdateGeese(float Weight, float DayFraction, float DeltaSeconds,
	TFunctionRef<bool(bool)> CanPass, FSpawn Spawn)
{
	const float Rate = AutumnPassRate(DayFraction);
	if (Weight <= 0.0f || Rate <= 0.0f)
	{
		StopGeese();
		return;
	}
	ConsumeBank();
	if (!Geese)
	{
		return;
	}
	// About -62 dBFS in the default mix, behind the sound of the river.
	const float Gain = 0.27f * Weight;
	if (UAudioComponent* Voice = GeeseVoice.Get(); Voice && Voice->IsPlaying())
	{
		if (CanPass(false))
		{
			Voice->SetVolumeMultiplier(Gain);
		}
		else
		{
			StopGeese();
		}
		return;
	}
	if (SecondsUntilGeese < 0.0f)
	{
		SecondsUntilGeese = FMath::FRandRange(35.0f, 80.0f);
	}
	SecondsUntilGeese -= DeltaSeconds * Rate;
	if (SecondsUntilGeese > 0.0f)
	{
		return;
	}
	if (!CanPass(true))
	{
		SecondsUntilGeese = FMath::FRandRange(10.0f, 25.0f);
		return;
	}
	SecondsUntilGeese = FMath::FRandRange(180.0f, 360.0f);
	GeeseVoice = Spawn(*Geese, Gain);
	UE_LOG(LogAcAudio, Verbose, TEXT("[audio] Autumn geese gain=%.4f playing=%d"), Gain, GeeseVoice.IsValid());
}

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcAutumnGeeseTest, "Mattekar.Audio.Autumn.Geese",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcAutumnGeeseTest::RunTest(const FString&)
{
	UAcWinterAudio* Audio = NewObject<UAcWinterAudio>();
	Audio->Geese = NewObject<UAcRuntimeSoundWave>(Audio);
	int32 Probes = 0;
	int32 Starts = 0;
	float Gain = 0.0f;
	bool bOpen = false;
	const auto Tick = [&](float Weight, float Day, float Seconds)
	{
		Audio->UpdateGeese(Weight, Day, Seconds, [&](bool) { ++Probes; return bOpen; },
			[&](USoundWave&, float Volume) -> UAudioComponent*
			{
				++Starts;
				Gain = Volume;
				return nullptr;
			});
	};
	Tick(0.0f, 0.27f, 500.0f);
	Tick(1.0f, 0.0f, 500.0f);
	Tick(1.0f, -1.0f, 500.0f);
	Tick(1.0f, 0.5625f, 90.0f);
	TestEqual(TEXT("No habitat probes at night, in Default or before a pass is due"), Probes, 0);
	Tick(1.0f, 0.27f, 81.0f);
	TestEqual(TEXT("Unsuitable terrain skips the pass"), Starts, 0);
	TestEqual(TEXT("One habitat check"), Probes, 1);
	bOpen = true;
	Tick(0.5f, 0.85f, 26.0f);
	TestEqual(TEXT("Single dusk pass"), Starts, 1);
	const float HalfGain = Gain;
	Audio->Stop();
	Tick(1.0f, 0.27f, 179.0f);
	TestEqual(TEXT("Re-entering the world preserves the quiet interval"), Starts, 1);
	Tick(1.0f, 0.27f, 182.0f);
	TestEqual(TEXT("A later dawn pass"), Starts, 2);
	TestTrue(TEXT("Calls scale with the season"), Gain > 0.0f && FMath::IsNearlyEqual(HalfGain * 2.0f, Gain));
	return true;
}
#endif
