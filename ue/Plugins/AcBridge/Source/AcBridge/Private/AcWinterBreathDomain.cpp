#include "AcWinterBreathDomain.h"

#include "AcSeasonAssets.h"
#include "AcAssetLibrary.h"
#include "AcBridgeLog.h"
#include "AcBridgeSubsystem.h"
#include "AcCore/AcDatOverlay.h"
#include "AcMusicWorldState.h"
#include "AcObjectMirror.h"
#include "AcPresentationFrame.h"
#include "AcSeasonDomain.h"
#include "AcWinterBreath.h"
#include "AcWorldStreamer.h"
#include "Util/AcParticleWind.h"
#include "ac_bridge_protocol.h"

#include "Animation/SkeletalMeshActor.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"

static TAutoConsoleVariable<int32> CVarSeasonsBreath(
	TEXT("ac.Seasons.Breath"),
	1,
	TEXT("Winter breath (#7944): 1 players, NPCs and creatures breathe puffs out of doors while Winter stands ")
	TEXT("(default), 0 off."),
	ECVF_Default);

/** The basic sphere's radius (cm). */
static constexpr double PuffMeshRadiusCm = 50.0;
/** Matches the per-instance inputs in build_winter_breath.py. */
static constexpr int32 PuffDataCount = 4;
/** A human's mouth sits this share of the rig's height above and in front of the head part's pivot. */
static constexpr double MouthRise = 0.05;
static constexpr double MouthReach = 0.06;

void UAcWinterBreathDomain::Initialize(UAcBridgeSubsystem& Owner)
{
	Assets = Owner.GetDomain<UAcAssetLibrary>();
	Mirror = Owner.GetDomain<UAcObjectMirror>();
	Season = Owner.GetDomain<UAcSeasonDomain>();
	Streamer = Owner.GetDomain<UAcWorldStreamer>();
	FString Error;
	TSharedRef<FAcMusicCreatureTable> Table = MakeShared<FAcMusicCreatureTable>();
	if (!Table->LoadShipped(Error))
	{
		// Creature exclusions need the table. Player bodies can still be checked directly.
		UE_LOG(LogAcBridge, Warning, TEXT("Winter breath: no creature type table (%s)"), *Error);
	}
	CreatureTypes = Table;
}

void UAcWinterBreathDomain::Deinitialize()
{
	DestroyRig();
}

void UAcWinterBreathDomain::OnBridgeLost()
{
	DestroyRig();
}

void UAcWinterBreathDomain::TickDomain(const FAcFrameContextV2& Ctx, float Dt)
{
	const bool bWinter = Season && Season->GetEffectiveSeason() == EAcSeason::Winter;
	if (!Ctx.bInWorld || !Ctx.World || !Ctx.Frame || !Assets || !Mirror || !Streamer || !bWinter ||
		CVarSeasonsBreath.GetValueOnGameThread() == 0)
	{
		Clear();
		return;
	}
	const uint64 OverlayGeneration = AcCore::AreWorldDatRequestsEnabled()
		? AcCore::GetDatOverlayGeneration(AcCore::EDatOverlayFile::Cell) : 0u;
	const uint64 ResidencyRevision = Streamer->GetResidencyRevision();
	if (OverlayGeneration != CachedOverlayGeneration || ResidencyRevision != CachedResidencyRevision)
	{
		LandblockSnowClimate.Reset();
		CachedOverlayGeneration = OverlayGeneration;
		CachedResidencyRevision = ResidencyRevision;
	}
	if (!EnsureRig(*Ctx.World))
	{
		return;
	}
	const APlayerController* Controller = Ctx.World->GetFirstPlayerController();
	const APlayerCameraManager* Camera = Controller ? Controller->PlayerCameraManager.Get() : nullptr;
	if (!Camera)
	{
		Clear();
		return;
	}
	FollowOrigin(*Ctx.World);
	Breathe(Ctx, Camera->GetCameraLocation(), Dt);
	Drift(*Ctx.World, Dt);
	Draw();
}

