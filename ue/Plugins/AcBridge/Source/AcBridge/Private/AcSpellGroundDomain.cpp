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
#include "AcSpringPetalDomain.h"
#include "AcSurfaceResponseDomain.h"
#include "AcWorldStreamer.h"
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
	TEXT("1: spell strikes disturb seasonal ground (Winter powder puffs, melt rings, frost blooms and tuft press; ")
	TEXT("Spring petal shakes; Autumn leaf-litter scatter) (#8207). 2: also log each strike and why it marked the ")
	TEXT("ground or not. 0: off."),
	ECVF_Default);

// A strike (or crowded-fight volley) to look at without a fight: the next tick strikes ahead of the player.
static FName GAcSpellGroundTestStrike;
static double GAcSpellGroundTestStrikeAheadCm = 300.0;
static int32 GAcSpellGroundTestStrikeCount = 0;
static FAutoConsoleCommand GAcSpellGroundStrikeCommand(
	TEXT("ac.Seasons.SpellGround.Strike"),
	TEXT("Strike the ground in front of the player as a spell of that element would: ")
	TEXT("ac.Seasons.SpellGround.Strike [fire|frost|blunt|slash|force|wind|...] [metres ahead] [count] ")
	TEXT("(fire, 3 m, 1 when omitted)."),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		GAcSpellGroundTestStrike = FName(Args.IsEmpty() ? TEXT("fire") : *Args[0]);
		GAcSpellGroundTestStrikeAheadCm = Args.Num() > 1 ? FCString::Atod(*Args[1]) * 100.0 : 300.0;
		GAcSpellGroundTestStrikeCount = Args.Num() > 2 ? FMath::Clamp(FCString::Atoi(*Args[2]), 1, 64) : 1;
	}));

// Spatial queries are admitted per consumer and frame.
static const FName AcSpellGroundOwner(TEXT("Seasons.SpellGround"));
// A strike further than this from the camera is not worth a puff, decal, shake or scatter, cm.
static constexpr double AcSpellGroundCameraReachCm = 4500.0;
// The strikes looked at in one frame: a volley past it is dropped.
static constexpr int32 AcSpellGroundStrikesPerFrame = 4;
// A melt ring holds, then refreezes back to snow over its last part, s (the material shapes the fade).
static constexpr double AcMeltRingLifeSeconds = 40.0;
static constexpr float AcMeltRingRadiusCm = 110.0f;
// A frost bloom flashes outward, holds briefly, then sublimates back into the snow, s.
static constexpr double AcFrostBloomLifeSeconds = 25.0;
static constexpr float AcFrostBloomRadiusCm = 115.0f;
// The decal's reach above and below the ground, cm: the slope under the mark's edge (the material keeps the ground of
// slopes up to about 40 degrees).
static constexpr float AcGroundDecalDepthCm = 150.0f;
// Half extent of a spell impact's tuft-flattening press, cm (MF_AcBiomeMotion adds a 20 cm falloff beyond the box).
static constexpr float AcImpactPressRadiusCm = 85.0f;
// Horizontal reach from a Spring strike to shake petals loose from a nearby blooming crown, cm.
static constexpr float AcSpringShakeRangeCm = 900.0f;
// Minimum visible Autumn leaf litter density to scatter ground leaves on impact.
static constexpr float AcMinAutumnLitter = 0.05f;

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

bool AcSpellGround::FindOpenGround(const FAcEnvironmentSpatialSampleV1& Spatial, double ImpactZ, float MaxHeightCm,
	bool bClimateProtected, float& OutGroundZ)
{
	if (bClimateProtected || !Spatial.bTerrainHeightValid || Spatial.SkyExposure < MinSkyExposure)
	{
		return false;
	}
	const double Height = ImpactZ - Spatial.TerrainHeightAbsoluteCm;
	if (Height > MaxHeightCm || Height < -MaxStrikeDepthCm)
	{
		return false;
	}
	OutGroundZ = Spatial.TerrainHeightAbsoluteCm;
	return true;
}

bool AcSpellGround::IsForceOrWindElement(FName Element)
{
	return Element == TEXT("blunt") || Element == TEXT("slash") ||
		Element == TEXT("force") || Element == TEXT("wind");
}

