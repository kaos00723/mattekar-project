#include "AcSpellEffectDomain.h"

#include "AcBridgeLog.h"
#include "AcCreatureBreathTable.h"
#include "AcCreatureEffectTable.h"
#include "AcEffectsDomain.h"
#include "AcFrameContext.h"
#include "AcNativeParticleState.h"
#include "AcObjectMirror.h"
#include "AcSpellAuraTable.h"
#include "AcSpellCastingTable.h"
#include "AcSpellProjectileTable.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInterface.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Util/AcFrameMath.h"

static const FName AcBreathScaleParameter(TEXT("User.Scale"));
static const FName AcBreathRangeParameter(TEXT("User.Range"));
static const FName AcBreathGroundDropParameter(TEXT("User.GroundDrop"));
static const FName AcBreathTintParameter(TEXT("User.Tint"));
// Retail breath scripts create two mouth emitters on the same tick; ignore duplicate bursts within this window.
static constexpr double AcCreatureBreathDebounceSeconds = 0.45;
// Keep updating the emitting component's transform to follow the creature's moving mouth for this long (seconds).
static constexpr double AcCreatureBreathTrackSeconds = 0.45;

static bool AcResolveBreathPose(const FAcNativeParticleEmitter& Anchor, const FAcCreatureBreathClaim& Claim,
	const AActor* Actor, const FIntVector& WorldOrigin, FVector& OutLocation, FRotator& OutFacing,
	float& OutCreatureScale)
{
	const AcParticlePose& Pose = Anchor.Census.pose;
	const bool bPartValid = (Pose.flags & AC_PARTICLE_POSE_PART_VALID) != 0;
	OutCreatureScale = ((Pose.flags & AC_PARTICLE_POSE_ROOT_VALID) != 0 && Pose.scale > 0.1f) ? Pose.scale : 1.0f;

	FQuat PartUe = FQuat::Identity;
	if (bPartValid)
	{
		const AcQuat& PartRot = Pose.part_rotation;
		PartUe = FQuat(PartRot.x, -PartRot.y, PartRot.z, -PartRot.w).GetNormalized();
	}

	if (Claim.bHasMouthOffset && bPartValid && Pose.cell_id != 0)
	{
		const FVector PartAcWorld(
			((Pose.cell_id >> 24) & 255u) * 192.0 + Pose.part_origin.x,
			((Pose.cell_id >> 16) & 255u) * 192.0 + Pose.part_origin.y,
			Pose.part_origin.z);
		const FVector PartOriginUe = AcUtil::AcWorldToUe(PartAcWorld, WorldOrigin);
		const FVector LocalOffsetUe(Claim.MouthOffsetAc.X, -Claim.MouthOffsetAc.Y, Claim.MouthOffsetAc.Z);
		OutLocation = PartOriginUe + PartUe.RotateVector(LocalOffsetUe * (100.0 * OutCreatureScale));
	}
	else if ((Anchor.Range.flags & AC_PARTICLE_VISUAL_CHILD_CELL_PRESENT) != 0)
	{
		OutLocation = FAcNativeParticleState::ChildOrigin(Anchor.Range, WorldOrigin);
	}
	else if (Actor)
	{
		OutLocation = Actor->GetActorLocation() + FVector(0.0, 0.0, 140.0);
	}
	else
	{
		return false;
	}

	FVector AimDirUe = Actor ? -Actor->GetActorRightVector() : FVector::ForwardVector;
	if (bPartValid)
	{
		const FVector LocalDirUe(Claim.LocalDirectionAc.X, -Claim.LocalDirectionAc.Y, Claim.LocalDirectionAc.Z);
		const FVector Candidate = PartUe.RotateVector(LocalDirUe);
		if (Candidate.SizeSquared() > UE_KINDA_SMALL_NUMBER)
		{
			AimDirUe = Candidate.GetSafeNormal();
		}
	}
	OutFacing = AimDirUe.Rotation();
	OutFacing.Pitch = FMath::Clamp(OutFacing.Pitch, -28.0, 6.0);
	OutFacing.Roll = 0.0;
	return true;
}