bool UAcWinterBreathDomain::EnsureRig(UWorld& World)
{
	if (Rig && Instances && Rig->GetWorld() == &World)
	{
		return true;
	}
	if (bRigFailed)
	{
		return false;
	}
	DestroyRig();
	UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr, AcSeasonAssets::WinterBreathMaterial);
	UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, AcSeasonAssets::WinterBreathPuffMesh);
	Weather = LoadObject<UMaterialParameterCollection>(nullptr, AcSeasonAssets::WeatherCollection);
	if (!Material || !Mesh)
	{
		bRigFailed = true;
		UE_LOG(LogAcBridge, Warning, TEXT("Winter breath: %s missing -- run ue/Tools/build_winter_breath.py"),
			AcSeasonAssets::WinterBreathMaterial);
		return false;
	}
	FActorSpawnParameters Params;
	Params.ObjectFlags |= RF_Transient;
	Rig = World.SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Params);
	if (!Rig)
	{
		bRigFailed = true;
		return false;
	}
	Instances = NewObject<UInstancedStaticMeshComponent>(Rig, TEXT("WinterBreath"));
	Instances->SetMobility(EComponentMobility::Movable);
	Instances->SetStaticMesh(Mesh);
	Instances->SetMaterial(0, Material);
	Instances->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Instances->SetCanEverAffectNavigation(false);
	Instances->SetCastShadow(false);
	Instances->SetGenerateOverlapEvents(false);
	Instances->NumCustomDataFloats = PuffDataCount;
	Instances->RegisterComponent();
	Rig->SetRootComponent(Instances);
	return true;
}

void UAcWinterBreathDomain::Clear()
{
	LandblockSnowClimate.Reset();
	CachedOverlayGeneration = 0;
	CachedResidencyRevision = 0;
	Breathers.Reset();
	if (Puffs.Num() > 0)
	{
		Puffs.Reset();
		Draw();
	}
}

void UAcWinterBreathDomain::DestroyRig()
{
	LandblockSnowClimate.Reset();
	CachedOverlayGeneration = 0;
	CachedResidencyRevision = 0;
	Breathers.Reset();
	Puffs.Reset();
	if (Rig)
	{
		Rig->Destroy();
	}
	Rig = nullptr;
	Instances = nullptr;
}

bool UAcWinterBreathDomain::IsSnowClimateLandblock(uint32 LandblockWord)
{
	if (const bool* Cached = LandblockSnowClimate.Find(LandblockWord))
	{
		return *Cached;
	}
	if (!Streamer || !Assets || LandblockWord > 0xFFFFu)
	{
		return false;
	}
	// Do not cache before this landblock's terrain is resident, so late-loading terrain retries cleanly.
	uint8 ProbeType = 0;
	if (!Streamer->SampleTerrainType(LandblockWord, FVector::ZeroVector, ProbeType))
	{
		return false;
	}
	if (Streamer->IsWinterClimateProtected(LandblockWord))
	{
		LandblockSnowClimate.Add(LandblockWord, false);
		return false;
	}
	// Sample the landblock's 8x8 own vertices (24 m spacing, matching AcSpringAridity::CountBlock).
	constexpr int32 CellsPerSide = 8;
	constexpr double CellMeters = 24.0;
	TArray<uint8, TInlineAllocator<CellsPerSide * CellsPerSide>> Types;
	for (int32 X = 0; X < CellsPerSide; ++X)
	{
		for (int32 Y = 0; Y < CellsPerSide; ++Y)
		{
			uint8 Type = 0;
			if (!Streamer->SampleTerrainType(LandblockWord, FVector(X * CellMeters, Y * CellMeters, 0.0), Type))
			{
				return false;
			}
			Types.Add(Type);
		}
	}
	const bool bSnow = AcWinterBreath::IsSnowClimateLandblock(Types, false,
		[this](uint8 Type) { return Assets->FindTerrainClimate(Type); });
	LandblockSnowClimate.Add(LandblockWord, bSnow);
	return bSnow;
}