float AcSpellGround::PressEnvelope(double AgeSeconds)
{
	constexpr double CrushSeconds = 0.08;
	constexpr double HoldEndSeconds = 1.3;
	if (AgeSeconds < 0.0 || AgeSeconds >= PressLifeSeconds)
	{
		return 0.0f;
	}
	if (AgeSeconds < CrushSeconds)
	{
		return FMath::Lerp(0.35f, 1.0f, static_cast<float>(AgeSeconds / CrushSeconds));
	}
	if (AgeSeconds <= HoldEndSeconds)
	{
		return 1.0f;
	}
	const float T = static_cast<float>((AgeSeconds - HoldEndSeconds) / (PressLifeSeconds - HoldEndSeconds));
	return 1.0f - T * T * (3.0f - 2.0f * T);
}

void UAcSpellGroundDomain::Initialize(UAcBridgeSubsystem& Owner)
{
	Season = Owner.GetDomain<UAcSeasonDomain>();
	SpellWakes = Owner.GetDomain<UAcSpellWakeDomain>();
	Streamer = Owner.GetDomain<UAcWorldStreamer>();
	SpringPetals = Owner.GetDomain<UAcSpringPetalDomain>();
	SurfaceResponse = Owner.GetDomain<UAcSurfaceResponseDomain>();
}

void UAcSpellGroundDomain::Deinitialize()
{
	Clear();
	Season = nullptr;
	SpellWakes = nullptr;
	Streamer = nullptr;
	SpringPetals = nullptr;
	SurfaceResponse = nullptr;
}

void UAcSpellGroundDomain::OnBridgeLost()
{
	Clear();
	bRigFailed = false;
}

void UAcSpellGroundDomain::ClearWinterRig()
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
	FrostDecals.Reset();
	FrostMaterials.Reset();
	if (IsValid(Rig))
	{
		Rig->Destroy();
	}
	Rig = nullptr;
	for (FRing& Ring : Rings)
	{
		Ring = FRing{};
	}
	for (FRing& Frost : Frosts)
	{
		Frost = FRing{};
	}
	NextPuff = 0;
}

void UAcSpellGroundDomain::Clear()
{
	ClearWinterRig();
	for (FGrassPress& Press : Presses)
	{
		Press = FGrassPress{};
	}
	GrassStamps.Reset();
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
	// The season preload owns these assets: never flush streaming in a fight.
	UNiagaraSystem* Powder = FindObject<UNiagaraSystem>(nullptr, AcSeasonAssets::WinterSpindriftSystem);
	UMaterialInterface* Melt = FindObject<UMaterialInterface>(nullptr, AcSeasonAssets::WinterMeltRingMaterial);
	UMaterialInterface* Frost = FindObject<UMaterialInterface>(nullptr, AcSeasonAssets::WinterFrostBloomMaterial);
	if (!Powder || !Melt || !Frost || Powder->HasAnyFlags(RF_NeedLoad | RF_NeedPostLoad) ||
		Melt->HasAnyFlags(RF_NeedLoad | RF_NeedPostLoad) || Frost->HasAnyFlags(RF_NeedLoad | RF_NeedPostLoad))
	{
		// Still loading on the first Winter tick: try again at the next strike.
		return false;
	}
	ClearWinterRig();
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
	auto AddDecals = [this, Root](UMaterialInterface* Parent, int32 Count, float BaseRadiusCm,
		TArray<TObjectPtr<UDecalComponent>>& OutDecals,
		TArray<TObjectPtr<UMaterialInstanceDynamic>>& OutMaterials)
	{
		for (int32 Index = 0; Index < Count; ++Index)
		{
			UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Parent, this);
			UDecalComponent* Decal = NewObject<UDecalComponent>(Rig);
			Decal->SetupAttachment(Root);
			Decal->SetUsingAbsoluteLocation(true);
			Decal->SetUsingAbsoluteRotation(true);
			Decal->SetWorldRotation(FRotator(-90.0, 0.0, 0.0));
			Decal->DecalSize = FVector(AcGroundDecalDepthCm, BaseRadiusCm * 1.35, BaseRadiusCm * 1.35);
			Decal->SetDecalMaterial(Material);
			Decal->SetFadeScreenSize(0.0f);
			Decal->SetVisibility(false);
			Decal->RegisterComponent();
			OutDecals.Add(Decal);
			OutMaterials.Add(Material);
		}
	};
	AddDecals(Melt, RingCount, AcMeltRingRadiusCm, RingDecals, RingMaterials);
	AddDecals(Frost, FrostCount, AcFrostBloomRadiusCm, FrostDecals, FrostMaterials);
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

