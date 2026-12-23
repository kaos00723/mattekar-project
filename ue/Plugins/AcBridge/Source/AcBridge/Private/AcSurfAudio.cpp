#include "AcSurfAudio.h"

#include "AcBridgeLog.h"
#include "AcWorldStreamer.h"
#include "AcWaterTerrainGrid.h"
#include "Async/Async.h"
#include "AudioDevice.h"
#include "Components/AudioComponent.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Sound/SoundClass.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "UObject/StrongObjectPtr.h"
#endif

namespace AcSurfAudio
{
	static TAutoConsoleVariable<float> Volume(TEXT("ac.audio.SurfVolume"), 1.0f,
		TEXT("Recorded coastal surf on Ambience. Zero stops the bed and close voices."));
	static TAutoConsoleVariable<int32> Debug(TEXT("ac.audio.SurfDebug"), 0,
		TEXT("Log nearby surf events, water clock and distance to the coast."));

	static constexpr float BedRadius = 11000.0f;
	static constexpr float CloseRadius = 3300.0f;

	// AcPrecisionField.ush, evaluated only on the few nearby break lines.
	static float Hash(int32 X, int32 Y, float Seed)
	{
		const float A = FMath::Frac((X & 4095) * 0.1031f);
		const float B = FMath::Frac((Y & 4095) * 0.1031f);
		const float C = FMath::Frac(Seed * 0.1031f);
		const float D = A * (C + 31.32f) + B * (B + 31.32f) + C * (A + 31.32f);
		return FMath::Frac(((A + D) + (B + D)) * (C + D));
	}

	static float Noise(const FVector& Point, float Cell, float OffsetX, float OffsetY, float Seed)
	{
		const double X = Point.X / Cell + OffsetX;
		const double Y = Point.Y / Cell + OffsetY;
		const int32 I = FMath::FloorToInt(X);
		const int32 J = FMath::FloorToInt(Y);
		const float U = FMath::SmoothStep(0.0f, 1.0f, static_cast<float>(X - I));
		const float V = FMath::SmoothStep(0.0f, 1.0f, static_cast<float>(Y - J));
		return FMath::Lerp(FMath::Lerp(Hash(I, J, Seed), Hash(I + 1, J, Seed), U),
			FMath::Lerp(Hash(I, J + 1, Seed), Hash(I + 1, J + 1, Seed), U), V);
	}

	struct FWave
	{
		float Cycles = 0.0f;
		float Strength = 0.0f;
	};

	// AcCoastalBreaker at 12 m offshore (RestXY == BreakXY). Unwrap Age to
	// count arrivals, including the wash after the shader picks the next crest.
	static FWave Sample(const FVector& Point, float Time, float Breeze)
	{
		const float Bend = Noise(Point, 1750, Time * 0.016f, Time * 0.004f, 25) - 0.5f;
		const float Section = Noise(Point, 870, Time * -0.015f, Time * 0.019f, 27) - 0.5f;
		const float Ripple = Noise(Point, 395, Time * 0.016f, Time * -0.01f, 26) - 0.5f;
		const float U = static_cast<float>(FMath::Frac(Point.X / 18400.0));
		const float V = static_cast<float>(FMath::Frac(Point.Y / 14300.0));
		const float First = FMath::Sin(2 * PI * (U + V + FMath::Frac(Time * 0.024f)));
		const float Second = FMath::Sin(2 * PI * (U - V + FMath::Frac(Time * -0.036f)));
		const float Set = FMath::SmoothStep(-0.60f, 0.60f, First * 0.66f + Second * 0.34f);
		const float Peel = FMath::Sin(2 * PI * (9 * U + 7 * V + 0.38f * Bend + FMath::Frac(Time * 0.061f)));
		const float Impact = 12.15f + Section * 4.6f + Ripple + 1.05f * Peel + 1.2f * (Set - 0.5f);
		const float Advance = 0.96f * First + 0.62f * Second + Bend * 5.4f + Ripple * 0.66f;
		const float Breaking = FMath::SmoothStep(-0.05f, 0.86f, Set + 0.24f * Peel + 0.45f * Section);
		const float Energy = (0.82f + 0.30f * Breeze) * (0.885f + 0.33f * Section) * (0.58f + 0.52f * Set);
		return {(Time * 2.5f + Advance + Impact) / 19.5f, Energy * (0.35f + 0.65f * Breaking)};
	}