bool UAcWinterBreathDomain::Breathes(const AcObject& Object)
{
	if ((Object.flags & (AC_OBJ_IS_PLAYER | AC_OBJ_IS_CREATURE)) == 0u || (Object.flags & AC_OBJ_NODRAW) != 0u ||
		(Object.flags & AC_OBJ_VISIBLE) == 0u || Object.cell_id == 0u || !AcUtil::IsOutdoorParticleCell(Object.cell_id))
	{
		return false;
	}
	const bool bWinter = Season && Season->GetEffectiveSeason() == EAcSeason::Winter;
	const bool bSnowClimate = IsSnowClimateLandblock(Object.cell_id >> 16);
	if (!AcWinterBreath::ShouldEmitBreath(bWinter, Object.cell_id, bSnowClimate))
	{
		return false;
	}
	const int32 CreatureType = CreatureTypes && Object.weenie_class_id != 0u
		? CreatureTypes->FindCreatureType(Object.weenie_class_id) : INDEX_NONE;
	return AcWinterBreath::CanBreathe(CreatureType, Object.setup_id);
}

const UAcWinterBreathDomain::FHeadAnchor& UAcWinterBreathDomain::FindHeadAnchor(USkeletalMesh& Mesh)
{
	if (const FHeadAnchor* Found = HeadAnchors.Find(&Mesh))
	{
		return *Found;
	}
	// The runtime rig names each retail part's bone Part%02d; place them in the rig's own space at rest.
	const FReferenceSkeleton& Skeleton = Mesh.GetRefSkeleton();
	const TArray<FTransform>& Local = Skeleton.GetRefBonePose();
	TArray<FTransform> Space;
	Space.SetNum(Local.Num());
	TArray<FVector> Parts;
	TArray<FName> PartBones;
	for (int32 Bone = 0; Bone < Local.Num(); ++Bone)
	{
		const int32 Parent = Skeleton.GetParentIndex(Bone);
		Space[Bone] = Parent == INDEX_NONE ? Local[Bone] : Local[Bone] * Space[Parent];
	}
	for (int32 Part = 0;; ++Part)
	{
		const FName Bone(*FString::Printf(TEXT("Part%02d"), Part));
		const int32 Index = Skeleton.FindBoneIndex(Bone);
		if (Index == INDEX_NONE)
		{
			break;
		}
		Parts.Add(Space[Index].GetLocation());
		PartBones.Add(Bone);
	}
	FHeadAnchor Anchor;
	const int32 Head = AcWinterBreath::FindHeadPart(Parts);
	if (Head != INDEX_NONE)
	{
		Anchor.Bone = PartBones[Head];
		Anchor.HeightCm = 2.0 * Mesh.GetBounds().BoxExtent.Z;
	}
	return HeadAnchors.Add(&Mesh, Anchor);
}

bool UAcWinterBreathDomain::FindMouth(const AActor& Actor, FVector& OutMouth, FVector& OutForward, double& OutHeightCm)
{
	const ASkeletalMeshActor* Skeletal = Cast<ASkeletalMeshActor>(&Actor);
	USkeletalMeshComponent* Component = Skeletal ? Skeletal->GetSkeletalMeshComponent() : nullptr;
	USkeletalMesh* Mesh = Component ? Component->GetSkeletalMeshAsset() : nullptr;
	if (!Mesh)
	{
		return false;
	}
	const FHeadAnchor& Anchor = FindHeadAnchor(*Mesh);
	if (Anchor.Bone.IsNone() || Anchor.HeightCm <= 1.0)
	{
		return false;
	}
	const FTransform& Transform = Component->GetComponentTransform();
	OutHeightCm = Anchor.HeightCm * Transform.GetScale3D().Z;
	OutForward = Transform.TransformVectorNoScale(AcWinterBreath::RigForward).GetSafeNormal2D();
	OutMouth = Component->GetBoneLocation(Anchor.Bone) + FVector::UpVector * (MouthRise * OutHeightCm) +
		OutForward * (MouthReach * OutHeightCm);
	return !OutMouth.ContainsNaN();
}

