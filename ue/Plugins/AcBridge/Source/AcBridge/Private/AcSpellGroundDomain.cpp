#include "AcSpellGroundDomain.h"

#include "AcBridgeLog.h"
#include "AcBridgeSubsystem.h"
#include "AcEnvironmentPresentationState.h"
#include "AcEnvironmentSpatialService.h"
#include "AcFrameContext.h"
#include "AcPresentationFrame.h"
#include "AcSeasonAssets.h"
#include "AcSeasonDomain.h"
#include "AcSpellWakeDomain.h"
#include "AcSurfaceResponseDomain.h"
#include "MattekarPlayerSettings.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/DecalComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"

static TAutoConsoleVariable<int32> CVarSeasonsSpellGround(
	TEXT("ac.Seasons.SpellGround"), 1,
	TEXT("1: in Winter a spell strike on open snow throws up a puff of powder, and a fire strike melts a ring that ")
	TEXT("refreezes (#8207). 2: also log each strike and why it marked the snow or not. 0: off."),
	ECVF_Default);

// A strike to look at without a fight: the next tick strikes the snow ahead of the player.
static FName GAcSpellGroundTestStrike;
static double GAcSpellGroundTestStrikeAheadCm = 300.0;
static FAutoConsoleCommand GAcSpellGroundStrikeCommand(
	TEXT("ac.Seasons.SpellGround.Strike"),
	TEXT("Strike the snow in front of the player as a spell of that element would: ")
	TEXT("ac.Seasons.SpellGround.Strike [fire|frost|...] [metres ahead] (fire, 3 m when omitted)."),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		GAcSpellGroundTestStrike = FName(Args.IsEmpty() ? TEXT("fire") : *Args[0]);
		GAcSpellGroundTestStrikeAheadCm = Args.Num() > 1 ? FCString::Atod(*Args[1]) * 100.0 : 300.0;
	}));

// Spatial queries are admitted per consumer and frame.
static const FName AcSpellGroundOwner(TEXT("Seasons.SpellGround"));
// A strike further than this from the camera is not worth a puff or a ring, cm.
static constexpr double AcSpellGroundCameraReachCm = 4500.0;
// The strikes looked at in one frame: a volley past it is dropped.
static constexpr int32 AcSpellGroundStrikesPerFrame = 4;
// A melt ring holds, then refreezes back to snow over its last part, s (the material shapes the fade).
static constexpr double AcMeltRingLifeSeconds = 40.0;
static constexpr float AcMeltRingRadiusCm = 110.0f;
// The decal's reach above and below the ground, cm: the slope under the ring's edge (the material keeps the ground of
// slopes up to about 40 degrees).
static constexpr float AcMeltRingDepthCm = 150.0f;

bool AcSpellGround::FindMark(const FAcEnvironmentSpatialSampleV1& Spatial, double ImpactZ, FMark& OutMark)
{
	if (!Spatial.bTerrainHeightValid || Spatial.SkyExposure < MinSkyExposure)
	{
		return false;
	}
	const double Height = ImpactZ - Spatial.TerrainHeightAbsoluteCm;
	if (Height > MaxStrikeHeightCm || Height < -MaxStrikeDepthCm)
	{
		return false;
	}
	// The snow the player sees, as the footsteps read it (#7913): roads cleared, and none where a season protection
	// keeps Winter off (desert, tropical, volcanic).
	const float Cover = FMath::Clamp(Spatial.VisibleSnowCover, 0.0f, 1.0f);
	if (Cover < MinSnowCover)
	{
		return false;
	}
	OutMark.GroundZ = Spatial.TerrainHeightAbsoluteCm;
	OutMark.Cover = Cover;
	return true;
}

void UAcSpellGroundDomain::Initialize(UAcBridgeSubsystem& Owner)
{
	Season = Owner.GetDomain<UAcSeasonDomain>();
	SpellWakes = Owner.GetDomain<UAcSpellWakeDomain>();
	SurfaceResponse = Owner.GetDomain<UAcSurfaceResponseDomain>();
}

void UAcSpellGroundDomain::Deinitialize()
{
	Clear();
	Season = nullptr;
	SpellWakes = nullptr;
	SurfaceResponse = nullptr;
}