	// Newly audible sections join in phase without replaying the last event.
	static bool Crossed(float Cycles, float OffsetSeconds, int32& Last)
	{
		const int32 Cycle = FMath::FloorToInt(Cycles - OffsetSeconds / 7.8f);
		if (Cycle <= Last)
		{
			return false;
		}
		const bool bPlay = Last != MIN_int32;
		Last = Cycle;
		return bPlay;
	}

	static bool ReadVertex(const UAcWorldStreamer& Terrain, int32 X, int32 Y, uint8& OutType)
	{
		float Height = 0.0f;
		return X >= 0 && Y >= 0 && X < 2048 && Y < 2048 &&
			Terrain.GetTerrainVertex(((X / 8) << 8) | (Y / 8), X % 8, Y % 8, Height, OutType);
	}
}

void UAcSurfAudio::FindCoast(const UAcWorldStreamer& Terrain, const FVector& Listener)
{
	// A stationary listener can acquire new shoreline as terrain streams in.
	const uint64 Revision = Terrain.GetResidencyRevision();
	if (SearchCentre && SearchResidencyRevision == Revision &&
		FVector::DistSquared(*SearchCentre, Listener) <= FMath::Square(200.0))
	{
		return;
	}
	SearchResidencyRevision = Revision;

	// A sea vertex bordering land owns one section. Its halfway point to
	// land is the same 0.5 contour as CollectWaterShorelineTexels. Global
	// grid keys survive landblock handoffs and ignore water actor overlap.
	using namespace AcSurfAudio;
	TArray<FSection> Previous = MoveTemp(Sections);
	SearchCentre = Listener;
	CoastDistance = BedRadius;
	BedGain = 0.0f;
	constexpr int32 Cell = 2400;
	const int32 CentreX = FMath::RoundToInt(Listener.X / Cell);
	const int32 CentreY = FMath::RoundToInt(-Listener.Y / Cell);
	for (int32 X = CentreX - 6; X <= CentreX + 6; ++X)
	{
		for (int32 Y = CentreY - 6; Y <= CentreY + 6; ++Y)
		{
			uint8 Type = 0;
			if (!ReadVertex(Terrain, X, Y, Type) || AcWaterTerrainGrid::TerrainDerivedWaterTypeWeight(Type) <= 0.32f)
			{
				continue;
			}
			const float Exposure = Terrain.GetSeaExposure(X, Y);
			if (Exposure <= 0.0f)
			{
				continue;
			}
			static const FIntPoint Sides[] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
			for (const FIntPoint& Side : Sides)
			{
				uint8 Neighbor = 0;
				if (!ReadVertex(Terrain, X + Side.X, Y + Side.Y, Neighbor) || AcWaterTerrainGrid::IsWaterTerrainType(Neighbor))
				{
					continue;
				}
				float Height = 0.0f;
				if (!Terrain.GetWaterSurfaceHeightAtAcCm(X * Cell, Y * Cell, Height))
				{
					continue;
				}
				const FVector Break(X * Cell, -Y * Cell, Height);
				const FVector Shore = Break + FVector(Side.X, -Side.Y, 0) * (Cell * 0.5);
				const float Distance = static_cast<float>(FMath::Min(
					FVector::Distance(Listener, Break), FVector::Distance(Listener, Shore)));
				CoastDistance = FMath::Min(CoastDistance, Distance);
				const float Falloff = 1.0f - FMath::SmoothStep(800.0f, BedRadius, Distance);
				BedGain = FMath::Max(BedGain, Exposure * Falloff * Falloff);
				if (Distance < CloseRadius)
				{
					const FSection* Old = Previous.FindByPredicate([&](const FSection& Other) { return Other.Break == Break; });
					FSection& Current = Sections.Add_GetRef(FSection{Break, Shore, Exposure});
					if (Old)
					{
						Current.BreakCycle = Old->BreakCycle;
						Current.WashCycle = Old->WashCycle;
					}
				}
				break;
			}
		}
	}
	if (Debug.GetValueOnGameThread())
	{
		UE_LOG(LogAcAudio, Log, TEXT("[surf] coast=%.1fm sections=%d bed_gain=%.3f"), CoastDistance / 100, Sections.Num(), BedGain);
	}
}