void UAcSpellGroundDomain::StampDecal(TArrayView<FRing> Pool, const FVector& Ground, float Cover,
	float BaseRadiusCm, double Now)
{
	if (Pool.IsEmpty())
	{
		return;
	}
	int32 Oldest = 0;
	for (int32 Index = 1; Index < Pool.Num(); ++Index)
	{
		if (Pool[Index].StartSeconds < Pool[Oldest].StartSeconds)
		{
			Oldest = Index;
		}
	}
	// A little larger or smaller by where it falls, so a volley does not stamp identical marks.
	const float Variation = FMath::Frac(static_cast<float>(FMath::Abs(Ground.X * 0.0137 + Ground.Y * 0.0291)));
	Pool[Oldest] = FRing{Ground, Now, Cover, BaseRadiusCm * (0.85f + 0.3f * Variation)};
}

void UAcSpellGroundDomain::DrawDecalPool(const UWorld& World, double Now, TArrayView<FRing> Pool,
	const TArray<TObjectPtr<UDecalComponent>>& Decals,
	const TArray<TObjectPtr<UMaterialInstanceDynamic>>& Materials,
	double LifeSeconds, float DepthCm, FName CenterParam, FName AgeParam, FName CoverParam)
{
	const FVector Origin(World.OriginLocation);
	for (int32 Index = 0; Index < Pool.Num() && Index < Decals.Num() && Index < Materials.Num(); ++Index)
	{
		FRing& Mark = Pool[Index];
		UDecalComponent* Decal = Decals[Index];
		UMaterialInstanceDynamic* Material = Materials[Index];
		const double Age = Now - Mark.StartSeconds;
		if (!Decal || !Material || Mark.StartSeconds < 0.0 || Age >= LifeSeconds || Age < 0.0)
		{
			Mark = FRing{};
			if (Decal && Decal->IsVisible())
			{
				Decal->SetVisibility(false);
			}
			continue;
		}
		Decal->SetWorldLocation(Mark.AbsoluteCm - Origin);
		Decal->DecalSize = FVector(DepthCm, Mark.RadiusCm * 1.35, Mark.RadiusCm * 1.35);
		Material->SetVectorParameterValue(CenterParam,
			FLinearColor(Mark.AbsoluteCm.X, Mark.AbsoluteCm.Y, Mark.AbsoluteCm.Z, Mark.RadiusCm));
		Material->SetScalarParameterValue(AgeParam, static_cast<float>(Age / LifeSeconds));
		Material->SetScalarParameterValue(CoverParam, Mark.Cover);
		if (!Decal->IsVisible())
		{
			Decal->SetVisibility(true);
		}
	}
}

void UAcSpellGroundDomain::PressGrass(const FVector& Ground, const FVector& Direction, float Strength, double Now)
{
	int32 Oldest = 0;
	for (int32 Index = 1; Index < PressCount; ++Index)
	{
		if (Presses[Index].StartSeconds < Presses[Oldest].StartSeconds)
		{
			Oldest = Index;
		}
	}
	const float Variation = FMath::Frac(static_cast<float>(FMath::Abs(Ground.X * 0.0193 + Ground.Y * 0.0317)));
	const FVector2D Along = FVector2D(Direction.X, Direction.Y).GetSafeNormal();
	const float Yaw = Along.IsNearlyZero() ? 0.0f : static_cast<float>(FMath::Atan2(Along.Y, Along.X));
	Presses[Oldest] = FGrassPress{Ground, Now, FMath::Clamp(Strength, 0.0f, 1.0f),
		AcImpactPressRadiusCm * (0.9f + 0.2f * Variation), Yaw};
}