static UNiagaraSystem* AcLoadSpellSystem(const FString& Path)
{
	if (Path.IsEmpty())
	{
		return nullptr;
	}
	UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, *Path);
	if (!System)
	{
		UE_LOG(LogAcBridge, Warning, TEXT("Spell effect system %s did not load; its retail emitters stay"), *Path);
	}
	return System;
}

void UAcSpellEffectDomain::CancelLookAssetPrewarm()
{
	if (LookPrewarmHandle.IsValid())
	{
		LookPrewarmHandle->CancelHandle();
		LookPrewarmHandle.Reset();
	}
}

void UAcSpellEffectDomain::ResetLookAssetState()
{
	CancelLookAssetPrewarm();
	bLookPrewarmRequested = false;
	const FAcSpellProjectileTable& Table = FAcSpellProjectileTable::Shipped();
	const FAcSpellAuraTable& AuraTable = FAcSpellAuraTable::Shipped();
	const FAcCreatureEffectTable& CreatureTable = FAcCreatureEffectTable::Shipped();
	const FAcCreatureBreathTable& BreathTable = FAcCreatureBreathTable::Shipped();
	FlightSystems.Reset();
	ImpactSystems.Reset();
	FlightSystems.SetNum(Table.GetLookCount());
	ImpactSystems.SetNum(Table.GetLookCount());
	FlightLoaded.Init(false, Table.GetLookCount());
	ImpactLoaded.Init(false, Table.GetLookCount());
	AuraSystems.Reset();
	AuraSheens.Reset();
	AuraSystems.SetNum(AuraTable.GetLookCount());
	AuraSheens.SetNum(AuraTable.GetLookCount());
	AuraLoaded.Init(false, AuraTable.GetLookCount());
	WindupSystem = nullptr;
	bWindupLoaded = false;
	CreatureSystems.Reset();
	CreatureSystems.SetNum(CreatureTable.GetLookCount());
	CreatureLoaded.Init(false, CreatureTable.GetLookCount());
	CreatureBreathSystems.Reset();
	CreatureBreathSystems.SetNum(BreathTable.GetLookCount());
	CreatureBreathLoaded.Init(false, BreathTable.GetLookCount());
}

void UAcSpellEffectDomain::StartAsyncLookAssetPrewarm()
{
	if (bLookPrewarmRequested)
	{
		return;
	}
	bLookPrewarmRequested = true;
	const FAcSpellProjectileTable& Table = FAcSpellProjectileTable::Shipped();
	const FAcSpellAuraTable& AuraTable = FAcSpellAuraTable::Shipped();
	const FAcCreatureEffectTable& CreatureTable = FAcCreatureEffectTable::Shipped();
	const FAcCreatureBreathTable& BreathTable = FAcCreatureBreathTable::Shipped();
	TArray<FSoftObjectPath> Paths;
	auto QueueIfUnloaded = [&Paths](const FString& Path)
	{
		if (Path.IsEmpty())
		{
			return;
		}
		const FSoftObjectPath SoftPath(Path);
		if (SoftPath.IsValid() && !SoftPath.ResolveObject())
		{
			Paths.AddUnique(SoftPath);
		}
	};
	for (int32 Look = 0; Look < Table.GetLookCount(); ++Look)
	{
		const FAcSpellProjectileLook* Entry = Table.GetLook(Look);
		if (!FlightLoaded.IsValidIndex(Look) || !FlightLoaded[Look])
		{
			QueueIfUnloaded(Entry->SystemPath);
		}
		if (!ImpactLoaded.IsValidIndex(Look) || !ImpactLoaded[Look])
		{
			QueueIfUnloaded(Entry->ImpactSystemPath);
		}
	}
	for (int32 Look = 0; Look < AuraTable.GetLookCount(); ++Look)
	{
		if (!AuraLoaded.IsValidIndex(Look) || !AuraLoaded[Look])
		{
			const FAcSpellAuraLook* Entry = AuraTable.GetLook(Look);
			QueueIfUnloaded(Entry->SystemPath);
			QueueIfUnloaded(Entry->SheenPath);
		}
	}
	if (!bWindupLoaded)
	{
		QueueIfUnloaded(FAcSpellCastingTable::Shipped().GetSystemPath());
	}
	for (int32 Look = 0; Look < CreatureTable.GetLookCount(); ++Look)
	{
		if (!CreatureLoaded.IsValidIndex(Look) || !CreatureLoaded[Look])
		{
			QueueIfUnloaded(CreatureTable.GetLook(Look)->SystemPath);
		}
	}
	for (int32 Look = 0; Look < BreathTable.GetLookCount(); ++Look)
	{
		if (!CreatureBreathLoaded.IsValidIndex(Look) || !CreatureBreathLoaded[Look])
		{
			QueueIfUnloaded(BreathTable.GetLook(Look)->SystemPath);
		}
	}
	if (Paths.IsEmpty())
	{
		FinalizePrewarmedLookAssets();
	}
	else if (UAssetManager::IsInitialized())
	{
		LookPrewarmHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(
			MoveTemp(Paths),
			FStreamableDelegate::CreateWeakLambda(this, [this]()
			{
				FinalizePrewarmedLookAssets();
			}));
	}
}