bool UAcSurfAudio::EnsureSounds()
{
	if (!bLoadStarted)
	{
		bLoadStarted = true;
		Pending = Async(EAsyncExecution::ThreadPool, []()
		{
			FBank Bank;
			AcPreparedSounds::Load(AcPreparedSounds::ShippedDirectory(TEXT("Surf")), Bank.Sounds, Bank.Error);
			return Bank;
		});
	}
	if (Pending.IsValid() && Pending.IsReady())
	{
		FBank Bank = Pending.Consume();
		for (AcPreparedSounds::FSound& Sound : Bank.Sounds)
		{
			UAcRuntimeSoundWave* Wave = NewObject<UAcRuntimeSoundWave>(this);
			if (Sound.Role == TEXT("bed"))
			{
				Wave->InitializeFromRuntimeData(MoveTemp(Sound.Data), EAcRuntimeSoundPlayback::Loop);
				Bed = Wave;
				continue;
			}
			Wave->InitializeFromRuntimeData(MoveTemp(Sound.Data));
			if (Sound.Role == TEXT("break"))
			{
				Breaks.Add(Wave);
			}
			else if (Sound.Role == TEXT("lap"))
			{
				Laps.Add(Wave);
			}
			else if (Sound.Role == TEXT("wash"))
			{
				Washes.Add(Wave);
			}
		}
		if (!Bed || Breaks.IsEmpty() || Laps.IsEmpty() || Washes.IsEmpty())
		{
			UE_LOG(LogAcAudio, Warning, TEXT("[surf] incomplete surf bank, staying silent. %s"), *Bank.Error);
			Bed = nullptr;
		}
	}
	return Bed != nullptr;
}

void UAcSurfAudio::PlayTake(const TArray<TObjectPtr<UAcRuntimeSoundWave>>& Takes, int32& Last,
	const FVector& Position, float Gain, FSpawn Spawn)
{
	Voices.RemoveAll([](const TWeakObjectPtr<UAudioComponent>& Voice) { return !Voice.IsValid() || !Voice->IsPlaying(); });
	if (Voices.Num() >= 6)
	{
		return;
	}
	Last = (Last + FMath::RandRange(1, FMath::Max(1, Takes.Num() - 1))) % Takes.Num();
	if (UAudioComponent* Voice = Spawn(*Takes[Last], Position, Gain))
	{
		Voices.Add(Voice);
	}
}

