#include "AcSpellWakeDomain.h"

#include "AcAssetLibrary.h"
#include "AcBridgeLog.h"
#include "AcBridgeReader.h"
#include "AcBridgeSubsystem.h"
#include "AcEffectsDomain.h"
#include "AcFrameContext.h"
#include "AcNativeParticleState.h"
#include "AcObjectMirror.h"
#include "AcPresentationFrame.h"
#include "AcSpellCastingTable.h"
#include "AcSpellEffectDomain.h"
#include "AcSpellWakeFlights.h"
#include "AcSpellWakeTable.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Util/AcWindWake.h"

static TAutoConsoleVariable<int32> CVarSpellWakes(
	TEXT("ac.SpellWakes"), 1,
	TEXT("1: passing spell projectiles stir the wind along their paths (grass, foliage, fire, water, weapon smoke, ")
	TEXT("hanging fixtures). 0: only the weather moves them."),
	ECVF_Default);

static TAutoConsoleVariable<float> CVarSpellWakeScale(
	TEXT("ac.SpellWakeScale"), 1.0f,
	TEXT("Scales every spell wake's strength (spell_wakes_v1.json sets each element's)."),
	ECVF_Default);

// Edit spell_wakes_v1.json and see it on the next cast.
static FAutoConsoleCommand GAcSpellWakesTableReloadCommand(
	TEXT("ac.SpellWakesTableReload"),
	TEXT("Read Resources/Effects/spell_wakes_v1.json again. A malformed table is refused and the one in use kept."),
	FConsoleCommandDelegate::CreateLambda([]()
	{
		FString Error;
		if (!FAcSpellWakeTable::ReloadShipped(Error))
		{
			UE_LOG(LogAcBridge, Error, TEXT("ac.SpellWakesTableReload: kept the wake table in use: %s"), *Error);
			return;
		}
		UE_LOG(LogAcBridge, Log, TEXT("ac.SpellWakesTableReload: %d projectile weenies"),
			FAcSpellWakeTable::Shipped().Num());
	}));

// A casting windup's burst at its first stage and at its tenth: about a strong front's push at the orb (a level I bolt's
// wake is 1), felt this far out (cm), straight out from the orb.
static constexpr float AcWindupBurstFirstStrength = 0.5f;
static constexpr float AcWindupBurstLastStrength = 1.5f;
static constexpr float AcWindupBurstFirstReachCm = 300.0f;
static constexpr float AcWindupBurstLastReachCm = 600.0f;
// Retail PScriptType::Launch / Explode / ProjectileCollision: played on spell projectile launch and hit.
static constexpr uint32 AcSpellWakeLaunchScriptType = 4u;
static constexpr uint32 AcSpellWakeExplodeScriptType = 5u;
static constexpr uint32 AcSpellWakeCollisionScriptType = 90u;

bool UAcSpellWakeDomain::IsSpellAuraScriptType(uint32 ScriptType, bool& bOutHarmful)
{
	bOutHarmful = false;
	if (ScriptType >= 6u && ScriptType <= 29u)
	{
		// AttribUp/Down (6..17), SkillUp/Down (18..29): even is Up, odd is Down.
		bOutHarmful = (ScriptType & 1u) != 0u;
		return true;
	}
	if (ScriptType == 30u)
	{
		// SkillDownBlack.
		bOutHarmful = true;
		return true;
	}
	if (ScriptType >= 31u && ScriptType <= 72u)
	{
		// Health/Regen (31..42), Shield (43..56), Enchant (57..68), Vitae/Vision (69..72): odd is Up, even is Down.
		bOutHarmful = (ScriptType & 1u) == 0u;
		return true;
	}
	if (ScriptType >= 73u && ScriptType <= 78u)
	{
		// SwapHealth_*.
		return true;
	}
	if (ScriptType == 79u || ScriptType == 80u)
	{
		// TransUpWhite (79), TransDownBlack (80).
		bOutHarmful = ScriptType == 80u;
		return true;
	}
	if (ScriptType == 82u || ScriptType == 83u)
	{
		// PortalEntry / PortalExit.
		return true;
	}
	if (ScriptType >= 84u && ScriptType <= 87u)
	{
		// BreatheFlame / BreatheFrost / BreatheAcid / BreatheLightning.
		bOutHarmful = true;
		return true;
	}
	if (ScriptType == 139u || ScriptType == 140u || ScriptType == 142u || ScriptType == 143u)
	{
		// EnchantUpGrey/DownGrey, EnchantUpWhite/DownWhite.
		bOutHarmful = (ScriptType == 140u || ScriptType == 143u);
		return true;
	}
	if (ScriptType >= 146u && ScriptType <= 150u)
	{
		// DispelLife / DispelCreature / DispelAll / BunnySmite / BaelZharonSmite.
		bOutHarmful = true;
		return true;
	}
	if (ScriptType == 155u)
	{
		// LayingofHands.
		return true;
	}
	if (ScriptType >= 162u && ScriptType <= 169u)
	{
		// AetheriaSurge* (162..166), HealthDownVoid / RegenDownVoid / SkillDownVoid (167..169).
		bOutHarmful = ScriptType == 162u || ScriptType >= 165u;
		return true;
	}
	return false;
}

