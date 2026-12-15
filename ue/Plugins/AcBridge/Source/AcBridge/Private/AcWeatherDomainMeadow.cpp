#include "AcWeatherDomain.h"

#include "AcBridgeSubsystem.h"
#include "AcFrameContext.h"
#include "AcSeasonDomain.h"
#include "AcWorldStreamer.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/PointLightComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Math/RandomStream.h"
#include "MattekarPlayerSettings.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "Util/AcFrameMath.h"
#include "ac_bridge_protocol.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif

static TAutoConsoleVariable<int32> CVarGrassLights(TEXT("ac.Seasons.GrassLights"), 1,
	TEXT("Enable meadow fireflies and crickets on clear Default nights."));

static float MeadowNight(float Phase, float Cloud, float Wind)
{
	// Dusk and dawn straddle the wrap in the client's day fraction.
	const float Night = FMath::SmoothStep(0.91f, 0.96f, Phase) + 1.0f - FMath::SmoothStep(0.19f, 0.25f, Phase);
	return Night * (1.0f - FMath::SmoothStep(0.18f, 0.46f, Cloud)) *
		(1.0f - FMath::SmoothStep(0.24f, 0.56f, Wind));
}

static bool IsMeadowFooting(EAcTerrainFootingV1 Footing, EAcTerrainClimate Climate, uint16 Word, float TownWear)
{
	return Climate == EAcTerrainClimate::None && (Word & 3u) == 0 && TownWear < 0.2f &&
		(Footing == EAcTerrainFootingV1::Grass || Footing == EAcTerrainFootingV1::Forest);
}

static bool IsMeadow(const UAcWorldStreamer& Terrain, const UAcAssetLibrary& Assets,
	uint32 Block, const FVector& Local)
{
	uint16 Word = 0;
	if (Terrain.UsesDatOutdoors(Block) || Terrain.IsWinterClimateProtected(Block) ||
		!Terrain.SampleTerrainWord(Block, Local, Word))
	{
		return false;
	}
	const uint8 Type = static_cast<uint8>((Word >> 2) & 31u);
	return IsMeadowFooting(Assets.FindTerrainFooting(Type), Assets.FindTerrainClimate(Type), Word,
		Terrain.SampleTownWear(Block, Local.X * AcUtil::AcToUe, Local.Y * AcUtil::AcToUe));
}

void UAcWeatherDomain::ClearFireflies()
{
	for (const FAcFireflyPulse& Pulse : FireflyPulses)
	{
		if (IsValid(Pulse.Sprite))
		{
			Pulse.Sprite->DestroyComponent();
		}
		if (IsValid(Pulse.Light))
		{
			Pulse.Light->DestroyComponent();
		}
	}
	FireflyPulses.Reset();
	NextFireflyPulse = 0.0f;
	for (const auto& Entry : Fireflies)
	{
		if (IsValid(Entry.Value))
		{
			Entry.Value->DestroyComponent();
		}
	}
	Fireflies.Reset();
	FireflyScanSeconds = 0.0f;
}

