#include "AcWinterAurora.h"

#include "AcBridgeLog.h"
#include "AcBridgeSubsystem.h"
#include "AcCore/AcDatRegionCalendar.h"
#include "AcFrameContext.h"
#include "AcLightingControllerMoonShared.h"
#include "AcRegionCalendarSource.h"
#include "AcSeasonDomain.h"
#include "AcSkyStars.h"
#include "AcWeatherDomain.h"
#include "AcWorldStreamer.h"
#include "MattekarPlayerSettings.h"
#include "Util/AcSeasonTerrainCover.h"

#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"

static TAutoConsoleVariable<int32> CVarForceAurora(TEXT("ac.Seasons.ForceAurora"), -1,
	TEXT("-1: Dereth night roll. 0: hide. 1: always win the roll. Winter, night, climate and weather still apply."));
static TAutoConsoleVariable<float> CVarAuroraStrength(TEXT("ac.Seasons.AuroraStrength"), -1.0f,
	TEXT("-1: nightly strength (normal when forced). Override with 0.45 dim, 1 normal, 1.35 high."));

static float AuroraNightStrength(double Days)
{
	// Roll at noon, so midnight and year boundaries never split a night. Finalize the
	// integer with MurmurHash3's 32-bit avalanche to decorrelate neighbouring nights.
	uint32 Hash = static_cast<uint32>(FMath::FloorToInt64(Days - 0.5));
	Hash ^= Hash >> 16;
	Hash *= 0x85ebca6bu;
	Hash ^= Hash >> 13;
	Hash *= 0xc2b2ae35u;
	Hash ^= Hash >> 16;
	if (Hash % 5 != 0)
	{
		return 0.0f;
	}
	// One in twelve displays climbs higher. The others range from dim to normal.
	const float Sample = static_cast<float>(Hash >> 8) / 16777216.0f;
	return Sample >= 11.0f / 12.0f ? 1.35f : 0.45f + 0.6f * Sample;
}

static float ResolveAuroraNight(const FAcFrameContextV2& Context)
{
	const int32 Force = CVarForceAurora.GetValueOnGameThread();
	if (Force == 0)
	{
		return 0.0f;
	}
	float Strength = 1.0f;
	if (Force < 0)
	{
		const TOptional<double> Time = AcRegionCalendarSource::ReadGameTime(Context);
		const AcCore::FRegionCalendar* Calendar = AcRegionCalendarSource::Find();
		if (!Time.IsSet() || !Calendar || !(Calendar->DayLength > 0.0f))
		{
			return 0.0f;
		}
		Strength = AuroraNightStrength((*Time + Calendar->ZeroTime) / Calendar->DayLength);
	}
	const float Override = CVarAuroraStrength.GetValueOnGameThread();
	return Strength > 0.0f && Override >= 0.0f ? FMath::Min(Override, 1.35f) : Strength;
}

static float AuroraVisibility(float NorthMeters, float HeightMeters, float Coverage, float Precipitation, float Wind)
{
	// Ordinary Winter grassland can be snow climate too. Require a northern or
	// alpine load, and fade with the weather's eased values. Dry Snow is calm.
	const float Site = FMath::SmoothStep(1.04f, AcSeasonNorthLoad, AcSeasonSiteScale(NorthMeters, HeightMeters));
	return Site * (1.0f - FMath::SmoothStep(0.12f, 0.46f, Coverage)) *
		(1.0f - FMath::SmoothStep(0.0f, 0.04f, Precipitation)) *
		(1.0f - FMath::SmoothStep(0.18f, 0.45f, Wind));
}

