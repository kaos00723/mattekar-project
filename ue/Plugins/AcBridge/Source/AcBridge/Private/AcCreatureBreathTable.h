#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "HAL/Platform.h"
#include "Math/Color.h"
#include "Math/Vector.h"

/** One Remastered creature breath/spit look (creature_breaths_v1.json): a transient directional
 *  Niagara system spawned at a creature's mouth emitter whenever a claimed PhysicsScript (0x33,
 *  such as BreatheAcid) fires, in place of that script's retail emitters. */
struct FAcCreatureBreathLook
{
	FString Name;
	FString SystemPath;
	FLinearColor Tint{FLinearColor::White};
	float DurationSeconds = 2.0f;
};

/** Per-script placement and scale rule for a claimed creature breath/spit script. */
struct FAcCreatureBreathClaim
{
	int32 Look = INDEX_NONE;
	/** Primary mouth emitter (0x32) whose world origin anchors the burst; trailing vapor emitters
	 *  in the same script are hidden without spawning duplicate bursts. */
	uint32 MouthEmitterInfoId = 0;
	/** Aim direction in the emitter's parent part local AC space (meters, right-handed Z-up). */
	FVector LocalDirectionAc{0.0, -1.0, 0.0};
	/** Optional mouth origin override in the parent part's local AC space (meters), replacing retail's
	 *  often-distant billboard hook offset. When false, the emitter's retail ChildOrigin is used. */
	bool bHasMouthOffset = false;
	FVector MouthOffsetAc{FVector::ZeroVector};
	float Scale = 1.0f;
	float RangeCm = 240.0f;

	bool IsClaimed() const { return Look != INDEX_NONE; }
};

/**
 * Resources/Effects/creature_breaths_v1.json (mattekar.creature-breaths.v1): maps directional
 * creature breath/spit PhysicsScripts (0x33, e.g. the 15 green-acid BreatheAcid scripts across
 * Olthoi, Gromnies, Grievvers, Eaters, Moarsmen, Mukkir, Marguls, Rats -- excluding red blood-spray
 * scripts) to a parameterized one-shot Niagara system.
 */
class FAcCreatureBreathTable
{
public:
	bool LoadFromString(const FString& Json, FString& OutError);

	/** What an emitter created by ScriptId becomes; unclaimed for 0 or an unlisted script. */
	FAcCreatureBreathClaim Classify(uint32 ScriptId) const;

	const FAcCreatureBreathLook* GetLook(int32 Look) const;
	int32 GetLookCount() const { return Looks.Num(); }

	static FString ShippedPath();
	static const FAcCreatureBreathTable& Shipped();
	static bool ReloadShipped(FString& OutError);

private:
	TArray<FAcCreatureBreathLook> Looks;
	TMap<uint32, FAcCreatureBreathClaim> Scripts;
};
