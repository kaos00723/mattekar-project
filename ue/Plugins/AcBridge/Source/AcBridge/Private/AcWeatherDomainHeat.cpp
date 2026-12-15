#include "AcWeatherDomain.h"

#include "AcBridgeSubsystem.h"
#include "AcFrameContext.h"
#include "AcObjectMirror.h"
#include "AcSeasonDomain.h"
#include "AcWorldStreamer.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "MattekarPlayerSettings.h"
#include "ProceduralMeshComponent.h"
#include "Util/AcClimateWeather.h"
#include "Util/AcFrameMath.h"
#include "Util/AcSpringAridity.h"
#include "ac_bridge_protocol.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif

static TAutoConsoleVariable<int32> CVarDesertHeat(TEXT("ac.Seasons.DesertHeat"), 1,
	TEXT("Refract distant air over sunlit desert sand at midday."));

static float DesertHeatStrength(float Phase, float Cloud, float Dust)
{
	const float Noon = FMath::SmoothStep(0.40f, 0.51f, Phase) * (1.0f - FMath::SmoothStep(0.62f, 0.74f, Phase));
	return Noon * (1.0f - FMath::SmoothStep(0.20f, 0.48f, Cloud)) * (1.0f - FMath::SmoothStep(0.35f, 0.80f, Dust));
}

static bool IsHotGround(uint16 Word, float Aridity, bool bDesertBasin)
{
	// Dust precipitation is keyed to yellow sand alone. Use the shared
	// desert field to include rock-strewn sand and the arid slopes of
	// Samsur, without giving every grey beach a mirage.
	const uint8 Type = static_cast<uint8>((Word >> 2) & 31u);
	// Heat persists across paths and patchy scrub between dunes in the
	// desert core. At the edge it needs actual sand or sedimentary rock.
	return (Type == 9 && Aridity >= 0.9f) ||
		(AcSpringAridity::IsAridType(Type) && (bDesertBasin || Aridity >= 0.5f));
}

// A player on the grass at an oasis can see heat rise over the surrounding sand.
static bool IsHeatSite(const UAcWorldStreamer& Terrain, double East, double North)
{
	constexpr double BlockSize = AcUtil::AcLandblockMeters * AcUtil::AcToUe;
	const int32 X = FMath::FloorToInt(East / BlockSize);
	const int32 Y = FMath::FloorToInt(North / BlockSize);
	if (X < 0 || Y < 0 || X >= AcUtil::AcExteriorLandblockCount || Y >= AcUtil::AcExteriorLandblockCount)
	{
		return false;
	}
	const uint32 Block = (X << 8) | Y;
	const FVector Local((East - X * BlockSize) / AcUtil::AcToUe, (North - Y * BlockSize) / AcUtil::AcToUe, 0.0);
	uint16 Word = 0;
	if (Terrain.UsesDatOutdoors(Block) || !Terrain.SampleTerrainWord(Block, Local, Word))
	{
		return false;
	}
	return IsHotGround(Word, Terrain.SampleSpringAridity(East / AcUtil::AcToUe, North / AcUtil::AcToUe),
		AcClimateWeather::IsDesertWeatherArea(Block));
}

// Depth testing protects the foreground. A character *behind* hot air
// could still be refracted, so also mask the sightline to its bounds.
// A direction scaled by the secant of the cone angle fits one RGB vector.
static bool SetHeatSightlines(UMaterialInstanceDynamic& Material, const FAcFrameContextV2& Context,
	const UAcObjectMirror* Mirror)
{
	const APlayerController* Controller = Context.World->GetFirstPlayerController();
	const APlayerCameraManager* Camera = Controller ? Controller->PlayerCameraManager.Get() : nullptr;
	if (!Camera || !Mirror)
	{
		return false;
	}
	const FVector Eye = Camera->GetCameraLocation();
	const FVector Forward = Camera->GetCameraRotation().Vector();
	static const FName Masks[] = {
		TEXT("Sight0"), TEXT("Sight1"), TEXT("Sight2"), TEXT("Sight3"),
		TEXT("Sight4"), TEXT("Sight5"), TEXT("Sight6"), TEXT("Sight7"),
		TEXT("Sight8"), TEXT("Sight9"), TEXT("Sight10"), TEXT("Sight11")
	};
	int32 Count = 0;
	for (const FAcAnimatedObjectPresentationFrameV1& Published : Context.PresentationFrame().Objects)
	{
		const AcObject& Object = Published.Object;
		if ((Object.flags & (AC_OBJ_IS_PLAYER | AC_OBJ_IS_CREATURE)) == 0 || !Object.cell_id)
		{
			continue;
		}
		const AActor* Actor = Mirror->FindMirroredActor(Object.object_id);
		if (!Actor || Actor->IsHidden())
		{
			continue;
		}
		const FVector Delta = Actor->GetActorLocation() - Eye;
		if (Delta.SizeSquared() < FMath::Square(1700.0) || FVector::DotProduct(Delta, Forward) < 0.0)
		{
			continue;
		}
		FVector Centre = FVector::ZeroVector;
		FVector Extent = FVector::ZeroVector;
		Actor->GetActorBounds(false, Centre, Extent);
		const FVector ToEye = Eye - Centre;
		const double Radius = FMath::Max(150.0, Extent.Size()) + 65.0;
		if (FMath::Abs(ToEye.Z) > ToEye.Size() * 0.24 + Radius)
		{
			continue;
		}
		// Prefer undistorted scenery to missing a character in a crowd.
		if (Count == UE_ARRAY_COUNT(Masks) || ToEye.SizeSquared() <= Radius * Radius)
		{
			return false;
		}
		const FVector Cone = ToEye / FMath::Sqrt(ToEye.SizeSquared() - Radius * Radius);
		Material.SetVectorParameterValue(Masks[Count++], FLinearColor(Cone.X, Cone.Y, Cone.Z));
	}
	while (Count < UE_ARRAY_COUNT(Masks))
	{
		Material.SetVectorParameterValue(Masks[Count++], FLinearColor::Black);
	}
	return true;
}

