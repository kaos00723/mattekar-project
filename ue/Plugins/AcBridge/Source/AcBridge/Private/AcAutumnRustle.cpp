#include "AcWinterAudio.h"

#include "AcBridgeLog.h"
#include "AcSpringPetalDomain.h"
#include "Components/AudioComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Util/AcWindGust.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif

namespace
{
	// A whole stand shares one voice. Let the nearest lively crown carry it.
	struct FCanopyGust
	{
		static constexpr float RangeCm = 1800.0f;
		FVector Location = FVector::ZeroVector;
		float Level = 0.0f;
		bool bStrong = false;

		void Consider(const FVector& Crown, float Distance, float WindStrength, float Speed)
		{
			// The same passing front that releases leaves. Steady air alone stays quiet.
			constexpr float Steady = AcWindGust::SteadyAirCmPerSecond;
			constexpr float Pulse = AcWindGust::GustAirCmPerSecond;
			if (Distance >= RangeCm || WindStrength <= 0.20f || Speed < WindStrength * (Steady + 0.60f * Pulse))
			{
				return;
			}
			const float Pressure = FMath::Clamp(Speed / (Steady + Pulse), 0.0f, 1.0f);
			const float Proximity = 1.0f - FMath::SmoothStep(650.0f, RangeCm, Distance);
			const float Gain = 0.05f * Pressure * Proximity;
			if (Gain > Level)
			{
				Level = Gain;
				Location = Crown;
				bStrong = WindStrength >= 0.8f && Pressure >= 0.68f;
			}
		}
	};
}

void UAcWinterAudio::StopRustle()
{
	if (UAudioComponent* Voice = RustleVoice.Get())
	{
		Voice->Stop();
		Voice->DestroyComponent();
	}
	RustleVoice.Reset();
	NextRustleSearch = 0.0;
}

void UAcWinterAudio::UpdateRustle(UWorld& World, UAcSpringPetalDomain* Trees, const AcWindGust::FState& Wind,
	const FVector& Listener, float Weight, TFunctionRef<UAudioComponent*(USoundWave&, const FVector&, float)> Spawn)
{
	const float Strength = static_cast<float>(Wind.Wind.Size());
	if (!Trees || Weight <= 0.0f || Strength <= 0.20f)
	{
		StopRustle();
		return;
	}
	if (UAudioComponent* Voice = RustleVoice.Get())
	{
		if (FVector::DistSquared(Listener, Voice->GetComponentLocation()) > FMath::Square(FCanopyGust::RangeCm))
		{
			Voice->FadeOut(0.25f, 0.0f);
			RustleVoice.Reset();
		}
	}
	const double Now = World.GetTimeSeconds();
	if (Now < NextRustleSearch || Rustles.IsEmpty())
	{
		return;
	}
	NextRustleSearch = Now + 0.20;
	const FVector Origin(World.OriginLocation);
	FCanopyGust Gust;
	Trees->VisitLeafHosts(World, Listener, [&](const UStaticMeshComponent& Tree, const FTransform& Transform, int32)
	{
		const UStaticMesh& Mesh = *Tree.GetStaticMesh();
		FBox Bounds = Mesh.GetBoundingBox();
		Bounds.Min += Mesh.GetNegativeBoundsExtension();
		Bounds.Max -= Mesh.GetPositiveBoundsExtension();
		// Place the source among the low branches on the listener's side. A
		// source on the trunk can be muffled by its own tree's collision.
		const FVector Extent = Bounds.GetExtent();
		const FVector Centre = Bounds.GetCenter() + FVector::UpVector * (0.12 * Extent.Z);
		FVector Offset = Transform.InverseTransformPosition(Listener) - Centre;
		Offset.Z = 0.0;
		Offset = Offset.GetClampedToMaxSize(0.65 * FMath::Min(Extent.X, Extent.Y));
		const FVector Crown = Transform.TransformPosition(Centre + Offset);
		const float Distance = static_cast<float>(FVector::Dist(Crown, Listener));
		if (Distance < FCanopyGust::RangeCm)
		{
			// Wind phase is sampled at the tree root, as in the falling-leaf simulation.
			const FVector2D Root(Origin + Transform.GetLocation());
			const float Speed = static_cast<float>(AcWindGust::AirVelocity(Wind, Root, Now).Size());
			Gust.Consider(Crown, Distance, Strength, Speed);
		}
	});
	if (Gust.Level <= 0.0f)
	{
		return;
	}

	const bool bStrong = Gust.bStrong && !StrongRustles.IsEmpty();
	const TArray<TObjectPtr<UAcRuntimeSoundWave>>& Takes = bStrong ? StrongRustles : Rustles;
	int32& Last = bStrong ? LastStrongRustle : LastRustle;
	Last = Last == INDEX_NONE ? FMath::RandHelper(Takes.Num()) :
		(Last + FMath::RandRange(1, FMath::Max(1, Takes.Num() - 1))) % Takes.Num();
	RustleVoice = Spawn(*Takes[Last], Gust.Location, Weight * Gust.Level);
	NextRustleSearch = Now + 8.0;
	UE_LOG(LogAcAudio, Verbose, TEXT("[audio] Autumn canopy strong=%d wind=%.2f gain=%.4f playing=%d"),
		bStrong, Strength, Weight * Gust.Level, RustleVoice.IsValid());
}

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcAutumnCanopyTest, "Mattekar.Audio.Autumn.Canopy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcAutumnCanopyTest::RunTest(const FString&)
{
	FCanopyGust Gust;
	const FVector Near(100.0, 0.0, 300.0);
	Gust.Consider(Near, 320.0f, 0.9f, 180.0f);
	Gust.Consider(FVector(2500.0, 0.0, 500.0), 2550.0f, 1.0f, 500.0f);
	TestEqual(TEXT("Steady air and distant crowns are silent"), Gust.Level, 0.0f);
	Gust.Consider(Near, 320.0f, 0.35f, 155.0f);
	const float Ordinary = Gust.Level;
	TestTrue(TEXT("Soft passage for an ordinary crest"), Ordinary > 0.0f && !Gust.bStrong);
	Gust.Consider(FVector(1600.0, 0.0, 0.0), 1600.0f, 0.35f, 170.0f);
	TestTrue(TEXT("The nearer crown keeps the voice"), Gust.Location == Near);
	Gust.Consider(Near, 320.0f, 0.75f, 370.0f);
	TestTrue(TEXT("A lively front alone cannot select a storm take"), !Gust.bStrong && Gust.Level > Ordinary);
	Gust.Consider(Near, 320.0f, 0.95f, 460.0f);
	TestTrue(TEXT("High wind can approach the full preview"), Gust.bStrong && Gust.Level > 2.5f * Ordinary);
	return true;
}
#endif
