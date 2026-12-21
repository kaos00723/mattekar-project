#include "AcWeatherSoundBank.h"

#include "AcPreparedSounds.h"
#include "Math/UnrealMathUtility.h"
#include "Util/AcWeatherMath.h" // Mix32, the strike hash the weather domain already uses

TSharedPtr<const FAcWeatherSoundBank, ESPMode::ThreadSafe> FAcWeatherSoundBank::LoadShipped(FString& OutError)
{
	return Load(AcPreparedSounds::ShippedDirectory(TEXT("Weather")), OutError);
}

TSharedPtr<const FAcWeatherSoundBank, ESPMode::ThreadSafe> FAcWeatherSoundBank::Load(const FString& Directory,
	FString& OutError)
{
	TArray<AcPreparedSounds::FSound> Sounds;
	if (!AcPreparedSounds::Load(Directory, Sounds, OutError))
	{
		OutError = TEXT("weather: ") + OutError;
		return nullptr;
	}
	TSharedRef<FAcWeatherSoundBank, ESPMode::ThreadSafe> Bank = MakeShared<FAcWeatherSoundBank, ESPMode::ThreadSafe>();
	int32 RainCount = 0;
	for (AcPreparedSounds::FSound& Sound : Sounds)
	{
		if (Sound.Role == TEXT("rain"))
		{
			Bank->Rain = MoveTemp(Sound.Data);
			++RainCount;
		}
		else if (Sound.Role == TEXT("thunder_close"))
		{
			Bank->ThunderClose.Add(MoveTemp(Sound.Data));
		}
		else if (Sound.Role == TEXT("thunder_near"))
		{
			Bank->ThunderNear.Add(MoveTemp(Sound.Data));
		}
		else if (Sound.Role == TEXT("thunder_far"))
		{
			Bank->ThunderFar.Add(MoveTemp(Sound.Data));
		}
		else
		{
			OutError = FString::Printf(TEXT("unknown weather sound role: %s"), *Sound.Role);
			return nullptr;
		}
	}
	if (RainCount != 1 || (Bank->ThunderClose.IsEmpty() && Bank->ThunderNear.IsEmpty() && Bank->ThunderFar.IsEmpty()))
	{
		OutError = TEXT("weather sound manifest needs exactly one rain bed and at least one thunder take");
		return nullptr;
	}
	return Bank;
}

namespace AcWeatherAudio
{
	// The authored bolt range (AcWeatherMath::LightningDistanceMeters).
	static constexpr float NearestBoltMeters = 300.0f;
	static constexpr float FarthestBoltMeters = 1400.0f;

	static float DistanceAlpha(float DistanceMeters)
	{
		return FMath::Clamp((DistanceMeters - NearestBoltMeters) / (FarthestBoltMeters - NearestBoltMeters),
			0.0f, 1.0f);
	}

	EAcThunderRange ClassifyThunder(float DistanceMeters)
	{
		if (DistanceMeters < CloseThunderMaxMeters)
		{
			return EAcThunderRange::Close;
		}
		return DistanceMeters < NearThunderMaxMeters ? EAcThunderRange::Near : EAcThunderRange::Far;
	}

	int32 PickThunderTake(uint32 Epoch, uint32 Seq, int32 CloseCount, int32 NearCount, int32 FarCount,
		EAcThunderRange Range, float DistanceMeters, EAcThunderRange& OutRange)
	{
		auto CountFor = [&](EAcThunderRange Tier) -> int32
		{
			if (Tier == EAcThunderRange::Close) { return CloseCount; }
			return Tier == EAcThunderRange::Near ? NearCount : FarCount;
		};
		static constexpr EAcThunderRange Fallbacks[3][3] = {
			{ EAcThunderRange::Close, EAcThunderRange::Near,  EAcThunderRange::Far  },
			{ EAcThunderRange::Near,  EAcThunderRange::Far,   EAcThunderRange::Close },
			{ EAcThunderRange::Far,   EAcThunderRange::Near,  EAcThunderRange::Close },
		};
		const int32 Row = Range == EAcThunderRange::Close ? 0 : (Range == EAcThunderRange::Near ? 1 : 2);
		int32 Count = 0;
		OutRange = Range;
		for (int32 i = 0; i < 3; ++i)
		{
			if (CountFor(Fallbacks[Row][i]) > 0)
			{
				OutRange = Fallbacks[Row][i];
				Count = CountFor(OutRange);
				break;
			}
		}
		if (Count <= 0)
		{
			return INDEX_NONE;
		}
		const uint32 Hash = AcWeatherMath::Mix32(Epoch ^ (Seq * 0x9e3779b9u) ^ 0x54484e44u);
		if (OutRange == EAcThunderRange::Close && Count > 1)
		{
			// Reserve takes beyond index 0 (the ultra-powerful overhead blast) for rare ultra-close bolts.
			if (DistanceMeters >= RareCloseMaxMeters)
			{
				return 0;
			}
			return 1 + static_cast<int32>(Hash % static_cast<uint32>(Count - 1));
		}
		return static_cast<int32>(Hash % static_cast<uint32>(Count));
	}

