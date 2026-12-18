#include "AcNativeSessionWorker.h"

#include "AcCore/AcCombatGameplay.h"
#include "AcCore/AcMagicCombatEvents.h"
#include "AcCore/AcMotionInterpreter.h"
#include "AcCore/AcSelectionCycle.h"
#include "AcNativeCasting.h"
#include "AcNativeCombat.h"
#include "AcNativeGameplay.h"
#include "AcNativeOperationHistory.h"
#include "HAL/PlatformTime.h"
#include "HAL/UnrealMemory.h"
#include "Misc/ScopeLock.h"

#include <algorithm>
#include <string_view>

static const TCHAR* const NotInMagicModeNotice = TEXT("Enter magic combat mode before casting a spell.");

EAcNativeGameplayResult FAcNativeSessionWorker::RequestCombat(const FAcNativeCombatInput& Input)
{
	FScopeLock Lock(&UpdateMutex);
	if (bCloseRequested.load() || Update.Phase != EAcNativeSessionPhase::InWorld)
	{
		return EAcNativeGameplayResult::Unavailable;
	}
	FAcNativeCombatInput Command = Input;
	if (Command.Kind == EAcNativeCombatInputKind::Press &&
		AcCore::GetPlayerCombatMode(WorldState) == AcCore::ECombatMode::NonCombat &&
		GetPhysicalAttackBindingModeLocked(AcCore::ECombatMode::NonCombat) != AcCore::ECombatMode::Unknown)
	{
		Command.StanceAttackPressedAt = FPlatformTime::Seconds();
	}
	return GameplayCommands.Enqueue(Command);
}

AcCore::ECombatMode FAcNativeSessionWorker::GetPhysicalAttackBindingModeLocked(AcCore::ECombatMode Mode) const
{
	using AcCore::ECombatMode;
	if (Mode == ECombatMode::NonCombat)
	{
		// Key presses can follow the toggle before this worker has taken it from the queue.
		Mode = PublishedRequestedCombatMode;
		if (Mode == ECombatMode::Unknown && GameplayCommands.HasCombatToggle())
		{
			Mode = AcCore::GetDefaultCombatMode(WorldState);
		}
	}
	return Mode == ECombatMode::Melee || Mode == ECombatMode::Missile ? Mode : ECombatMode::Unknown;
}

uint32 FAcNativeSessionWorker::ReadPhysicalAttackBindingMode() const
{
	FScopeLock Lock(&UpdateMutex);
	return static_cast<uint32>(GetPhysicalAttackBindingModeLocked(AcCore::GetPlayerCombatMode(WorldState)));
}

uint32 FAcNativeSessionWorker::ReadRequestedCombatMode() const
{
	using AcCore::ECombatMode;
	FScopeLock Lock(&UpdateMutex);
	if (PublishedRequestedCombatMode != ECombatMode::Unknown)
	{
		return static_cast<uint32>(PublishedRequestedCombatMode);
	}
	// A toggle the worker has not taken from the queue yet is on its way too: to the default stance from peace, else
	// to peace (FAcNativeCombat::ApplyInput's Toggle).
	if (GameplayCommands.HasCombatToggle())
	{
		const ECombatMode Mode = AcCore::GetPlayerCombatMode(WorldState);
		return static_cast<uint32>(Mode == ECombatMode::NonCombat ? AcCore::GetDefaultCombatMode(WorldState)
			: ECombatMode::NonCombat);
	}
	return 0u;
}

EAcNativeGameplayResult FAcNativeSessionWorker::RequestSpellCast(uint32 SpellId)
{
	FScopeLock Lock(&UpdateMutex);
	if (bCloseRequested.load() || bCharacterLogoffRequested.load() || Update.Phase != EAcNativeSessionPhase::InWorld)
	{
		return EAcNativeGameplayResult::Unavailable;
	}
	return GameplayCommands.Enqueue(FAcNativeCastCommand{SpellId});
}