void UAcSurfAudio::Update(UWorld& World, const UAcWorldStreamer& Terrain, UMaterialParameterCollection& Weather,
	USoundClass& Bus, const FVector& Listener, FSpawn Spawn)
{
	using namespace AcSurfAudio;
	// The normal follow camera sits another six metres behind the player.
	// Match the recorded takes against outdoor ambience there, with bus falloff applied.
	const float Gain = 2.25f * Volume.GetValueOnGameThread();
	if (Gain <= 0.0f)
	{
		Stop();
		return;
	}
	const float Now = World.GetTimeSeconds();
	if (Now >= LastUpdate && Now - LastUpdate < 0.05f)
	{
		return;
	}
	LastUpdate = Now;
	const FVector Origin(World.OriginLocation);
	const FVector Absolute = Listener + Origin;
	if (SearchCentre && FVector::DistSquared(*SearchCentre, Absolute) > FMath::Square(6000.0))
	{
		Stop();
	}
	FindCoast(Terrain, Absolute);
	if (CoastDistance >= BedRadius)
	{
		if (BedVoice)
		{
			BedVoice->Stop();
		}
		return;
	}
	if (!EnsureSounds())
	{
		return;
	}
	const UMaterialParameterCollectionInstance* Collection = World.GetParameterCollectionInstance(&Weather);
	float Clock = 0.0f;
	float Reduced = 0.0f;
	FLinearColor Wind = FLinearColor::Black;
	if (!Collection || !Collection->GetScalarParameterValue(TEXT("WaterWeatherClock"), Clock))
	{
		Stop();
		return;
	}
	Collection->GetScalarParameterValue(TEXT("BiomeReducedMotion"), Reduced);
	Collection->GetVectorParameterValue(TEXT("WaterSurfaceWind"), Wind);
	const float Breeze = FMath::SmoothStep(0.35f, 1.0f, FVector2f(Wind.R, Wind.G).Size());
	const float Motion = FMath::Lerp(1.0f, 0.35f, FMath::Clamp(Reduced, 0.0f, 1.0f));
	const float Time = Clock * Motion;
	if (!BedVoice)
	{
		FAudioDevice::FCreateComponentParams Params(&World);
		Params.bAutoDestroy = false;
		BedVoice = FAudioDevice::CreateComponent(Bed, Params);
		if (BedVoice)
		{
			BedVoice->SoundClassOverride = &Bus;
			BedVoice->bAllowSpatialization = false;
		}
	}
	if (BedVoice)
	{
		const float Level = Gain * (0.16f + 0.10f * Breeze) * BedGain;
		if (Level < 0.001f)
		{
			BedVoice->Stop();
		}
		else if (!BedVoice->IsPlaying())
		{
			BedVoice->FadeIn(1.5f, Level);
		}
		else
		{
			BedVoice->AdjustVolume(0.35f, Level);
		}
	}

	for (FSection& Section : Sections)
	{
		if (Time < LastClock || Time - LastClock > 1.0f)
		{
			Section.BreakCycle = Section.WashCycle = MIN_int32;
		}
		FWave Wave = Sample(Section.Break, Time, Breeze);
		// Sheltered waves choose the quiet lap recordings. Keep the same
		// phase as the visible crest and fade the whole take towards still water.
		Wave.Strength *= Section.Exposure;
		const float SectionGain = Gain * FMath::Sqrt(Section.Exposure);
		// Leave time for the recorded attack. Don't pitch the sound down
		// when Reduced Motion stretches the travel time up the beach.
		const bool bBreak = Crossed(Wave.Cycles, -0.72f * Motion, Section.BreakCycle);
		const bool bWash = Crossed(Wave.Cycles, 4.55f - 1.35f * Motion, Section.WashCycle);
		if (bBreak)
		{
			const bool bSoft = Wave.Strength < 0.39f;
			PlayTake(bSoft ? Laps : Breaks, bSoft ? LastLap : LastBreak, Section.Break - Origin,
				SectionGain * (0.25f + 0.58f * Wave.Strength), Spawn);
		}
		if (bWash)
		{
			PlayTake(Washes, LastWash, Section.Shore - Origin, SectionGain * (0.095f + 0.24f * Wave.Strength), Spawn);
		}
		if (Debug.GetValueOnGameThread() && (bBreak || bWash))
		{
			UE_LOG(LogAcAudio, Log, TEXT("[surf] t=%.2f %s x=%.0f y=%.0f strength=%.2f voices=%d bed=%d"),
				Time, bWash ? TEXT("wash") : Wave.Strength < 0.39f ? TEXT("lap") : TEXT("break"),
				Section.Break.X, Section.Break.Y, Wave.Strength, Voices.Num(), BedVoice && BedVoice->IsPlaying());
		}
	}
	LastClock = Time;
}