void UAcSpellGroundDomain::OnBridgeLost()
{
	Clear();
	bRigFailed = false;
}

void UAcSpellGroundDomain::Clear()
{
	for (UNiagaraComponent* Puff : Puffs)
	{
		if (IsValid(Puff))
		{
			Puff->DeactivateImmediate();
		}
	}
	Puffs.Reset();
	RingDecals.Reset();
	RingMaterials.Reset();
	if (IsValid(Rig))
	{
		Rig->Destroy();
	}
	Rig = nullptr;
	for (FRing& Ring : Rings)
	{
		Ring = FRing{};
	}
	NextPuff = 0;
}

bool UAcSpellGroundDomain::EnsureRig(UWorld& World)
{
	if (IsValid(Rig) && Rig->GetWorld() == &World)
	{
		return true;
	}
	if (bRigFailed)
	{
		return false;
	}
	// The season preload owns both assets: never flush streaming in a fight.
	UNiagaraSystem* Powder = FindObject<UNiagaraSystem>(nullptr, AcSeasonAssets::WinterSpindriftSystem);
	UMaterialInterface* Melt = FindObject<UMaterialInterface>(nullptr, AcSeasonAssets::WinterMeltRingMaterial);
	if (!Powder || !Melt || Powder->HasAnyFlags(RF_NeedLoad | RF_NeedPostLoad) ||
		Melt->HasAnyFlags(RF_NeedLoad | RF_NeedPostLoad))
	{
		// Still loading on the first Winter tick: try again at the next strike.
		return false;
	}
	Clear();
	FActorSpawnParameters Params;
	Params.ObjectFlags |= RF_Transient;
	Rig = World.SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Params);
	if (!Rig)
	{
		bRigFailed = true;
		return false;
	}
	USceneComponent* Root = NewObject<USceneComponent>(Rig);
	Rig->SetRootComponent(Root);
	Root->RegisterComponent();
	for (int32 Index = 0; Index < PuffCount; ++Index)
	{
		UNiagaraComponent* Puff = NewObject<UNiagaraComponent>(Rig);
		Puff->SetupAttachment(Root);
		Puff->SetAutoActivate(false);
		Puff->SetAutoDestroy(false);
		Puff->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Puff->SetCanEverAffectNavigation(false);
		Puff->SetAsset(Powder);
		Puff->RegisterComponent();
		Puffs.Add(Puff);
	}
	for (int32 Index = 0; Index < RingCount; ++Index)
	{
		UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Melt, this);
		UDecalComponent* Decal = NewObject<UDecalComponent>(Rig);
		Decal->SetupAttachment(Root);
		Decal->SetUsingAbsoluteLocation(true);
		Decal->SetUsingAbsoluteRotation(true);
		Decal->SetWorldRotation(FRotator(-90.0, 0.0, 0.0));
		Decal->DecalSize = FVector(AcMeltRingDepthCm, AcMeltRingRadiusCm * 1.3, AcMeltRingRadiusCm * 1.3);
		Decal->SetDecalMaterial(Material);
		Decal->SetFadeScreenSize(0.0f);
		Decal->SetVisibility(false);
		Decal->RegisterComponent();
		RingDecals.Add(Decal);
		RingMaterials.Add(Material);
	}
	return true;
}

