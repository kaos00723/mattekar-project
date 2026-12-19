#include "AcFreshwaterAudio.h"

#include "AcBridgeLog.h"
#include "AcWorldStreamer.h"
#include "AcWaterTerrainGrid.h"
#include "Async/Async.h"
#include "Components/AudioComponent.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "UObject/StrongObjectPtr.h"
#endif

namespace AcFreshwaterAudio
{
	static TAutoConsoleVariable<float> Volume(TEXT("ac.audio.FreshwaterVolume"), 1.0f,
		TEXT("Recorded river and lake ambience. Zero stops all freshwater loops."));
	static TAutoConsoleVariable<int32> Debug(TEXT("ac.audio.FreshwaterDebug"), 0,
		TEXT("Log the freshwater mix at the listener."));

	enum ELayer : int32 { River, Rapids, Lap, Count };
	static constexpr const TCHAR* Roles[Count] = { TEXT("river"), TEXT("rapids"), TEXT("lap") };
	static constexpr double Cell = 2400.0;
	static constexpr float Radius = 6400.0f;

	// One emitter per recording, even where several landblocks or river arms meet.
	// Nearby contributions steer it along the bank. The loudest one sets the
	// level so a dense group of water vertices cannot stack up into a roar.
	struct FSource
	{
		FVector WeightedPosition = FVector::ZeroVector;
		double Weight = 0.0;
		float Level = 0.0f;

		void Add(const FVector& Listener, const FVector& Point, float Strength)
		{
			const double DistanceSquared = FVector::DistSquared(Listener, Point);
			if (DistanceSquared >= Radius * Radius || Strength <= 0.0f)
			{
				return;
			}
			const float Fade = 1.0f - FMath::SmoothStep(1800.0f, Radius, static_cast<float>(FMath::Sqrt(DistanceSquared)));
			const double Contribution = FMath::Square(Strength * Fade / (1.0 + DistanceSquared / FMath::Square(1000.0)));
			WeightedPosition += Point * Contribution;
			Weight += Contribution;
			Level = FMath::Max(Level, Strength * Fade);
		}
	};

	struct FMix
	{
		FSource Layers[Count];

		void AddCurrent(const FVector& Listener, const FVector& Point, float Speed)
		{
			// The renderer's field puts banks near 0.46, flat channels up to
			// 0.72 and accelerates over drops. Keep some babble under the rush.
			const float Rush = FMath::SmoothStep(0.60f, 0.82f, Speed);
			Layers[River].Add(Listener, Point, 0.32f - 0.22f * Rush);
			Layers[Rapids].Add(Listener, Point, 0.47f * Rush);
		}
	};

	static bool ReadVertex(const UAcWorldStreamer& Terrain, int32 X, int32 Y, float& OutHeight, uint8& OutType)
	{
		return X >= 0 && Y >= 0 && X < 2048 && Y < 2048 &&
			Terrain.GetTerrainVertex(((X / 8) << 8) | (Y / 8), X % 8, Y % 8, OutHeight, OutType);
	}

	static FMix Sample(const UAcWorldStreamer& Terrain, const FVector& Listener, float Wind)
	{
		FMix Mix;
		const int32 CentreX = FMath::RoundToInt(Listener.X / Cell);
		const int32 CentreY = FMath::RoundToInt(-Listener.Y / Cell);
		const float Chop = FMath::SmoothStep(0.08f, 0.90f, Wind);
		for (int32 X = CentreX - 3; X <= CentreX + 3; ++X)
		{
			for (int32 Y = CentreY - 3; Y <= CentreY + 3; ++Y)
			{
				float Height = 0.0f;
				uint8 Type = 0;
				if (!ReadVertex(Terrain, X, Y, Height, Type))
				{
					continue;
				}
				const FVector Centre(X * Cell, -Y * Cell, Height);
				const FVector Closest(FMath::Clamp(Listener.X - Centre.X, -Cell * 0.5, Cell * 0.5),
					FMath::Clamp(Listener.Y - Centre.Y, -Cell * 0.5, Cell * 0.5), 0.0);
				if (Type == 0x10 || Type == 0x16)
				{
					Mix.AddCurrent(Listener, Centre + Closest * 0.8, Terrain.GetRiverSpeed(X, Y));
				}
				else if (Type == 0x11)
				{
					// Laps come from the bank, never a missing tile, open water
					// or a river mouth. A small pond catches less wind than a lake.
					static const FIntPoint Sides[] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
					int32 StillNeighbors = 0;
					TArray<FVector, TInlineAllocator<4>> Edges;
					for (const FIntPoint& Side : Sides)
					{
						uint8 Neighbor = 0;
						float OtherHeight = 0.0f;
						if (!ReadVertex(Terrain, X + Side.X, Y + Side.Y, OtherHeight, Neighbor))
						{
							continue;
						}
						if (Neighbor == 0x11)
						{
							++StillNeighbors;
						}
						else if (!AcWaterTerrainGrid::IsWaterTerrainType(Neighbor))
						{
							Edges.Add(Centre + FVector(Side.X ? Side.X * Cell * 0.5 : Closest.X,
								Side.Y ? -Side.Y * Cell * 0.5 : Closest.Y, 0.0));
						}
					}
					const float Strength = (0.13f + 0.37f * Chop) * (0.28f + 0.24f * StillNeighbors);
					for (const FVector& Edge : Edges)
					{
						Mix.Layers[Lap].Add(Listener, Edge, Strength);
					}
				}
			}
		}
		return Mix;
	}
}