	static float LogLerp(float From, float To, float Alpha)
	{
		return FMath::Exp(FMath::Lerp(FMath::Loge(From), FMath::Loge(To), Alpha));
	}

	FAcThunderVoice ShapeThunder(uint32 Epoch, uint32 Seq, float DistanceMeters, float Exposure, bool bReduced,
		bool bIntracloud)
	{
		FAcThunderVoice Voice{};
		const float Alpha = DistanceAlpha(DistanceMeters);
		const float Draw = static_cast<float>(AcWeatherMath::Mix32(Epoch ^ (Seq * 0x9e3779b9u) ^ 0x4c4f5544u)
			& 0x00ffffffu) / static_cast<float>(0x01000000u);
		const float PitchRoll = static_cast<float>(AcWeatherMath::Mix32(Epoch ^ (Seq * 0x85ebca6bu) ^ 0x50495443u)
			& 0x00ffffffu) / static_cast<float>(0x01000000u);

		float AirHz = 0.0f;
		if (bIntracloud)
		{
			// High intracloud spider sheets stay warm rolling sky rumbles clearly audible above rain;
			// only the farthest horizon sheets occasionally flash silently.
			if (Alpha > 0.85f && Draw < 0.20f)
			{
				return Voice;
			}
			Voice.Range = EAcThunderRange::Far;
			Voice.Volume = FMath::Lerp(0.84f, 0.54f, Alpha);
			AirHz = LogLerp(5200.0f, 2200.0f, Alpha);
			Voice.Pitch = FMath::Lerp(0.88f, 1.00f, PitchRoll);
		}
		else
		{
			// Cloud-to-ground strikes always carry audible thunder matched to visual distance across
			// three tiers: explosive close cracks, everyday mid-distance strikes, and distant rumbles.
			Voice.Range = ClassifyThunder(DistanceMeters);
			if (Voice.Range == EAcThunderRange::Close)
			{
				const float CloseAlpha = FMath::Clamp(
					(DistanceMeters - NearestBoltMeters) / FMath::Max(1.0f, CloseThunderMaxMeters - NearestBoltMeters),
					0.0f, 1.0f);
				Voice.Volume = FMath::Lerp(1.20f, 1.02f, CloseAlpha);
				AirHz = LogLerp(19000.0f, 14000.0f, CloseAlpha);
				Voice.Pitch = FMath::Lerp(0.95f, 1.04f, PitchRoll);
			}
			else if (Voice.Range == EAcThunderRange::Near)
			{
				const float NearAlpha = FMath::Clamp(
					(DistanceMeters - CloseThunderMaxMeters) / FMath::Max(1.0f, NearThunderMaxMeters - CloseThunderMaxMeters),
					0.0f, 1.0f);
				Voice.Volume = FMath::Lerp(0.98f, 0.80f, NearAlpha);
				AirHz = LogLerp(12500.0f, 6800.0f, NearAlpha);
				Voice.Pitch = FMath::Lerp(0.94f, 1.05f, PitchRoll);
			}
			else
			{
				const float FarAlpha = FMath::Clamp(
					(DistanceMeters - NearThunderMaxMeters) / FMath::Max(1.0f, FarthestBoltMeters - NearThunderMaxMeters),
					0.0f, 1.0f);
				Voice.Volume = FMath::Lerp(0.84f, 0.62f, FarAlpha);
				AirHz = LogLerp(5800.0f, 2600.0f, FarAlpha);
				Voice.Pitch = FMath::Lerp(0.88f, 0.99f, PitchRoll);
			}
		}
		const float Shelter = FMath::Clamp((1.0f - Exposure) / 0.82f, 0.0f, 1.0f);
		const float ShelterHz = RainLowPassHz(Shelter);
		const float Scale = (bReduced ? 0.56f : 1.0f) * Exposure;
		Voice.bAudible = true;
		Voice.Volume *= Scale;
		Voice.LowPassHz = FMath::Min(AirHz, ShelterHz);
		return Voice;
	}