void UAcWeatherDomain::UpdateMeadow(const FAcFrameContextV2& Context, bool bClear, float DeltaSeconds)
{
	MeadowActivity = 0.0f;
	const auto& Frame = Context.PresentationFrame();
	const auto& Place = Context.WorldPresentation();
	const AcSky& Sky = Context.Frame->sky;
	const UAcSeasonDomain* Season = Subsystem ? Subsystem->GetDomain<UAcSeasonDomain>() : nullptr;
	const UAcWorldStreamer* Terrain = Subsystem ? Subsystem->GetDomain<UAcWorldStreamer>() : nullptr;
	if (bClear && CVarGrassLights.GetValueOnGameThread() != 0 &&
		(Sky.flags & AC_SKY_DAY_FRACTION_VALID) != 0 && !Place.bSuppressOverworld &&
		!Place.bInEnvCell && !Place.bEnclosedInteriorKnown && Frame.bHavePlayerLandblock && Frame.bHavePlayerPose &&
		Season && Season->GetInputs().bRemasteredWorldArt && !Season->GetInputs().bOriginalView &&
		Season->GetEffectiveSeason() == EAcSeason::Default && CurrentTerrainClimate == EAcTerrainClimate::None &&
		CurrentPrecipitationIntensity <= UE_KINDA_SMALL_NUMBER &&
		ShelterAmount < 0.45f && Terrain && Assets)
	{
		const float Activity = MeadowNight(Sky.day_fraction, CurrentCloudCoverage, static_cast<float>(SurfaceWind.Size()));
		if (Activity > 0.0f && IsMeadow(*Terrain, *Assets, Frame.PlayerLandblock, Frame.PlayerAcLocalOrigin))
		{
			MeadowActivity = Activity;
		}
	}
	if (MeadowActivity <= 0.0f || !FireflySystem || !EffectsActor || !Context.World ||
		UMattekarPlayerSettings::Get()->GetReduceEnvironmentalMotion())
	{
		ClearFireflies();
		return;
	}

	NextFireflyPulse -= DeltaSeconds;
	constexpr float PulseDuration = 2.6f;
	constexpr int32 MaxPulses = 3;
	for (FAcFireflyPulse& Pulse : FireflyPulses)
	{
		// Follow the burst's age envelope, including a short plateau at peak.
		Pulse.AgeSeconds += DeltaSeconds;
		const float Age = Pulse.AgeSeconds / PulseDuration;
		const float Strength = FMath::SmoothStep(0.0f, 0.28f, Age) * (1.0f - FMath::SmoothStep(0.58f, 1.0f, Age));
		Pulse.Light->SetIntensity(112.0f * MeadowActivity * Strength);
	}
	FireflyScanSeconds -= DeltaSeconds;
	if (FireflyScanSeconds > 0.0f)
	{
		return;
	}
	FireflyScanSeconds = 0.35f;
	const UWorld& World = *Context.World;
	const APlayerController* Controller = World.GetFirstPlayerController();
	const APlayerCameraManager* Camera = Controller ? Controller->PlayerCameraManager.Get() : nullptr;
	const FVector Origin(World.OriginLocation);
	const FVector Player = Frame.PlayerUeLocation + Origin;
	const FVector Eye = Camera ? Camera->GetCameraLocation() + Origin : Player;
	const FVector Forward = Camera ? Camera->GetCameraRotation().Vector() : FVector::ForwardVector;
	// Jittered, world-fixed sites. Keep at most one cluster in each 12 m
	// square. Only the 5x5 neighbourhood is visited, even in a dense field.
	constexpr double Step = 1200.0;
	const FIntPoint Centre(FMath::FloorToInt(Player.X / Step), FMath::FloorToInt(-Player.Y / Step));
	TSet<FIntPoint> Active;
	float NearestDistance = 1800.0f;
	FIntPoint NearestCell = FIntPoint::ZeroValue;
	FVector NearestSite = FVector::ZeroVector;
	for (int32 X = Centre.X - 2; X <= Centre.X + 2; ++X)
	{
		for (int32 Y = Centre.Y - 2; Y <= Centre.Y + 2; ++Y)
		{
			const FIntPoint Cell(X, Y);
			FRandomStream Random(GetTypeHash(Cell));
			if (Random.FRand() > 0.6f || X < 0 || Y < 0)
			{
				continue;
			}
			const double East = (X + Random.FRandRange(0.2f, 0.8f)) * Step;
			const double North = (Y + Random.FRandRange(0.2f, 0.8f)) * Step;
			constexpr double BlockSize = AcUtil::AcLandblockMeters * AcUtil::AcToUe;
			const int32 BlockX = FMath::FloorToInt(East / BlockSize);
			const int32 BlockY = FMath::FloorToInt(North / BlockSize);
			if (BlockX >= AcUtil::AcExteriorLandblockCount || BlockY >= AcUtil::AcExteriorLandblockCount)
			{
				continue;
			}
			const FVector Local((East - BlockX * BlockSize) / AcUtil::AcToUe,
				(North - BlockY * BlockSize) / AcUtil::AcToUe, 0.0);
			float Height = 0.0f;
			if (!IsMeadow(*Terrain, *Assets, (BlockX << 8) | BlockY, Local) ||
				!Terrain->GetTerrainHeightAtAcCm(East, North, Height))
			{
				continue;
			}
			const FVector Site(East, -North, Height + 75.0f);
			const float Distance = static_cast<float>(FVector::Distance(Site, Eye));
			if (Distance < 320.0f || Distance >= 2600.0f || FVector::Dist2D(Site, Player) < 310.0)
			{
				continue;
			}
			Active.Add(Cell);
			if (NextFireflyPulse <= 0.0f && Distance < NearestDistance &&
				FVector::DotProduct(Site - Eye, Forward) > 0.56 * Distance &&
				!FireflyPulses.ContainsByPredicate([Cell](const FAcFireflyPulse& Pulse)
				{
					return Pulse.Cell == Cell && Pulse.AgeSeconds < PulseDuration;
				}))
			{
				NearestDistance = Distance;
				NearestSite = Site;
				NearestCell = Cell;
			}
			TObjectPtr<UNiagaraComponent>& Lights = Fireflies.FindOrAdd(Cell);
			const bool bNew = !IsValid(Lights);
			if (bNew)
			{
				Lights = NewObject<UNiagaraComponent>(EffectsActor);
				Lights->SetupAttachment(EffectsActor->GetRootComponent());
				Lights->SetAutoActivate(false);
				Lights->SetAutoDestroy(false);
				Lights->SetCanEverAffectNavigation(false);
				Lights->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				Lights->SetAsset(FireflySystem);
				Lights->SetWorldLocation(Site - Origin);
				Lights->SetWorldRotation(FVector(SurfaceWind, 0.0).Rotation());
				Lights->RegisterComponent();
				Lights->SetVariableFloat(TEXT("User.FireflyRate"), Random.FRandRange(2.2f, 3.4f));
			}
			const float Fade = FMath::SmoothStep(320.0f, 540.0f, Distance) *
				(1.0f - FMath::SmoothStep(1900.0f, 2600.0f, Distance));
			Lights->SetVariableLinearColor(TEXT("User.ContactTint"), FLinearColor(1, 1, 1, Fade * MeadowActivity));
			if (bNew)
			{
				Lights->Activate(true);
			}
		}
	}
	for (FAcFireflyPulse& Pulse : FireflyPulses)
	{
		if (Pulse.AgeSeconds < PulseDuration && !Active.Contains(Pulse.Cell))
		{
			Pulse.Light->SetIntensity(0.0f);
			Pulse.Sprite->DeactivateImmediate();
			Pulse.AgeSeconds = PulseDuration;
		}
	}
	if (FireflyPulseSystem && !NearestSite.IsZero())
	{
		FAcFireflyPulse* Slot = FireflyPulses.FindByPredicate([](const FAcFireflyPulse& Pulse)
		{
			return Pulse.AgeSeconds >= PulseDuration;
		});
		if (!Slot && FireflyPulses.Num() < MaxPulses)
		{
			Slot = &FireflyPulses.AddDefaulted_GetRef();
			Slot->Light = NewObject<UPointLightComponent>(EffectsActor);
			Slot->Light->SetupAttachment(EffectsActor->GetRootComponent());
			Slot->Light->SetMobility(EComponentMobility::Movable);
			Slot->Light->SetCastShadows(false);
			Slot->Light->SetIndirectLightingIntensity(0.0f);
			Slot->Light->SetVolumetricScatteringIntensity(0.0f);
			Slot->Light->SetIntensityUnits(ELightUnits::Candelas);
			Slot->Light->SetAttenuationRadius(150.0f);
			Slot->Light->SetLightColor(FLinearColor(1.0f, 0.74f, 0.14f));
			Slot->Light->SetIntensity(0.0f);
			Slot->Light->RegisterComponent();
			Slot->Sprite = NewObject<UNiagaraComponent>(EffectsActor);
			Slot->Sprite->SetupAttachment(Slot->Light);
			Slot->Sprite->SetAutoActivate(false);
			Slot->Sprite->SetAutoDestroy(false);
			Slot->Sprite->SetAsset(FireflyPulseSystem);
			Slot->Sprite->RegisterComponent();
		}
		if (Slot)
		{
			// Pick a point within the patch. At close range favour the far side
			// so the ground under the flash stays in the camera's field of view.
			const FVector Drift = Forward.GetSafeNormal2D() * FMath::Clamp(555.0f - NearestDistance, 0.0f, 120.0f);
			FVector Position = NearestSite + Drift +
				FVector(FMath::FRandRange(-48.0f, 48.0f), FMath::FRandRange(-48.0f, 48.0f), -20.0);
			float Ground = 0.0f;
			if (Terrain->GetTerrainHeightAtAcCm(Position.X, -Position.Y, Ground))
			{
				Position.Z = Ground + 55.0f;
			}
			Slot->Light->SetWorldLocation(Position - Origin);
			Slot->Sprite->SetVariableLinearColor(TEXT("User.ContactTint"), FLinearColor(1, 1, 1, MeadowActivity));
			Slot->Sprite->Activate(true);
			Slot->Cell = NearestCell;
			Slot->AgeSeconds = 0.0f;
			NextFireflyPulse = FMath::FRandRange(0.6f, 1.05f);
		}
	}
	for (auto It = Fireflies.CreateIterator(); It; ++It)
	{
		if (!Active.Contains(It.Key()))
		{
			It.Value()->DestroyComponent();
			It.RemoveCurrent();
		}
	}
}

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcMeadowTest, "Mattekar.Seasons.Meadow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcMeadowTest::RunTest(const FString&)
{
	TestEqual(TEXT("clear midnight"), MeadowNight(0.0f, 0.05f, 0.15f), 1.0f);
	TestEqual(TEXT("daylight"), MeadowNight(0.56f, 0.05f, 0.15f), 0.0f);
	TestEqual(TEXT("overcast"), MeadowNight(0.99f, 0.58f, 0.15f), 0.0f);
	TestEqual(TEXT("strong wind"), MeadowNight(0.99f, 0.05f, 0.8f), 0.0f);
	using Footing = EAcTerrainFootingV1;
	using Climate = EAcTerrainClimate;
	TestTrue(TEXT("forest edge"), IsMeadowFooting(Footing::Forest, Climate::None, 0, 0.0f));
	TestFalse(TEXT("road"), IsMeadowFooting(Footing::Grass, Climate::None, 1, 0.0f));
	TestFalse(TEXT("town"), IsMeadowFooting(Footing::Grass, Climate::None, 0, 0.5f));
	TestFalse(TEXT("desert"), IsMeadowFooting(Footing::Grass, Climate::Dust, 0, 0.0f));
	return true;
}
#endif
