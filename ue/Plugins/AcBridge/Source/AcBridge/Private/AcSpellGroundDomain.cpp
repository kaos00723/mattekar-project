#include "AcSpellGroundDomain.h"

#include "AcBiomeDressingArtifact.h"
#include "AcAssetLibrary.h"
#include "AcBridgeLog.h"
#include "AcBridgeSubsystem.h"
#include "AcEnvironmentPresentationState.h"
#include "AcEnvironmentSpatialService.h"
#include "AcFrameContext.h"
#include "AcPresentationFrame.h"
#include "AcSeasonAssets.h"
#include "AcSeasonCover.ush"
#include "AcSeasonDomain.h"
#include "AcSpellWakeDomain.h"
#include "AcSpringPetalDomain.h"
#include "AcSurfaceResponseDomain.h"
#include "AcWeaponElementDomain.h"
#include "AcWorldStreamer.h"
#include "MattekarPlayerSettings.h"
#include "Util/AcFrameMath.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/DecalComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"

static TAutoConsoleVariable<int32> CVarSeasonsSpellGround(
	TEXT("ac.Seasons.SpellGround"), 1,
	TEXT("1: spells scour and blow seasonal ground at cast, along travel and at impact (#8207, #8503). ")
	TEXT("2: also log each event and why it marked the ground or not. 0: off."),
	ECVF_Default);

enum class EAcSpellGroundTestMode : uint8
{
	None,
	Impact,
	Cast,
	Track,
	Volley,
	Clear
};

// Dev command state to test impacts, cast rings, travel tracks and crowded volleys without a fight.
static EAcSpellGroundTestMode GAcSpellGroundTestMode = EAcSpellGroundTestMode::None;
static FName GAcSpellGroundTestStrike;
static double GAcSpellGroundTestStrikeAheadCm = 300.0;
static int32 GAcSpellGroundTestStrikeCount = 0;

static FAutoConsoleCommand GAcSpellGroundStrikeCommand(
	TEXT("ac.Seasons.SpellGround.Strike"),
	TEXT("Test seasonal spell ground effects in front of the player without a fight:\n")
	TEXT("  ac.Seasons.SpellGround.Strike [element] [metres] [count]            (impact only, default fire 3 1)\n")
	TEXT("  ac.Seasons.SpellGround.Strike cast [element] [count]                (cast windup ring)\n")
	TEXT("  ac.Seasons.SpellGround.Strike track [element] [metres] [count]      (cast ring + low bolt track + crater)\n")
	TEXT("  ac.Seasons.SpellGround.Strike volley [element] [metres] [count]     (many-caster volley fan for perf)\n")
	TEXT("  ac.Seasons.SpellGround.Strike clear                                 (clear active scour and marks)"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		if (Args.IsEmpty())
		{
			GAcSpellGroundTestMode = EAcSpellGroundTestMode::Impact;
			GAcSpellGroundTestStrike = TEXT("fire");
			GAcSpellGroundTestStrikeAheadCm = 300.0;
			GAcSpellGroundTestStrikeCount = 1;
			return;
		}
		const FString First = Args[0].ToLower();
		if (First == TEXT("clear"))
		{
			GAcSpellGroundTestMode = EAcSpellGroundTestMode::Clear;
			GAcSpellGroundTestStrike = NAME_None;
			GAcSpellGroundTestStrikeCount = 0;
			return;
		}
		if (First == TEXT("cast"))
		{
			GAcSpellGroundTestMode = EAcSpellGroundTestMode::Cast;
			GAcSpellGroundTestStrike = FName(Args.Num() > 1 ? *Args[1] : TEXT("fire"));
			GAcSpellGroundTestStrikeAheadCm = 0.0;
			GAcSpellGroundTestStrikeCount = Args.Num() > 2 ? FMath::Clamp(FCString::Atoi(*Args[2]), 1, 24) : 1;
			return;
		}
		if (First == TEXT("track"))
		{
			GAcSpellGroundTestMode = EAcSpellGroundTestMode::Track;
			GAcSpellGroundTestStrike = FName(Args.Num() > 1 ? *Args[1] : TEXT("fire"));
			GAcSpellGroundTestStrikeAheadCm = Args.Num() > 2 ? FMath::Clamp(FCString::Atod(*Args[2]), 3.0, 40.0) * 100.0 : 1600.0;
			GAcSpellGroundTestStrikeCount = Args.Num() > 3 ? FMath::Clamp(FCString::Atoi(*Args[3]), 1, 24) : 1;
			return;
		}
		if (First == TEXT("volley"))
		{
			GAcSpellGroundTestMode = EAcSpellGroundTestMode::Volley;
			GAcSpellGroundTestStrike = FName(Args.Num() > 1 ? *Args[1] : TEXT("fire"));
			GAcSpellGroundTestStrikeAheadCm = Args.Num() > 2 ? FMath::Clamp(FCString::Atod(*Args[2]), 3.0, 40.0) * 100.0 : 1800.0;
			GAcSpellGroundTestStrikeCount = Args.Num() > 3 ? FMath::Clamp(FCString::Atoi(*Args[3]), 1, 24) : 12;
			return;
		}
		GAcSpellGroundTestMode = EAcSpellGroundTestMode::Impact;
		GAcSpellGroundTestStrike = FName(*Args[0]);
		GAcSpellGroundTestStrikeAheadCm = Args.Num() > 1 ? FCString::Atod(*Args[1]) * 100.0 : 300.0;
		GAcSpellGroundTestStrikeCount = Args.Num() > 2 ? FMath::Clamp(FCString::Atoi(*Args[2]), 1, 64) : 1;
	}));

// Spatial queries are admitted per consumer and frame.
static const FName AcSpellGroundOwner(TEXT("Seasons.SpellGround"));
// A spell event further than this from the camera is not worth a scour stamp, puff, decal, shake or scatter, cm.
static constexpr double AcSpellGroundCameraReachCm = 4500.0;
// Hard per-frame caps so a crowded volley never blows the frame budget; the nearest events are kept. A ring spell
// lands nine strikes in one frame.
static constexpr int32 AcSpellGroundStrikesPerFrame = 12;
static constexpr int32 AcSpellGroundCastBurstsPerFrame = 4;
static constexpr int32 AcSpellGroundFlightStepsPerFrame = 12;
static constexpr int32 AcSpellGroundTrailEmitsPerFrame = 6;
// Distance a low-flying bolt travels between blowing powder/leaf/petal trail puffs, cm.
static constexpr double AcSpellGroundTrailStepEmitCm = 95.0;
// Minimum gap between Autumn/Spring cast-ring particle bursts per caster, s.
static constexpr double AcSpellGroundCastParticleCooldownSeconds = 0.22;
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
// Minimum visible Autumn leaf litter density to scatter ground leaves.
static constexpr float AcMinAutumnLitter = 0.05f;
// Simulated dev-command bolt speed, cm/s, and windup duration, s.
static constexpr double AcTestFlightWindupSeconds = 0.36;
static constexpr double AcTestFlightSpeedCmPerSecond = 1700.0;

