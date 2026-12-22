#pragma once

/**
 * The copied-out ADR 0018 character state for FAcBridgeReader: the character snapshot, its stat, skill and
 * augmentation records, the v107 buff split and the operation terminal. Split out of AcBridgeReaderTypes.h,
 * which re-includes it, so every consumer sees these types unchanged.
 */

#include "AcCharacterVitae.h"
#include "AcLuminanceCatalog.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "HAL/Platform.h"

THIRD_PARTY_INCLUDES_START
#include "ac_bridge_protocol.h" // the IPC contract (shared/include)
THIRD_PARTY_INCLUDES_END

struct FAcCharacterStatState
{
	uint32 Id = 0;
	uint32 Kind = AC_CHARACTER_STAT_NONE;
	uint32 Flags = 0;
	uint32 BaseValue = 0;
	uint32 EffectiveValue = 0;
	uint32 CurrentValue = 0;
	uint64 InvestedXp = 0;
	uint64 CostToRaise1 = 0;
	uint64 CostToRaise10 = 0;
	// #8753: a primary attribute's innate (creation) value, its InitialLevel. Only the core projection
	// knows it; the bridge's stat record does not carry it.
	uint32 InnateValue = 0;
	bool bInnateKnown = false;
};

struct FAcCharacterSkillState
{
	uint32 Id = 0;
	uint32 Flags = 0;
	uint32 AdvancementClass = AC_CHARACTER_CLASS_UNAVAILABLE;
	uint32 DisplayOrder = 0;
	uint32 BaseValue = 0;
	uint32 EffectiveValue = 0;
	uint32 TrainCreditCost = 0;
	uint64 InvestedXp = 0;
	uint64 CostToRaise1 = 0;
	uint64 CostToRaise10 = 0;
	// #5697: retail's InqSkillLevel, the trained start and ranks without the attribute part. Only the core
	// projection knows it; the bridge's skill record does not carry it.
	uint32 Level = 0;
	bool bLevelKnown = false;
	// #9101: an untrained skill the skill table says must be trained first, listed as Unusable Untrained while it
	// stays trainable. Only the core projection reads it; the bridge publishes such a skill with its own class.
	bool bNeedsTraining = false;
	// #9039: what the session's own skill table says of the skill, which a server's DATs may rename, rework or add.
	// Only the core projection knows it, for a skill the table has; without an entry the installed definitions serve.
	FString Name;
	FString Description;
	uint32 Category = 0;
	uint32 Attribute1 = 0;
	uint32 Attribute2 = 0;
	uint32 FormulaDivisor = 0;
	// The session's skill table has this skill, so the fields above hold its words even where they are empty.
	bool bInSkillTable = false;
};

struct FAcCharacterAugmentationState
{
	uint32 CatalogId = 0;
	uint32 Rank = 0;
	uint32 Flags = 0;
};

/** One stat's helpful/harmful split (v107, #1926): the value with neither side and each side's delta. */
struct FAcCharacterBuffSplitRecordState
{
	uint32 Id = 0;
	bool bValid = false;
	bool bExact = false;
	int32 NeutralValue = 0;
	int32 HelpfulDelta = 0;
	int32 HarmfulDelta = 0;
};

/**
 * The v107 AcCharacterBuffSplit tail, copied out under its seqlock. It describes the character
 * snapshot with the same PlayerIid and Generation only; bValid is false when the bridge could not
 * split (disabled, an unknown spell, too many enchantments) or has published nothing yet.
 */
struct FAcCharacterBuffSplitState
{
	bool bValid = false;
	uint32 PlayerIid = 0;
	uint64 Generation = 0;
	TArray<FAcCharacterBuffSplitRecordState> Primaries;
	TArray<FAcCharacterBuffSplitRecordState> Vitals;
	TArray<FAcCharacterBuffSplitRecordState> Skills;
};

/** Validated, copied-out ADR 0018 character snapshot. */
struct FAcCharacterSnapshotState
{
	bool bValid = false;
	bool bComplete = false;
	bool bFromCore = false;
	uint32 Flags = 0;
	uint32 PlayerIid = 0;
	uint32 BridgeEpoch = 0;
	uint32 PlayerEpoch = 0;
	uint64 Generation = 0;
	uint64 TotalXp = 0;
	uint64 AvailableXp = 0;
	/** #8324: the player's Int64 6 and 7 (the core projection only; the bridge's snapshot has neither). */
	int64 AvailableLuminance = 0;
	int64 MaximumLuminance = 0;
	/** #8747: luminance aura integer qualities (333..365) from FPlayerDescriptionQualities (core projection only). */
	FAcLuminanceAuraProperties LuminanceAuras;
	/**
	 * #8324: the session's own level table (the total XP each level begins at), from its portal DAT's XpTable (the core
	 * projection only): a server's DATs set its highest level (Dark Destiny's ends at 126). Empty: not known here.
	 */
	TArray<int64> LevelThresholds;
	uint32 Level = 0;
	uint32 AvailableSkillCredits = 0;
	uint32 InvalidReason = AC_CHARACTER_INVALID_NONE;
	uint32 OrderingFlags = AC_CHARACTER_ORDER_NONE;
	FAcCharacterVitae Vitae; // v148 (#3311)
	TArray<FAcCharacterStatState> Primaries;
	TArray<FAcCharacterStatState> Vitals;
	TArray<FAcCharacterSkillState> Skills;
	TArray<FAcCharacterAugmentationState> Augmentations;
};

/** Validated, process-owned copy of the retained ADR 0018 terminal. */
struct FAcCharacterOperationResultState
{
	uint32 PublishedSeq = 0;
	uint32 RequestSeq = 0;
	uint64 RequestId = 0;
	uint32 Flags = 0;
	uint32 SubmittedBridgeEpoch = 0;
	uint32 SubmittedPlayerEpoch = 0;
	uint64 ObservedGeneration = 0;
	uint32 PlayerIid = 0;
	uint32 Operation = 0;
	uint32 TargetId = 0;
	uint32 TerminalState = 0;
	uint32 ErrorCode = 0;
	uint32 NativeResult = 0;
	uint32 BeforeValue = 0;
	uint32 AfterValue = 0;
	uint32 BeforeAdvancementClass = 0;
	uint32 AfterAdvancementClass = 0;
	uint64 BeforeAvailableXp = 0;
	uint64 AfterAvailableXp = 0;
	uint32 BeforeAvailableSkillCredits = 0;
	uint32 AfterAvailableSkillCredits = 0;
};