	FAcRuntimeSoundData TrimThunderLeadIn(const FAcRuntimeSoundData& Source, float PeakThreshold, float MaxTrimSeconds)
	{
		if (Source.SampleRate <= 0 || Source.NumChannels <= 0 || Source.FrameCount <= 0 || Source.Pcm.IsEmpty())
		{
			return Source;
		}
		const int32 MaxTrimFrames = FMath::Min(Source.FrameCount / 4,
			FMath::Max(0, static_cast<int32>(Source.SampleRate * MaxTrimSeconds)));
		const int32 ThresholdInt = FMath::Clamp(static_cast<int32>(PeakThreshold * 32767.0f), 1, 32767);
		int32 StartFrame = 0;
		for (int32 Frame = 0; Frame < MaxTrimFrames; ++Frame)
		{
			bool bAbove = false;
			for (int32 Ch = 0; Ch < Source.NumChannels; ++Ch)
			{
				if (FMath::Abs(static_cast<int32>(Source.Pcm[Frame * Source.NumChannels + Ch])) >= ThresholdInt)
				{
					bAbove = true;
					break;
				}
			}
			if (bAbove)
			{
				StartFrame = FMath::Max(0, Frame - Source.SampleRate / 120); // keep ~8 ms pre-onset ramp
				break;
			}
		}
		if (StartFrame <= 0)
		{
			return Source;
		}

		FAcRuntimeSoundData Out;
		Out.SampleRate = Source.SampleRate;
		Out.NumChannels = Source.NumChannels;
		Out.WaveId = Source.WaveId;
		Out.FrameCount = Source.FrameCount - StartFrame;
		const int32 StartSample = StartFrame * Source.NumChannels;
		Out.Pcm.Append(Source.Pcm.GetData() + StartSample, Out.FrameCount * Out.NumChannels);

		// Smooth 8 ms fade-in at the new start so trimming never introduces a click.
		const int32 FadeFrames = FMath::Min(Out.FrameCount, FMath::Max(1, Out.SampleRate / 125));
		for (int32 Frame = 0; Frame < FadeFrames; ++Frame)
		{
			const float Gain = static_cast<float>(Frame) / static_cast<float>(FadeFrames);
			for (int32 Ch = 0; Ch < Out.NumChannels; ++Ch)
			{
				int16& Sample = Out.Pcm[Frame * Out.NumChannels + Ch];
				Sample = static_cast<int16>(FMath::RoundToInt(static_cast<float>(Sample) * Gain));
			}
		}
		return Out;
	}

	bool IsReplacedRetailWeather(uint32 SoundId, bool bOriginalView)
	{
		// The Waves the retail storm-sky PhysicsScripts play through SoundTweaked hooks (the rain sky
		// objects' PES, see weather_profiles.json source_pes_ids; dump them with
		// `datpipe probe-motion-hooks <id>`): 0x33000428/0x3300042C (and their ping-pong partners
		// 0x33000429/0x3300042D) repeat the rain sample every 2.8 s, and 0x33000453 scatters thunder
		// over a 30 s cycle. Retail DIDs are stable for the one supported client build.
		static constexpr uint32 SkyWeatherWaves[] =
		{
			0x0A00038Bu, // rain
			0x0A0004D0u, 0x0A0004D1u, 0x0A0004D2u, // thunder
		};
		if (bOriginalView)
		{
			return false;
		}
		for (const uint32 Wave : SkyWeatherWaves)
		{
			if (Wave == SoundId)
			{
				return true;
			}
		}
		return false;
	}

	float RainVolume(float RainIntensity)
	{
		// Retail rain is always the 0.95 storm profile; about 0.3 there keeps the bed under the
		// ambience and music for long sessions (listener sign-off, #2851).
		return FMath::Clamp(RainIntensity * 0.32f, 0.0f, 0.4f);
	}

	float RainLowPassHz(float Shelter)
	{
		return FMath::Lerp(1400.0f, 20000.0f, 1.0f - FMath::Clamp(Shelter, 0.0f, 1.0f));
	}
}