bool UAcFreshwaterAudio::EnsureSounds()
{
	using namespace AcFreshwaterAudio;
	if (!bLoadStarted)
	{
		bLoadStarted = true;
		Pending = Async(EAsyncExecution::ThreadPool, []()
		{
			FBank Bank;
			AcPreparedSounds::Load(AcPreparedSounds::ShippedDirectory(TEXT("Freshwater")), Bank.Sounds, Bank.Error);
			return Bank;
		});
	}
	if (Pending.IsValid() && Pending.IsReady())
	{
		const FBank Bank = Pending.Consume();
		for (const TCHAR* Role : Roles)
		{
			const AcPreparedSounds::FSound* Take = Bank.Sounds.FindByPredicate(
				[Role](const AcPreparedSounds::FSound& Sound) { return Sound.Role == Role && Sound.Data.NumChannels == 1; });
			if (!Take)
			{
				UE_LOG(LogAcAudio, Warning, TEXT("[freshwater] missing mono %s, staying silent. %s"), Role, *Bank.Error);
				Sounds.Reset();
				return false;
			}
			UAcRuntimeSoundWave* Wave = NewObject<UAcRuntimeSoundWave>(this);
			Wave->InitializeFromRuntimeData(Take->Data, EAcRuntimeSoundPlayback::Loop);
			Sounds.Add(Wave);
		}
		Voices.SetNum(Count);
	}
	return Sounds.Num() == Count;
}

void UAcFreshwaterAudio::Update(UWorld& World, const UAcWorldStreamer& Terrain,
	UMaterialParameterCollection& Weather, const FVector& Listener, FSpawn Spawn)
{
	using namespace AcFreshwaterAudio;
	const float Scale = Volume.GetValueOnGameThread();
	const float Now = World.GetTimeSeconds();
	if (Scale <= 0.0f)
	{
		Stop();
		return;
	}
	if (Now >= LastUpdate && Now - LastUpdate < 0.1f)
	{
		return;
	}
	const FVector Origin(World.OriginLocation);
	const FVector Absolute = Listener + Origin;
	if (Now < LastUpdate || (LastListener && FVector::DistSquared(*LastListener, Absolute) > Radius * Radius))
	{
		Stop();
	}
	LastListener = Absolute;
	LastUpdate = Now;
	FLinearColor Wind = FLinearColor::Black;
	if (const UMaterialParameterCollectionInstance* Collection = World.GetParameterCollectionInstance(&Weather))
	{
		Collection->GetVectorParameterValue(TEXT("WaterSurfaceWind"), Wind);
	}
	const float Breeze = FVector2f(Wind.R, Wind.G).Size();
	const FMix Mix = Sample(Terrain, Absolute, Breeze);
	int32 Playing = 0;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const FSource& Source = Mix.Layers[Index];
		if (Sounds.IsEmpty() && (Source.Level <= 0.0f || !EnsureSounds()))
		{
			continue;
		}
		FVoice& Voice = Voices[Index];
		UAudioComponent* Component = Voice.Component.Get();
		const float Target = Scale * Source.Level;
		if (Target > 0.001f)
		{
			const FVector Position = Source.WeightedPosition / Source.Weight;
			if (!Component || !Component->IsPlaying())
			{
				// Keep the bus gain fixed for occlusion. AdjustVolume supplies
				// the independent fade, including when a voice wins readmission.
				Component = Spawn(*Sounds[Index], Position - Origin, 1.0f);
				if (!Component)
				{
					continue;
				}
				Voice.Component = Component;
				Voice.Position = Position;
				Voice.Gain = 0.0f;
				Component->AdjustVolume(0.0f, 0.001f);
			}
			Voice.Position = FMath::Lerp(Voice.Position, Position, 0.45);
		}
		else if (!Component)
		{
			continue;
		}
		Voice.Gain = FMath::Lerp(Voice.Gain, Target, 0.32f);
		if (Target <= 0.001f && Voice.Gain < 0.002f)
		{
			Component->Stop();
			Voice = FVoice{};
			continue;
		}
		Component->SetWorldLocation(Voice.Position - Origin);
		Component->AdjustVolume(0.11f, Voice.Gain);
		++Playing;
	}
	if (Debug.GetValueOnGameThread())
	{
		UE_LOG(LogAcAudio, Log, TEXT("[freshwater] river=%.3f rapids=%.3f lap=%.3f wind=%.2f voices=%d"),
			Mix.Layers[River].Level, Mix.Layers[Rapids].Level, Mix.Layers[Lap].Level, Breeze, Playing);
	}
}