bool AcSpellGround::FindMark(const FAcEnvironmentSpatialSampleV1& Spatial, double ImpactZ, FMark& OutMark,
	float MaxHeightCm)
{
	if (!Spatial.bTerrainHeightValid || Spatial.SkyExposure < MinSkyExposure)
	{
		return false;
	}
	const double Height = ImpactZ - Spatial.TerrainHeightAbsoluteCm;
	if (Height > MaxHeightCm || Height < -MaxStrikeDepthCm)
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

float AcSpellGround::TravelHeightFactor(double HeightCm)
{
	if (HeightCm < -MaxStrikeDepthCm || HeightCm > MaxTravelHeightCm)
	{
		return 0.0f;
	}
	const float Clamped = static_cast<float>(FMath::Max(0.0, HeightCm));
	return 1.0f - 0.45f * FMath::SmoothStep(40.0f, MaxTravelHeightCm, Clamped)
		- 0.55f * FMath::SmoothStep(155.0f, MaxTravelHeightCm, Clamped);
}

AcSpellGround::FScourMetrics AcSpellGround::ComputeCastRingMetrics(float Stage, float WakeStrength, float WakeReachCm)
{
	// Gentle baseline cast ring during windup (fires for every spell, including buffs and heals); war/void projectile
	// launches surge this ring to full war power via ComputeWarCastRingMetrics.
	const float ClampedStage = FMath::Clamp(Stage, 0.0f, 1.0f);
	const float ReachScale = FMath::Clamp(WakeReachCm / 450.0f, 0.75f, 1.20f);
	const float StrengthScale = FMath::Clamp(WakeStrength / 1.1f, 0.75f, 1.15f);
	FScourMetrics Metrics;
	Metrics.RadiusCm = FMath::Clamp(FMath::Lerp(110.0f, 190.0f, ClampedStage) * ReachScale, 100.0f, 220.0f);
	Metrics.Strength = FMath::Clamp(FMath::Lerp(0.40f, 0.68f, ClampedStage) * StrengthScale, 0.34f, 0.74f);
	Metrics.ParticleScale = FMath::Lerp(0.58f, 0.88f, ClampedStage);
	return Metrics;
}

AcSpellGround::FScourMetrics AcSpellGround::ComputeTrackMetrics(float WakeStrength, float WakeReachCm, float WakeSpread,
	float HeightFactor)
{
	const float Height = FMath::Clamp(HeightFactor, 0.0f, 1.0f);
	if (Height <= 0.0f || !(WakeStrength > 0.0f) || !(WakeReachCm > 0.0f))
	{
		return {};
	}
	const float BasePower = FMath::Clamp(0.42f + 0.28f * WakeStrength, 0.55f, 1.0f);
	const float BaseRadius = FMath::Clamp(WakeReachCm * 0.44f + FMath::Clamp(WakeSpread, 0.0f, 1.0f) * 35.0f, 75.0f, 210.0f);
	FScourMetrics Metrics;
	Metrics.RadiusCm = BaseRadius * (0.56f + 0.44f * Height);
	Metrics.Strength = FMath::Clamp(BasePower * Height, 0.0f, 1.0f);
	Metrics.ParticleScale = FMath::Clamp(WakeStrength / 1.6f, 0.70f, 1.60f) * (0.55f + 0.45f * Height);
	return Metrics;
}

AcSpellGround::FScourMetrics AcSpellGround::ComputeCraterMetrics(float WakeStrength, float WakeReachCm, float WakeSpread)
{
	const float SafeStrength = FMath::Max(WakeStrength, 0.8f);
	const float SafeReach = FMath::Max(WakeReachCm, 140.0f);
	const float SafeSpread = FMath::Clamp(WakeSpread, 0.0f, 1.0f);
	FScourMetrics Metrics;
	Metrics.RadiusCm = FMath::Clamp(SafeReach * 0.68f + SafeSpread * 95.0f, 135.0f, 360.0f);
	Metrics.Strength = FMath::Clamp(0.60f + 0.22f * SafeStrength, 0.75f, 1.0f);
	Metrics.ParticleScale = FMath::Clamp(SafeStrength / 1.6f, 0.75f, 1.75f);
	return Metrics;
}

void AcSpellGround::ResolveTestElementWake(FName Element, float& OutStrength, float& OutReachCm, float& OutSpread)
{
	const FString Lower = Element.ToString().ToLower();
	if (Lower == TEXT("blunt") || Lower == TEXT("force"))
	{
		OutStrength = 3.0f;
		OutReachCm = 400.0f;
		OutSpread = 0.7f;
	}
	else if (Lower == TEXT("ring") || Lower == TEXT("blast"))
	{
		OutStrength = 2.8f;
		OutReachCm = 380.0f;
		OutSpread = 0.85f;
	}
	else if (Lower == TEXT("slash") || Lower == TEXT("wind"))
	{
		OutStrength = 2.6f;
		OutReachCm = 300.0f;
		OutSpread = 0.45f;
	}
	else if (Lower == TEXT("pierce"))
	{
		OutStrength = 2.0f;
		OutReachCm = 250.0f;
		OutSpread = 0.3f;
	}
	else if (Lower == TEXT("fire") || Lower == TEXT("nether"))
	{
		OutStrength = 1.6f;
		OutReachCm = 220.0f;
		OutSpread = 0.4f;
	}
	else if (Lower == TEXT("frost"))
	{
		OutStrength = 1.6f;
		OutReachCm = 220.0f;
		OutSpread = 0.3f;
	}
	else if (Lower == TEXT("acid"))
	{
		OutStrength = 1.4f;
		OutReachCm = 200.0f;
		OutSpread = 0.3f;
	}
	else
	{
		OutStrength = 1.2f;
		OutReachCm = 180.0f;
		OutSpread = 0.3f;
	}
}

void UAcSpellGroundDomain::Initialize(UAcBridgeSubsystem& Owner)
{
	Assets = Owner.GetDomain<UAcAssetLibrary>();
	Season = Owner.GetDomain<UAcSeasonDomain>();
	SpellWakes = Owner.GetDomain<UAcSpellWakeDomain>();
	Streamer = Owner.GetDomain<UAcWorldStreamer>();
	SpringPetals = Owner.GetDomain<UAcSpringPetalDomain>();
	SurfaceResponse = Owner.GetDomain<UAcSurfaceResponseDomain>();
	WeaponElements = Owner.GetDomain<UAcWeaponElementDomain>();
}

void UAcSpellGroundDomain::Deinitialize()
{
	Clear(GetWorld());
	Assets = nullptr;
	Season = nullptr;
	SpellWakes = nullptr;
	Streamer = nullptr;
	SpringPetals = nullptr;
	SurfaceResponse = nullptr;
	WeaponElements = nullptr;
}

void UAcSpellGroundDomain::OnBridgeLost()
{
	Clear(GetWorld());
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
	bDecalMaterialsReady = false;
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

void UAcSpellGroundDomain::ClearScour(UWorld* World)
{
	for (FScourRecord& Record : Scours)
	{
		Record = FScourRecord{};
	}
	PendingScours.Reset();
	WeaponMelt = AcWeaponMelt::FState{};
	PublishedScour = AcSpellScour::FState{};
	if (bScourPublished && World && Assets && Assets->WorldOriginMPC)
	{
		if (UMaterialParameterCollectionInstance* WorldMpc = World->GetParameterCollectionInstance(Assets->WorldOriginMPC))
		{
			AcSpellScour::Write(*WorldMpc, PublishedScour);
		}
	}
	bScourPublished = false;
}

void UAcSpellGroundDomain::Clear(UWorld* World)
{
	ClearWinterRig();
	ClearScour(World);
	for (FGrassPress& Press : Presses)
	{
		Press = FGrassPress{};
	}
	GrassStamps.Reset();
	TrailStates.Reset();
	CastParticleCooldowns.Reset();
	CastWaveStates.Reset();
	RecentLaunches.Reset();
	TestFlights.Reset();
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
	UMaterialInterface* const DecalParents[] = {Melt, Frost};
	RequestDecalShaders(DecalParents);
	return true;
}

bool UAcSpellGroundDomain::Puff(UWorld& World, const FVector& Ground, const FVector& Direction, float Cover,
	float Scale, EPuffMode Mode, float SideSign, bool bMayRecycle)
{
	// A strike's own puff never waits on the trail and cast-ring budget: the strike cap bounds it.
	if ((!bMayRecycle && PuffsEmittedThisFrame >= MaxPuffsThisFrame) || Puffs.IsEmpty())
	{
		return false;
	}
	const double Now = World.GetTimeSeconds();
	const int32 PoolLimit = FMath::Clamp(ActivePuffCap, 1, Puffs.Num());
	int32 ChosenIndex = INDEX_NONE;
	int32 FreeCount = 0;
	for (int32 Offset = 0; Offset < PoolLimit; ++Offset)
	{
		const int32 Index = (NextPuff + Offset) % PoolLimit;
		if (Puffs[Index] && !Puffs[Index]->IsActive())
		{
			ChosenIndex = ChosenIndex == INDEX_NONE ? Index : ChosenIndex;
			++FreeCount;
		}
	}
	// Trail and cast-ring powder leave a few slots free for the strikes that follow them.
	const int32 StrikeReserve = FMath::Max(1, PoolLimit / 6);
	if (!bMayRecycle && Mode != EPuffMode::Impact && FreeCount <= StrikeReserve)
	{
		return false;
	}
	if (ChosenIndex == INDEX_NONE)
	{
		if (!bMayRecycle)
		{
			return false;
		}
		// Every slot is in the air: a strike restarts the oldest puff, never one thrown this frame.
		double OldestStart = Now;
		for (int32 Index = 0; Index < PoolLimit; ++Index)
		{
			if (Puffs[Index] && PuffStartSeconds[Index] < OldestStart)
			{
				OldestStart = PuffStartSeconds[Index];
				ChosenIndex = Index;
			}
		}
	}
	if (ChosenIndex == INDEX_NONE || !Puffs[ChosenIndex])
	{
		return false;
	}
	UNiagaraComponent* Slot = Puffs[ChosenIndex];
	if (Slot->IsActive())
	{
		// Activate(true) on a live puff resets it but keeps its bursts still in the air: two puffs' bursts then
		// overflow the stateless emitters' eight spawn infos and particles flicker or go missing (#8622).
		Slot->DeactivateImmediate();
	}
	NextPuff = (ChosenIndex + 1) % PoolLimit;
	PuffStartSeconds[ChosenIndex] = Now;
	if (!bMayRecycle)
	{
		++PuffsEmittedThisFrame;
	}
	const float ClampedScale = FMath::Clamp(Scale * PuffQualityScale, 0.45f, 1.85f);
	const FVector2D Along = FVector2D(Direction.X, Direction.Y).GetSafeNormal();
	const FVector2D Right(-Along.Y, Along.X);
	const double Yaw = Along.IsNearlyZero() ? 0.0 : FMath::RadiansToDegrees(FMath::Atan2(Along.Y, Along.X));
	Slot->SetWorldLocationAndRotation(Ground - FVector(World.OriginLocation) + FVector(0.0, 0.0, 12.0),
		FRotator(0.0, Yaw, 0.0));

	if (Mode == EPuffMode::CastRing)
	{
		// Radial snow jet blasted outward from the expanding cast-ring perimeter.
		Slot->SetVariableVec3(TEXT("User.ReleaseExtent"), FVector(48.0 * ClampedScale, 72.0 * ClampedScale, 12.0));
		for (int32 Weight = 1; Weight <= 4; ++Weight)
		{
			Slot->SetVariableInt(FName(*FString::Printf(TEXT("User.Mist%d"), Weight)),
				FMath::RoundToInt(Weight * 8.0f * ClampedScale));
			Slot->SetVariableInt(FName(*FString::Printf(TEXT("User.Powder%d"), Weight)),
				FMath::RoundToInt(Weight * 12.0f * ClampedScale));
		}
		Slot->SetVariableVec2(TEXT("User.ReleaseScale"), FVector2D(0.92 * ClampedScale, 0.92 * ClampedScale));
		const FVector Kick = FVector(Along * (300.0 * ClampedScale), 0.0) + FVector::UpVector * (145.0 * ClampedScale);
		Slot->SetVariableVec3(TEXT("User.ReleaseKick"), Kick);
		Slot->SetVariableVec3(TEXT("User.ReleaseTravel"), FVector(190.0 * ClampedScale, 0.0, 48.0 * ClampedScale));
	}
	else if (Mode == EPuffMode::Trail)
	{
		// Swept plume blasted outward from the leading edge of a low-flying bolt's track.
		Slot->SetVariableVec3(TEXT("User.ReleaseExtent"), FVector(46.0 * ClampedScale, 42.0 * ClampedScale, 12.0));
		for (int32 Weight = 1; Weight <= 4; ++Weight)
		{
			Slot->SetVariableInt(FName(*FString::Printf(TEXT("User.Mist%d"), Weight)),
				FMath::RoundToInt(Weight * 7.0f * ClampedScale));
			Slot->SetVariableInt(FName(*FString::Printf(TEXT("User.Powder%d"), Weight)),
				FMath::RoundToInt(Weight * 10.0f * ClampedScale));
		}
		Slot->SetVariableVec2(TEXT("User.ReleaseScale"), FVector2D(0.88 * ClampedScale, 0.88 * ClampedScale));
		const FVector Kick = FVector(Along * (265.0 * ClampedScale), 0.0) + FVector::UpVector * (148.0 * ClampedScale);
		Slot->SetVariableVec3(TEXT("User.ReleaseKick"), Kick);
		Slot->SetVariableVec3(TEXT("User.ReleaseTravel"), FVector(165.0 * ClampedScale, 0.0, 44.0 * ClampedScale));
	}
	else
	{
		// Impact burst: explosive outward spray of snow thrown off the expanding crater rim.
		Slot->SetVariableVec3(TEXT("User.ReleaseExtent"), FVector(65.0 * ClampedScale, 65.0 * ClampedScale, 14.0));
		for (int32 Weight = 1; Weight <= 4; ++Weight)
		{
			Slot->SetVariableInt(FName(*FString::Printf(TEXT("User.Mist%d"), Weight)),
				FMath::RoundToInt(Weight * 11.0f * ClampedScale));
			Slot->SetVariableInt(FName(*FString::Printf(TEXT("User.Powder%d"), Weight)),
				FMath::RoundToInt(Weight * 15.0f * ClampedScale));
		}
		Slot->SetVariableVec2(TEXT("User.ReleaseScale"), FVector2D(1.0 * ClampedScale, 1.0 * ClampedScale));
		const FVector Kick = FVector(Along * (275.0 * ClampedScale), 0.0) + FVector::UpVector * (230.0 * ClampedScale);
		Slot->SetVariableVec3(TEXT("User.ReleaseKick"), Kick);
		Slot->SetVariableVec3(TEXT("User.ReleaseTravel"), FVector(175.0 * ClampedScale, 0.0, 62.0 * ClampedScale));
	}
	// Crisp sunlit snow tint so blasted powder reads brightly against both dark bare earth and settled snow.
	Slot->SetVariableLinearColor(TEXT("User.ContactTint"), FLinearColor(0.82f, 0.89f, 0.98f, 0.98f * Cover));
	Slot->Activate(true);
	return true;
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

bool UAcSpellGroundDomain::IsSpringFlowerMeadow(const FVector& GroundAbsCm, uint32 LandblockWord) const
{
	if (!Streamer || Streamer->IsWinterClimateProtected(LandblockWord))
	{
		return false;
	}
	const float Stage = AcSeasonSpringStageAtUe(static_cast<float>(GroundAbsCm.Y), static_cast<float>(GroundAbsCm.Z));
	if (AcSeasonSpringBloom(AC_SPRING_SPECIES_FLOWERS, Stage) <= 0.0f)
	{
		return false;
	}
	constexpr double BlockCm = AcUtil::AcLandblockMeters * AcUtil::AcToUe;
	const int32 LbX = static_cast<int32>((LandblockWord >> 8) & 0xffu);
	const int32 LbY = static_cast<int32>(LandblockWord & 0xffu);
	const FVector LocalMeters(
		FMath::Clamp((GroundAbsCm.X - LbX * BlockCm) / AcUtil::AcToUe, 0.0, 191.99),
		FMath::Clamp((-GroundAbsCm.Y - LbY * BlockCm) / AcUtil::AcToUe, 0.0, 191.99),
		GroundAbsCm.Z / AcUtil::AcToUe);
	float Climate = 0.0f;
	float Snow = 0.0f;
	float Exposure = 1.0f;
	float Road = 0.0f;
	uint8 Type = 0;
	if (!Streamer->TrySampleEnvironmentSurface(LandblockWord, LocalMeters, -1.0f, Climate, Snow, Exposure, Road, Type))
	{
		return false;
	}
	const bool bMeadowTerrain = Type == 1 || Type == 3 || Type == 9 || Type == 21;
	return bMeadowTerrain && Exposure >= AcSpellGround::MinSkyExposure && Road < 0.25f;
}

void UAcSpellGroundDomain::AdvanceTestFlights(const UWorld& World, float Dt,
	TArray<FAcSpellCastBurst, TInlineAllocator<8>>& OutCastBursts,
	TArray<FAcSpellFlightStep, TInlineAllocator<12>>& OutFlightSteps,
	TArray<FAcSpellImpact, TInlineAllocator<8>>& OutImpacts)
{
	if (TestFlights.IsEmpty())
	{
		return;
	}
	const double SafeDt = FMath::Clamp(static_cast<double>(Dt), 0.005, 0.1);
	for (int32 Index = TestFlights.Num() - 1; Index >= 0; --Index)
	{
		FTestFlight& Flight = TestFlights[Index];
		Flight.ElapsedSeconds += SafeDt;
		if (Flight.bIncludeCastRing && Flight.ElapsedSeconds <= AcTestFlightWindupSeconds)
		{
			const float Progress = static_cast<float>(FMath::Clamp(Flight.ElapsedSeconds / AcTestFlightWindupSeconds, 0.0, 1.0));
			const int32 StageBucket = Progress < 0.35f ? 1 : (Progress < 0.72f ? 2 : 3);
			if (StageBucket > Flight.WindupStageSent)
			{
				Flight.WindupStageSent = StageBucket;
				const float Stage = StageBucket == 1 ? 0.25f : (StageBucket == 2 ? 0.65f : 1.0f);
				OutCastBursts.Add({Flight.SyntheticCasterKey, Flight.OriginAbsoluteCm + FVector(0.0, 0.0, 110.0),
					Stage, FMath::Lerp(0.55f, 1.5f, Stage), FMath::Lerp(300.0f, 600.0f, Stage)});
			}
			continue;
		}
		if (Flight.bIncludeCastRing && Flight.WindupStageSent < 3)
		{
			Flight.WindupStageSent = 3;
			OutCastBursts.Add({Flight.SyntheticCasterKey, Flight.OriginAbsoluteCm + FVector(0.0, 0.0, 110.0),
				1.0f, 1.5f, 600.0f});
		}
		const double PrevDist = Flight.TraveledCm;
		const double NextDist = FMath::Min(Flight.TotalDistanceCm, PrevDist + AcTestFlightSpeedCmPerSecond * SafeDt);
		Flight.TraveledCm = NextDist;
		auto FollowGround = [&World](const FVector& Base)
		{
			const double GroundZ = TraceGround(World, Base + FVector(0.0, 0.0, 220.0), 600.0f);
			return FMath::IsNaN(GroundZ) ? Base + FVector(0.0, 0.0, 110.0) : FVector(Base.X, Base.Y, GroundZ + 110.0);
		};
		const FVector StartPos = Flight.bHasLastPos
			? Flight.LastPosAbsoluteCm
			: FollowGround(Flight.OriginAbsoluteCm + Flight.Direction * PrevDist);
		const FVector EndPos = FollowGround(Flight.OriginAbsoluteCm + Flight.Direction * NextDist);
		Flight.LastPosAbsoluteCm = EndPos;
		Flight.bHasLastPos = true;
		if (NextDist > PrevDist + 1.0)
		{
			OutFlightSteps.Add({Flight.SyntheticObjectId, StartPos, EndPos, Flight.Direction,
				Flight.Element, Flight.Strength, Flight.ReachCm, Flight.Spread});
		}
		if (NextDist >= Flight.TotalDistanceCm - 0.1)
		{
			OutImpacts.Add({EndPos, Flight.Direction, Flight.Element, Flight.Strength, Flight.ReachCm, Flight.Spread});
			TestFlights.RemoveAtSwap(Index);
		}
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

void UAcSpellGroundDomain::ConsumeTestCommand(UWorld& World, const FVector& Origin,
	const APlayerCameraManager* Camera, const FAcCoherentPresentationFrameV1& Presentation,
	TArray<FAcSpellCastBurst, TInlineAllocator<8>>& OutCastBursts,
	TArray<FAcSpellImpact, TInlineAllocator<8>>& OutImpacts)
{
	if (GAcSpellGroundTestMode == EAcSpellGroundTestMode::Clear)
	{
		Clear(&World);
		GAcSpellGroundTestMode = EAcSpellGroundTestMode::None;
		return;
	}
	if (GAcSpellGroundTestMode == EAcSpellGroundTestMode::None || GAcSpellGroundTestStrikeCount <= 0 ||
		!Camera || !Presentation.bHavePlayerPose)
	{
		return;
	}
	const FVector Ahead = FVector(Camera->GetCameraRotation().Vector().GetSafeNormal2D());
	const FVector Right(-Ahead.Y, Ahead.X, 0.0);
	const FVector PlayerAbs = Presentation.PlayerUeLocation + Origin;
	float WakeStrength = 1.6f;
	float WakeReach = 220.0f;
	float WakeSpread = 0.4f;
	AcSpellGround::ResolveTestElementWake(GAcSpellGroundTestStrike, WakeStrength, WakeReach, WakeSpread);
	if (GAcSpellGroundTestMode == EAcSpellGroundTestMode::Impact)
	{
		const FVector Base = PlayerAbs + Ahead * GAcSpellGroundTestStrikeAheadCm + FVector(0.0, 0.0, 100.0);
		for (int32 Index = 0; Index < GAcSpellGroundTestStrikeCount; ++Index)
		{
			FVector Offset{FVector::ZeroVector};
			if (GAcSpellGroundTestStrikeCount > 1)
			{
				const double Angle = (UE_TWO_PI * Index) / GAcSpellGroundTestStrikeCount;
				const double Radius = 120.0 + 40.0 * (Index % 3);
				Offset = Ahead * (FMath::Cos(Angle) * Radius) + Right * (FMath::Sin(Angle) * Radius);
			}
			OutImpacts.Add({Base + Offset, Ahead, GAcSpellGroundTestStrike, WakeStrength, WakeReach, WakeSpread});
		}
	}
	else if (GAcSpellGroundTestMode == EAcSpellGroundTestMode::Cast)
	{
		for (int32 Index = 0; Index < GAcSpellGroundTestStrikeCount; ++Index)
		{
			FVector Offset{FVector::ZeroVector};
			if (GAcSpellGroundTestStrikeCount > 1)
			{
				const double Angle = (UE_TWO_PI * Index) / GAcSpellGroundTestStrikeCount;
				Offset = Ahead * (FMath::Cos(Angle) * 380.0) + Right * (FMath::Sin(Angle) * 380.0);
			}
			const uint64 CasterKey = (0xF0000000ull << 32) | static_cast<uint64>(NextTestObjectId++);
			OutCastBursts.Add({CasterKey, PlayerAbs + Offset + FVector(0.0, 0.0, 110.0), 1.0f,
				FMath::Max(1.5f, WakeStrength * 0.65f), FMath::Max(450.0f, WakeReach * 1.6f)});
		}
	}
	else if (GAcSpellGroundTestMode == EAcSpellGroundTestMode::Track ||
		GAcSpellGroundTestMode == EAcSpellGroundTestMode::Volley)
	{
		const int32 Count = GAcSpellGroundTestStrikeCount;
		const bool bVolley = GAcSpellGroundTestMode == EAcSpellGroundTestMode::Volley;
		for (int32 Index = 0; Index < Count && TestFlights.Num() < 24; ++Index)
		{
			const double SpreadAngle = Count == 1 ? 0.0
				: (bVolley ? (UE_TWO_PI * Index) / Count
					: FMath::Lerp(-0.35, 0.35, static_cast<double>(Index) / FMath::Max(1, Count - 1)));
			const FVector Dir = (Ahead * FMath::Cos(SpreadAngle) + Right * FMath::Sin(SpreadAngle)).GetSafeNormal();
			const FVector LateralOffset = bVolley ? Dir * 220.0
				: (Count == 1 ? Ahead * 120.0 : Right * ((Index - 0.5 * (Count - 1)) * 180.0) + Ahead * 120.0);
			FTestFlight Flight;
			Flight.SyntheticObjectId = NextTestObjectId++;
			Flight.SyntheticCasterKey = (0xF1000000ull << 32) | static_cast<uint64>(Flight.SyntheticObjectId);
			Flight.OriginAbsoluteCm = PlayerAbs + LateralOffset;
			Flight.Direction = Dir;
			Flight.Element = GAcSpellGroundTestStrike;
			Flight.Strength = WakeStrength;
			Flight.ReachCm = WakeReach;
			Flight.Spread = WakeSpread;
			Flight.TotalDistanceCm = GAcSpellGroundTestStrikeAheadCm;
			Flight.bIncludeCastRing = true;
			TestFlights.Add(Flight);
		}
	}
	GAcSpellGroundTestMode = EAcSpellGroundTestMode::None;
	GAcSpellGroundTestStrike = NAME_None;
	GAcSpellGroundTestStrikeCount = 0;
}

bool UAcSpellGroundDomain::QueryTracedSpatial(const UWorld& World, const FVector& Origin,
	uint64 EnvironmentGeneration, const FVector& AbsoluteCm, float MaxTraceHeightCm,
	FAcEnvironmentSpatialSampleV1& OutSpatial, double& OutHeightfieldZ) const
{
	if (Streamer && Streamer->IsInAnyEnvCell(AbsoluteCm - Origin))
	{
		return false;
	}
	const bool bSampled = SurfaceResponse->QueryEnvironmentSpatialSample(AcSpellGroundOwner,
		EnvironmentGeneration, AbsoluteCm, OutSpatial);
	OutHeightfieldZ = OutSpatial.TerrainHeightAbsoluteCm;
	if (bSampled && OutSpatial.bTerrainHeightValid)
	{
		const double TracedZ = TraceGround(World, AbsoluteCm, MaxTraceHeightCm);
		OutSpatial.bTerrainHeightValid = !FMath::IsNaN(TracedZ);
		OutSpatial.TerrainHeightAbsoluteCm = static_cast<float>(TracedZ);
	}
	return bSampled;
}

void UAcSpellGroundDomain::ProcessCastBursts(UWorld& World, const FVector& Origin, const FVector& Eye, double Now,
	uint64 EnvironmentGeneration, float SeasonWeight, bool bWinter, bool bSpring, bool bAutumn, bool bMotion,
	bool bReport, TConstArrayView<FAcSpellCastBurst> CastBursts)
{
	TArray<FVector, TInlineAllocator<16>> Positions;
	for (const FAcSpellCastBurst& Burst : CastBursts)
	{
		Positions.Add(Burst.AbsoluteCm);
	}
	TArray<int32> Selected;
	AcSpellGround::SelectNearestEvents(Positions, Eye, AcSpellGroundCameraReachCm, AcSpellGroundCastBurstsPerFrame,
		Selected);
	for (const int32 BurstIndex : Selected)
	{
		const FAcSpellCastBurst& Burst = CastBursts[BurstIndex];
		FAcEnvironmentSpatialSampleV1 Spatial;
		double SampledZ = 0.0;
		const bool bSampled = QueryTracedSpatial(World, Origin, EnvironmentGeneration, Burst.AbsoluteCm,
			AcSpellGround::MaxStrikeHeightCm, Spatial, SampledZ);
		const bool bProtected = bSampled && Streamer && Streamer->IsWinterClimateProtected(Spatial.LandblockWord);
		const AcSpellGround::FScourMetrics Metrics = AcSpellGround::ComputeCastRingMetrics(
			Burst.Stage, Burst.Strength, Burst.ReachCm);
		double* LastEmit = CastParticleCooldowns.Find(Burst.CasterKey);
		const bool bCanEmitParticles = bMotion && (!LastEmit || (Now - *LastEmit) >= AcSpellGroundCastParticleCooldownSeconds);
		bool bScoured = false;

		if (bWinter)
		{
			AcSpellGround::FMark Mark;
			if (bSampled && !bProtected && AcSpellGround::FindMark(Spatial, Burst.AbsoluteCm.Z, Mark))
			{
				const FVector Ground(Burst.AbsoluteCm.X, Burst.AbsoluteCm.Y, Mark.GroundZ);
				StampCastRingScour(Burst.CasterKey, Ground, Metrics.RadiusCm, Metrics.Strength * Mark.Cover, Now,
					ActiveScourCap);
				bScoured = true;
				if (bMotion)
				{
					FCastWaveState& Wave = CastWaveStates.FindOrAdd(Burst.CasterKey);
					Wave.GroundAbsoluteCm = Ground;
					Wave.LastSurgeSeconds = Now;
					Wave.Cover = Mark.Cover;
					Wave.ParticleScale = Metrics.ParticleScale;
				}
			}
		}
		else if (bAutumn)
		{
			float GroundZ = 0.0f;
			if (bSampled && AcSpellGround::FindOpenGround(Spatial, Burst.AbsoluteCm.Z,
				AcSpellGround::MaxStrikeHeightCm, bProtected, GroundZ))
			{
				const FVector Ground(Burst.AbsoluteCm.X, Burst.AbsoluteCm.Y, GroundZ);
				StampCastRingScour(Burst.CasterKey, Ground, Metrics.RadiusCm, Metrics.Strength, Now, ActiveScourCap);
				bScoured = true;
				if (bCanEmitParticles && Streamer && SpringPetals)
				{
					float Turn = 0.5f;
					const float Litter = Streamer->LeafLitterLevel(Ground - Origin, Metrics.RadiusCm, SeasonWeight, Turn);
					if (Litter >= AcMinAutumnLitter)
					{
						SpringPetals->ScatterAutumnLeaves(World, Ground, FVector::ZeroVector, Litter,
							Burst.Stage >= 0.6f, Turn, false, Metrics.RadiusCm * 0.75f,
							FMath::RoundToInt(FMath::Lerp(5.0f, 10.0f, Burst.Stage)));
						CastParticleCooldowns.Add(Burst.CasterKey, Now);
					}
				}
			}
		}
		else if (bSpring)
		{
			float GroundZ = 0.0f;
			if (bSampled && bCanEmitParticles && SpringPetals &&
				AcSpellGround::FindOpenGround(Spatial, Burst.AbsoluteCm.Z,
					AcSpellGround::MaxSpringStrikeHeightCm, bProtected, GroundZ))
			{
				const FVector Ground(Burst.AbsoluteCm.X, Burst.AbsoluteCm.Y, GroundZ);
				int32 Petals = 0;
				if (Burst.AbsoluteCm.Z - GroundZ <= AcSpellGround::MaxStrikeHeightCm &&
					IsSpringFlowerMeadow(Ground, Spatial.LandblockWord))
				{
					Petals += SpringPetals->ScatterSpringMeadowPetals(World, Ground, FVector::ZeroVector,
						Metrics.RadiusCm * 0.75f, FMath::RoundToInt(FMath::Lerp(7.0f, 13.0f, Burst.Stage)),
						Burst.Stage >= 0.6f, false);
				}
				Petals += SpringPetals->ShakeCrowns(World, Burst.AbsoluteCm, FVector::ZeroVector,
					FMath::Min(AcSpringShakeRangeCm, Metrics.RadiusCm * 2.5f), Burst.Stage >= 0.6f);
				if (Petals > 0)
				{
					CastParticleCooldowns.Add(Burst.CasterKey, Now);
				}
			}
		}
		if (bReport)
		{
			UE_LOG(LogAcBridge, Display, TEXT("SpellGround: cast stage=%.2f at %s scour=%d(r=%.0f str=%.2f) cover=%.2f"),
				Burst.Stage, *Burst.AbsoluteCm.ToCompactString(), bScoured ? 1 : 0, Metrics.RadiusCm, Metrics.Strength,
				Spatial.VisibleSnowCover);
		}
	}
}

void UAcSpellGroundDomain::ProcessFlightSteps(UWorld& World, const FVector& Origin, const FVector& Eye, double Now,
	uint64 EnvironmentGeneration, float SeasonWeight, bool bWinter, bool bSpring, bool bAutumn, bool bMotion,
	bool bReport, TConstArrayView<FAcSpellFlightStep> FlightSteps)
{
	TArray<FVector, TInlineAllocator<32>> Positions;
	for (const FAcSpellFlightStep& Step : FlightSteps)
	{
		Positions.Add(Step.EndAbsoluteCm);
	}
	TArray<int32> Selected;
	AcSpellGround::SelectNearestEvents(Positions, Eye, AcSpellGroundCameraReachCm, AcSpellGroundFlightStepsPerFrame,
		Selected);
	int32 TrailEmits = 0;
	for (const int32 StepIndex : Selected)
	{
		const FAcSpellFlightStep& Step = FlightSteps[StepIndex];
		FAcEnvironmentSpatialSampleV1 Spatial;
		double SampledZ = 0.0;
		const bool bSampled = QueryTracedSpatial(World, Origin, EnvironmentGeneration, Step.EndAbsoluteCm,
			AcSpellGround::MaxTravelHeightCm, Spatial, SampledZ);
		const bool bProtected = bSampled && Streamer && Streamer->IsWinterClimateProtected(Spatial.LandblockWord);
		const bool bForceWind = AcSpellGround::IsForceOrWindElement(Step.Element);
		const double StepLength2D = FVector::Dist2D(Step.StartAbsoluteCm, Step.EndAbsoluteCm);
		const bool bFirstFlightStep = !TrailStates.Contains(Step.ObjectId);
		if (bFirstFlightStep)
		{
			FTrailEmitState& InitState = TrailStates.Add(Step.ObjectId);
			InitState.LastSeenSeconds = Now;
		}

		auto HandleFirstStepLaunch = [&](const FVector& StartGround, float Cover)
		{
			if (!bFirstFlightStep)
			{
				return;
			}
			if (bWinter || bAutumn)
			{
				SurgeCastRingForLaunch(StartGround, Step.Strength, Step.ReachCm, Cover, Now, ActiveScourCap,
					bWinter, bMotion, Step.Direction);
			}
			const AcSpellGround::FLaunchClusterResult Cluster = RecordAndClassifyLaunch(
				Step.ObjectId, StartGround, Step.Direction, Step.Element, Now);
			if (Cluster.Shape == AcSpellGround::ELaunchClusterShape::Ring && (bWinter || bAutumn))
			{
				const float RingRadius = FMath::Clamp(Step.ReachCm * 2.0f + 40.0f, 400.0f, 540.0f);
				const float RingStrength = FMath::Clamp(0.86f + 0.06f * Step.Strength, 0.86f, 1.0f) * Cover;
				const bool bNewBlast = StampAreaBlastScour(Cluster.CenterAbsoluteCm, Cluster.CenterAbsoluteCm,
					RingRadius, RingStrength, Now, ActiveScourCap);
				if (bNewBlast && bWinter && bMotion)
				{
					for (int32 DirIndex = 0; DirIndex < 4; ++DirIndex)
					{
						const float Angle = DirIndex * (UE_HALF_PI);
						const FVector Out(FMath::Cos(Angle), FMath::Sin(Angle), 0.0);
						Puff(World, Cluster.CenterAbsoluteCm + Out * 160.0, Out, Cover, 1.35f, EPuffMode::CastRing, 1.0f);
					}
				}
				if (bReport)
				{
					UE_LOG(LogAcBridge, Display, TEXT("SpellGround: shape=ring element=%s bolts=%d r=%.0f str=%.2f"),
						*Step.Element.ToString(), Cluster.Count, RingRadius, RingStrength);
				}
			}
			else if (Cluster.Shape == AcSpellGround::ELaunchClusterShape::BlastOrWall && (bWinter || bAutumn))
			{
				const float BlastRadius = FMath::Clamp(Step.ReachCm * 0.95f, 195.0f, 320.0f);
				const float BlastStrength = FMath::Clamp(0.78f + 0.08f * Step.Strength, 0.80f, 1.0f) * Cover;
				StampAreaBlastScour(Cluster.SpanStartAbsoluteCm, Cluster.SpanEndAbsoluteCm, BlastRadius,
					BlastStrength, Now, ActiveScourCap);
				if (bReport)
				{
					UE_LOG(LogAcBridge, Display, TEXT("SpellGround: shape=blast element=%s bolts=%d r=%.0f str=%.2f"),
						*Step.Element.ToString(), Cluster.Count, BlastRadius, BlastStrength);
				}
			}
		};

		auto AdvanceTrailEmit = [&](float& OutSideSign) -> bool
		{
			if (!bMotion || TrailEmits >= AcSpellGroundTrailEmitsPerFrame)
			{
				return false;
			}
			FTrailEmitState& State = TrailStates.FindOrAdd(Step.ObjectId);
			State.LastSeenSeconds = Now;
			State.AccumulatedCm += StepLength2D;
			if (State.AccumulatedCm < AcSpellGroundTrailStepEmitCm)
			{
				return false;
			}
			State.AccumulatedCm = FMath::Fmod(State.AccumulatedCm, AcSpellGroundTrailStepEmitCm);
			OutSideSign = State.SideSign;
			State.SideSign = -State.SideSign;
			++TrailEmits;
			return true;
		};

		if (bWinter)
		{
			AcSpellGround::FMark Mark;
			if (bSampled && !bProtected &&
				AcSpellGround::FindMark(Spatial, Step.EndAbsoluteCm.Z, Mark, AcSpellGround::MaxTravelHeightCm))
			{
				const FVector StartGround(Step.StartAbsoluteCm.X, Step.StartAbsoluteCm.Y, Mark.GroundZ);
				const FVector EndGround(Step.EndAbsoluteCm.X, Step.EndAbsoluteCm.Y, Mark.GroundZ);
				HandleFirstStepLaunch(StartGround, Mark.Cover);
				const float HeightFactor = AcSpellGround::TravelHeightFactor(Step.EndAbsoluteCm.Z - Mark.GroundZ);
				const AcSpellGround::FScourMetrics Metrics = AcSpellGround::ComputeTrackMetrics(
					Step.Strength, Step.ReachCm, Step.Spread, HeightFactor);
				if (Metrics.Strength > 0.05f)
				{
					StampTrackScour(Step.ObjectId, StartGround, EndGround, Metrics.RadiusCm,
						Metrics.Strength * Mark.Cover, Now, ActiveScourCap, bFirstFlightStep);
					float SideSign = 1.0f;
					if (AdvanceTrailEmit(SideSign))
					{
						const FVector Forward2D = FVector(Step.Direction.X, Step.Direction.Y, 0.0).GetSafeNormal();
						const FVector Right2D(-Forward2D.Y, Forward2D.X, 0.0);
						const double FlankOffset = Metrics.RadiusCm * 0.52;
						for (const float Side : {SideSign, -SideSign})
						{
							const FVector OutDir = (Right2D * (Side * 0.82) + Forward2D * 0.57).GetSafeNormal();
							const FVector EdgePos = EndGround + Right2D * (Side * FlankOffset);
							Puff(World, EdgePos, OutDir, Mark.Cover, Metrics.ParticleScale, EPuffMode::Trail, Side);
						}
					}
				}
			}
		}
		else if (bAutumn)
		{
			float GroundZ = 0.0f;
			if (bSampled && AcSpellGround::FindOpenGround(Spatial, Step.EndAbsoluteCm.Z,
				AcSpellGround::MaxTravelHeightCm, bProtected, GroundZ))
			{
				const FVector StartGround(Step.StartAbsoluteCm.X, Step.StartAbsoluteCm.Y, GroundZ);
				const FVector EndGround(Step.EndAbsoluteCm.X, Step.EndAbsoluteCm.Y, GroundZ);
				HandleFirstStepLaunch(StartGround, 1.0f);
				const float HeightFactor = AcSpellGround::TravelHeightFactor(Step.EndAbsoluteCm.Z - GroundZ);
				const AcSpellGround::FScourMetrics Metrics = AcSpellGround::ComputeTrackMetrics(
					Step.Strength, Step.ReachCm, Step.Spread, HeightFactor);
				if (Metrics.Strength > 0.05f)
				{
					StampTrackScour(Step.ObjectId, StartGround, EndGround, Metrics.RadiusCm, Metrics.Strength, Now,
						ActiveScourCap, bFirstFlightStep);
					float SideSign = 1.0f;
					if (Streamer && SpringPetals && AdvanceTrailEmit(SideSign))
					{
						float Turn = 0.5f;
						const float Litter = Streamer->LeafLitterLevel(EndGround - Origin,
							FMath::Max(140.0f, Metrics.RadiusCm), SeasonWeight, Turn);
						if (Litter >= AcMinAutumnLitter)
						{
							SpringPetals->ScatterAutumnLeaves(World, EndGround, Step.Direction, Litter, bForceWind,
								Turn, true, Metrics.RadiusCm * 0.85f, bForceWind ? 8 : 5);
						}
					}
				}
			}
		}
		else if (bSpring)
		{
			float GroundZ = 0.0f;
			if (bSampled && bMotion && SpringPetals &&
				AcSpellGround::FindOpenGround(Spatial, Step.EndAbsoluteCm.Z,
					AcSpellGround::MaxTravelHeightCm, bProtected, GroundZ))
			{
				const float HeightFactor = AcSpellGround::TravelHeightFactor(Step.EndAbsoluteCm.Z - GroundZ);
				const AcSpellGround::FScourMetrics Metrics = AcSpellGround::ComputeTrackMetrics(
					Step.Strength, Step.ReachCm, Step.Spread, HeightFactor);
				float SideSign = 1.0f;
				if (Metrics.Strength > 0.05f && AdvanceTrailEmit(SideSign))
				{
					const FVector EndGround(Step.EndAbsoluteCm.X, Step.EndAbsoluteCm.Y, GroundZ);
					if (IsSpringFlowerMeadow(EndGround, Spatial.LandblockWord))
					{
						SpringPetals->ScatterSpringMeadowPetals(World, EndGround, Step.Direction,
							Metrics.RadiusCm * 0.9f, bForceWind ? 12 : 8, bForceWind, true);
					}
					SpringPetals->ShakeCrowns(World, Step.EndAbsoluteCm, Step.Direction,
						FMath::Min(AcSpringShakeRangeCm, Metrics.RadiusCm * 4.0f), bForceWind);
				}
			}
		}
	}
}

void UAcSpellGroundDomain::ProcessImpacts(UWorld& World, const FVector& Origin, const FVector& Eye, double Now,
	uint64 EnvironmentGeneration, float SeasonWeight, bool bWinter, bool bSpring, bool bAutumn, bool bMotion,
	bool bReport, TConstArrayView<FAcSpellImpact> Impacts)
{
	const float TraceHeightCm = (bSpring || bAutumn) ? AcSpellGround::MaxSpringStrikeHeightCm : AcSpellGround::MaxStrikeHeightCm;
	TArray<FVector, TInlineAllocator<32>> Positions;
	for (const FAcSpellImpact& Impact : Impacts)
	{
		Positions.Add(Impact.AbsoluteCm);
	}
	TArray<int32> Selected;
	AcSpellGround::SelectNearestEvents(Positions, Eye, AcSpellGroundCameraReachCm, AcSpellGroundStrikesPerFrame,
		Selected);
	for (const int32 ImpactIndex : Selected)
	{
		const FAcSpellImpact& Impact = Impacts[ImpactIndex];
		FAcEnvironmentSpatialSampleV1 Spatial;
		double SampledZ = 0.0;
		const bool bSampled = QueryTracedSpatial(World, Origin, EnvironmentGeneration, Impact.AbsoluteCm,
			TraceHeightCm, Spatial, SampledZ);
		const bool bForceWind = AcSpellGround::IsForceOrWindElement(Impact.Element);
		const bool bProtected = bSampled && Streamer && Streamer->IsWinterClimateProtected(Spatial.LandblockWord);
		const AcSpellGround::FScourMetrics Crater = AcSpellGround::ComputeCraterMetrics(
			Impact.Strength, Impact.ReachCm, Impact.Spread);
		bool bPuffed = false;
		bool bMelted = false;
		bool bFrosted = false;
		bool bPressed = false;
		bool bScoured = false;
		int32 Petals = 0;
		int32 Leaves = 0;
		float Litter = 0.0f;
		if (bWinter)
		{
			AcSpellGround::FMark Mark;
			const bool bMarked = bSampled && !bProtected && AcSpellGround::FindMark(Spatial, Impact.AbsoluteCm.Z, Mark);
			const FVector Ground(Impact.AbsoluteCm.X, Impact.AbsoluteCm.Y, Mark.GroundZ);
			if (bMarked)
			{
				StampCraterScour(Ground, Crater.RadiusCm, Crater.Strength * Mark.Cover, Now, ActiveScourCap, Impact.Direction);
				bScoured = true;
			}
			if (bMarked && bMotion)
			{
				const FVector Forward2D = FVector(Impact.Direction.X, Impact.Direction.Y, 0.0).GetSafeNormal();
				const FVector Right2D = Forward2D.IsNearlyZero() ? FVector::RightVector : FVector(-Forward2D.Y, Forward2D.X, 0.0);
				const FVector BaseDir = Forward2D.IsNearlyZero() ? FVector::ForwardVector : Forward2D;
				// Every strike puffs: its first side may restart the oldest puff, its second takes a free slot if any.
				for (const float Side : {1.0f, -1.0f})
				{
					const FVector OutDir = (BaseDir * 0.48 + Right2D * (Side * 0.88)).GetSafeNormal();
					bPuffed |= Puff(World, Ground + OutDir * 50.0, OutDir, Mark.Cover, Crater.ParticleScale,
						EPuffMode::Impact, Side, Side > 0.0f);
				}
			}
			bPressed = bMarked && bMotion;
			if (bPressed)
			{
				PressGrass(Ground, Impact.Direction, FMath::Min(1.0f, Mark.Cover * 1.4f), Now);
			}
			bMelted = bMarked && Impact.Element == TEXT("fire");
			if (bMelted)
			{
				StampDecal(Rings, Ground, Mark.Cover, AcMeltRingRadiusCm, Now, AcMeltRingLifeSeconds);
			}
			bFrosted = bMarked && Impact.Element == TEXT("frost");
			if (bFrosted)
			{
				StampDecal(Frosts, Ground, Mark.Cover, AcFrostBloomRadiusCm, Now, AcFrostBloomLifeSeconds);
			}
		}
		else if (bSpring)
		{
			float GroundZ = 0.0f;
			const bool bMarked = bSampled && AcSpellGround::FindOpenGround(Spatial, Impact.AbsoluteCm.Z,
				AcSpellGround::MaxSpringStrikeHeightCm, bProtected, GroundZ);
			if (bMarked && bMotion)
			{
				const FVector Ground(Impact.AbsoluteCm.X, Impact.AbsoluteCm.Y, GroundZ);
				if (Impact.AbsoluteCm.Z - GroundZ <= AcSpellGround::MaxStrikeHeightCm)
				{
					bPressed = true;
					PressGrass(Ground, Impact.Direction, 1.0f, Now);
					if (SpringPetals && IsSpringFlowerMeadow(Ground, Spatial.LandblockWord))
					{
						Petals += SpringPetals->ScatterSpringMeadowPetals(World, Ground, Impact.Direction,
							Crater.RadiusCm * 0.75f, bForceWind ? 18 : 12, bForceWind, false);
					}
				}
				if (SpringPetals)
				{
					Petals += SpringPetals->ShakeCrowns(World, Impact.AbsoluteCm, Impact.Direction,
						AcSpringShakeRangeCm, bForceWind);
				}
			}
		}
		else if (bAutumn)
		{
			float GroundZ = 0.0f;
			const bool bMarked = bSampled && AcSpellGround::FindOpenGround(Spatial, Impact.AbsoluteCm.Z,
				AcSpellGround::MaxSpringStrikeHeightCm, bProtected, GroundZ);
			if (bMarked)
			{
				// Project obstacle hits (e.g. a tree trunk) down to the terrain beneath when within the ground limit,
				// while hits high in a tree canopy shed leaves from the crown without clearing the ground below.
				const float EffectiveGroundZ = (GroundZ > SampledZ + 40.0 && Impact.AbsoluteCm.Z - SampledZ <= AcSpellGround::MaxStrikeHeightCm)
					? static_cast<float>(SampledZ) : GroundZ;
				const bool bNearGround = (Impact.AbsoluteCm.Z - EffectiveGroundZ) <= AcSpellGround::MaxStrikeHeightCm;
				const FVector Ground(Impact.AbsoluteCm.X, Impact.AbsoluteCm.Y, EffectiveGroundZ);
				if (bNearGround)
				{
					StampCraterScour(Ground, Crater.RadiusCm, Crater.Strength, Now, ActiveScourCap, Impact.Direction);
					bScoured = true;
				}
				if (bMotion)
				{
					if (bNearGround)
					{
						bPressed = true;
						PressGrass(Ground, Impact.Direction, 1.0f, Now);
						float Turn = 0.5f;
						if (Streamer)
						{
							Litter = Streamer->LeafLitterLevel(Ground - Origin, FMath::Max(140.0f, Crater.RadiusCm * 0.85f),
								SeasonWeight, Turn);
						}
						if (SpringPetals && Litter >= AcMinAutumnLitter)
						{
							Leaves += SpringPetals->ScatterAutumnLeaves(World, Ground, Impact.Direction,
								Litter, bForceWind, Turn, false, Crater.RadiusCm * 0.75f,
								FMath::RoundToInt((bForceWind ? 15.0f : 9.0f) * Crater.ParticleScale));
						}
					}
					if (SpringPetals && (bForceWind || !bNearGround))
					{
						Leaves += SpringPetals->ShakeCrowns(World, Impact.AbsoluteCm, Impact.Direction,
							950.0f, bForceWind);
					}
				}
			}
		}
		if (bReport)
		{
			UE_LOG(LogAcBridge, Display, TEXT("SpellGround: %s strike at %s sampled=%d height=%.0f sky=%.2f "
				"protected=%d cover=%.2f scour=%d(r=%.0f) puff=%d ring=%d frost=%d press=%d petals=%d leaves=%d "
				"litter=%.2f (heightfield %.0f)"), *Impact.Element.ToString(), *Impact.AbsoluteCm.ToCompactString(),
				bSampled ? 1 : 0,
				Spatial.bTerrainHeightValid ? Impact.AbsoluteCm.Z - Spatial.TerrainHeightAbsoluteCm : -9999.0,
				Spatial.SkyExposure, bProtected ? 1 : 0, Spatial.VisibleSnowCover, bScoured ? 1 : 0, Crater.RadiusCm,
				bPuffed ? 1 : 0, bMelted ? 1 : 0, bFrosted ? 1 : 0, bPressed ? 1 : 0, Petals, Leaves, Litter,
				Impact.AbsoluteCm.Z - SampledZ);
		}
	}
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
		if (Rig || !GrassStamps.IsEmpty() || bScourPublished || !TestFlights.IsEmpty())
		{
			Clear(Ctx.World);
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
	TArray<FAcSpellCastBurst, TInlineAllocator<8>> CastBursts(SpellWakes->GetCastBursts());
	TArray<FAcSpellFlightStep, TInlineAllocator<12>> FlightSteps(SpellWakes->GetFlightSteps());
	TArray<FAcSpellImpact, TInlineAllocator<8>> Impacts(SpellWakes->GetImpacts());

	const FAcEnvironmentPresentationState& Environment = SurfaceResponse->GetEnvironmentPresentationState();
	const APlayerController* Controller = World.GetFirstPlayerController();
	const APlayerCameraManager* Camera = Controller ? Controller->PlayerCameraManager.Get() : nullptr;

	ConsumeTestCommand(World, Origin, Camera, Ctx.PresentationFrame(), CastBursts, Impacts);
	AdvanceTestFlights(World, Dt, CastBursts, FlightSteps, Impacts);

	const bool bReport = CVarSeasonsSpellGround.GetValueOnGameThread() > 1;
	const bool bMotion = !UMattekarPlayerSettings::Get()->GetReduceEnvironmentalMotion();
	if (!bMotion && Rig)
	{
		// Reduce Environmental Motion stills puffs already in the air too; melt rings, frost blooms and scoured ground stay.
		for (UNiagaraComponent* Puff : Puffs)
		{
			if (IsValid(Puff) && Puff->IsActive())
			{
				Puff->DeactivateImmediate();
			}
		}
	}

	for (auto It = TrailStates.CreateIterator(); It; ++It)
	{
		if (Now - It.Value().LastSeenSeconds > 2.0)
		{
			It.RemoveCurrent();
		}
	}
	for (auto It = CastParticleCooldowns.CreateIterator(); It; ++It)
	{
		if (Now - It.Value() > 4.0)
		{
			It.RemoveCurrent();
		}
	}

	const bool bLowQuality = Environment.Quality.WeatherEffects <= EAcWeatherEffectsQualityV1::Low;
	ActiveScourCap = bLowQuality ? LowTierScourCount : ScourCount;
	ActivePuffCap = bLowQuality ? LowTierPuffCount : PuffCount;
	PuffQualityScale = bLowQuality ? 0.65f : 1.0f;
	PuffsEmittedThisFrame = 0;
	MaxPuffsThisFrame = bLowQuality ? 3 : 6;
	if (bLowQuality && Rig)
	{
		for (int32 Index = ActivePuffCap; Index < Puffs.Num(); ++Index)
		{
			if (IsValid(Puffs[Index]) && Puffs[Index]->IsActive())
			{
				Puffs[Index]->DeactivateImmediate();
			}
		}
	}

	const bool bRigReady = !bWinter || EnsureRig(World);
	if (Camera && Environment.bValid && Environment.Quality.WeatherEffects != EAcWeatherEffectsQualityV1::Off && bRigReady)
	{
		const FVector Eye = Camera->GetCameraLocation() + Origin;
		ScourFocusAbsCm = Eye;
		bHaveScourFocus = true;
		ProcessCastBursts(World, Origin, Eye, Now, Environment.EnvironmentStateGeneration, SeasonWeight,
			bWinter, bSpring, bAutumn, bMotion, bReport, CastBursts);
		ProcessAuraBursts(World, Origin, Eye, Now, Environment.EnvironmentStateGeneration, SeasonWeight,
			bWinter, bSpring, bAutumn, bMotion, bReport, SpellWakes->GetAuraBursts());
		ProcessFlightSteps(World, Origin, Eye, Now, Environment.EnvironmentStateGeneration, SeasonWeight,
			bWinter, bSpring, bAutumn, bMotion, bReport, FlightSteps);
		if (bReport && !Impacts.IsEmpty())
		{
			UE_LOG(LogAcBridge, Display, TEXT("SpellGround: season=%s %d strike(s) %d cast(s) %d step(s), scour=%d"),
				AcSeason::LexToString(ActiveSeason), Impacts.Num(), CastBursts.Num(), FlightSteps.Num(),
				PublishedScour.Slots.Num());
		}
		ProcessImpacts(World, Origin, Eye, Now, Environment.EnvironmentStateGeneration, SeasonWeight,
			bWinter, bSpring, bAutumn, bMotion, bReport, Impacts);
	}

	const FAcCoherentPresentationFrameV1& Presentation = Ctx.PresentationFrame();
	AdvanceWeaponMelt(World, Origin, Environment.EnvironmentStateGeneration, Ctx.PlayerGuid,
		Presentation.PlayerUeLocation + Origin, bWinter, Presentation.bHavePlayerPose && Environment.bValid &&
			Environment.Quality.WeatherEffects != EAcWeatherEffectsQualityV1::Off, Now, Dt);
	// Publish the shared ground scour mask every rendered frame, even under Reduce Environmental Motion.
	PublishScour(&World, Origin, Now, Dt, (bWinter || bAutumn) ? SeasonWeight : 0.0f, ActiveScourCap);
	TickCastWaveParticles(World, Now, bWinter, bMotion);

	if (Rig)
	{
		const bool bRingsReady = IsDecalMaterialReady(RingMaterials.IsEmpty() ? nullptr : RingMaterials[0].Get());
		const bool bFrostsReady = IsDecalMaterialReady(FrostMaterials.IsEmpty() ? nullptr : FrostMaterials[0].Get());
		if (bRingsReady && bFrostsReady && !bDecalMaterialsReady)
		{
			bDecalMaterialsReady = true;
			UE_LOG(LogAcBridge, Display, TEXT("SpellGround: Winter decal materials ready"));
		}
		DrawDecalPool(Origin, Now, bRingsReady, Rings, RingDecals, RingMaterials, AcMeltRingLifeSeconds,
			AcGroundDecalDepthCm, TEXT("MeltCenter"), TEXT("MeltAge"), TEXT("MeltCover"));
		DrawDecalPool(Origin, Now, bFrostsReady, Frosts, FrostDecals, FrostMaterials, AcFrostBloomLifeSeconds,
			AcGroundDecalDepthCm, TEXT("FrostCenter"), TEXT("FrostAge"), TEXT("FrostCover"));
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