bool FAcNativeSessionWorker::IsMagicStancePending() const
{
	return Combat.GetRequestedMode() == AcCore::ECombatMode::Magic &&
		AcCore::GetPlayerCombatMode(WorldState) != AcCore::ECombatMode::Magic;
}

void FAcNativeSessionWorker::DispatchSpellCast(const FAcNativeCastCommand& Cast, uint32 Selection)
{
	if (IsMagicStancePending())
	{
		if (HeldSpellCast)
		{
			// One cast waits for the stance; a second one is the player casting faster than the stance comes up.
			UE_LOG(LogAcNativeSession, Log, TEXT("Spell cast spell=%u refused: spell=%u already waits for the stance"),
				Cast.SpellId, HeldSpellCast->SpellId);
			PostGameplayNotice(TEXT("You're too busy!"));
			return;
		}
		// The gameplay pump runs before the combat pump sends the stance: wait for it rather than reach the server first.
		HeldSpellCast = Cast;
		HeldSpellCastSelection = Selection;
		return;
	}
	if (SendSpellCast(Cast.SpellId, Selection) == AcDecal::EResult::Busy)
	{
		PostGameplayNotice(TEXT("You're too busy!"));
	}
}

void FAcNativeSessionWorker::PumpHeldSpellCast()
{
	if (!HeldSpellCast)
	{
		return;
	}
	bool bInPortal = false;
	{
		FScopeLock Lock(&UpdateMutex);
		bInPortal = PlayerMovement.GetPendingTeleport().has_value();
	}
	if (bInPortal)
	{
		// A portal ends the moment the cast was meant for.
		UE_LOG(LogAcNativeSession, Log, TEXT("Held spell cast spell=%u dropped: the player entered portal space"),
			HeldSpellCast->SpellId);
		HeldSpellCast.Reset();
		return;
	}
	if (IsMagicStancePending())
	{
		return;
	}
	const FAcNativeCastCommand Cast = *HeldSpellCast;
	HeldSpellCast.Reset();
	// Sent, the stance is the player's mode and the cast goes; a stance change that ended otherwise refuses it.
	DispatchSpellCast(Cast, HeldSpellCastSelection);
}