void UAcWinterBreathDomain::Breathe(const FAcFrameContextV2& Ctx, const FVector& Camera, float Dt)
{
	struct FCandidate
	{
		double DistanceSquared = 0.0;
		uint32 ObjectId = 0;
		AActor* Actor = nullptr;
	};
	TArray<FCandidate> Candidates;
	if (!Ctx.WorldPresentation().bSuppressOverworld)
	{
		const uint32 Count = FMath::Min<uint32>(Ctx.Frame->header.object_count, AC_BRIDGE_MAX_OBJECTS);
		for (uint32 Index = 0; Index < Count; ++Index)
		{
			const AcObject& Object = Ctx.Frame->objects[Index];
			if (!Breathes(Object))
			{
				continue;
			}
			AActor* Actor = Mirror->FindMirroredActor(Object.object_id);
			if (!Actor || Actor->IsHidden())
			{
				continue;
			}
			const double DistanceSquared = FVector::DistSquared(Actor->GetActorLocation(), Camera);
			if (DistanceSquared <= FMath::Square(AcWinterBreath::MaxDistanceCm))
			{
				Candidates.Add({DistanceSquared, Object.object_id, Actor});
			}
		}
	}
	Candidates.Sort([](const FCandidate& A, const FCandidate& B) { return A.DistanceSquared < B.DistanceSquared; });
	Candidates.SetNum(FMath::Min(Candidates.Num(), AcWinterBreath::Budget));

	const double Now = Ctx.World->GetTimeSeconds();
	for (const FCandidate& Candidate : Candidates)
	{
		FBreather* Breather = Breathers.Find(Candidate.ObjectId);
		if (!Breather || Breather->Actor.Get() != Candidate.Actor)
		{
			Breather = &Breathers.Add(Candidate.ObjectId);
			Breather->Actor = Candidate.Actor;
			// Out of step with one another, so a crowd does not breathe in unison.
			Breather->SinceBreath = static_cast<float>(GetTypeHash(Candidate.ObjectId) % 1000u) * 0.0036f;
		}
		Breather->LastSeenSeconds = Now;
		FVector Mouth;
		FVector Forward;
		double HeightCm = 0.0;
		// A camera at the head (first person, or pressed against a wall) would look out through the breath.
		if (!FindMouth(*Candidate.Actor, Mouth, Forward, HeightCm) || FVector::DistSquared(Mouth, Camera) < FMath::Square(100.0))
		{
			continue;
		}
		if (Breather->bHasLocation && Dt > 0.0f)
		{
			const float Speed = static_cast<float>(FVector::Dist2D(Mouth, Breather->LastLocation) / Dt);
			Breather->SpeedCmPerSecond = FMath::Lerp(Breather->SpeedCmPerSecond, Speed, FMath::Min(1.0f, Dt * 4.0f));
		}
		Breather->LastLocation = Mouth;
		Breather->bHasLocation = true;
		Breather->SinceBreath += Dt;
		if (Breather->SinceBreath < AcWinterBreath::BreathPeriodSeconds(Breather->SpeedCmPerSecond))
		{
			continue;
		}
		Breather->SinceBreath = 0.0f;
		if (Puffs.Num() >= AcWinterBreath::MaxPuffs)
		{
			continue;
		}
		// A small creature breathes a small puff; a lugian a large one.
		const float Size = 24.0f * FMath::Clamp(static_cast<float>(HeightCm / 180.0), 0.5f, 2.0f);
		const FVector Carried = Forward * (Breather->SpeedCmPerSecond * 0.6f);
		// Keep the jet aligned with the face at emission, even as wind takes over the velocity.
		const float Heading = static_cast<float>(FMath::Atan2(Forward.Y, Forward.X));
		const float Phase = static_cast<float>(FMath::Fmod(Now * 2.4 + Candidate.ObjectId % 97u, UE_DOUBLE_TWO_PI));
		Puffs.Add({Mouth, Forward * 72.0f + FVector(0.0, 0.0, -12.0) + Carried, 0.0f, Size, Heading, Phase});
	}
	for (auto It = Breathers.CreateIterator(); It; ++It)
	{
		if (Now - It->Value.LastSeenSeconds > 2.0 || !It->Value.Actor.IsValid())
		{
			It.RemoveCurrent();
		}
	}
}