void UAcSpellWakeDomain::Initialize(UAcBridgeSubsystem& Owner)
{
	Assets = Owner.GetDomain<UAcAssetLibrary>();
	Mirror = Owner.GetDomain<UAcObjectMirror>();
	Effects = Owner.GetDomain<UAcEffectsDomain>();
	SpellEffects = Owner.GetDomain<UAcSpellEffectDomain>();
	Flights = MakeShared<FAcSpellWakeFlights>();
	WindupBursts = MakeShared<FAcSpellWindupBursts>();
	ProjectileTracker = MakeShared<FAcSpellWakeProjectileTracker>();
}

void UAcSpellWakeDomain::ObserveWindups(const FAcFrameContextV2& Ctx, double Now)
{
	if (!Effects || !WindupBursts || !Ctx.World)
	{
		return;
	}
	const FIntVector WorldOrigin = Ctx.World->OriginLocation;
	// Where each caster is in its animation: a windup's, or past it (the cast gesture, its recovery).
	const TSharedPtr<const FAcCoherentPresentationFrameV1, ESPMode::ThreadSafe> Presentation =
		Ctx.PresentationProvider.GetPresentationFrame();
	const FAcNativeParticleState& Census = Effects->GetNativeParticles();
	// A new census epoch numbers its owners and emitters afresh.
	if (Census.GetBridgeEpoch() != WindupCensusBridgeEpoch || Census.GetParticleEpoch() != WindupCensusParticleEpoch)
	{
		WindupBursts->Reset();
		WindupCensusBridgeEpoch = Census.GetBridgeEpoch();
		WindupCensusParticleEpoch = Census.GetParticleEpoch();
	}
	const FAcSpellCastingTable& Table = FAcSpellCastingTable::Shipped();
	const FVector Origin(WorldOrigin);
	TArray<FAcSpellWindupBursts::FStageEmitter, TInlineAllocator<16>> Stages;
	for (const TPair<uint32, FAcNativeParticleOwner>& Owner : Census.GetOwners())
	{
		// Missing from this census (not retired): its windup keeps its place until it shows again or is forgotten.
		if (!Owner.Value.bPresent)
		{
			continue;
		}
		Stages.Reset();
		FVector Orb{FVector::ZeroVector};
		for (const TPair<uint32, FAcNativeParticleEmitter>& EmitterPair : Owner.Value.Emitters)
		{
			const FAcNativeParticleEmitter& Emitter = EmitterPair.Value;
			if (!(Emitter.Census.flags & AC_PARTICLE_EMITTER_VALID) || !Emitter.Range.child_cell_id)
			{
				continue;
			}
			const FAcSpellCastingClaim Claim = Table.Classify(Emitter.Census.info_id);
			if (!Claim.IsStage())
			{
				continue;
			}
			// Every stage hangs off the caster's root at one hook, in front of the chest: the orb.
			if (Stages.IsEmpty())
			{
				Orb = FAcNativeParticleState::ChildOrigin(Emitter.Range, WorldOrigin);
			}
			Stages.Add({Emitter.Census.instance_serial, Claim.Stage});
		}
		// An incoherent frame republishes the last observations, so its playback may be stale: unknown.
		const FAcAnimatedObjectPresentationFrameV1* Animated = Presentation && Presentation->bCoherent
			? Presentation->FindObject(Owner.Key) : nullptr;
		// Unknown counts as still winding up: only a playback seen past the windup ends it early.
		const bool bWindupAnimation = !Animated || !(Animated->Object.playback_flags & AC_PLAYBACK_VALID) ||
			Table.GetWindupFrames(Animated->Object.playback_anim_id) > 0.0f;
		float Stage = 0.0f;
		const uint64 Caster = FAcSpellWindupBursts::CasterKey(Owner.Key, Owner.Value.Serial);
		if (!WindupBursts->Observe(Caster, Stages, bWindupAnimation,
			Now, Stage))
		{
			continue;
		}
		// Out from the orb the caster is drawn with (a moving caster is drawn a little behind the census, #4742).
		const FVector Drawn = Mirror ? Mirror->GetNewestToDrawn(Owner.Key).TransformPosition(Orb) : Orb;
		FAcSpellWake Burst;
		Burst.Strength = FMath::Lerp(AcWindupBurstFirstStrength, AcWindupBurstLastStrength, Stage);
		Burst.ReachCm = FMath::Lerp(AcWindupBurstFirstReachCm, AcWindupBurstLastReachCm, Stage);
		Burst.Spread = 1.0f;
		const FVector AbsoluteOrb = Drawn + Origin;
		Flights->Burst(AbsoluteOrb, Now, Burst);
		CastBursts.Add({Caster, AbsoluteOrb, Stage, Burst.Strength, Burst.ReachCm});
	}
	WindupBursts->Forget(Now);
}