AcDecal::EResult FAcNativeSessionWorker::SendSpellCast(uint32 SpellId, uint32 Selection, uint32* OutTarget)
{
	if (OutTarget)
	{
		*OutTarget = 0;
	}
	if (!bSpellDatReady)
	{
		PostGameplayNotice(TEXT("The installed spell tables are unavailable."));
		return AcDecal::EResult::Unavailable;
	}
	const AcCore::FSpellCastDecision Cast = AcCore::PlanKnownSpellCast(SpellDat, WorldState,
		SpellId, Selection, AccountBytes);
	if (OutTarget && Cast.Outcome == AcCore::ESpellCastOutcome::SendTargeted)
	{
		*OutTarget = Cast.TargetId;
	}
	if (const TCHAR* Refusal = AcNativeCastRefusal(Cast.Outcome))
	{
		UE_LOG(LogAcNativeSession, Log, TEXT("Spell cast refused spell=%u selection=0x%08X outcome=%u"), SpellId, Selection,
			static_cast<uint32>(Cast.Outcome));
		FAcOperationHistory::Add(FString::Printf(TEXT("Cast refused before sending: spell %u, selection 0x%08X: %s"), SpellId,
			Selection, Refusal));
		PostGameplayNotice(Refusal);
		return AcDecal::EResult::Refused;
	}
	// ACE answers a cast outside magic mode with a bare UseDone and no words (#8665). The sent stance is the player's
	// mode at once, so a magic stance still waiting to be sent makes the cast wait too: busy for a plugin, which asks
	// again, and held by the gameplay pump for the player (PumpHeldSpellCast).
	const AcCore::ECombatMode Mode = AcCore::GetPlayerCombatMode(WorldState);
	if (IsMagicStancePending())
	{
		UE_LOG(LogAcNativeSession, Log, TEXT("Spell cast spell=%u waits for the magic stance to be sent"), SpellId);
		return AcDecal::EResult::Busy;
	}
	if (Mode != AcCore::ECombatMode::Magic)
	{
		UE_LOG(LogAcNativeSession, Log, TEXT("Spell cast refused spell=%u: combat mode %u is not magic"), SpellId,
			static_cast<uint32>(Mode));
		FAcOperationHistory::Add(FString::Printf(TEXT("Cast refused before sending: spell %u: combat mode %u is not magic"),
			SpellId, static_cast<uint32>(Mode)));
		PostGameplayNotice(NotInMagicModeNotice);
		return AcDecal::EResult::Refused;
	}
	if (Decal)
	{
		// ACE uses the same uncorrelated UseDone event for spells and item use.
		FScopeLock Lock(&UpdateMutex);
		if (bInventoryQueued || bUseDoneUncertain)
		{
			return AcDecal::EResult::Busy;
		}
		bInventoryQueued = true;
		SpellDeadline = FPlatformTime::Seconds() + InventoryResponseSeconds;
	}
	const uint32 Sequence = LastActionSequence.load() + 1u;
	std::vector<uint8> Bytes = Cast.Outcome == AcCore::ESpellCastOutcome::SendTargeted
		? AcCore::EncodeCastTargetedSpell(Sequence, Cast.TargetId, SpellId)
		: AcCore::EncodeCastUntargetedSpell(Sequence, SpellId);
	if (SendGameAction(Sequence, std::move(Bytes)))
	{
		UE_LOG(LogAcNativeSession, Log, TEXT("Spell cast sent spell=%u target=0x%08X sequence=%u"), SpellId,
			Cast.Outcome == AcCore::ESpellCastOutcome::SendTargeted ? Cast.TargetId : 0u, Sequence);
		CastAwaitingDone = SpellId;
		if (Cast.bShowCastingNotice)
		{
			const auto Spell = SpellDat.Spells.find(SpellId);
			if (Spell != SpellDat.Spells.end())
			{
				const FString Name = AcDecodeNativeCombatNarrowText(Spell->second.Name);
				PostGameplayNotice(*FString::Printf(TEXT("Casting %s"), *Name));
			}
		}
		return AcDecal::EResult::Succeeded;
	}
	UE_LOG(LogAcNativeSession, Warning, TEXT("Spell cast spell=%u was not sent"), SpellId);
	if (SpellDeadline)
	{
		FinishSpellCast();
	}
	return AcDecal::EResult::Unavailable;
}

static constexpr uint32 CombatCreatureItemType = 0x10u;

static bool HasServerDeathMotion(const AcCore::FPhysicsDesc& Physics)
{
	if (!Physics.DecodedMovement || Physics.AutonomousMovement)
	{
		return false;
	}
	const auto* Motion = std::get_if<AcCore::FInterpretedMotionState>(&Physics.DecodedMovement->Motion);
	constexpr uint16 DeathIndex = static_cast<uint16>(AcCore::MotionCommand::Dead);
	return Motion && (Motion->ForwardCommandIndex == DeathIndex ||
		std::any_of(Motion->Actions.begin(), Motion->Actions.end(),
			[](const AcCore::FMotionAction& Action) { return Action.CommandIndex == DeathIndex && !Action.bAutonomous; }));
}

