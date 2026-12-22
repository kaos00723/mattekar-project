#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "HAL/Platform.h"
#include "Math/Color.h"

/** One Remastered creature effect look (creature_effects_v1.json; docs/creature-workflow-automation.md, step 9): the
 *  system a creature draws in place of the retail emitters its own looping script creates (the Virindi Dreamslayer's
 *  dream-fire hem for its setup's default script), in the look's tint, sized to the creature it was made for
 *  (HeightCm and RadiusCm at scale 1: the drawn body is not the mirrored actor, whose bounds are the hidden Local rig's).
 *  An empty SystemPath hides those emitters and draws nothing in their place (a retail effect dropped, such as the
 *  Virindi's glints). */
struct FAcCreatureEffectLook
{
	FString Name;
	FString SystemPath;
	/** Optional authored creature payload directory name (e.g. "golem-diamond"): when non-empty, only objects
	 *  currently presenting that pilot match this look, leaving other variants on the same Setup retail. */
	FString PilotName;
	FLinearColor Tint{FLinearColor::White};
	float HeightCm = 0.0f;
	float RadiusCm = 0.0f;

	bool IsHideOnly() const { return SystemPath.IsEmpty(); }
};

/**
 * Resources/Effects/creature_effects_v1.json (mattekar.creature-effects.v1): per look its system, its tint and, per
 * Setup it serves, the emitters (0x32 ParticleEmitterInfo) that Setup's looping script creates. Claimed by Setup and
 * emitter, not by the creating script: a creature's idle emitters live as long as it does, so most were created before
 * this session saw their script (FAcNativeParticleEmitter::ScriptId is known only for a create seen live).
 */
class FAcCreatureEffectTable
{
public:
	/** False, with OutError and an empty table, when Json is not a creature effect table or names one Setup and
	 *  emitter twice. */
	bool LoadFromString(const FString& Json, FString& OutError);

	/** The look EmitterInfoId on an object drawing SetupId (and optionally presenting ActivePilotName) belongs to,
	 *  or INDEX_NONE. A pilot-specific look matches first; an unscoped look matches any object on SetupId. */
	int32 Classify(uint32 SetupId, uint32 EmitterInfoId, const FString& ActivePilotName = FString()) const;

	/** True when SetupId has at least one emitter claimed by a creature effect look for ActivePilotName (or unscoped). */
	bool ClaimsSetup(uint32 SetupId, const FString& ActivePilotName = FString()) const;

	/** True when SetupId has any pilot-scoped look, so callers know whether they need to resolve the presenting pilot. */
	bool HasPilotScopedLooks(uint32 SetupId) const { return PilotScopedSetups.Contains(SetupId); }

	const FAcCreatureEffectLook* GetLook(int32 Look) const;
	int32 GetLookCount() const { return Looks.Num(); }

	/** Resources/Effects/creature_effects_v1.json in the AcBridge plugin; empty if the plugin is not found. */
	static FString ShippedPath();

	/** The shipped table, read on first use; empty (every creature effect stays retail) when missing or malformed. */
	static const FAcCreatureEffectTable& Shipped();

	/** Read the shipped table again (ac.SpellEffectsTableReload). False, with OutError, when it is missing or
	 *  malformed; the one in use is then kept. */
	static bool ReloadShipped(FString& OutError);

private:
	TArray<FAcCreatureEffectLook> Looks;
	/** Keyed by Setup << 32 | emitter info; holds at most one unscoped look plus distinct pilot-scoped looks. */
	TMap<uint64, TArray<int32, TInlineAllocator<2>>> Claims;
	TSet<uint32> UnscopedClaimedSetups;
	TMap<uint32, TSet<FString>> PilotClaimedSetups;
	TSet<uint32> PilotScopedSetups;
};