void UAcSpellGroundDomain::RefreshGrassPresses(const FVector& ViewAbsoluteCm, double Now, float SeasonWeight,
	bool bMotion)
{
	GrassStamps.Reset();
	if (!bMotion || SeasonWeight <= 0.0f)
	{
		if (!bMotion)
		{
			for (FGrassPress& Press : Presses)
			{
				Press = FGrassPress{};
			}
		}
		return;
	}
	const double RangeSquared = FMath::Square(FAcBiomeRestingPressV1::RestingViewRangeCm);
	for (FGrassPress& Press : Presses)
	{
		if (Press.StartSeconds < 0.0)
		{
			continue;
		}
		const double Age = Now - Press.StartSeconds;
		if (Age < 0.0 || Age >= AcSpellGround::PressLifeSeconds)
		{
			Press = FGrassPress{};
			continue;
		}
		const float Envelope = AcSpellGround::PressEnvelope(Age);
		if (Envelope <= 0.0f)
		{
			continue;
		}
		if (FVector::DistSquared2D(Press.AbsoluteCm, ViewAbsoluteCm) > RangeSquared)
		{
			continue;
		}
		FAcBiomeRestingPressV1::FStamp& Stamp = GrassStamps.AddDefaulted_GetRef();
		Stamp.Priority = FAcBiomeRestingPressV1::EPriority::RemotePlayer;
		Stamp.bCharacter = false;
		Stamp.Footprint.CenterAbsoluteCm = Press.AbsoluteCm;
		Stamp.Footprint.HalfExtentCm = FVector2f(Press.RadiusCm, Press.RadiusCm);
		Stamp.Footprint.YawRadians = Press.YawRadians;
		Stamp.Strength01 = FMath::Clamp(Envelope * Press.Strength * SeasonWeight, 0.0f, 1.0f);
	}
	GrassStamps.Sort([&ViewAbsoluteCm](const FAcBiomeRestingPressV1::FStamp& A,
		const FAcBiomeRestingPressV1::FStamp& B)
	{
		return FVector::DistSquared2D(A.Footprint.CenterAbsoluteCm, ViewAbsoluteCm) <
			FVector::DistSquared2D(B.Footprint.CenterAbsoluteCm, ViewAbsoluteCm);
	});
}

void UAcSpellGroundDomain::AddGrassPresses(TArray<FAcBiomeRestingPressV1::FStamp>& OutPresses) const
{
	// Live contacts and dropped objects always keep their slots, even in a crowd.
	const int32 Count = FMath::Min3(GrassStamps.Num(), PressCount,
		FAcBiomeRestingPressV1::MaxShaderStamps - OutPresses.Num());
	if (Count > 0)
	{
		OutPresses.Append(GrassStamps.GetData(), Count);
	}
}

double UAcSpellGroundDomain::TraceGround(const UWorld& World, const FVector& AbsoluteCm, float MaxHeightCm)
{
	// Terrain, floors and roofs are world-static; creatures, the player and effects are not.
	const FVector Local = AbsoluteCm - FVector(World.OriginLocation);
	FHitResult Hit;
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(AcSpellGround), true);
	if (!World.LineTraceSingleByObjectType(Hit, Local + FVector(0.0, 0.0, AcSpellGround::MaxStrikeDepthCm),
			Local - FVector(0.0, 0.0, MaxHeightCm + AcSpellGround::MaxStrikeDepthCm),
			FCollisionObjectQueryParams(ECC_WorldStatic), Params))
	{
		return NAN;
	}
	return Hit.ImpactPoint.Z + World.OriginLocation.Z;
}