static std::string_view ReadKillVictimName(std::string_view Line)
{
	// KillerNotification has several sentence forms (re/wire/decal-server-chat.md). Names in other
	// positions may be incidental. The id-bearing death motion still handles unknown wording.
	constexpr std::string_view SendingPrefix = "Your assault sends ";
	if (Line.starts_with(SendingPrefix) && Line.ends_with(" death!"))
	{
		const std::string_view Remainder = Line.substr(SendingPrefix.size());
		const size_t End = Remainder.rfind(" to ");
		return End == std::string_view::npos ? std::string_view{} : Remainder.substr(0, End);
	}
	if (Line.starts_with("You ") && Line.ends_with("!"))
	{
		const size_t VerbEnd = Line.find(' ', 4);
		return VerbEnd == std::string_view::npos ? std::string_view{} : Line.substr(VerbEnd + 1, Line.size() - VerbEnd - 2);
	}
	if (const size_t End = Line.find(" is "); End != std::string_view::npos && Line.ends_with("by your assault!"))
	{
		return Line.substr(0, End);
	}
	if (const size_t End = Line.rfind("'s "); End != std::string_view::npos && Line.ends_with(" corpse smolders before you!"))
	{
		return Line.substr(0, End);
	}
	return {};
}

static uint32 FindNamedCombatVictim(const AcCore::FShadowState& World, std::string_view Name)
{
	// The event envelope identifies the recipient. Kill prose and weapon-hit feedback carry only a name.
	// If the name fits multiple objects, their id-bearing health or motion update will identify the victim.
	uint32 Victim = 0;
	for (const auto& [Id, Object] : World.GetObjects())
	{
		const AcCore::FPublicWeenieDesc& Description = Object.Description.Weenie;
		if (!(Description.ItemType & CombatCreatureItemType) || Description.Name.Text != Name)
		{
			continue;
		}
		if (Victim)
		{
			return 0;
		}
		Victim = Id;
	}
	return Victim;
}

void FAcNativeSessionWorker::ConfirmCombatTargetDeathLocked(uint32 ObjectId, const TCHAR* Source)
{
	if (!ObjectId || ObjectId == PlayerId || ConfirmedCombatDeaths.Contains(ObjectId))
	{
		return;
	}
	const auto Object = WorldState.GetObjects().find(ObjectId);
	if (Object != WorldState.GetObjects().end() && (Object->second.Description.Weenie.ItemType & CombatCreatureItemType))
	{
		ConfirmedCombatDeaths.Add(ObjectId);
		if (SelectedObjectId == ObjectId && bEarlyAutoTarget.load())
		{
			bEarlyAutoTargetPending = true;
			UE_LOG(LogAcNativeSession, Verbose, TEXT("Native auto-target: selected 0x%08X died (%s)"), ObjectId, Source);
		}
	}
}

void FAcNativeSessionWorker::ObserveCombatAutoTargetLocked(const AcCore::FInboundMessage& Message, double Now)
{
	if (Message.bCreatedObjectInstance || Message.DeletedObject)
	{
		if (ConfirmedCombatDeaths.Remove(Message.ObjectId) && Message.ObjectId == SelectedObjectId)
		{
			bEarlyAutoTargetPending = false;
		}
	}
	else if (std::holds_alternative<AcCore::FPlayerTeleport>(Message.Payload))
	{
		bEarlyAutoTargetPending = false;
	}
	else if (std::holds_alternative<AcCore::FUpdateMotion>(Message.Payload) ||
		std::holds_alternative<AcCore::FUpdatePositionAndMovement>(Message.Payload))
	{
		// Read the reduced wire state. The shadow already checked the instance and movement stamps.
		const auto Object = WorldState.GetObjects().find(Message.ObjectId);
		if (Object != WorldState.GetObjects().end() && HasServerDeathMotion(Object->second.Description.Physics))
		{
			ConfirmCombatTargetDeathLocked(Message.ObjectId, TEXT("death motion"));
		}
	}

	const auto* Event = std::get_if<AcCore::FMagicCombatEvent>(&Message.Payload);
	using AcCore::EMagicCombatEventType;
	if (!Event || (Event->Envelope && Event->Envelope->ObjectId != PlayerId))
	{
		return;
	}
	if (Event->Type == EMagicCombatEventType::DefenderNotification ||
		Event->Type == EMagicCombatEventType::EvasionDefenderNotification)
	{
		LastDefendedAttackTime = Now;
		bCombatAutoTargetPending |= SelectedObjectId == 0;
	}
	else if (Event->Type == EMagicCombatEventType::PlayerDeath)
	{
		LastDefendedAttackTime.Reset();
		bCombatAutoTargetPending = false;
		// The dead cast nothing: a cast still waiting for its stance goes with the stance.
		HeldSpellCast.Reset();
	}
	else if (Event->Type == EMagicCombatEventType::AttackerNotification)
	{
		const auto* Hit = std::get_if<AcCore::FCombatHit>(&Event->Payload);
		if (Hit && Hit->HealthFraction == 0.0 && !Hit->OtherName.empty())
		{
			ConfirmCombatTargetDeathLocked(FindNamedCombatVictim(WorldState, Hit->OtherName), TEXT("weapon hit"));
		}
	}
	else if (Event->Type == EMagicCombatEventType::KillerNotification)
	{
		const auto* Line = std::get_if<std::string>(&Event->Payload);
		if (Line)
		{
			const std::string_view Name = ReadKillVictimName(*Line);
			if (!Name.empty())
			{
				ConfirmCombatTargetDeathLocked(FindNamedCombatVictim(WorldState, Name), TEXT("kill notification"));
			}
		}
	}
}

