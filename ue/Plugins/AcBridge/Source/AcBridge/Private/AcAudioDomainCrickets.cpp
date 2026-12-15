#include "AcAudioDomain.h"

#include "AcBridgeLog.h"
#include "AcRuntimeSound.h"
#include "Components/AudioComponent.h"
#include "Engine/World.h"
#include "Math/RandomStream.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif

// A few wing strokes per chirp. Each stroke rises quickly and rings down
// at a slightly falling pitch. A quieter second singer answers from the
// other side of the stereo field, leaving the centre free for game cues.
static FAcRuntimeSoundData CricketExchange(FRandomStream& Random)
{
	FAcRuntimeSoundData Sound;
	Sound.NumChannels = 2;
	Sound.SampleRate = 24000;
	Sound.FrameCount = Sound.SampleRate * 2;
	Sound.Pcm.SetNumZeroed(Sound.FrameCount * Sound.NumChannels);
	const int32 Side = Random.RandRange(0, 1);
	for (int32 Singer = 0; Singer < 2; ++Singer)
	{
		const int32 NearChannel = Side ^ Singer;
		const float Pitch = Random.FRandRange(3950.0f, 4230.0f) + 360.0f * Singer;
		const float Start = Singer == 0 ? 0.0f : Random.FRandRange(1.0f, 1.25f);
		const float Interval = Random.FRandRange(0.26f, 0.33f);
		for (int32 Chirp = 0; Chirp < 3 - Singer; ++Chirp)
		{
			const int32 Strokes = Random.RandRange(3, 5);
			const float Level = Random.FRandRange(2600.0f, 4200.0f) * (Singer == 0 ? 1.0f : 0.62f);
			for (int32 Stroke = 0; Stroke < Strokes; ++Stroke)
			{
				const float Frequency = Pitch + Random.FRandRange(-30.0f, 30.0f);
				const float Time = Start + Chirp * Interval + Stroke * 0.032f;
				const int32 First = FMath::RoundToInt(Time * Sound.SampleRate);
				const float Strength = Stroke == 0 || Stroke == Strokes - 1 ? 0.68f : 1.0f;
				for (int32 Sample = 0; Sample < 480; ++Sample)
				{
					const float T = static_cast<float>(Sample) / Sound.SampleRate;
					const float Pulse = FMath::SmoothStep(0.0f, 0.003f, T) * (1.0f - FMath::SmoothStep(0.005f, 0.02f, T));
					const float Wave = FMath::Sin(UE_TWO_PI * T * (Frequency - 2000.0f * T));
					const float Value = Level * Strength * Pulse * Wave;
					const int32 Index = (First + Sample) * 2;
					Sound.Pcm[Index + NearChannel] = static_cast<int16>(Value);
					Sound.Pcm[Index + 1 - NearChannel] = static_cast<int16>(0.55f * Value);
				}
			}
		}
	}
	return Sound;
}

void UAcAudioDomain::StopCrickets()
{
	if (UAudioComponent* Voice = CricketVoice.Get())
	{
		Voice->Stop();
	}
	CricketVoice.Reset();
}

void UAcAudioDomain::UpdateCrickets(UWorld& World, float Activity)
{
	if (Activity <= 0.0f)
	{
		StopCrickets();
		return;
	}
	const float Gain = 0.18f * Activity;
	if (UAudioComponent* Voice = CricketVoice.Get(); Voice && Voice->IsPlaying())
	{
		Voice->SetVolumeMultiplier(Gain);
		return;
	}
	CricketPauseSeconds -= World.GetDeltaSeconds();
	if (CricketPauseSeconds > 0.0f)
	{
		return;
	}
	FRandomStream Random(FMath::Rand());
	CricketPauseSeconds = Random.FRandRange(2.5f, 8.0f);
	static const FName Ambience(TEXT("Ambience"));
	if (USoundClass* Bus = GetBusClass(Ambience))
	{
		UAcRuntimeSoundWave* Wave = NewObject<UAcRuntimeSoundWave>(this);
		Wave->InitializeFromRuntimeData(CricketExchange(Random));
		UAudioComponent* Voice = nullptr;
		SpawnBusVoice(&World, Wave, Bus, Ambience, EBusVoiceMix::Flat, FVector::ZeroVector,
			0.15f, Gain, false, 0, false, 0, EAcVoiceClass::Idle, false, &Voice);
		CricketVoice = Voice;
		UE_LOG(LogAcAudio, Verbose, TEXT("[audio] Meadow crickets gain=%.4f playing=%d"), Gain, CricketVoice.IsValid());
	}
}

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcCricketTest, "Mattekar.Seasons.Crickets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcCricketTest::RunTest(const FString&)
{
	FRandomStream Random(32);
	const FAcRuntimeSoundData Sound = CricketExchange(Random);
	int32 ActiveFrames = 0;
	int32 Balance[2] = {0, 0};
	for (int32 Frame = 0; Frame < Sound.FrameCount; ++Frame)
	{
		const int32 Left = FMath::Abs(static_cast<int32>(Sound.Pcm[2 * Frame]));
		const int32 Right = FMath::Abs(static_cast<int32>(Sound.Pcm[2 * Frame + 1]));
		Balance[Frame < Sound.SampleRate ? 0 : 1] += Left - Right;
		ActiveFrames += Left + Right > 0 ? 1 : 0;
	}
	TestTrue(TEXT("the answer switches sides"), (Balance[0] > 0 && Balance[1] < 0) || (Balance[0] < 0 && Balance[1] > 0));
	TestTrue(TEXT("most of the exchange is quiet"), ActiveFrames < Sound.FrameCount / 4);
	return true;
}
#endif