void UAcSpellEffectDomain::EnsureProjectileLookLoaded(int32 Look, bool bImpact)
{
	TArray<bool>& Loaded = bImpact ? ImpactLoaded : FlightLoaded;
	if (!Loaded.IsValidIndex(Look) || Loaded[Look])
	{
		return;
	}
	Loaded[Look] = true;
	const FAcSpellProjectileLook* Entry = FAcSpellProjectileTable::Shipped().GetLook(Look);
	if (!Entry)
	{
		return;
	}
	if (bImpact)
	{
		ImpactSystems[Look] = AcLoadSpellSystem(Entry->ImpactSystemPath);
	}
	else
	{
		FlightSystems[Look] = AcLoadSpellSystem(Entry->SystemPath);
	}
}

void UAcSpellEffectDomain::EnsureAuraLookLoaded(int32 Look)
{
	if (!AuraLoaded.IsValidIndex(Look) || AuraLoaded[Look])
	{
		return;
	}
	AuraLoaded[Look] = true;
	const FAcSpellAuraLook* Entry = FAcSpellAuraTable::Shipped().GetLook(Look);
	if (!Entry)
	{
		return;
	}
	AuraSystems[Look] = AcLoadSpellSystem(Entry->SystemPath);
	if (!Entry->SheenPath.IsEmpty())
	{
		AuraSheens[Look] = LoadObject<UMaterialInterface>(nullptr, *Entry->SheenPath);
		if (!AuraSheens[Look])
		{
			UE_LOG(LogAcBridge, Warning, TEXT("Spell aura sheen %s did not load; %s plays without it"),
				*Entry->SheenPath, *Entry->Name);
		}
	}
}

void UAcSpellEffectDomain::EnsureWindupLoaded()
{
	if (bWindupLoaded)
	{
		return;
	}
	bWindupLoaded = true;
	WindupSystem = AcLoadSpellSystem(FAcSpellCastingTable::Shipped().GetSystemPath());
}

void UAcSpellEffectDomain::EnsureCreatureLookLoaded(int32 Look)
{
	if (!CreatureLoaded.IsValidIndex(Look) || CreatureLoaded[Look])
	{
		return;
	}
	CreatureLoaded[Look] = true;
	if (const FAcCreatureEffectLook* Entry = FAcCreatureEffectTable::Shipped().GetLook(Look))
	{
		// A hide-only look has no system to load.
		CreatureSystems[Look] = AcLoadSpellSystem(Entry->SystemPath);
	}
}

void UAcSpellEffectDomain::EnsureCreatureBreathLookLoaded(int32 Look)
{
	if (!CreatureBreathLoaded.IsValidIndex(Look) || CreatureBreathLoaded[Look])
	{
		return;
	}
	CreatureBreathLoaded[Look] = true;
	if (const FAcCreatureBreathLook* Entry = FAcCreatureBreathTable::Shipped().GetLook(Look))
	{
		CreatureBreathSystems[Look] = AcLoadSpellSystem(Entry->SystemPath);
	}
}