void FAcNativeSessionWorker::PumpCombatAutoTargetLocked(double Now, bool bInPortal)
{
	if (bInPortal)
	{
		return;
	}
	using AcCore::ECombatMode;
	const ECombatMode Mode = AcCore::GetPlayerCombatMode(WorldState);
	const bool bModeChanged = Mode != AutoTargetMode;
	AutoTargetMode = Mode;
	const bool bSelectionTrigger = bCombatAutoTargetPending && !SelectedObjectId;
	const bool bHasAutoTarget = IsPlayerOptionEnabled(AC_PLAYER_OPTION_AUTO_TARGET);
	const bool bEarly = bEarlyAutoTarget.load();
	const bool bEarlySelectionTrigger = bEarlyAutoTargetPending && bEarly && bHasAutoTarget;
	bCombatAutoTargetPending = false;
	bEarlyAutoTargetPending = false;
	if ((!bModeChanged && !bSelectionTrigger && !bEarlySelectionTrigger) ||
		(Mode != ECombatMode::Melee && Mode != ECombatMode::Missile))
	{
		return;
	}
	if (bModeChanged && !bEarlySelectionTrigger)
	{
		const uint32 AttackTarget = AcCore::ResolveCombatTarget(WorldState, SelectedObjectId);
		if (SelectedObjectId != PlayerId)
		{
			ChangeSelectionLocked(AttackTarget);
		}
		if (AttackTarget)
		{
			return;
		}
	}
	if (!bHasAutoTarget)
	{
		return;
	}
	const AcCore::FPlayerMovementSnapshot Movement = PlayerMovement.GetSnapshot();
	AcCore::FSelectionKeyContext Context;
	Context.Player = Movement.Position;
	if (!Context.Player.CellId)
	{
		const auto& Objects = WorldState.GetObjects();
		if (const auto Player = Objects.find(PlayerId); Player != Objects.end())
		{
			Context.Player = Player->second.Description.Physics.Position;
		}
	}
	const bool bPreferReach = Mode == ECombatMode::Melee && bNearestMeleeTarget.load();
	const bool bClosest = bPreferReach || (Mode == ECombatMode::Missile && bClosestMissileTarget.load());
	constexpr double RecentAttackerSeconds = 15.0;
	const bool bPreferAttacker = !bClosest && LastDefendedAttackTime.IsSet() &&
		Now - LastDefendedAttackTime.GetValue() < RecentAttackerSeconds;
	std::function<bool(uint32)> IsExcluded;
	if ((bEarly || bClosest) && !ConfirmedCombatDeaths.IsEmpty())
	{
		IsExcluded = [this](uint32 Id) { return ConfirmedCombatDeaths.Contains(Id); };
	}
	std::optional<uint32> Target;
	if (bPreferReach)
	{
		// Estimate contact using the gap between the scaled bodies. The server still decides whether to move.
		Target = AcCore::FindCombatAutoTarget(WorldState, Context, false, [this, &Movement](uint32 Id)
		{
			constexpr double MeleeGapMeters = 1.0;
			return ConfirmedCombatDeaths.Contains(Id) ||
				!PlayerMovement.IsWithinObjectRange(WorldState, Movement, Id, MeleeGapMeters);
		});
	}
	if (!Target)
	{
		Target = AcCore::FindCombatAutoTarget(WorldState, Context, bPreferAttacker, IsExcluded);
	}
	if (Target)
	{
		UE_LOG(LogAcNativeSession, Verbose, TEXT("Native auto-target mode %u closest %d early death %d -> 0x%08X"),
			static_cast<uint32>(Mode), bClosest, bEarlySelectionTrigger, *Target);
		ChangeSelectionLocked(*Target);
	}
	else if (bEarlySelectionTrigger)
	{
		ChangeSelectionLocked(0);
	}
}

