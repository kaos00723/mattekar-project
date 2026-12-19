#include "AcLuminanceCatalog.h"

#include "AcUiNumberFormat.h"
#include "Math/UnrealMathUtility.h"

namespace AcLuminanceCatalog
{
	static constexpr FAcLuminanceSeerDefinition GSeers[] = {
		{EAcLuminanceSeer::Nalicana, TEXT("Luminance.Nalicana"), TEXT("Seer: Nalicana")},
		{EAcLuminanceSeer::Kahiri, TEXT("Luminance.Kahiri"), TEXT("Seer: Ka'hiri")},
		{EAcLuminanceSeer::ShadeOfLadyAdja, TEXT("Luminance.ShadeOfLadyAdja"), TEXT("Seer: Shade of Lady Adja")},
		{EAcLuminanceSeer::LiamOfGelid, TEXT("Luminance.LiamOfGelid"), TEXT("Seer: Liam of Gelid")},
		{EAcLuminanceSeer::LordTyragar, TEXT("Luminance.LordTyragar"), TEXT("Seer: Lord Tyragar")},
	};

	static constexpr FAcLuminanceAuraDefinition GAuras[] = {
		// Seer: Nalicana (9 five-rank auras at 1,000,000 each + World at 5,500,000 = 14,500,000).
		{1, EAcLuminanceSeer::Nalicana, 338u, 0, 5, 100000, 50000, TEXT("Aetheric Vision"),
			TEXT("Increase chance of aetheria surge")},
		{2, EAcLuminanceSeer::Nalicana, 335u, 0, 5, 100000, 50000, TEXT("Glory"),
			TEXT("Increase critical damage rating")},
		{3, EAcLuminanceSeer::Nalicana, 336u, 0, 5, 100000, 50000, TEXT("Temperance"),
			TEXT("Increase critical damage reduction rating")},
		{4, EAcLuminanceSeer::Nalicana, 334u, 0, 5, 100000, 50000, TEXT("Protection"),
			TEXT("Increase damage reduction rating")},
		{5, EAcLuminanceSeer::Nalicana, 333u, 0, 5, 100000, 50000, TEXT("Valor"),
			TEXT("Increase damage rating")},
		{6, EAcLuminanceSeer::Nalicana, 342u, 0, 5, 100000, 50000, TEXT("Purity"),
			TEXT("Increase healing rating")},
		{7, EAcLuminanceSeer::Nalicana, 340u, 0, 5, 100000, 50000, TEXT("Mana Infusion"),
			TEXT("Increase the mana provided by mana stones")},
		{8, EAcLuminanceSeer::Nalicana, 339u, 0, 5, 100000, 50000, TEXT("Mana Flow"),
			TEXT("Reduce the mana consumption of items")},
		{9, EAcLuminanceSeer::Nalicana, 343u, 0, 5, 100000, 50000, TEXT("Craftsman"),
			TEXT("Increase crafting and tinkering skills level")},
		{10, EAcLuminanceSeer::Nalicana, 365u, 0, 10, 100000, 100000, TEXT("World"),
			TEXT("Increase all skills by 1")},

		// Seer: Ka'hiri (2 five-rank auras at 2,250,000 each = 4,500,000).
		{11, EAcLuminanceSeer::Kahiri, 344u, 0, 5, 350000, 50000, TEXT("Specialization"),
			TEXT("Increase all specialized skills by 2")},
		{12, EAcLuminanceSeer::Kahiri, 333u, 5, 5, 350000, 50000, TEXT("Destruction"),
			TEXT("Increase damage rating")},

		// Seer: Shade of Lady Adja.
		{13, EAcLuminanceSeer::ShadeOfLadyAdja, 344u, 0, 5, 350000, 50000, TEXT("Specialization"),
			TEXT("Increase all specialized skills by 2")},
		{14, EAcLuminanceSeer::ShadeOfLadyAdja, 334u, 5, 5, 350000, 50000, TEXT("Invulnerability"),
			TEXT("Increase damage reduction rating")},

		// Seer: Liam of Gelid.
		{15, EAcLuminanceSeer::LiamOfGelid, 335u, 5, 5, 350000, 50000, TEXT("Retribution"),
			TEXT("Increase critical damage rating")},
		{16, EAcLuminanceSeer::LiamOfGelid, 333u, 5, 5, 350000, 50000, TEXT("Destruction"),
			TEXT("Increase damage rating")},

		// Seer: Lord Tyragar.
		{17, EAcLuminanceSeer::LordTyragar, 336u, 5, 5, 350000, 50000, TEXT("Hardening"),
			TEXT("Increase critical damage reduction rating")},
		{18, EAcLuminanceSeer::LordTyragar, 334u, 5, 5, 350000, 50000, TEXT("Invulnerability"),
			TEXT("Increase damage reduction rating")},
	};