bool UAcSpellGroundDomain::Puff(UWorld& World, const FVector& Ground, const FVector& Direction, float Cover)
{
	UNiagaraComponent* Slot = nullptr;
	for (int32 Offset = 0; Offset < Puffs.Num() && !Slot; ++Offset)
	{
		const int32 Index = (NextPuff + Offset) % Puffs.Num();
		if (Puffs[Index] && !Puffs[Index]->IsActive())
		{
			Slot = Puffs[Index];
			NextPuff = (Index + 1) % Puffs.Num();
		}
	}
	if (!Slot)
	{
		return false;
	}
	const FVector2D Along = FVector2D(Direction.X, Direction.Y).GetSafeNormal();
	const double Yaw = Along.IsNearlyZero() ? 0.0 : FMath::RadiansToDegrees(FMath::Atan2(Along.Y, Along.X));
	Slot->SetWorldLocationAndRotation(Ground - FVector(World.OriginLocation) + FVector(0.0, 0.0, 12.0),
		FRotator(0.0, Yaw, 0.0));
	// A low, wide shell of powder around the strike (the spindrift's release shape, in cm).
	Slot->SetVariableVec3(TEXT("User.ReleaseExtent"), FVector(70.0, 70.0, 14.0));
	for (int32 Weight = 1; Weight <= 4; ++Weight)
	{
		Slot->SetVariableInt(FName(*FString::Printf(TEXT("User.Mist%d"), Weight)), Weight * 9);
		Slot->SetVariableInt(FName(*FString::Printf(TEXT("User.Powder%d"), Weight)), Weight * 12);
	}
	Slot->SetVariableVec2(TEXT("User.ReleaseScale"), FVector2D(0.9, 0.9));
	// Thrown up and on along the flight; the drag module settles the kick within about half a second, and the
	// travel curve carries the haze a little further the way the bolt flew.
	const FVector Kick = FVector(Along * 90.0, 0.0) + FVector::UpVector * 260.0;
	Slot->SetVariableVec3(TEXT("User.ReleaseKick"), Kick);
	Slot->SetVariableVec3(TEXT("User.ReleaseTravel"), FVector(80.0, 0.0, 45.0));
	// The roof wisps' cool shade, so the powder reads against the snow it rose from.
	Slot->SetVariableLinearColor(TEXT("User.ContactTint"), FLinearColor(0.68f, 0.78f, 0.92f, 0.95f * Cover));
	Slot->Activate(true);
	return true;
}

void UAcSpellGroundDomain::Melt(const FVector& Ground, float Cover, double Now)
{
	int32 Oldest = 0;
	for (int32 Index = 1; Index < RingCount; ++Index)
	{
		if (Rings[Index].StartSeconds < Rings[Oldest].StartSeconds)
		{
			Oldest = Index;
		}
	}
	// A little larger or smaller by where it falls, so a volley does not stamp identical rings.
	const float Variation = FMath::Frac(static_cast<float>(FMath::Abs(Ground.X * 0.0137 + Ground.Y * 0.0291)));
	Rings[Oldest] = FRing{Ground, Now, Cover, AcMeltRingRadiusCm * (0.85f + 0.3f * Variation)};
}

void UAcSpellGroundDomain::DrawRings(const UWorld& World, double Now)
{
	const FVector Origin(World.OriginLocation);
	for (int32 Index = 0; Index < RingCount && Index < RingDecals.Num(); ++Index)
	{
		FRing& Ring = Rings[Index];
		UDecalComponent* Decal = RingDecals[Index];
		UMaterialInstanceDynamic* Material = RingMaterials[Index];
		const double Age = Now - Ring.StartSeconds;
		if (!Decal || !Material || Ring.StartSeconds < 0.0 || Age >= AcMeltRingLifeSeconds || Age < 0.0)
		{
			Ring = FRing{};
			if (Decal && Decal->IsVisible())
			{
				Decal->SetVisibility(false);
			}
			continue;
		}
		Decal->SetWorldLocation(Ring.AbsoluteCm - Origin);
		Decal->DecalSize = FVector(AcMeltRingDepthCm, Ring.RadiusCm * 1.3, Ring.RadiusCm * 1.3);
		Material->SetVectorParameterValue(TEXT("MeltCenter"),
			FLinearColor(Ring.AbsoluteCm.X, Ring.AbsoluteCm.Y, Ring.AbsoluteCm.Z, Ring.RadiusCm));
		Material->SetScalarParameterValue(TEXT("MeltAge"), static_cast<float>(Age / AcMeltRingLifeSeconds));
		Material->SetScalarParameterValue(TEXT("MeltCover"), Ring.Cover);
		if (!Decal->IsVisible())
		{
			Decal->SetVisibility(true);
		}
	}
}