void FAcNativeSessionWorker::PumpCombat(double Now)
{
	uint32 Selection = 0;
	{
		FScopeLock Lock(&UpdateMutex);
		Selection = SelectedObjectId;
	}
	const uint32 Sequence = LastActionSequence.load() + 1u;
	const uint64 PlayerOptionBits = PlayerState ? AcCore::GetPlayerOptionBits(PlayerState->GetOptions()) : 0;
	FAcNativeCombatStep Step = Combat.Advance(WorldState, PlayerMovement.GetCombatMotion(WorldState),
		Selection, PlayerOptionBits, Sequence, Now);
	PostGameplayNotice(Step.Notice);
	const bool bSent = !Step.Bytes.empty() && !bCloseRequested.load() && Send(GameQueue, std::move(Step.Bytes));
	if (bSent)
	{
		LastActionSequence.store(Sequence);
		if (Step.SentMode != AcCore::ECombatMode::Unknown)
		{
			FScopeLock Lock(&UpdateMutex);
			AcCore::SetSentPlayerCombatMode(WorldState, Step.SentMode);
		}
	}
	const AcCore::ECombatMode Mode = AcCore::GetPlayerCombatMode(WorldState);
	const AcCombatBar Bar = Combat.MakeBar(Mode, Now, PlayerOptionBits, PlayerMovement.GetJumpCharge(Now));
	FScopeLock Lock(&UpdateMutex);
	if (bSent && Step.Attack.TargetId)
	{
		PublishedCombatSnapshot.LastAttack = Step.Attack;
	}
	PublishedCombatSnapshot.bAttackInProgress = Combat.IsAttacking();
	PublishedCombatSnapshot.bAwaitingAttackReply = Combat.IsAwaitingAttackReply();
	PublishedRequestedCombatMode = Combat.GetRequestedMode();
	if (PublishedCombatMode != static_cast<uint32>(Mode) ||
		FMemory::Memcmp(&PublishedCombatBar, &Bar, sizeof(Bar)) != 0)
	{
		PublishedCombatMode = static_cast<uint32>(Mode);
		PublishedCombatBar = Bar;
		ObserveSpellEndowment();
		++CombatRevision;
	}
}

bool FAcNativeSessionWorker::CopyCombatSnapshot(uint32 ExpectedPlayer, FAcNativeCombatSnapshot& Out) const
{
	FScopeLock Lock(&UpdateMutex);
	if (!ExpectedPlayer || Update.Phase != EAcNativeSessionPhase::InWorld || MovementSnapshot.ObjectId != ExpectedPlayer)
	{
		return false;
	}
	Out = PublishedCombatSnapshot;
	Out.MoveToTarget = MovementSnapshot.MoveToTarget;
	Out.bMoveToActive = MovementSnapshot.bMoveToActive;
	Out.bServerControlled = MovementSnapshot.bServerControlled;
	return true;
}