void UAcFreshwaterAudio::Stop()
{
	for (FVoice& Voice : Voices)
	{
		if (UAudioComponent* Component = Voice.Component.Get())
		{
			Component->Stop();
		}
		Voice = FVoice{};
	}
	LastListener.Reset();
	LastUpdate = -1.0f;
}

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcFreshwaterMixTest, "Mattekar.Audio.Freshwater",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcFreshwaterMixTest::RunTest(const FString& Parameters)
{
	using namespace AcFreshwaterAudio;
	const FVector Listener(123 * 19200 + 9600, -116 * 19200, 150);
	FMix Slow;
	Slow.AddCurrent(Listener, Listener, 0.46f);
	TestTrue(TEXT("A slow bank has babble without rapids"),
		Slow.Layers[River].Level > 0.0f && Slow.Layers[Rapids].Level == 0.0f);
	FMix Fast;
	Fast.AddCurrent(Listener, Listener, 0.9f);
	TestTrue(TEXT("The rush overtakes the quieter channel sound"),
		Fast.Layers[Rapids].Level > Fast.Layers[River].Level && Fast.Layers[River].Level < Slow.Layers[River].Level);
	const float Level = Fast.Layers[Rapids].Level;
	Fast.AddCurrent(Listener, Listener + FVector(400, 0, 0), 0.9f);
	TestEqual(TEXT("Adjacent vertices cannot double the gain"), Fast.Layers[Rapids].Level, Level);

	TStrongObjectPtr<UAcWorldStreamer> Terrain(NewObject<UAcWorldStreamer>());
	Terrain->SetTerrainWorldForWaterTesting(9, 24.0f, {0.0f, 10.0f});
	TArray<uint8> Heights;
	TArray<uint8> Types;
	Heights.Init(0, 81);
	Types.Init(0x11, 81);
	const auto StreamBlock = [&](uint32 Word)
	{
		Terrain->SetTerrainRecordForWaterTesting(Word, Heights, Types);
		Terrain->SetTerrainActorForWaterTesting(Word, nullptr, 1);
	};
	StreamBlock(0x7B74);
	TestEqual(TEXT("A missing neighbour does not create a beach"), Sample(*Terrain, Listener, 1).Layers[Lap].Level, 0.0f);
	Types.Init(1, 81);
	StreamBlock(0x7B73);
	const FMix Calm = Sample(*Terrain, Listener, 0);
	const FMix Windy = Sample(*Terrain, Listener, 1);
	TestTrue(TEXT("Wind raises shore laps across a block boundary"),
		Windy.Layers[Lap].Level > Calm.Layers[Lap].Level && Calm.Layers[Lap].Level > 0.0f);
	TestEqual(TEXT("Lake bank is quiet at altitude"),
		Sample(*Terrain, Listener + FVector(0, 0, 9000), 1).Layers[Lap].Level, 0.0f);
	Types.Init(0x10, 81);
	StreamBlock(0x7B74);
	const FMix Channel = Sample(*Terrain, Listener, 1);
	TestTrue(TEXT("River near land carries current without lake waves"),
		Channel.Layers[River].Level > 0.0f && Channel.Layers[Lap].Level == 0.0f);
	Types.Init(0x13, 81);
	StreamBlock(0x7B74);
	const FMix Sea = Sample(*Terrain, Listener, 1);
	for (const FSource& Source : Sea.Layers)
	{
		TestEqual(TEXT("Sea belongs exclusively to surf"), Source.Level, 0.0f);
	}
	return true;
}
#endif