void UAcSpellGroundDomain::TickDomain(const FAcFrameContextV2& Ctx, float Dt)
{
	// Original View resolves to Default: nothing is drawn there.
	const EAcSeason ActiveSeason = Season ? Season->GetEffectiveSeason() : EAcSeason::Default;
	const float SeasonWeight = ActiveSeason == EAcSeason::Winter ? Season->GetWinterWeight()
		: ActiveSeason == EAcSeason::Spring ? Season->GetSpringWeight()
		: ActiveSeason == EAcSeason::Autumn ? Season->GetAutumnWeight() : 0.0f;
	const bool bWinter = ActiveSeason == EAcSeason::Winter && SeasonWeight > 0.0f;
	const bool bSpring = ActiveSeason == EAcSeason::Spring && SeasonWeight > 0.0f;
	const bool bAutumn = ActiveSeason == EAcSeason::Autumn && SeasonWeight > 0.0f;
	if (!Ctx.bInWorld || !Ctx.World || (!bWinter && !bSpring && !bAutumn) || !SpellWakes || !SurfaceResponse ||
		CVarSeasonsSpellGround.GetValueOnGameThread() == 0)
	{
		if (Rig || !GrassStamps.IsEmpty())
		{
			Clear();
		}
		return;
	}
	if (!bWinter && Rig)
	{
		ClearWinterRig();
	}
	UWorld& World = *Ctx.World;
	const double Now = World.GetTimeSeconds();
	const FVector Origin(World.OriginLocation);
	TArray<FAcSpellImpact, TInlineAllocator<8>> Impacts(SpellWakes->GetImpacts());
	const FAcEnvironmentPresentationState& Environment = SurfaceResponse->GetEnvironmentPresentationState();
	const APlayerController* Controller = World.GetFirstPlayerController();
	const APlayerCameraManager* Camera = Controller ? Controller->PlayerCameraManager.Get() : nullptr;
	const FAcCoherentPresentationFrameV1& Presentation = Ctx.PresentationFrame();
	if (!GAcSpellGroundTestStrike.IsNone() && GAcSpellGroundTestStrikeCount > 0 && Camera && Presentation.bHavePlayerPose)
	{
		const FVector Ahead = FVector(Camera->GetCameraRotation().Vector().GetSafeNormal2D());
		const FVector Right(-Ahead.Y, Ahead.X, 0.0);
		const FVector Base = Presentation.PlayerUeLocation + Origin +
			Ahead * GAcSpellGroundTestStrikeAheadCm + FVector(0.0, 0.0, 100.0);
		for (int32 Index = 0; Index < GAcSpellGroundTestStrikeCount; ++Index)
		{
			FVector Offset{FVector::ZeroVector};
			if (GAcSpellGroundTestStrikeCount > 1)
			{
				const double Angle = (UE_TWO_PI * Index) / GAcSpellGroundTestStrikeCount;
				const double Radius = 120.0 + 40.0 * (Index % 3);
				Offset = Ahead * (FMath::Cos(Angle) * Radius) + Right * (FMath::Sin(Angle) * Radius);
			}
			Impacts.Add({Base + Offset, Ahead, GAcSpellGroundTestStrike});
		}
		GAcSpellGroundTestStrike = NAME_None;
		GAcSpellGroundTestStrikeCount = 0;
	}
	const bool bReport = CVarSeasonsSpellGround.GetValueOnGameThread() > 1;
	if (bReport && !Impacts.IsEmpty())
	{
		UE_LOG(LogAcBridge, Display, TEXT("SpellGround: season=%s %d strike(s), camera=%d environment=%d effects=%d rig=%d"),
			AcSeason::LexToString(ActiveSeason), Impacts.Num(), Camera ? 1 : 0, Environment.bValid ? 1 : 0,
			static_cast<int32>(Environment.Quality.WeatherEffects), IsValid(Rig) ? 1 : 0);
	}
	const bool bMotion = !UMattekarPlayerSettings::Get()->GetReduceEnvironmentalMotion();
	if (!bMotion && Rig)
	{
		// Reduce Environmental Motion stills puffs already in the air too; melt rings and frost blooms are still.
		for (UNiagaraComponent* Puff : Puffs)
		{
			if (IsValid(Puff) && Puff->IsActive())
			{
				Puff->DeactivateImmediate();
			}
		}
	}
	const bool bRigReady = !bWinter || EnsureRig(World);
	if (!Impacts.IsEmpty() && Camera && Environment.bValid &&
		Environment.Quality.WeatherEffects != EAcWeatherEffectsQualityV1::Off && bRigReady)
	{
		const FVector Eye = Camera->GetCameraLocation() + Origin;
		const float TraceHeightCm = bSpring ? AcSpellGround::MaxSpringStrikeHeightCm : AcSpellGround::MaxStrikeHeightCm;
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
			const bool bSampled = SurfaceResponse->QueryEnvironmentSpatialSample(AcSpellGroundOwner,
				Environment.EnvironmentStateGeneration, Impact.AbsoluteCm, Spatial);
			// The sample's heightfield can stand well off the drawn terrain on a steep slope (190 cm at Holtburg), and a
			// decal box or scatter that misses the surface draws nothing: mark the ground the player sees (#8214).
			const double SampledZ = Spatial.TerrainHeightAbsoluteCm;
			if (bSampled && Spatial.bTerrainHeightValid)
			{
				const double TracedZ = TraceGround(World, Impact.AbsoluteCm, TraceHeightCm);
				Spatial.bTerrainHeightValid = !FMath::IsNaN(TracedZ);
				Spatial.TerrainHeightAbsoluteCm = static_cast<float>(TracedZ);
			}
			const bool bForceWind = AcSpellGround::IsForceOrWindElement(Impact.Element);
			const bool bProtected = bSampled && Streamer && Streamer->IsWinterClimateProtected(Spatial.LandblockWord);
			bool bPuffed = false;
			bool bMelted = false;
			bool bFrosted = false;
			bool bPressed = false;
			int32 Petals = 0;
			int32 Leaves = 0;
			float Litter = 0.0f;
			if (bWinter)
			{
				AcSpellGround::FMark Mark;
				const bool bMarked = bSampled && AcSpellGround::FindMark(Spatial, Impact.AbsoluteCm.Z, Mark);
				const FVector Ground(Impact.AbsoluteCm.X, Impact.AbsoluteCm.Y, Mark.GroundZ);
				bPuffed = bMarked && bMotion && Puff(World, Ground, Impact.Direction, Mark.Cover);
				bPressed = bMarked && bMotion;
				if (bPressed)
				{
					PressGrass(Ground, Impact.Direction, FMath::Min(1.0f, Mark.Cover * 1.4f), Now);
				}
				bMelted = bMarked && Impact.Element == TEXT("fire");
				if (bMelted)
				{
					StampDecal(Rings, Ground, Mark.Cover, AcMeltRingRadiusCm, Now);
				}
				bFrosted = bMarked && Impact.Element == TEXT("frost");
				if (bFrosted)
				{
					StampDecal(Frosts, Ground, Mark.Cover, AcFrostBloomRadiusCm, Now);
				}
			}
			else if (bSpring)
			{
				float GroundZ = 0.0f;
				const bool bMarked = bSampled && AcSpellGround::FindOpenGround(Spatial, Impact.AbsoluteCm.Z,
					AcSpellGround::MaxSpringStrikeHeightCm, bProtected, GroundZ);
				if (bMarked && bMotion)
				{
					if (Impact.AbsoluteCm.Z - GroundZ <= AcSpellGround::MaxStrikeHeightCm)
					{
						bPressed = true;
						PressGrass(FVector(Impact.AbsoluteCm.X, Impact.AbsoluteCm.Y, GroundZ), Impact.Direction, 1.0f, Now);
					}
					if (SpringPetals)
					{
						Petals = SpringPetals->ShakeCrowns(World, Impact.AbsoluteCm, Impact.Direction,
							AcSpringShakeRangeCm, bForceWind);
					}
				}
			}
			else if (bAutumn)
			{
				float GroundZ = 0.0f;
				const bool bMarked = bSampled && AcSpellGround::FindOpenGround(Spatial, Impact.AbsoluteCm.Z,
					AcSpellGround::MaxStrikeHeightCm, bProtected, GroundZ);
				if (bMarked && bMotion)
				{
					const FVector Ground(Impact.AbsoluteCm.X, Impact.AbsoluteCm.Y, GroundZ);
					bPressed = true;
					PressGrass(Ground, Impact.Direction, 1.0f, Now);
					float Turn = 0.5f;
					if (Streamer)
					{
						Litter = Streamer->LeafLitterLevel(Ground - Origin, bForceWind ? 200.0f : 140.0f,
							SeasonWeight, Turn);
					}
					if (SpringPetals)
					{
						if (Litter >= AcMinAutumnLitter)
						{
							Leaves += SpringPetals->ScatterAutumnLeaves(World, Ground, Impact.Direction,
								Litter, bForceWind, Turn);
						}
						if (bForceWind)
						{
							Leaves += SpringPetals->ShakeCrowns(World, Impact.AbsoluteCm, Impact.Direction,
								950.0f, true);
						}
					}
				}
			}
			if (bReport)
			{
				UE_LOG(LogAcBridge, Display, TEXT("SpellGround: %s strike at %s sampled=%d height=%.0f sky=%.2f "
					"protected=%d cover=%.2f puff=%d ring=%d frost=%d press=%d petals=%d leaves=%d litter=%.2f "
					"(heightfield %.0f)"), *Impact.Element.ToString(), *Impact.AbsoluteCm.ToCompactString(),
					bSampled ? 1 : 0,
					Spatial.bTerrainHeightValid ? Impact.AbsoluteCm.Z - Spatial.TerrainHeightAbsoluteCm : -9999.0,
					Spatial.SkyExposure, bProtected ? 1 : 0, Spatial.VisibleSnowCover, bPuffed ? 1 : 0,
					bMelted ? 1 : 0, bFrosted ? 1 : 0, bPressed ? 1 : 0, Petals, Leaves, Litter,
					Impact.AbsoluteCm.Z - SampledZ);
			}
		}
	}
	if (Rig)
	{
		DrawDecalPool(World, Now, Rings, RingDecals, RingMaterials, AcMeltRingLifeSeconds, AcGroundDecalDepthCm,
			TEXT("MeltCenter"), TEXT("MeltAge"), TEXT("MeltCover"));
		DrawDecalPool(World, Now, Frosts, FrostDecals, FrostMaterials, AcFrostBloomLifeSeconds, AcGroundDecalDepthCm,
			TEXT("FrostCenter"), TEXT("FrostAge"), TEXT("FrostCover"));
	}
	if (Camera)
	{
		RefreshGrassPresses(Camera->GetCameraLocation() + Origin, Now, SeasonWeight, bMotion);
	}
	else
	{
		GrassStamps.Reset();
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

	// Spring and Autumn open-ground tests: respect sky exposure, height bounds and season protections.
	float GroundZ = 0.0f;
	TestTrue(TEXT("Spring canopy strike reaches open ground"),
		AcSpellGround::FindOpenGround(Bare, 1450.0, AcSpellGround::MaxSpringStrikeHeightCm, false, GroundZ));
	TestEqual(TEXT("returns traced ground height"), GroundZ, 1000.0f);
	TestFalse(TEXT("season-protected landblocks stay quiet"),
		AcSpellGround::FindOpenGround(Bare, 1100.0, AcSpellGround::MaxStrikeHeightCm, true, GroundZ));
	TestFalse(TEXT("indoor roofed strikes stay quiet"),
		AcSpellGround::FindOpenGround(Roofed, 1100.0, AcSpellGround::MaxStrikeHeightCm, false, GroundZ));
	TestFalse(TEXT("cellar strikes stay quiet"),
		AcSpellGround::FindOpenGround(Bare, 800.0, AcSpellGround::MaxStrikeHeightCm, false, GroundZ));
	TestTrue(TEXT("blunt and slash count as force/wind spells"),
		AcSpellGround::IsForceOrWindElement(TEXT("blunt")) && AcSpellGround::IsForceOrWindElement(TEXT("slash")) &&
		AcSpellGround::IsForceOrWindElement(TEXT("force")) && AcSpellGround::IsForceOrWindElement(TEXT("wind")));
	TestFalse(TEXT("fire and frost are not force/wind spells"),
		AcSpellGround::IsForceOrWindElement(TEXT("fire")) || AcSpellGround::IsForceOrWindElement(TEXT("frost")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSpellGroundPressTest, "Mattekar.Seasons.SpellGround.Press",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSpellGroundPressTest::RunTest(const FString& Parameters)
{
	// Impact press envelope: snappy crush starting on frame 0, brief hold, smooth spring-back, zero outside lifetime.
	TestEqual(TEXT("negative age is inert"), AcSpellGround::PressEnvelope(-0.1), 0.0f);
	TestTrue(TEXT("impact frame starts pressing immediately"), AcSpellGround::PressEnvelope(0.0) > 0.3f);
	TestTrue(TEXT("mid-crush is rising"), AcSpellGround::PressEnvelope(0.04) > 0.6f &&
		AcSpellGround::PressEnvelope(0.04) < 0.8f);
	TestEqual(TEXT("hold is full"), AcSpellGround::PressEnvelope(0.5), 1.0f);
	TestTrue(TEXT("recovery eases smoothly"), AcSpellGround::PressEnvelope(2.5) > 0.2f &&
		AcSpellGround::PressEnvelope(2.5) < 0.8f);
	TestEqual(TEXT("expired press is inert"), AcSpellGround::PressEnvelope(AcSpellGround::PressLifeSeconds), 0.0f);

	UAcSpellGroundDomain* Domain = NewObject<UAcSpellGroundDomain>();
	// Same-frame refresh right after PressGrass must keep the new stamp alive (regression check).
	Domain->PressGrass(FVector(50.0, 0.0, 0.0), FVector::ForwardVector, 1.0f, 9.0);
	Domain->RefreshGrassPresses(FVector::ZeroVector, 9.0, 1.0f, true);
	TestEqual(TEXT("same-frame refresh retains new press"), Domain->GrassStamps.Num(), 1);
	Domain->RefreshGrassPresses(FVector::ZeroVector, 9.2, 1.0f, true);
	TestEqual(TEXT("press reaches full strength after crush ramp"), Domain->GrassStamps[0].Strength01, 1.0f);

	for (int32 Index = 0; Index < UAcSpellGroundDomain::PressCount + 4; ++Index)
	{
		Domain->PressGrass(FVector(Index * 100.0, 0.0, 0.0), FVector::ForwardVector, 1.0f, 10.0 + Index * 0.1);
	}
	Domain->RefreshGrassPresses(FVector::ZeroVector, 11.0, 1.0f, true);
	TestEqual(TEXT("press pool stays capped"), Domain->GrassStamps.Num(), UAcSpellGroundDomain::PressCount);

	// Spare slots only: live contacts and dropped objects keep their slots.
	TArray<FAcBiomeRestingPressV1::FStamp> Stamps;
	Stamps.SetNum(FAcBiomeRestingPressV1::MaxShaderStamps - 2);
	Stamps.Last().bCharacter = true;
	const int32 LastLive = Stamps.Num() - 1;
	Domain->AddGrassPresses(Stamps);
	TestEqual(TEXT("fills only spare slots"), Stamps.Num(), FAcBiomeRestingPressV1::MaxShaderStamps);
	TestTrue(TEXT("preserves existing live contact"), Stamps[LastLive].bCharacter);

	// Reduced environmental motion clears active tuft presses immediately.
	Domain->RefreshGrassPresses(FVector::ZeroVector, 11.1, 1.0f, false);
	TestTrue(TEXT("reduced motion clears tuft presses"), Domain->GrassStamps.IsEmpty());

	// Decal pool reuses the oldest slot in a crowded volley.
	for (int32 Index = 0; Index < UAcSpellGroundDomain::FrostCount + 3; ++Index)
	{
		UAcSpellGroundDomain::StampDecal(Domain->Frosts, FVector(Index * 50.0, 0.0, 0.0), 1.0f, 115.0f,
			20.0 + Index * 0.2);
	}
	double Oldest = 1e9;
	for (const UAcSpellGroundDomain::FRing& Frost : Domain->Frosts)
	{
		Oldest = FMath::Min(Oldest, Frost.StartSeconds);
	}
	TestTrue(TEXT("oldest frost bloom was evicted first"), Oldest >= 20.6 - 1e-4);
	return true;
}
#endif