void UAcSpellEffectDomain::FinalizePrewarmedLookAssets()
{
	for (int32 Look = 0; Look < FlightSystems.Num(); ++Look)
	{
		EnsureProjectileLookLoaded(Look, false);
		EnsureProjectileLookLoaded(Look, true);
	}
	for (int32 Look = 0; Look < AuraSystems.Num(); ++Look)
	{
		EnsureAuraLookLoaded(Look);
	}
	EnsureWindupLoaded();
	for (int32 Look = 0; Look < CreatureSystems.Num(); ++Look)
	{
		EnsureCreatureLookLoaded(Look);
	}
	for (int32 Look = 0; Look < CreatureBreathSystems.Num(); ++Look)
	{
		EnsureCreatureBreathLookLoaded(Look);
	}
	LookPrewarmHandle.Reset();
	if (Effects)
	{
		Effects->InvalidateNativePresentation();
	}
}

void UAcSpellEffectDomain::LoadLookAssets()
{
	ResetLookAssetState();
	bLookPrewarmRequested = true;
	for (int32 Look = 0; Look < FlightSystems.Num(); ++Look)
	{
		EnsureProjectileLookLoaded(Look, false);
		EnsureProjectileLookLoaded(Look, true);
	}
	for (int32 Look = 0; Look < AuraSystems.Num(); ++Look)
	{
		EnsureAuraLookLoaded(Look);
	}
	EnsureWindupLoaded();
	for (int32 Look = 0; Look < CreatureSystems.Num(); ++Look)
	{
		EnsureCreatureLookLoaded(Look);
	}
	for (int32 Look = 0; Look < CreatureBreathSystems.Num(); ++Look)
	{
		EnsureCreatureBreathLookLoaded(Look);
	}
}

void UAcSpellEffectDomain::ReloadLooks()
{
	ReleaseAll();
	LoadLookAssets();
}

bool UAcSpellEffectDomain::ClaimsCreatureBreathEmitter(const FAcNativeParticleEmitter& Emitter) const
{
	const FAcCreatureBreathClaim Claim = FAcCreatureBreathTable::Shipped().Classify(Emitter.ScriptId);
	if (!Claim.IsClaimed())
	{
		return false;
	}
	if (CreatureBreathLoaded.IsValidIndex(Claim.Look) && !CreatureBreathLoaded[Claim.Look])
	{
		const_cast<UAcSpellEffectDomain*>(this)->EnsureCreatureBreathLookLoaded(Claim.Look);
	}
	return CreatureBreathSystems.IsValidIndex(Claim.Look) && CreatureBreathSystems[Claim.Look] != nullptr;
}