void UAcWinterBreathDomain::FollowOrigin(const UWorld& World)
{
	// The bridge rebases the world origin as the player travels; the cached positions are relative to the old one.
	if (World.OriginLocation == CachedOrigin)
	{
		return;
	}
	const FVector Shift(CachedOrigin - World.OriginLocation);
	CachedOrigin = World.OriginLocation;
	for (FPuff& Puff : Puffs)
	{
		Puff.Location += Shift;
	}
	for (TPair<uint32, FBreather>& Pair : Breathers)
	{
		Pair.Value.LastLocation += Shift;
	}
}

void UAcWinterBreathDomain::Drift(UWorld& World, float Dt)
{
	FVector Wind = FVector::ZeroVector;
	if (UMaterialParameterCollectionInstance* Collection = Weather ? World.GetParameterCollectionInstance(Weather) : nullptr)
	{
		FLinearColor Value = FLinearColor::Transparent;
		if (Collection->GetVectorParameterValue(TEXT("BiomeWind"), Value))
		{
			// BiomeWind is in m/s at grass height; breath at head height drifts with a share of it.
			Wind = FVector(Value.R, Value.G, 0.0f) * 60.0f;
		}
	}
	const float Damping = FMath::Exp(-2.2f * Dt);
	const float Catch = 1.0f - FMath::Exp(-1.0f * Dt);
	for (int32 Index = Puffs.Num() - 1; Index >= 0; --Index)
	{
		FPuff& Puff = Puffs[Index];
		Puff.Age += Dt;
		if (Puff.Age >= AcWinterBreath::PuffLifeSeconds)
		{
			Puffs.RemoveAtSwap(Index, EAllowShrinking::No);
			continue;
		}
		// The breath slows in the still air, warms upward a little and drifts with the wind.
		Puff.Velocity = Puff.Velocity * Damping + (Wind - Puff.Velocity) * Catch + FVector(0.0, 0.0, 14.0f * Dt);
		Puff.Location += Puff.Velocity * Dt;
	}
}

void UAcWinterBreathDomain::Draw()
{
	if (!Instances)
	{
		return;
	}
	if (Puffs.Num() == 0)
	{
		if (Instances->GetInstanceCount() > 0)
		{
			Instances->ClearInstances();
		}
		return;
	}
	Instances->ClearInstances();
	TArray<FTransform> Transforms;
	Transforms.Reserve(Puffs.Num());
	for (const FPuff& Puff : Puffs)
	{
		const double Scale = Puff.SizeCm * AcWinterBreath::PuffGrowth(Puff.Age) / PuffMeshRadiusCm;
		Transforms.Add(FTransform(FQuat::Identity, Puff.Location, FVector(Scale)));
	}
	Instances->AddInstances(Transforms, false, true);
	for (int32 Index = 0; Index < Puffs.Num(); ++Index)
	{
		const FPuff& Puff = Puffs[Index];
		const float Data[PuffDataCount] = {AcWinterBreath::PuffOpacity(Puff.Age),
			Puff.Age / AcWinterBreath::PuffLifeSeconds, Puff.HeadingRadians, Puff.CurlPhase};
		Instances->SetCustomData(Index, MakeArrayView(Data), Index + 1 == Puffs.Num());
	}
}