void UAcSpellWakeDomain::ReadScriptEvents(const FAcFrameContextV2& Ctx, double Now, const FVector& Origin,
	TArray<uint32, TInlineAllocator<8>>& OutFallbackExplodes)
{
	if (!Ctx.Reader)
	{
		return;
	}
	const FAcNativeParticleState* Census = Effects ? &Effects->GetNativeParticles() : nullptr;
	TArray<AcScriptTypeEvent> Events;
	uint32 Dropped = 0;
	Ctx.Reader->ReadScriptTypeEvents(ScriptTypeLastSeq, Events, Dropped);
	for (const AcScriptTypeEvent& Event : Events)
	{
		if (Event.object_id == 0u)
		{
			continue;
		}
		if (Event.script_type == AcSpellWakeLaunchScriptType)
		{
			if (ProjectileTracker)
			{
				const FAcNativeParticleOwner* Owner = Census ? Census->GetOwners().Find(Event.object_id) : nullptr;
				ProjectileTracker->MarkLaunched(Event.object_id, (Owner && Owner->bPresent) ? Owner->Serial : 0u, Now);
			}
			continue;
		}
		if (Event.script_type == AcSpellWakeExplodeScriptType || Event.script_type == AcSpellWakeCollisionScriptType)
		{
			// Deferred until after UAcSpellEffectDomain::GetProjectileStrikes() so authoritative emitter-root strikes
			// always win when both signals arrive on the same tick.
			OutFallbackExplodes.AddUnique(Event.object_id);
			continue;
		}
		bool bHarmful = false;
		if (Mirror && IsSpellAuraScriptType(Event.script_type, bHarmful))
		{
			if (const AActor* Actor = Mirror->FindMirroredActor(Event.object_id))
			{
				const float Level = FMath::IsFinite(Event.speed) ? FMath::Clamp(Event.speed, 0.0f, 1.0f) : 0.5f;
				AuraBursts.Add({Event.object_id, Actor->GetActorLocation() + Origin, Level, bHarmful});
			}
		}
	}
}

void UAcSpellWakeDomain::Clear(UWorld* World)
{
	Impacts.Reset();
	CastBursts.Reset();
	FlightSteps.Reset();
	AuraBursts.Reset();
	ScriptTypeLastSeq = ~0u;
	if (ProjectileTracker)
	{
		ProjectileTracker->Reset();
	}
	if (Flights)
	{
		Flights->Reset();
	}
	if (WindupBursts)
	{
		WindupBursts->Reset();
	}
	if (!bPublished || !World || !Assets || !Assets->BiomeMotionMPC)
	{
		return;
	}
	if (UMaterialParameterCollectionInstance* Weather = World->GetParameterCollectionInstance(Assets->BiomeMotionMPC))
	{
		AcWindWake::Write(*Weather, AcWindWake::FState{});
	}
	bPublished = false;
}