double UAcSpellGroundDomain::TraceGround(const UWorld& World, const FVector& AbsoluteCm)
{
	// Terrain, floors and roofs are world-static; creatures, the player and effects are not.
	const FVector Local = AbsoluteCm - FVector(World.OriginLocation);
	FHitResult Hit;
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(AcSpellGround), true);
	if (!World.LineTraceSingleByObjectType(Hit, Local + FVector(0.0, 0.0, AcSpellGround::MaxStrikeDepthCm),
			Local - FVector(0.0, 0.0, AcSpellGround::MaxStrikeHeightCm + AcSpellGround::MaxStrikeDepthCm),
			FCollisionObjectQueryParams(ECC_WorldStatic), Params))
	{
		return NAN;
	}
	return Hit.ImpactPoint.Z + World.OriginLocation.Z;
}

void UAcSpellGroundDomain::TickDomain(const FAcFrameContextV2& Ctx, float Dt)
{
	// Original View and every other season read Default or their own: nothing is drawn there.
	const bool bWinter = Season && Season->GetEffectiveSeason() == EAcSeason::Winter && Season->GetWinterWeight() > 0.0f;
	if (!Ctx.bInWorld || !Ctx.World || !bWinter || !SpellWakes || !SurfaceResponse ||
		CVarSeasonsSpellGround.GetValueOnGameThread() == 0)
	{
		if (Rig)
		{
			Clear();
		}
		return;
	}
	UWorld& World = *Ctx.World;
	const double Now = World.GetTimeSeconds();
	TArray<FAcSpellImpact, TInlineAllocator<8>> Impacts(SpellWakes->GetImpacts());
	const FAcEnvironmentPresentationState& Environment = SurfaceResponse->GetEnvironmentPresentationState();
	const APlayerController* Controller = World.GetFirstPlayerController();
	const APlayerCameraManager* Camera = Controller ? Controller->PlayerCameraManager.Get() : nullptr;
	const FAcCoherentPresentationFrameV1& Presentation = Ctx.PresentationFrame();
	if (!GAcSpellGroundTestStrike.IsNone() && Camera && Presentation.bHavePlayerPose)
	{
		const FVector Ahead = FVector(Camera->GetCameraRotation().Vector().GetSafeNormal2D());
		Impacts.Add({Presentation.PlayerUeLocation + FVector(World.OriginLocation) + Ahead * GAcSpellGroundTestStrikeAheadCm +
			FVector(0.0, 0.0, 100.0), Ahead, GAcSpellGroundTestStrike});
		GAcSpellGroundTestStrike = NAME_None;
	}
	const bool bReport = CVarSeasonsSpellGround.GetValueOnGameThread() > 1;
	if (bReport && !Impacts.IsEmpty())
	{
		UE_LOG(LogAcBridge, Display, TEXT("SpellGround: %d strike(s), camera=%d environment=%d effects=%d rig=%d"),
			Impacts.Num(), Camera ? 1 : 0, Environment.bValid ? 1 : 0, static_cast<int32>(Environment.Quality.WeatherEffects),
			IsValid(Rig) ? 1 : 0);
	}
	const bool bMotion = !UMattekarPlayerSettings::Get()->GetReduceEnvironmentalMotion();
	if (!bMotion)
	{
		// Reduce Environmental Motion stills a puff already in the air too; the melt rings are still and age on.
		for (UNiagaraComponent* Puff : Puffs)
		{
			if (IsValid(Puff) && Puff->IsActive())
			{
				Puff->DeactivateImmediate();
			}
		}
	}
	if (!Impacts.IsEmpty() && Camera && Environment.bValid &&
		Environment.Quality.WeatherEffects != EAcWeatherEffectsQualityV1::Off && EnsureRig(World))
	{
		const FVector Eye = Camera->GetCameraLocation() + FVector(World.OriginLocation);
		int32 Looked = 0;
		for (const FAcSpellImpact& Impact : Impacts)
		{
			if (Looked >= AcSpellGroundStrikesPerFrame)
			{
				break;
			}
			if (FVector::DistSquared(Impact.AbsoluteCm, Eye) > FMath::Square(AcSpellGroundCameraReachCm))
			{
				continue;
			}
			++Looked;
			FAcEnvironmentSpatialSampleV1 Spatial;
			AcSpellGround::FMark Mark;
			const bool bSampled = SurfaceResponse->QueryEnvironmentSpatialSample(AcSpellGroundOwner,
				Environment.EnvironmentStateGeneration, Impact.AbsoluteCm, Spatial);
			// The sample's heightfield can stand well off the drawn terrain on a steep slope (190 cm at Holtburg), and a
			// decal box that misses the surface draws nothing: mark the ground the player sees.
			const double SampledZ = Spatial.TerrainHeightAbsoluteCm;
			if (bSampled && Spatial.bTerrainHeightValid)
			{
				const double TracedZ = TraceGround(World, Impact.AbsoluteCm);
				Spatial.bTerrainHeightValid = !FMath::IsNaN(TracedZ);
				Spatial.TerrainHeightAbsoluteCm = static_cast<float>(TracedZ);
			}
			const bool bMarked = bSampled && AcSpellGround::FindMark(Spatial, Impact.AbsoluteCm.Z, Mark);
			const bool bPuffed = bMarked && bMotion &&
				Puff(World, FVector(Impact.AbsoluteCm.X, Impact.AbsoluteCm.Y, Mark.GroundZ), Impact.Direction, Mark.Cover);
			const bool bMelted = bMarked && Impact.Element == TEXT("fire");
			if (bMelted)
			{
				Melt(FVector(Impact.AbsoluteCm.X, Impact.AbsoluteCm.Y, Mark.GroundZ), Mark.Cover, Now);
			}
			if (bReport)
			{
				UE_LOG(LogAcBridge, Display, TEXT("SpellGround: %s strike at %s sampled=%d height=%.0f sky=%.2f cover=%.2f "
					"puff=%d ring=%d (heightfield %.0f)"), *Impact.Element.ToString(), *Impact.AbsoluteCm.ToCompactString(),
					bSampled ? 1 : 0, Spatial.bTerrainHeightValid ? Impact.AbsoluteCm.Z - Spatial.TerrainHeightAbsoluteCm : -9999.0,
					Spatial.SkyExposure, Spatial.VisibleSnowCover, bPuffed ? 1 : 0, bMelted ? 1 : 0, Impact.AbsoluteCm.Z - SampledZ);
			}
		}
	}
	if (Rig)
	{
		DrawRings(World, Now);
	}
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSpellGroundMarkTest, "Mattekar.Seasons.SpellGround.Mark",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSpellGroundMarkTest::RunTest(const FString& Parameters)
{
	FAcEnvironmentSpatialSampleV1 Snow;
	Snow.bTerrainHeightValid = true;
	Snow.TerrainHeightAbsoluteCm = 1000.0f;
	Snow.SkyExposure = 1.0f;
	Snow.VisibleSnowCover = 0.9f;
	AcSpellGround::FMark Mark;
	TestTrue(TEXT("a strike on open snow marks it"), AcSpellGround::FindMark(Snow, 1000.0, Mark));
	TestEqual(TEXT("at the ground"), Mark.GroundZ, 1000.0f);
	TestEqual(TEXT("with its cover"), Mark.Cover, 0.9f);
	TestTrue(TEXT("a strike on a creature's chest reaches the snow below"), AcSpellGround::FindMark(Snow, 1120.0, Mark));
	TestFalse(TEXT("an airburst does not"), AcSpellGround::FindMark(Snow, 1000.0 + AcSpellGround::MaxStrikeHeightCm + 1.0, Mark));
	TestFalse(TEXT("nor a strike in a cellar below"), AcSpellGround::FindMark(Snow, 800.0, Mark));
	FAcEnvironmentSpatialSampleV1 Roofed = Snow;
	Roofed.SkyExposure = 0.2f;
	TestFalse(TEXT("nor one under a roof"), AcSpellGround::FindMark(Roofed, 1000.0, Mark));
	FAcEnvironmentSpatialSampleV1 Bare = Snow;
	Bare.VisibleSnowCover = 0.1f;
	TestFalse(TEXT("nor bare ground (a road, a protected desert)"), AcSpellGround::FindMark(Bare, 1000.0, Mark));
	FAcEnvironmentSpatialSampleV1 Unloaded = Snow;
	Unloaded.bTerrainHeightValid = false;
	TestFalse(TEXT("nor ground not streamed in"), AcSpellGround::FindMark(Unloaded, 1000.0, Mark));
	return true;
}
#endif