void UAcSpellEffectDomain::PresentCreatureBreaths(uint32 ObjectId, const FAcNativeParticleOwner& Owner,
	const FAcFrameContextV2& Ctx, TSet<uint64>& OutSeen)
{
	const FAcCreatureBreathTable& Table = FAcCreatureBreathTable::Shipped();
	TMap<uint32, TArray<const FAcNativeParticleEmitter*, TInlineAllocator<8>>> ByScript;
	for (const TPair<uint32, FAcNativeParticleEmitter>& EmitterPair : Owner.Emitters)
	{
		const FAcNativeParticleEmitter& Emitter = EmitterPair.Value;
		if (!(Emitter.Census.flags & AC_PARTICLE_EMITTER_VALID) || !ClaimsCreatureBreathEmitter(Emitter))
		{
			continue;
		}
		ByScript.FindOrAdd(Emitter.ScriptId).Add(&Emitter);
	}
	if (ByScript.IsEmpty())
	{
		return;
	}
	const double Now = Ctx.World->GetTimeSeconds();
	const AActor* Actor = Mirror->FindMirroredActor(ObjectId);
	for (const TPair<uint32, TArray<const FAcNativeParticleEmitter*, TInlineAllocator<8>>>& ScriptPair : ByScript)
	{
		const uint32 ScriptId = ScriptPair.Key;
		const FAcCreatureBreathClaim Claim = Table.Classify(ScriptId);
		const FAcCreatureBreathLook* Look = Table.GetLook(Claim.Look);
		UNiagaraSystem* System = CreatureBreathSystems.IsValidIndex(Claim.Look)
			? CreatureBreathSystems[Claim.Look].Get() : nullptr;
		if (!Look || !System)
		{
			continue;
		}
		const uint64 Key = (static_cast<uint64>(ObjectId) << 32) | ScriptId;
		OutSeen.Add(Key);
		FCreatureBreath& Breath = CreatureBreaths.FindOrAdd(Key);
		if (Breath.OwnerSerial != Owner.Serial)
		{
			Breath = FCreatureBreath{};
			Breath.OwnerSerial = Owner.Serial;
		}
		const FAcNativeParticleEmitter* NewMouthEmitter = nullptr;
		const FAcNativeParticleEmitter* TrackedEmitter = nullptr;
		for (const FAcNativeParticleEmitter* Emitter : ScriptPair.Value)
		{
			if (Breath.AnchorInstanceSerial != 0 && Emitter->Census.instance_serial == Breath.AnchorInstanceSerial)
			{
				TrackedEmitter = Emitter;
			}
			bool bAlreadySeen = false;
			Breath.Instances.Add(Emitter->Census.instance_serial, &bAlreadySeen);
			if (!bAlreadySeen && Emitter->Census.info_id == Claim.MouthEmitterInfoId && !NewMouthEmitter)
			{
				NewMouthEmitter = Emitter;
			}
		}

		// Keep an active burst's nozzle glued to the creature's moving mouth while it is emitting; already-spawned
		// world-space droplets continue along their ballistic arcs independently.
		if (UNiagaraComponent* Active = Breath.ActiveComponent.Get())
		{
			if (TrackedEmitter && (Now - Breath.LastBurstSeconds) <= AcCreatureBreathTrackSeconds)
			{
				FVector LiveLocation = FVector::ZeroVector;
				FRotator LiveFacing = FRotator::ZeroRotator;
				float LiveScale = 1.0f;
				if (AcResolveBreathPose(*TrackedEmitter, Claim, Actor, Ctx.World->OriginLocation,
					LiveLocation, LiveFacing, LiveScale))
				{
					Active->SetWorldLocationAndRotation(LiveLocation, LiveFacing);
				}
			}
			else if ((Now - Breath.LastBurstSeconds) > AcCreatureBreathTrackSeconds)
			{
				Breath.ActiveComponent.Reset();
				Breath.AnchorInstanceSerial = 0;
			}
		}

		if (!NewMouthEmitter || (Now - Breath.LastBurstSeconds) < AcCreatureBreathDebounceSeconds)
		{
			continue;
		}
		FVector MouthLocation = FVector::ZeroVector;
		FRotator Facing = FRotator::ZeroRotator;
		float CreatureScale = 1.0f;
		if (!AcResolveBreathPose(*NewMouthEmitter, Claim, Actor, Ctx.World->OriginLocation,
			MouthLocation, Facing, CreatureScale))
		{
			continue;
		}
		const float EffectiveScale = FMath::Clamp(Claim.Scale * CreatureScale, 0.4f, 3.0f);
		const float EffectiveRange = FMath::Clamp(Claim.RangeCm * CreatureScale, 100.0f, 600.0f);
		if (UNiagaraComponent* Component = UNiagaraFunctionLibrary::SpawnSystemAtLocation(Ctx.World, System,
			MouthLocation, Facing, FVector::OneVector, /*bAutoDestroy=*/false, /*bAutoActivate=*/false,
			ENCPoolMethod::None, /*bPreCullCheck=*/false))
		{
			Component->SetTickBehavior(ENiagaraTickBehavior::ForceTickLast);
			Component->SetVariableFloat(AcBreathScaleParameter, EffectiveScale);
			Component->SetVariableFloat(AcBreathRangeParameter, EffectiveRange);
			Component->SetVariableFloat(AcBreathGroundDropParameter, FindGroundDrop(*Ctx.World, MouthLocation));
			Component->SetVariableLinearColor(AcBreathTintParameter, Look->Tint);
			Component->Activate(true);
			Impacts.Add({Component, Now});
			Breath.LastBurstSeconds = Now;
			Breath.ActiveComponent = Component;
			Breath.AnchorInstanceSerial = NewMouthEmitter->Census.instance_serial;
		}
	}
}
