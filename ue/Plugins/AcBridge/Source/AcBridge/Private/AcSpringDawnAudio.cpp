#include "AcSpringDawnAudio.h"

#include "AcAssetLibrary.h"
#include "AcBridgeLog.h"
#include "AcFrameContext.h"
#include "AcSeasonDomain.h"
#include "AcWeatherDomain.h"
#include "AcWorldStreamer.h"
#include "Async/Async.h"
#include "AudioDevice.h"
#include "Components/AudioComponent.h"
#include "Engine/World.h"
#include "Sound/SoundClass.h"
#include "Util/AcSpringAridity.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif

static float SpringDawnGain(float DayFraction, float Spring, float Shelter, float Rain)
{
	// Published Dereth sky clock (dawn 0.27, midday 0.5625). Sun height also matches dusk.
	const float Dawn = FMath::SmoothStep(0.25f, 0.28f, DayFraction) *
		(1.0f - FMath::SmoothStep(0.32f, 0.40f, DayFraction));
	// About -63 dBFS per exchange through the default Ambience mix, just under open-country ambience.
	return 0.15f * Dawn * Spring * (1.0f - FMath::Clamp(Shelter, 0.0f, 1.0f)) *
		(1.0f - FMath::Clamp(Rain, 0.0f, 1.0f));
}

void UAcSpringDawnAudio::LoadPhrases()
{
	if (!bRequested)
	{
		bRequested = true;
		Pending = Async(EAsyncExecution::ThreadPool, []()
		{
			TArray<AcPreparedSounds::FSound> Sounds;
			FString Error;
			if (!AcPreparedSounds::Load(AcPreparedSounds::ShippedDirectory(TEXT("Spring")), Sounds, Error))
			{
				UE_LOG(LogAcAudio, Warning, TEXT("[audio] Spring dawn: %s"), *Error);
				Sounds.Reset();
			}
			return Sounds;
		});
	}
	if (Pending.IsValid() && Pending.IsReady())
	{
		TArray<AcPreparedSounds::FSound> Sounds = Pending.Consume();
		for (AcPreparedSounds::FSound& Sound : Sounds)
		{
			if (Sound.Role == TEXT("dawn"))
			{
				UAcRuntimeSoundWave* Wave = NewObject<UAcRuntimeSoundWave>(this);
				Wave->InitializeFromRuntimeData(MoveTemp(Sound.Data));
				Phrases.Add(Wave);
			}
		}
	}
}

void UAcSpringDawnAudio::Update(const FAcFrameContextV2& Context, USoundClass* Bus, const UAcSeasonDomain* Season,
	const UAcWeatherDomain* Weather, const UAcWorldStreamer* Streamer, const UAcAssetLibrary* Assets)
{
	const auto& Frame = Context.PresentationFrame();
	if (!Season || Season->GetSpringWeight() <= 0.0f || !Context.Frame || !Context.World || !Bus ||
		!Weather || !Assets || !Streamer || !Frame.bHavePlayerLandblock || !Frame.bHavePlayerPose ||
		Context.WorldPresentation().bInEnvCell || !(Context.Frame->sky.flags & AC_SKY_DAY_FRACTION_VALID))
	{
		Stop();
		return;
	}
	const float Gain = SpringDawnGain(Context.Frame->sky.day_fraction, Season->GetSpringWeight(),
		Weather->GetShelterAmount(), Weather->GetSurfaceRainIntensity());
	uint16 Word = 0;
	if (Gain <= 0.0001f || Streamer->IsWinterClimateProtected(Frame.PlayerLandblock) ||
		!Streamer->SampleTerrainWord(Frame.PlayerLandblock, Frame.PlayerAcLocalOrigin, Word))
	{
		Stop();
		return;
	}
	const uint8 Type = static_cast<uint8>((Word >> 2) & 0x1Fu);
	if (Assets->FindTerrainClimate(Type) != EAcTerrainClimate::None || AcSpringAridity::IsAridType(Type))
	{
		Stop();
		return;
	}

	LoadPhrases();
	if (Voice && Voice->GetWorld() != Context.World)
	{
		Stop();
	}
	if (Voice && Voice->IsPlaying())
	{
		Voice->SetVolumeMultiplier(Gain);
		return;
	}
	PauseSeconds -= Context.World->GetDeltaSeconds();
	if (PauseSeconds > 0.0f || Phrases.IsEmpty())
	{
		return;
	}
	PauseSeconds = FMath::FRandRange(2.0f, 7.0f);
	const int32 Count = Phrases.Num();
	LastPhrase = LastPhrase == INDEX_NONE || Count == 1 ? FMath::RandHelper(Count) :
		(LastPhrase + FMath::RandRange(1, Count - 1)) % Count;
	if (!Voice)
	{
		FAudioDevice::FCreateComponentParams Params(Context.World);
		Params.bAutoDestroy = false;
		Voice = FAudioDevice::CreateComponent(Phrases[LastPhrase], Params);
		if (!Voice)
		{
			return;
		}
		Voice->SoundClassOverride = Bus;
		Voice->bAllowSpatialization = false;
	}
	Voice->SetSound(Phrases[LastPhrase]);
	Voice->SetVolumeMultiplier(Gain);
	Voice->Play();
	UE_LOG(LogAcAudio, Verbose, TEXT("[audio] Spring dawn phrase %d gain %.5f"), LastPhrase + 1, Gain);
}

void UAcSpringDawnAudio::Stop()
{
	if (Voice)
	{
		Voice->Stop();
		Voice->DestroyComponent();
		Voice = nullptr;
	}
	PauseSeconds = 0.8f;
}

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSpringDawnTest, "Mattekar.Seasons.SpringDawn",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSpringDawnTest::RunTest(const FString&)
{
	const float Open = SpringDawnGain(0.30f, 1, 0, 0);
	TestTrue(TEXT("Dawn sings in open country"), Open > 0 && SpringDawnGain(0.27f, 1, 0, 0) > 0);
	TestTrue(TEXT("Shelter, rain and easing each soften it"),
		FMath::IsNearlyEqual(SpringDawnGain(0.30f, 0.5f, 0.5f, 0.5f), Open / 8));
	TestEqual(TEXT("Default is silent"), SpringDawnGain(0.30f, 0, 0, 0), 0.0f);
	TestEqual(TEXT("Full shelter is silent"), SpringDawnGain(0.30f, 1, 1, 0), 0.0f);
	for (float Phase : {0.0625f, 0.215f, 0.40f, 0.5625f, 0.88f})
	{
		TestEqual(TEXT("No calls outside dawn"), SpringDawnGain(Phase, 1, 0, 0), 0.0f);
	}
	return true;
}
#endif