FAcWinterAurora FAcWinterAurora::Resolve(const FAcFrameContextV2& Context, const UAcBridgeSubsystem& Subsystem)
{
	const UAcSeasonDomain* Season = Subsystem.GetDomain<UAcSeasonDomain>();
	const float Winter = Season ? Season->GetWinterWeight() : 0.0f;
	const FAcCoherentPresentationFrameV1& Frame = Context.PresentationFrame();
	if (Winter <= 0.0f || Context.WorldPresentation().bInEnvCell || !Frame.bHavePlayerLandblock || !Frame.bHavePlayerPose)
	{
		return {};
	}
	const UAcWeatherDomain* Weather = Subsystem.GetDomain<UAcWeatherDomain>();
	const UAcWorldStreamer* Streamer = Subsystem.GetDomain<UAcWorldStreamer>();
	if (!Weather || !Weather->IsPlayerRegionSnowClimate() || !Streamer ||
		Streamer->IsWinterClimateProtected(Frame.PlayerLandblock))
	{
		return {};
	}
	const float North = static_cast<float>((Frame.PlayerLandblock & 0xff) * 192.0 + Frame.PlayerAcLocalOrigin.Y);
	const float Visibility = AuroraVisibility(North, static_cast<float>(Frame.PlayerAcLocalOrigin.Z),
		Weather->GetCloudCoverage(), FMath::Max(Weather->GetPrecipitationIntensity(), Weather->GetSnowfallRate()),
		static_cast<float>(Weather->GetSurfaceWind().Size()));
	const float Strength = Visibility > 0.0f ? ResolveAuroraNight(Context) : 0.0f;
	return { Winter * Visibility * Strength, 1.0f + FMath::Max(0.0f, Strength - 1.0f) };
}

static UProceduralMeshComponent* CreateAuroraCurtain(UWorld& World)
{
	FActorSpawnParameters Parameters{};
	Parameters.ObjectFlags |= RF_Transient;
	AActor* Rig = World.SpawnActor<AActor>(AActor::StaticClass(), Parameters);
	if (!Rig)
	{
		return nullptr;
	}
	UProceduralMeshComponent* Mesh = NewObject<UProceduralMeshComponent>(Rig, TEXT("WinterAurora"));
	Rig->SetRootComponent(Mesh);
	Mesh->SetCastShadow(false);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->bReceivesDecals = false;
	Mesh->SetTranslucentSortPriority(-1);

	// Two overlapping lengths of curtain on a cylinder facing AC north (UE -Y).
	// Fade both ends of each length. Doubling a single strip back on itself
	// would leave a hard vertical seam where it turns edge-on.
	TArray<FVector> Positions;
	TArray<FVector2D> Coordinates;
	TArray<int32> Triangles;
	constexpr int32 Segments = 96;
	for (const bool bReturn : { false, true })
	{
		for (int32 Index = 0; Index <= Segments; ++Index)
		{
			const float Along = static_cast<float>(Index) / Segments;
			const float Angle = bReturn ? 0.08f + 0.62f * Along : -0.72f + 1.07f * Along;
			const float Crest = FMath::Exp(-FMath::Square((Angle - 0.19f) / 0.145f));
			const float Hem = bReturn ? 0.122f + 0.031f * FMath::Sin(Along * 7.0f - 1.7f)
				: 0.124f + 0.035f * FMath::Sin(Angle * 6.5f + 0.4f) + 0.055f * Crest;
			const FVector Base(FMath::Sin(Angle), -FMath::Cos(Angle), Hem);
			const int32 Start = Positions.Num();
			for (const float Vertical : { -0.16f, 1.0f })
			{
				Positions.Add(Base + FVector::UpVector * (Vertical * (0.18f + 0.085f * Crest)));
				Coordinates.Emplace(Along, Vertical);
			}
			if (Index > 0)
			{
				Triangles.Append({ Start - 2, Start - 1, Start, Start, Start - 1, Start + 1 });
			}
		}
	}
	Mesh->CreateMeshSection_LinearColor(0, Positions, Triangles, TArray<FVector>(), Coordinates,
		TArray<FLinearColor>(), TArray<FProcMeshTangent>(), false);
	Mesh->RegisterComponent();
	return Mesh;
}