	static int32 RawRankForAura(const FAcLuminanceAuraProperties& Properties, const FAcLuminanceAuraDefinition& Aura)
	{
		const int32 Raw = ReadProperty(Properties, Aura.PropertyId) - Aura.BaseOffset;
		return FMath::Clamp(Raw, 0, Aura.MaximumRank);
	}

	static bool RivalSeerCoversProperty(EAcLuminanceSeer Seer, uint32 PropertyId)
	{
		for (const FAcLuminanceAuraDefinition& Aura : GAuras)
		{
			if (Aura.Seer == Seer && Aura.PropertyId == PropertyId)
			{
				return true;
			}
		}
		return false;
	}

	static TOptional<EAcLuminanceSeer> IdentifyRivalSeer(const FAcLuminanceAuraProperties& Properties)
	{
		constexpr uint32 SpecializedProperties[] = {344u, 333u, 334u, 335u, 336u};
		constexpr int32 SpecializedOffsets[] = {0, 5, 5, 5, 5};
		bool bAnySpecialized = false;
		uint32 ActiveMask = 0u;
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(SpecializedProperties); ++Index)
		{
			const int32 Rank = FMath::Clamp(
				ReadProperty(Properties, SpecializedProperties[Index]) - SpecializedOffsets[Index], 0, 5);
			if (Rank > 0)
			{
				bAnySpecialized = true;
				ActiveMask |= (1u << Index);
			}
		}
		if (!bAnySpecialized)
		{
			return {};
		}
		constexpr EAcLuminanceSeer RivalSeers[] = {
			EAcLuminanceSeer::Kahiri,
			EAcLuminanceSeer::ShadeOfLadyAdja,
			EAcLuminanceSeer::LiamOfGelid,
			EAcLuminanceSeer::LordTyragar,
		};
		TOptional<EAcLuminanceSeer> Match;
		for (const EAcLuminanceSeer Candidate : RivalSeers)
		{
			bool bCoversAll = true;
			for (int32 Index = 0; Index < UE_ARRAY_COUNT(SpecializedProperties); ++Index)
			{
				if ((ActiveMask & (1u << Index)) != 0u &&
					!RivalSeerCoversProperty(Candidate, SpecializedProperties[Index]))
				{
					bCoversAll = false;
					break;
				}
			}
			if (bCoversAll)
			{
				if (Match.IsSet())
				{
					// Ambiguous across more than one rival seer (for example only Specialization is raised).
					return {};
				}
				Match = Candidate;
			}
		}
		return Match;
	}

	TConstArrayView<FAcLuminanceSeerDefinition> GetSeers()
	{
		return MakeArrayView(GSeers);
	}

	TConstArrayView<FAcLuminanceAuraDefinition> GetAuras()
	{
		return MakeArrayView(GAuras);
	}

	const FAcLuminanceSeerDefinition* FindSeer(EAcLuminanceSeer Seer)
	{
		for (const FAcLuminanceSeerDefinition& Definition : GSeers)
		{
			if (Definition.Seer == Seer)
			{
				return &Definition;
			}
		}
		return nullptr;
	}

	const FAcLuminanceAuraDefinition* FindAuraById(int32 Id)
	{
		for (const FAcLuminanceAuraDefinition& Aura : GAuras)
		{
			if (Aura.Id == Id)
			{
				return &Aura;
			}
		}
		return nullptr;
	}

	int32 ReadProperty(const FAcLuminanceAuraProperties& Properties, uint32 PropertyId)
	{
		switch (PropertyId)
		{
		case 333u: return Properties.DamageRating;
		case 334u: return Properties.DamageReduction;
		case 335u: return Properties.CritDamage;
		case 336u: return Properties.CritReduction;
		case 338u: return Properties.SurgeChance;
		case 339u: return Properties.ItemManaUsage;
		case 340u: return Properties.ItemManaGain;
		case 342u: return Properties.HealingRating;
		case 343u: return Properties.SkilledCraft;
		case 344u: return Properties.SkilledSpec;
		case 365u: return Properties.AllSkills;
		default: return 0;
		}
	}

	int64 CostForRanks(const FAcLuminanceAuraDefinition& Aura, int32 Rank)
	{
		const int32 Clamped = FMath::Clamp(Rank, 0, Aura.MaximumRank);
		int64 Total = 0;
		for (int32 Step = 0; Step < Clamped; ++Step)
		{
			Total += Aura.FirstRankCost + static_cast<int64>(Step) * Aura.RankCostStep;
		}
		return Total;
	}

	int64 NextRankCost(const FAcLuminanceAuraDefinition& Aura, int32 CurrentRank)
	{
		const int32 Clamped = FMath::Clamp(CurrentRank, 0, Aura.MaximumRank);
		if (Clamped >= Aura.MaximumRank)
		{
			return 0;
		}
		return Aura.FirstRankCost + static_cast<int64>(Clamped) * Aura.RankCostStep;
	}

	FAcLuminanceSummary Evaluate(const FAcLuminanceAuraProperties& Properties)
	{
		FAcLuminanceSummary Summary;
		Summary.MaximumTotalLuminance = MaximumSpendableLuminance;
		Summary.ActiveRivalSeer = IdentifyRivalSeer(Properties);
		Summary.Ranks.SetNumZeroed(UE_ARRAY_COUNT(GAuras));

		// Count each underlying (PropertyId, BaseOffset) once for SpentLuminance so shared rival-seer
		// rows (Specialization, Destruction, Invulnerability) are never double-counted.
		TArray<uint64, TInlineAllocator<16>> CountedKeys;
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(GAuras); ++Index)
		{
			const FAcLuminanceAuraDefinition& Aura = GAuras[Index];
			const int32 RawRank = RawRankForAura(Properties, Aura);
			const bool bShowRank = Aura.Seer == EAcLuminanceSeer::Nalicana ||
				!Summary.ActiveRivalSeer.IsSet() ||
				Summary.ActiveRivalSeer.GetValue() == Aura.Seer;
			Summary.Ranks[Index] = bShowRank ? RawRank : 0;

			const uint64 PropertyKey = (static_cast<uint64>(Aura.PropertyId) << 32) |
				static_cast<uint64>(static_cast<uint32>(Aura.BaseOffset));
			if (!CountedKeys.Contains(PropertyKey))
			{
				CountedKeys.Add(PropertyKey);
				Summary.SpentLuminance += CostForRanks(Aura, RawRank);
			}
		}

		if (Summary.MaximumTotalLuminance > 0)
		{
			const double Ratio = static_cast<double>(Summary.SpentLuminance) * 100.0 /
				static_cast<double>(Summary.MaximumTotalLuminance);
			Summary.SpentPercent = FMath::RoundToInt(Ratio);
		}
		return Summary;
	}

	FString FormatSpentSummary(const FAcLuminanceSummary& Summary)
	{
		return FString::Printf(TEXT("%s / %s (%d%%)"),
			*AcUiNumberFormat::Exact(Summary.SpentLuminance),
			*AcUiNumberFormat::Exact(Summary.MaximumTotalLuminance),
			Summary.SpentPercent);
	}
}
