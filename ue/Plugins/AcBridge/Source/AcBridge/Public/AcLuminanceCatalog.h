#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"
#include "HAL/Platform.h"
#include "Misc/Optional.h"
#include "UObject/NameTypes.h"

/**
 * Raw luminance augmentation integer qualities from FPlayerDescriptionQualities.Properties.Integers.
 *
 * The server sends the player's available and maximum banked luminance in Int64 properties 6 and 7,
 * and does not send a "luminance spent" property directly. Spent luminance is therefore derived from
 * these 11 rank properties and the retail per-rank costs (14,500,000 for Nalicana's 10 auras plus
 * 4,500,000 for one rival seer's 2 auras = 19,000,000 maximum).
 */
struct FAcLuminanceAuraProperties
{
	int32 DamageRating = 0;		// PropertyInt 333: 0..5 Nalicana Valor, 6..10 Ka'hiri / Liam Destruction
	int32 DamageReduction = 0;	// PropertyInt 334: 0..5 Nalicana Protection, 6..10 Adja / Tyragar Invulnerability
	int32 CritDamage = 0;		// PropertyInt 335: 0..5 Nalicana Glory, 6..10 Liam Retribution
	int32 CritReduction = 0;	// PropertyInt 336: 0..5 Nalicana Temperance, 6..10 Tyragar Hardening
	int32 SurgeChance = 0;		// PropertyInt 338: 0..5 Nalicana Aetheric Vision
	int32 ItemManaUsage = 0;	// PropertyInt 339: 0..5 Nalicana Mana Flow
	int32 ItemManaGain = 0;		// PropertyInt 340: 0..5 Nalicana Mana Infusion
	int32 HealingRating = 0;	// PropertyInt 342: 0..5 Nalicana Purity
	int32 SkilledCraft = 0;		// PropertyInt 343: 0..5 Nalicana Craftsman
	int32 SkilledSpec = 0;		// PropertyInt 344: 0..5 Ka'hiri / Adja Specialization
	int32 AllSkills = 0;		// PropertyInt 365: 0..10 Nalicana World

	bool operator==(const FAcLuminanceAuraProperties& Other) const = default;
};

/** The five luminance seers, in display order. */
enum class EAcLuminanceSeer : uint8
{
	Nalicana = 0,
	Kahiri = 1,
	ShadeOfLadyAdja = 2,
	LiamOfGelid = 3,
	LordTyragar = 4,
};

struct FAcLuminanceSeerDefinition
{
	EAcLuminanceSeer Seer = EAcLuminanceSeer::Nalicana;
	const TCHAR* SectionKey = TEXT("");
	const TCHAR* Heading = TEXT("");
};

/** One seer-aura row in the Luminance page's table. */
struct FAcLuminanceAuraDefinition
{
	/** Stable row id (1..18), unique per seer+aura row so shared rival auras keep distinct rows. */
	int32 Id = 0;
	EAcLuminanceSeer Seer = EAcLuminanceSeer::Nalicana;
	/** Retail PropertyInt key (333..365). */
	uint32 PropertyId = 0;
	/** Ranks below this belong to the base aura (0 for Nalicana and 344; 5 for rival auras sharing 333..336). */
	int32 BaseOffset = 0;
	int32 MaximumRank = 0;
	/** Cost of rank 1, and the per-rank increment (cost of rank k = FirstRankCost + (k - 1) * RankCostStep). */
	int64 FirstRankCost = 0;
	int64 RankCostStep = 0;
	const TCHAR* Name = TEXT("");
	const TCHAR* Description = TEXT("");
};

/** Evaluated luminance totals and per-row ranks for one character snapshot. */
struct FAcLuminanceSummary
{
	int64 SpentLuminance = 0;
	int64 MaximumTotalLuminance = 19000000;
	int32 SpentPercent = 0;
	/** Set when the character's specialized aura ranks uniquely identify one of the four rival seers. */
	TOptional<EAcLuminanceSeer> ActiveRivalSeer;
	/** One clamped rank per entry in AcLuminanceCatalog::GetAuras(), in the same order. */
	TArray<int32> Ranks;
};

namespace AcLuminanceCatalog
{
	/** Maximum luminance spendable across Nalicana (14,500,000) and one rival seer (4,500,000). */
	inline constexpr int64 MaximumSpendableLuminance = 19000000;

	ACBRIDGE_API TConstArrayView<FAcLuminanceSeerDefinition> GetSeers();
	ACBRIDGE_API TConstArrayView<FAcLuminanceAuraDefinition> GetAuras();
	ACBRIDGE_API const FAcLuminanceSeerDefinition* FindSeer(EAcLuminanceSeer Seer);
	ACBRIDGE_API const FAcLuminanceAuraDefinition* FindAuraById(int32 Id);

	/** Read one PropertyInt (333..365) out of Properties; returns 0 for any other key. */
	ACBRIDGE_API int32 ReadProperty(const FAcLuminanceAuraProperties& Properties, uint32 PropertyId);
	/** Cumulative luminance cost for the first Rank ranks of Aura (clamped to 0..MaximumRank). */
	ACBRIDGE_API int64 CostForRanks(const FAcLuminanceAuraDefinition& Aura, int32 Rank);
	/** Cost to purchase the next rank after CurrentRank, or 0 once at MaximumRank. */
	ACBRIDGE_API int64 NextRankCost(const FAcLuminanceAuraDefinition& Aura, int32 CurrentRank);
	/**
	 * Evaluate per-row ranks and total spent luminance from the character's raw integer qualities.
	 *
	 * Rival seers share three specialized properties (344 Specialization, 333-5 Destruction, 334-5 Invulnerability)
	 * and the server stores no separate "current seer" property. When the non-zero specialized ranks match
	 * exactly one rival seer, specialized ranks are attributed only to that seer; otherwise each rival seer
	 * displays its own aura's rank. Spent luminance always counts each underlying property once.
	 */
	ACBRIDGE_API FAcLuminanceSummary Evaluate(const FAcLuminanceAuraProperties& Properties);
	/** Format the spent header value: "7,350,000 / 19,000,000 (39%)". */
	ACBRIDGE_API FString FormatSpentSummary(const FAcLuminanceSummary& Summary);
}