void UAcWeatherDomain::ResetDesertHeat()
{
	if (IsValid(DesertHeat))
	{
		DesertHeat->DestroyComponent();
	}
	DesertHeat = nullptr;
	DesertHeatMaterial = nullptr;
	HeatScanSeconds = 0.0f;
	LastHeatScan = FVector::ZeroVector;
}

void UAcWeatherDomain::UpdateDesertHeat(const FAcFrameContextV2& Context, bool bClear, float DeltaSeconds)
{
	const auto& Frame = Context.PresentationFrame();
	const auto& Place = Context.WorldPresentation();
	const AcSky& Sky = Context.Frame->sky;
	const UAcSeasonDomain* Season = Subsystem ? Subsystem->GetDomain<UAcSeasonDomain>() : nullptr;
	const UAcWorldStreamer* Terrain = Subsystem ? Subsystem->GetDomain<UAcWorldStreamer>() : nullptr;
	const float Strength = DesertHeatStrength(Sky.day_fraction, CurrentCloudCoverage, CurrentDustHaze);
	if (!bClear || (Sky.flags & AC_SKY_DAY_FRACTION_VALID) == 0 || Strength <= 0.0f ||
		!Context.World || !EffectsActor || !Terrain || !Assets || !Frame.bHavePlayerPose || !Frame.bHavePlayerLandblock ||
		Place.bSuppressOverworld || Place.bInEnvCell || Place.bEnclosedInteriorKnown || ShelterAmount >= 0.45f ||
		SurfaceRainIntensity > UE_KINDA_SMALL_NUMBER || SurfaceSnowIntensity > UE_KINDA_SMALL_NUMBER ||
		!Season || Season->GetEffectiveSeason() != EAcSeason::Default || Season->GetInputs().bOriginalView ||
		!Season->GetInputs().bRemasteredWorldArt || UMattekarPlayerSettings::Get()->GetReduceEnvironmentalMotion() ||
		CVarDesertHeat.GetValueOnGameThread() == 0)
	{
		ResetDesertHeat();
		return;
	}

	static const FName HeatParameter(TEXT("Heat"));
	if (DesertHeat && DesertHeat->IsVisible())
	{
		const bool bClearSight = SetHeatSightlines(*DesertHeatMaterial, Context, Subsystem->GetDomain<UAcObjectMirror>());
		DesertHeatMaterial->SetScalarParameterValue(HeatParameter, bClearSight ? Strength : 0.0f);
	}
	const FVector Origin(Context.World->OriginLocation);
	const FVector Player = Frame.PlayerUeLocation + Origin;
	HeatScanSeconds -= DeltaSeconds;
	if (FVector::DistSquared2D(Player, LastHeatScan) < FMath::Square(400.0) && HeatScanSeconds > 0.0f)
	{
		return;
	}
	LastHeatScan = Player;
	HeatScanSeconds = 3.0f;

	// One depth-tested mesh of short upright strips. The terrain grid fixes
	// their positions and their bases follow the slope. No camera-facing quad
	// or post pass. Leave clearance for the strip half-width and player travel.
	TArray<FVector> Vertices;
	TArray<int32> Indices;
	TArray<FVector2D> Coordinates;
	const auto AddStrip = [&](const FVector& Site, const FVector& Across, double Phase)
	{
		const int32 First = Vertices.Num();
		for (int32 Column = 0; Column < 3; ++Column)
		{
			FVector Base = Site + Across * ((Column - 1) * 710.0);
			float Height = 0.0f;
			if (!Terrain->GetTerrainHeightAtAcCm(Base.X, -Base.Y, Height))
			{
				break;
			}
			Base.Z = Height;
			Vertices.Add(Base - Player);
			Vertices.Add(Base - Player + FVector(0.0, 0.0, 215.0));
			Coordinates.Emplace(Phase + 0.5 * Column, 0.0);
			Coordinates.Emplace(Phase + 0.5 * Column, 1.0);
		}
		if (Vertices.Num() != First + 6)
		{
			Vertices.SetNum(First, EAllowShrinking::No);
			Coordinates.SetNum(First, EAllowShrinking::No);
			return;
		}
		for (int32 Start = First; Start < First + 4; Start += 2)
		{
			Indices.Add(Start);
			Indices.Add(Start + 1);
			Indices.Add(Start + 2);
			Indices.Add(Start + 2);
			Indices.Add(Start + 1);
			Indices.Add(Start + 3);
		}
	};

	constexpr double Step = 1200.0;
	constexpr int32 Radius = 11;
	const int32 CentreX = FMath::RoundToInt(Player.X / Step);
	const int32 CentreY = FMath::RoundToInt(-Player.Y / Step);
	for (int32 X = CentreX - Radius; X <= CentreX + Radius; ++X)
	{
		for (int32 Y = CentreY - Radius; Y <= CentreY + Radius; ++Y)
		{
			const FVector Site(X * Step, -Y * Step, 0.0);
			const double Distance = FVector::DistSquared2D(Site, Player);
			if (Distance < FMath::Square(1150.0) || Distance > FMath::Square(13000.0) ||
				!IsHeatSite(*Terrain, Site.X, -Site.Y))
			{
				continue;
			}
			// Cross the strips so a row stays continuous at any bearing.
			const uint32 Seed = GetTypeHash(FIntPoint(X, Y));
			AddStrip(Site, FVector::ForwardVector, Seed & 31u);
			AddStrip(Site, FVector::RightVector, (Seed >> 5) & 31u);
		}
	}
	if (Vertices.IsEmpty())
	{
		if (DesertHeat)
		{
			DesertHeat->SetVisibility(false);
		}
		return;
	}
	if (!DesertHeat)
	{
		UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr,
			TEXT("/Game/Mattekar/Weather/M_AcDesertHeat.M_AcDesertHeat"));
		if (!Material)
		{
			return;
		}
		DesertHeatMaterial = UMaterialInstanceDynamic::Create(Material, EffectsActor);
		DesertHeatMaterial->SetScalarParameterValue(HeatParameter, 0.0f);
		DesertHeat = NewObject<UProceduralMeshComponent>(EffectsActor);
		DesertHeat->SetupAttachment(EffectsActor->GetRootComponent());
		DesertHeat->SetCastShadow(false);
		DesertHeat->SetCanEverAffectNavigation(false);
		DesertHeat->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		DesertHeat->bReceivesDecals = false;
		DesertHeat->SetMaterial(0, DesertHeatMaterial);
		DesertHeat->RegisterComponent();
	}
	DesertHeat->SetWorldLocation(Player - Origin);
	DesertHeat->CreateMeshSection_LinearColor(0, Vertices, Indices, TArray<FVector>(), Coordinates,
		TArray<FLinearColor>(), TArray<FProcMeshTangent>(), false);
	DesertHeat->SetVisibility(true);
}

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcDesertHeatTest, "Mattekar.Seasons.DesertHeat",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcDesertHeatTest::RunTest(const FString&)
{
	TestEqual(TEXT("sunny noon"), DesertHeatStrength(0.5625f, 0.1f, 0.0f), 1.0f);
	TestEqual(TEXT("midnight"), DesertHeatStrength(0.0625f, 0.1f, 0.0f), 0.0f);
	TestEqual(TEXT("overcast"), DesertHeatStrength(0.5625f, 0.7f, 0.0f), 0.0f);
	TestEqual(TEXT("dust storm"), DesertHeatStrength(0.5625f, 0.1f, 0.9f), 0.0f);
	constexpr uint16 Sand = 10u << 2;
	TestTrue(TEXT("desert"), IsHotGround(Sand, 0.9f, false));
	TestTrue(TEXT("rock-strewn desert"), IsHotGround(12u << 2, 0.0f, true));
	TestTrue(TEXT("desert path"), IsHotGround(Sand | 1u, 0.9f, false));
	TestTrue(TEXT("desert scrub"), IsHotGround(9u << 2, 1.0f, false));
	TestFalse(TEXT("temperate scrub"), IsHotGround(9u << 2, 0.3f, false));
	TestFalse(TEXT("beach"), IsHotGround(11u << 2, 0.1f, false));
	return true;
}
#endif