void UAcSpellWakeDomain::TickDomain(const FAcFrameContextV2& Ctx, float Dt)
{
	if (!Ctx.bInWorld || !Ctx.Frame || !Ctx.World || !Mirror || !Flights || CVarSpellWakes.GetValueOnGameThread() == 0)
	{
		Clear(Ctx.World);
		return;
	}
	Impacts.Reset();
	CastBursts.Reset();
	FlightSteps.Reset();
	AuraBursts.Reset();
	const double Now = Ctx.World->GetTimeSeconds();
	const FVector Origin(Ctx.World->OriginLocation);
	const FAcNativeParticleState* Census = Effects ? &Effects->GetNativeParticles() : nullptr;
	if (Census)
	{
		if (Census->GetBridgeEpoch() != WindupCensusBridgeEpoch || Census->GetParticleEpoch() != WindupCensusParticleEpoch)
		{
			if (ProjectileTracker)
			{
				ProjectileTracker->Reset();
			}
			ScriptTypeLastSeq = ~0u;
		}
	}
	auto OwnerSerialOf = [Census](uint32 ObjectId) -> uint32
	{
		const FAcNativeParticleOwner* Owner = Census ? Census->GetOwners().Find(ObjectId) : nullptr;
		return (Owner && Owner->bPresent) ? Owner->Serial : 0u;
	};
	TArray<uint32, TInlineAllocator<8>> FallbackExplodes;
	ReadScriptEvents(Ctx, Now, Origin, FallbackExplodes);
	const FAcSpellWakeTable& Table = FAcSpellWakeTable::Shipped();
	const uint32 Count = FMath::Min<uint32>(Ctx.Frame->header.object_count, AC_BRIDGE_MAX_OBJECTS);

	// 1. Primary strike signal (#8503): share the exact impact frame, incarnation and position UAcSpellEffectDomain
	// already detected (including tree/obstacle hits), ahead of script/flag/flight-end fallbacks.
	if (SpellEffects && ProjectileTracker)
	{
		for (const FAcSpellEffectStrike& Strike : SpellEffects->GetProjectileStrikes())
		{
			if (Strike.ObjectId == 0u || ProjectileTracker->IsImpacted(Strike.ObjectId, Strike.OwnerSerial))
			{
				continue;
			}
			FAcSpellWakeFlights::FEnded Ended;
			if (Flights->EndFlight(Strike.ObjectId, &Strike.AbsoluteCm, Ended, /*bRequireFlew=*/false))
			{
				Impacts.Add({Ended.AbsoluteCm, Ended.Direction, Ended.Wake.Element,
					Ended.Wake.Strength, Ended.Wake.ReachCm, Ended.Wake.Spread});
				ProjectileTracker->MarkImpacted(Strike.ObjectId, Strike.OwnerSerial, Now);
				continue;
			}
			// Point-blank hit before Observe tracked a flight: look up the projectile's element from the frame.
			const FAcSpellWake* Wake = &Table.GetFallbackWake();
			for (uint32 Index = 0; Index < Count; ++Index)
			{
				const AcObject& Object = Ctx.Frame->objects[Index];
				if (Object.object_id == Strike.ObjectId)
				{
					if (const FAcSpellWake* Mapped = Table.Find(Object.weenie_class_id))
					{
						Wake = Mapped;
					}
					break;
				}
			}
			Impacts.Add({Strike.AbsoluteCm, FVector::ZeroVector, Wake->Element,
				Wake->Strength, Wake->ReachCm, Wake->Spread});
			ProjectileTracker->MarkImpacted(Strike.ObjectId, Strike.OwnerSerial, Now);
		}
	}
	// 2. Fallback script strikes (Explode / ProjectileCollision) for flights UAcSpellEffectDomain did not report.
	if (ProjectileTracker)
	{
		for (const uint32 ExplodedId : FallbackExplodes)
		{
			const uint32 Serial = OwnerSerialOf(ExplodedId);
			if (ProjectileTracker->IsImpacted(ExplodedId, Serial))
			{
				continue;
			}
			const AActor* Actor = Mirror->FindMirroredActor(ExplodedId);
			const FVector ActorAbs = Actor ? Actor->GetActorLocation() + Origin : FVector::ZeroVector;
			FAcSpellWakeFlights::FEnded Ended;
			if (Flights->EndFlight(ExplodedId, Actor ? &ActorAbs : nullptr, Ended, /*bRequireFlew=*/false))
			{
				Impacts.Add({Ended.AbsoluteCm, Ended.Direction, Ended.Wake.Element,
					Ended.Wake.Strength, Ended.Wake.ReachCm, Ended.Wake.Spread});
				ProjectileTracker->MarkImpacted(ExplodedId, Serial, Now);
			}
		}
	}

	TSet<uint32> PresentMissiles;
	for (uint32 Index = 0; Index < Count; ++Index)
	{
		const AcObject& Object = Ctx.Frame->objects[Index];
		if (!(Object.flags & AC_OBJ_IS_MISSILE) || Object.weenie_class_id == 0)
		{
			continue;
		}
		PresentMissiles.Add(Object.object_id);
		const uint32 Serial = OwnerSerialOf(Object.object_id);
		if (ProjectileTracker)
		{
			ProjectileTracker->ObserveFrameMissile(Object.object_id, Serial);
			if (ProjectileTracker->IsImpacted(Object.object_id, Serial))
			{
				continue;
			}
		}
		// 3. Fallback collision flags: on collision a projectile gets NODRAW immediately and lingers ~1s before delete.
		if (Object.flags & (AC_OBJ_STATIC_PLACEMENT | AC_OBJ_NODRAW))
		{
			const AActor* Actor = Mirror->FindMirroredActor(Object.object_id);
			const FVector ActorAbs = Actor ? Actor->GetActorLocation() + Origin : FVector::ZeroVector;
			FAcSpellWakeFlights::FEnded Ended;
			if (Flights->EndFlight(Object.object_id, Actor ? &ActorAbs : nullptr, Ended, /*bRequireFlew=*/true))
			{
				Impacts.Add({Ended.AbsoluteCm, Ended.Direction, Ended.Wake.Element,
					Ended.Wake.Strength, Ended.Wake.ReachCm, Ended.Wake.Spread});
				if (ProjectileTracker)
				{
					ProjectileTracker->MarkImpacted(Object.object_id, Serial, Now);
				}
			}
			continue;
		}
		const FAcSpellWake* Wake = Table.Find(Object.weenie_class_id);
		if (!Wake)
		{
			// Unknown spell projectile: fall back to a default magic wake when Launch played for this incarnation or
			// spell emitters ride it, while keeping mundane arrows and thrown weapons silent.
			const FAcNativeParticleOwner* ParticleOwner = Census ? Census->GetOwners().Find(Object.object_id) : nullptr;
			const bool bHasSpellEmitters = ParticleOwner && ParticleOwner->bPresent && !ParticleOwner->Emitters.IsEmpty();
			const bool bSpellLaunched = ProjectileTracker && ProjectileTracker->IsLaunched(Object.object_id, Serial);
			if (bSpellLaunched || bHasSpellEmitters)
			{
				Wake = &Table.GetFallbackWake();
			}
		}
		// The mirrored actor is where the projectile is drawn (hidden or not: a Remastered look draws in its place).
		const AActor* Actor = Wake ? Mirror->FindMirroredActor(Object.object_id) : nullptr;
		if (Actor)
		{
			FAcSpellWakeFlights::FStep Step;
			if (Flights->Observe(Object.object_id, Actor->GetActorLocation() + Origin, Now, *Wake, &Step))
			{
				FlightSteps.Add({Object.object_id, Step.StartAbsoluteCm, Step.EndAbsoluteCm, Step.Direction,
					Step.Wake.Element, Step.Wake.Strength, Step.Wake.ReachCm, Step.Wake.Spread});
			}
		}
	}
	ObserveWindups(Ctx, Now);
	if (Flights->IsEmpty() && !bPublished)
	{
		if (ProjectileTracker)
		{
			ProjectileTracker->Prune(Now, PresentMissiles);
		}
		return;
	}
	AcWindWake::FState State;
	TArray<FAcSpellWakeFlights::FEnded> Ended;
	Flights->Build(Now, Origin, CVarSpellWakeScale.GetValueOnGameThread(), State, &Ended);
	for (const FAcSpellWakeFlights::FEnded& Flight : Ended)
	{
		const uint32 Serial = OwnerSerialOf(Flight.ObjectId);
		if (!ProjectileTracker || !ProjectileTracker->IsImpacted(Flight.ObjectId, Serial))
		{
			Impacts.Add({Flight.AbsoluteCm, Flight.Direction, Flight.Wake.Element,
				Flight.Wake.Strength, Flight.Wake.ReachCm, Flight.Wake.Spread});
			if (ProjectileTracker)
			{
				ProjectileTracker->MarkImpacted(Flight.ObjectId, Serial, Now);
			}
		}
	}
	if (ProjectileTracker)
	{
		ProjectileTracker->Prune(Now, PresentMissiles);
	}
	if (!Assets || !Assets->BiomeMotionMPC)
	{
		return;
	}
	if (UMaterialParameterCollectionInstance* Weather = Ctx.World->GetParameterCollectionInstance(Assets->BiomeMotionMPC))
	{
		AcWindWake::Write(*Weather, State);
		bPublished = !State.Slots.IsEmpty();
	}
}

void UAcSpellWakeDomain::OnBridgeLost()
{
	Clear(GetWorld());
}