void UAcSkyStars::UpdateAurora(UWorld& World, const FVector& CameraLocation, float Opacity, const FAcWinterAurora& Aurora)
{
	const float Brightness = Aurora.Brightness * Opacity * Opacity;
	if (Brightness <= 0.0001f || bAuroraMaterialMissing)
	{
		if (AuroraCurtain)
		{
			AuroraCurtain->SetVisibility(false);
		}
		return;
	}
	if (!AuroraCurtain)
	{
		UMaterialInterface* Parent = LoadObject<UMaterialInterface>(nullptr,
			TEXT("/Game/Mattekar/Rendition/Sky/M_AcWinterAurora.M_AcWinterAurora"));
		if (!Parent)
		{
			bAuroraMaterialMissing = true;
			UE_LOG(LogAcLighting, Warning, TEXT("Missing M_AcWinterAurora. Run AcStarSkyAssetGen -AuroraOnly."));
			return;
		}
		AuroraCurtain = CreateAuroraCurtain(World);
		if (!AuroraCurtain)
		{
			return;
		}
		AuroraMaterial = UMaterialInstanceDynamic::Create(Parent, this);
		AuroraCurtain->SetMaterial(0, AuroraMaterial);
	}
	if (!UMattekarPlayerSettings::Get()->GetReduceEnvironmentalMotion())
	{
		AuroraSeconds += World.GetDeltaSeconds();
	}
	const float Distance = FMath::Max(1.0f, AcLightingMoon::CVarMoonSkyDistance.GetValueOnGameThread());
	AuroraMaterial->SetScalarParameterValue(TEXT("Brightness"), Brightness);
	AuroraMaterial->SetScalarParameterValue(TEXT("Drift"), AuroraSeconds);
	AuroraMaterial->SetScalarParameterValue(TEXT("SkyDistance"), Distance);
	AuroraCurtain->SetWorldTransform(FTransform(FQuat::Identity, CameraLocation,
		FVector(Distance, Distance, Distance * Aurora.Height)));
	AuroraCurtain->SetVisibility(true);
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcWinterAuroraTest, "AcBridge.Sky.WinterAurora",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcWinterAuroraTest::RunTest(const FString&)
{
	int32 Displays = 0;
	int32 Strong = 0;
	for (int32 Day = 0; Day < 1000; ++Day)
	{
		const float Evening = AuroraNightStrength(Day + 0.95);
		if (Evening != AuroraNightStrength(Day + 1.12))
		{
			AddError(TEXT("A display changed at midnight"));
			return false;
		}
		Displays += Evening > 0.0f ? 1 : 0;
		Strong += Evening > 1.0f ? 1 : 0;
	}
	TestTrue(TEXT("About a fifth of nights before weather"), Displays > 150 && Displays < 250);
	TestTrue(TEXT("Tall displays are rare"), Strong > 0 && Strong < Displays / 5);
	TestEqual(TEXT("Calm northern snow"), AuroraVisibility(AcSeasonNorthM, 20, 0.05f, 0, 0.08f), 1.0f);
	TestEqual(TEXT("Temperate snow"), AuroraVisibility(AcSeasonTemperateStartM, 20, 0, 0, 0), 0.0f);
	TestEqual(TEXT("High pass"), AuroraVisibility(AcSeasonTemperateStartM, AcSeasonAlpineHeightM, 0, 0, 0), 1.0f);
	TestEqual(TEXT("Cloudy"), AuroraVisibility(AcSeasonNorthM, 20, 0.58f, 0, 0), 0.0f);
	TestEqual(TEXT("Snowing"), AuroraVisibility(AcSeasonNorthM, 20, 0, 0.1f, 0), 0.0f);
	TestEqual(TEXT("Strong wind"), AuroraVisibility(AcSeasonNorthM, 20, 0, 0, 0.6f), 0.0f);
	return true;
}
#endif