void UAcSurfAudio::Stop()
{
	if (BedVoice)
	{
		BedVoice->Stop();
		BedVoice->DestroyComponent();
		BedVoice = nullptr;
	}
	for (const TWeakObjectPtr<UAudioComponent>& Weak : Voices)
	{
		if (UAudioComponent* Voice = Weak.Get())
		{
			Voice->Stop();
			Voice->DestroyComponent();
		}
	}
	Voices.Reset();
	Sections.Reset();
	SearchCentre.Reset();
	LastClock = -1.0f;
}

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSurfCoastTest, "Mattekar.Audio.SurfCoast",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSurfCoastTest::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UAcWorldStreamer> Terrain(NewObject<UAcWorldStreamer>());
	TStrongObjectPtr<UAcSurfAudio> Surf(NewObject<UAcSurfAudio>());
	Terrain->SetTerrainWorldForWaterTesting(9, 24.0f, {0.0f, 10.0f});
	TArray<uint8> Heights;
	TArray<uint8> Types;
	Heights.Init(0, 81);
	Types.Init(1, 81);
	const FVector Boundary(123 * 19200 + 9600, -116 * 19200, 150);
	const auto StreamBlock = [&](uint32 Word, uint8 Water)
	{
		for (int32 Index = 0; Index < 45; ++Index)
		{
			Types[Index] = Water;
		}
		Terrain->SetTerrainRecordForWaterTesting(Word, Heights, Types);
		Terrain->SetTerrainActorForWaterTesting(Word, nullptr, 1);
	};
	const FVector Listener = Boundary + FVector(0, 250, 0);
	StreamBlock(0x7B73, 0x11);
	Surf->FindCoast(*Terrain, Listener);
	TestEqual(TEXT("Fresh water has no bed"), Surf->CoastDistance, AcSurfAudio::BedRadius);
	TestTrue(TEXT("Fresh water has no close voices"), Surf->Sections.IsEmpty());

	StreamBlock(0x7B74, 0x12);
	Surf->FindCoast(*Terrain, Listener);
	TestTrue(TEXT("A stationary listener gains surf when the sea block arrives"), Surf->CoastDistance < AcSurfAudio::BedRadius);
	TestEqual(TEXT("Only the newly resident shore plays"), Surf->Sections.Num(), 2);

	StreamBlock(0x7B73, 0x12);
	Surf->FindCoast(*Terrain, Listener);
	TestEqual(TEXT("One sea section per vertex, including the shared edge"), Surf->Sections.Num(), 3);
	for (UAcSurfAudio::FSection& Section : Surf->Sections)
	{
		Section.BreakCycle = 42;
	}
	Surf->FindCoast(*Terrain, Boundary - FVector(0, 250, 0));
	TestEqual(TEXT("Same voices across the block boundary"), Surf->Sections.Num(), 3);
	for (const UAcSurfAudio::FSection& Section : Surf->Sections)
	{
		TestEqual(TEXT("Wave phase stays with the coast"), Section.BreakCycle, 42);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSurfCycleTest, "Mattekar.Audio.SurfCycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSurfCycleTest::RunTest(const FString& Parameters)
{
	using namespace AcSurfAudio;
	int32 Break = MIN_int32;
	int32 Wash = MIN_int32;
	TestFalse(TEXT("Joining mid-set stays quiet"), Crossed(3.6f, -0.72f, Break));
	TestFalse(TEXT("No late hiss on join"), Crossed(3.6f, 3.2f, Wash));
	TestTrue(TEXT("Recorded attack starts before impact"), Crossed(3.94f, -0.72f, Break));
	TestFalse(TEXT("No repeated break at impact"), Crossed(4.01f, -0.72f, Break));
	TestFalse(TEXT("No wash at impact"), Crossed(4.01f, 3.2f, Wash));
	TestTrue(TEXT("Wash follows as the bore reaches land"), Crossed(4.43f, 3.2f, Wash));
	TestFalse(TEXT("No doubled wash"), Crossed(4.46f, 3.2f, Wash));
	const FVector Coast(2371200, -2217600, 0);
	int32 Count = 0;
	int32 Cycle = MIN_int32;
	float Minimum = 1.0f;
	float Maximum = 0.0f;
	for (int32 Tick = 0; Tick < 1560; ++Tick)
	{
		const FWave Wave = Sample(Coast, Tick * 0.05f, 0.8f);
		if (Crossed(Wave.Cycles, -0.72f, Cycle))
		{
			++Count;
			Minimum = FMath::Min(Minimum, Wave.Strength);
			Maximum = FMath::Max(Maximum, Wave.Strength);
		}
	}
	TestTrue(TEXT("About ten waves in 78 s"), Count >= 9 && Count <= 11);
	TestTrue(TEXT("Both small waves and breakers"), Minimum < 0.39f && Maximum > 0.6f);
	return true;
}
#endif
