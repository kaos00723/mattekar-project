#include "AcCharacterCantrips.h"

#include "AcCantripTier.h"
#include "AcCharacterModel.h"
#include "AcItemTooltipText.h"
#include "AcMagicModel.h"
#include "AcUiInventoryModel.h"
#include "Algo/Sort.h"
#include "Containers/Map.h"
#include "ac_bridge_protocol.h"

#define LOCTEXT_NAMESPACE "MattekarCharacter"

/** Active-enchantment bit on FAcUiInventoryDetail::Spells entries (not an item's own spell). */
static constexpr int64 GAcCantripListEnchantmentFlag = 0x80000000ll;

/** Harmful cantrip category (Minor Evil Thirst) excluded from beneficial bonuses. */
static constexpr int64 GAcCantripHarmfulCategory = 280;

namespace
{
	struct FFixedCantripSlot
	{
		int32 RowId;
		int64 Category;
		const TCHAR* Name;
		const TCHAR* Alias;
		uint32 IconDid;
	};

	struct FSkillCantripSlot
	{
		int32 SkillId;
		int64 Category;
		int64 AltCategory;
		const TCHAR* CantripBase;
		const TCHAR* AltBase;
		uint32 IconDid;
	};

	struct FCantripAccumulator
	{
		int32 BestRank = 0;
		EAcUiLootTier BestTier = EAcUiLootTier::Plain;
		FText BestLevelLabel;
		uint32 ActiveIconDid = 0u;
		FString ActiveSpellName;
		FString ActiveSpellDescription;
		int32 BestCount = 0;
		FString PrimaryItemName;
		TArray<FAcCantripSourceEntry> Sources;
	};
}

static const FFixedCantripSlot GAcAttributeCantrips[] = {
	{100, 261, TEXT("Strength"), nullptr, 0x0600138Cu},
	{101, 263, TEXT("Endurance"), nullptr, 0x06001371u},
	{102, 267, TEXT("Coordination"), nullptr, 0x0600136Cu},
	{103, 265, TEXT("Quickness"), nullptr, 0x06001386u},
	{104, 269, TEXT("Focus"), nullptr, 0x06001375u},
	{105, 271, TEXT("Willpower"), nullptr, 0x06001388u},
};

static const FFixedCantripSlot GAcWardCantrips[] = {
	{200, 379, TEXT("Armor"), nullptr, 0x06001385u},
	{201, 401, TEXT("Bludgeoning Ward"), TEXT("Bludgeon Ward"), 0x060013B9u},
	{202, 405, TEXT("Piercing Ward"), nullptr, 0x060013BBu},
	{203, 403, TEXT("Slashing Ward"), nullptr, 0x060013BCu},
	{204, 285, TEXT("Acid Ward"), nullptr, 0x060013B8u},
	{205, 287, TEXT("Flame Ward"), nullptr, 0x06001383u},
	{206, 289, TEXT("Frost Ward"), nullptr, 0x06001384u},
	{207, 291, TEXT("Storm Ward"), nullptr, 0x060013BAu},
};

static const FFixedCantripSlot GAcEssenceCantrips[] = {
	{300, 279, TEXT("Essence"), nullptr, 0x06001D79u},
	{301, 273, TEXT("Warrior's Vitality"), nullptr, 0x06001DFCu},
	{302, 257, TEXT("Health Gain"), nullptr, 0x06001377u},
	{303, 407, TEXT("Stamina Gain"), nullptr, 0x0600138Bu},
	{304, 259, TEXT("Mana Gain"), nullptr, 0x06001380u},
};

static const FSkillCantripSlot GAcSkillCantrips[] = {
	{6, 351, 0, TEXT("Invulnerability"), nullptr, 0x060013ABu},
	{7, 297, 654, TEXT("Impregnability"), nullptr, 0x060016C6u},
	{14, 335, 0, TEXT("Arcane Prowess"), nullptr, 0x0600137Du},
	{15, 299, 0, TEXT("Magic Resistance"), nullptr, 0x060013AAu},
	{16, 363, 0, TEXT("Mana Conversion Prowess"), nullptr, 0x06001380u},
	{18, 353, 602, TEXT("Item Tinkering Expertise"), nullptr, 0x06001368u},
	{19, 367, 0, TEXT("Person Attunement"), nullptr, 0x060013C3u},
	{20, 343, 0, TEXT("Deception Prowess"), nullptr, 0x06001388u},
	{21, 349, 0, TEXT("Healing Prowess"), nullptr, 0x06001377u},
	{22, 355, 0, TEXT("Jumping Prowess"), nullptr, 0x06001368u},
	{23, 359, 0, TEXT("Lockpick Prowess"), nullptr, 0x0600137Cu},
	{24, 369, 0, TEXT("Sprint"), nullptr, 0x06001387u},
	{27, 365, 0, TEXT("Monster Attunement"), nullptr, 0x060013C1u},
	{28, 377, 0, TEXT("Weapon Tinkering Expertise"), nullptr, 0x060013C5u},
	{29, 337, 0, TEXT("Armor Tinkering Expertise"), nullptr, 0x060013C0u},
	{30, 361, 0, TEXT("Magic Item Tinkering Expertise"), nullptr, 0x060013C2u},
	{31, 251, 0, TEXT("Creature Enchantment Aptitude"), TEXT("Creature Magic Aptitude"), 0x060013C6u},
	{32, 253, 0, TEXT("Item Enchantment Aptitude"), nullptr, 0x06001370u},
	{33, 357, 0, TEXT("Life Magic Aptitude"), nullptr, 0x060013B1u},
	{34, 255, 0, TEXT("War Magic Aptitude"), nullptr, 0x06001370u},
	{35, 293, 0, TEXT("Leadership"), nullptr, 0x0600137Bu},
	{36, 345, 0, TEXT("Fealty"), nullptr, 0x0600137Eu},
	{37, 347, 0, TEXT("Fletching Prowess"), nullptr, 0x06001C74u},
	{38, 333, 0, TEXT("Alchemical Prowess"), nullptr, 0x06001C72u},
	{39, 339, 0, TEXT("Cooking Prowess"), nullptr, 0x06001C73u},
	{40, 437, 0, TEXT("Salvaging Aptitude"), nullptr, 0x060026BAu},
	{41, 595, 0, TEXT("Two Handed Combat Aptitude"), nullptr, 0x06006AD6u},
	{43, 646, 0, TEXT("Void Magic Aptitude"), nullptr, 0x06006E77u},
	{44, 371, 0, TEXT("Heavy Weapon Aptitude"), nullptr, 0x06007102u},
	{45, 311, 0, TEXT("Light Weapon Aptitude"), nullptr, 0x06007100u},
	{46, 313, 0, TEXT("Finesse Weapon Aptitude"), nullptr, 0x06007101u},
	{47, 331, 0, TEXT("Missile Weapon Aptitude"), nullptr, 0x0600136Au},
	{48, 675, 0, TEXT("Shield Aptitude"), nullptr, 0x06007105u},
	{49, 669, 0, TEXT("Dual Wield Aptitude"), nullptr, 0x06007104u},
	{50, 672, 0, TEXT("Recklessness Prowess"), nullptr, 0x06001369u},
	{51, 678, 0, TEXT("Sneak Attack Prowess"), nullptr, 0x06007106u},
	{52, 666, 0, TEXT("Dirty Fighting Prowess"), nullptr, 0x06007103u},
	{54, 698, 0, TEXT("Summoning Prowess"), nullptr, 0x0600740Fu},
};

static int32 TierRank(EAcUiLootTier Tier)
{
	switch (Tier)
	{
	case EAcUiLootTier::Minor: return 100;
	case EAcUiLootTier::Moderate: return 200;
	case EAcUiLootTier::Major: return 300;
	case EAcUiLootTier::Epic: return 400;
	case EAcUiLootTier::Legendary: return 500;
	default: return 0;
	}
}

static FStringView StripTierPrefix(FStringView Name, EAcUiLootTier Tier)
{
	switch (Tier)
	{
	case EAcUiLootTier::Minor: return Name.RightChop(6);
	case EAcUiLootTier::Moderate: return Name.RightChop(9);
	case EAcUiLootTier::Major: return Name.RightChop(6);
	case EAcUiLootTier::Epic: return Name.RightChop(5);
	case EAcUiLootTier::Legendary: return Name.RightChop(10);
	default: return Name;
	}
}

static bool MatchesSlotName(FStringView BaseName, const TCHAR* Name, const TCHAR* Alias)
{
	if (Name && BaseName.Equals(FStringView(Name), ESearchCase::IgnoreCase))
	{
		return true;
	}
	return Alias && BaseName.Equals(FStringView(Alias), ESearchCase::IgnoreCase);
}

static bool ClassifyEssenceSpell(const FAcMagicSpellValue& Spell, FAcCantripClassification& Out)
{
	const FStringView Name(Spell.Name);
	// Category 279: Essence Spike/Sluice/Glutton and sibling max-health item spells.
	if (Spell.Category == 279 || Name.StartsWith(TEXT("Essence "), ESearchCase::CaseSensitive))
	{
		if (Name.Equals(TEXT("Essence Void"), ESearchCase::IgnoreCase) ||
			Name.Equals(TEXT("Essence Blight"), ESearchCase::IgnoreCase) ||
			Name.Equals(TEXT("Essence Dissolution"), ESearchCase::IgnoreCase) ||
			Name.Equals(TEXT("Essence Bolt"), ESearchCase::IgnoreCase) ||
			Name.Equals(TEXT("Essence Lull"), ESearchCase::IgnoreCase))
		{
			return false;
		}
		Out.Kind = FAcCantripClassification::ESlotKind::EssenceOrVitality;
		Out.SlotKey = 0;
		Out.DisplayName = LOCTEXT("CantripEssence", "Essence");
		Out.DefaultIconDid = GAcEssenceCantrips[0].IconDid;
		if (Name.Equals(TEXT("Essence Spike"), ESearchCase::IgnoreCase))
		{
			Out.Rank = FMath::Max(Spell.Power, 20);
			Out.LevelLabel = LOCTEXT("EssenceSpike", "Spike");
		}
		else if (Name.Equals(TEXT("Essence Sluice"), ESearchCase::IgnoreCase))
		{
			Out.Rank = FMath::Max(Spell.Power, 25);
			Out.LevelLabel = LOCTEXT("EssenceSluice", "Sluice");
		}
		else if (Name.Equals(TEXT("Essence Glutton"), ESearchCase::IgnoreCase))
		{
			Out.Rank = FMath::Max(Spell.Power, 30);
			Out.LevelLabel = LOCTEXT("EssenceGlutton", "Glutton");
		}
		else
		{
			Out.Rank = FMath::Max(Spell.Power, 1);
			Out.LevelLabel = FText::FromString(Spell.Name);
		}
		return true;
	}
	// Category 273: Warrior's Lesser/Greater/Ultimate Vitality.
	if (Spell.Category == 273 || Name.StartsWith(TEXT("Warrior's "), ESearchCase::CaseSensitive))
	{
		if (Name.Contains(TEXT("Vitality"), ESearchCase::IgnoreCase))
		{
			Out.Kind = FAcCantripClassification::ESlotKind::EssenceOrVitality;
			Out.SlotKey = 1;
			Out.DisplayName = LOCTEXT("CantripWarriorsVitality", "Warrior's Vitality");
			Out.DefaultIconDid = GAcEssenceCantrips[1].IconDid;
			if (Name.Contains(TEXT("Ultimate"), ESearchCase::IgnoreCase))
			{
				Out.Rank = FMath::Max(Spell.Power, 260);
				Out.LevelLabel = LOCTEXT("VitalityUltimate", "Ultimate");
			}
			else if (Name.Contains(TEXT("Greater"), ESearchCase::IgnoreCase))
			{
				Out.Rank = FMath::Max(Spell.Power, 250);
				Out.LevelLabel = LOCTEXT("VitalityGreater", "Greater");
			}
			else if (Name.Contains(TEXT("Lesser"), ESearchCase::IgnoreCase))
			{
				Out.Rank = FMath::Max(Spell.Power, 240);
				Out.LevelLabel = LOCTEXT("VitalityLesser", "Lesser");
			}
			else
			{
				Out.Rank = FMath::Max(Spell.Power, 245);
				Out.LevelLabel = LOCTEXT("VitalityStandard", "Standard");
			}
			return true;
		}
		if (Spell.Category == 275 || Name.Contains(TEXT("Vigor"), ESearchCase::IgnoreCase))
		{
			Out.Kind = FAcCantripClassification::ESlotKind::OtherBonus;
			Out.OtherKey = TEXT("Cat:275");
			Out.DisplayName = LOCTEXT("CantripWarriorsVigor", "Warrior's Vigor");
			Out.DefaultIconDid = 0x06001E13u;
			if (Name.Contains(TEXT("Ultimate"), ESearchCase::IgnoreCase))
			{
				Out.Rank = FMath::Max(Spell.Power, 260);
				Out.LevelLabel = LOCTEXT("VitalityUltimate", "Ultimate");
			}
			else if (Name.Contains(TEXT("Greater"), ESearchCase::IgnoreCase))
			{
				Out.Rank = FMath::Max(Spell.Power, 250);
				Out.LevelLabel = LOCTEXT("VitalityGreater", "Greater");
			}
			else if (Name.Contains(TEXT("Lesser"), ESearchCase::IgnoreCase))
			{
				Out.Rank = FMath::Max(Spell.Power, 240);
				Out.LevelLabel = LOCTEXT("VitalityLesser", "Lesser");
			}
			else
			{
				Out.Rank = FMath::Max(Spell.Power, 245);
				Out.LevelLabel = LOCTEXT("VitalityStandard", "Standard");
			}
			return true;
		}
	}
	// Category 277: Wizard's Lesser/Greater/Ultimate Intellect.
	if (Spell.Category == 277 || Name.StartsWith(TEXT("Wizard's "), ESearchCase::CaseSensitive))
	{
		if (Name.Contains(TEXT("Intellect"), ESearchCase::IgnoreCase))
		{
			Out.Kind = FAcCantripClassification::ESlotKind::OtherBonus;
			Out.OtherKey = TEXT("Cat:277");
			Out.DisplayName = LOCTEXT("CantripWizardsIntellect", "Wizard's Intellect");
			Out.DefaultIconDid = 0x06001DFBu;
			if (Name.Contains(TEXT("Ultimate"), ESearchCase::IgnoreCase))
			{
				Out.Rank = FMath::Max(Spell.Power, 260);
				Out.LevelLabel = LOCTEXT("VitalityUltimate", "Ultimate");
			}
			else if (Name.Contains(TEXT("Greater"), ESearchCase::IgnoreCase))
			{
				Out.Rank = FMath::Max(Spell.Power, 250);
				Out.LevelLabel = LOCTEXT("VitalityGreater", "Greater");
			}
			else if (Name.Contains(TEXT("Lesser"), ESearchCase::IgnoreCase))
			{
				Out.Rank = FMath::Max(Spell.Power, 240);
				Out.LevelLabel = LOCTEXT("VitalityLesser", "Lesser");
			}
			else
			{
				Out.Rank = FMath::Max(Spell.Power, 245);
				Out.LevelLabel = LOCTEXT("VitalityStandard", "Standard");
			}
			return true;
		}
	}
	// Category 652: Luminous Vitality.
	if (Spell.Category == 652 || Name.Equals(TEXT("Luminous Vitality"), ESearchCase::IgnoreCase))
	{
		Out.Kind = FAcCantripClassification::ESlotKind::OtherBonus;
		Out.OtherKey = TEXT("Cat:652");
		Out.DisplayName = LOCTEXT("CantripLuminousVitality", "Luminous Vitality");
		Out.DefaultIconDid = 0x06001D79u;
		Out.Rank = FMath::Max(Spell.Power, 5);
		Out.LevelLabel = LOCTEXT("BonusActive", "Active");
		return true;
	}
	return false;
}

static void RecordContribution(FCantripAccumulator& Accum, const FAcUiInventoryItem& Item,
	const FAcMagicSpellValue& Spell, const FAcCantripClassification& Class)
{
	// One item contributes at most once per slot, using its strongest spell for that slot.
	if (FAcCantripSourceEntry* Existing = Accum.Sources.FindByPredicate([Iid = Item.Iid](const FAcCantripSourceEntry& Candidate)
	{
		return Candidate.ItemIid == Iid;
	}))
	{
		if (Class.Rank <= Existing->Rank)
		{
			return;
		}
		if (Existing->Rank == Accum.BestRank && Accum.BestCount > 0)
		{
			--Accum.BestCount;
		}
		Existing->SpellName = Spell.Name;
		Existing->LevelLabel = Class.LevelLabel;
		Existing->Rank = Class.Rank;
	}
	else
	{
		FAcCantripSourceEntry Source;
		Source.ItemIid = Item.Iid;
		Source.ItemName = Item.Name;
		Source.SpellName = Spell.Name;
		Source.LevelLabel = Class.LevelLabel;
		Source.Rank = Class.Rank;
		Accum.Sources.Add(MoveTemp(Source));
	}

	if (Class.Rank > Accum.BestRank)
	{
		Accum.BestRank = Class.Rank;
		Accum.BestTier = Class.Tier;
		Accum.BestLevelLabel = Class.LevelLabel;
		Accum.ActiveIconDid = Spell.IconId > 0 ? static_cast<uint32>(Spell.IconId) : Class.DefaultIconDid;
		Accum.ActiveSpellName = Spell.Name;
		Accum.ActiveSpellDescription = Spell.Description;
		Accum.BestCount = 1;
		Accum.PrimaryItemName = Item.Name;
	}
	else if (Class.Rank == Accum.BestRank)
	{
		++Accum.BestCount;
	}
}

static void FinalizeRow(FAcCantripRow& Row, FCantripAccumulator* Accum)
{
	if (!Accum || Accum->BestRank <= 0)
	{
		Row.bActive = false;
		Row.Tier = EAcUiLootTier::Plain;
		Row.BestCount = 0;
		Row.LevelText = AcCharacterCantrips::FormatLevel(FText::GetEmpty(), 0);
		Row.SourceText = FText::GetEmpty();
		return;
	}
	Algo::StableSort(Accum->Sources, [](const FAcCantripSourceEntry& Left, const FAcCantripSourceEntry& Right)
	{
		if (Left.Rank != Right.Rank)
		{
			return Left.Rank > Right.Rank;
		}
		const int32 Compared = Left.ItemName.Compare(Right.ItemName, ESearchCase::IgnoreCase);
		return Compared != 0 ? Compared < 0 : Left.ItemIid < Right.ItemIid;
	});
	Row.bActive = true;
	Row.Tier = Accum->BestTier;
	Row.BestCount = Accum->BestCount;
	Row.LevelText = AcCharacterCantrips::FormatLevel(Accum->BestLevelLabel, Accum->BestCount);
	Row.SourceText = FText::FromString(Accum->PrimaryItemName);
	if (Accum->ActiveIconDid != 0u)
	{
		Row.IconDid = Accum->ActiveIconDid;
	}
	Row.ActiveSpellName = Accum->ActiveSpellName;
	Row.ActiveSpellDescription = Accum->ActiveSpellDescription;
	Row.Sources = MoveTemp(Accum->Sources);
}

const FAcCantripRow* FAcCantripReport::FindRow(int32 RowId) const
{
	for (const FAcCantripGroupEntries& Group : Groups)
	{
		for (const FAcCantripRow& Row : Group.Rows)
		{
			if (Row.RowId == RowId)
			{
				return &Row;
			}
		}
	}
	return nullptr;
}

FText AcCharacterCantrips::TierLabel(EAcUiLootTier Tier)
{
	switch (Tier)
	{
	case EAcUiLootTier::Minor: return LOCTEXT("CantripTierMinor", "Minor");
	case EAcUiLootTier::Moderate: return LOCTEXT("CantripTierModerate", "Moderate");
	case EAcUiLootTier::Major: return LOCTEXT("CantripTierMajor", "Major");
	case EAcUiLootTier::Epic: return LOCTEXT("CantripTierEpic", "Epic");
	case EAcUiLootTier::Legendary: return LOCTEXT("CantripTierLegendary", "Legendary");
	default: return FText::GetEmpty();
	}
}

FText AcCharacterCantrips::FormatLevel(const FText& Label, int32 Count)
{
	if (Label.IsEmpty())
	{
		return LOCTEXT("CantripNone", "-");
	}
	if (Count > 1)
	{
		return FText::Format(LOCTEXT("CantripLevelMultiple", "{0} ({1})"), Label, FText::AsNumber(Count));
	}
	return Label;
}

uint32 AcCharacterCantrips::DefaultSkillSpellIconDid(int32 SkillId)
{
	for (const FSkillCantripSlot& Entry : GAcSkillCantrips)
	{
		if (Entry.SkillId == SkillId)
		{
			return Entry.IconDid;
		}
	}
	return 0u;
}

bool AcCharacterCantrips::ClassifySpell(const FAcMagicSpellValue& Spell, FAcCantripClassification& Out)
{
	Out = FAcCantripClassification();
	if (Spell.Name.IsEmpty() || !Spell.bHelpful || Spell.Category == GAcCantripHarmfulCategory)
	{
		return false;
	}
	const EAcUiLootTier Tier = AcCantripTier::FromSpellName(Spell.Name);
	if (Tier == EAcUiLootTier::Plain)
	{
		return ClassifyEssenceSpell(Spell, Out);
	}
	const FStringView BaseName = StripTierPrefix(Spell.Name, Tier);
	if (BaseName.IsEmpty() || BaseName.Equals(TEXT("Evil Thirst"), ESearchCase::IgnoreCase))
	{
		return false;
	}
	Out.Tier = Tier;
	Out.Rank = TierRank(Tier);
	Out.LevelLabel = TierLabel(Tier);

	for (int32 Index = 0; Index < UE_ARRAY_COUNT(GAcAttributeCantrips); ++Index)
	{
		const FFixedCantripSlot& Slot = GAcAttributeCantrips[Index];
		if ((Spell.Category != 0 && Spell.Category == Slot.Category) ||
			MatchesSlotName(BaseName, Slot.Name, Slot.Alias))
		{
			Out.Kind = FAcCantripClassification::ESlotKind::Attribute;
			Out.SlotKey = Index;
			Out.DisplayName = FText::FromString(Slot.Name);
			Out.DefaultIconDid = Slot.IconDid;
			return true;
		}
	}
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(GAcWardCantrips); ++Index)
	{
		const FFixedCantripSlot& Slot = GAcWardCantrips[Index];
		if ((Spell.Category != 0 && Spell.Category == Slot.Category) ||
			MatchesSlotName(BaseName, Slot.Name, Slot.Alias))
		{
			Out.Kind = FAcCantripClassification::ESlotKind::ArmorOrWard;
			Out.SlotKey = Index;
			Out.DisplayName = FText::FromString(Slot.Name);
			Out.DefaultIconDid = Slot.IconDid;
			return true;
		}
	}
	// Health Gain, Stamina Gain, Mana Gain live in Essence and Vitality (indices 2..4).
	for (int32 Index = 2; Index < UE_ARRAY_COUNT(GAcEssenceCantrips); ++Index)
	{
		const FFixedCantripSlot& Slot = GAcEssenceCantrips[Index];
		if ((Spell.Category != 0 && Spell.Category == Slot.Category) ||
			MatchesSlotName(BaseName, Slot.Name, Slot.Alias))
		{
			Out.Kind = FAcCantripClassification::ESlotKind::EssenceOrVitality;
			Out.SlotKey = Index;
			Out.DisplayName = FText::FromString(Slot.Name);
			Out.DefaultIconDid = Slot.IconDid;
			return true;
		}
	}
	for (const FSkillCantripSlot& Slot : GAcSkillCantrips)
	{
		const bool bCatMatch = Spell.Category != 0 &&
			(Spell.Category == Slot.Category || (Slot.AltCategory != 0 && Spell.Category == Slot.AltCategory));
		if (bCatMatch || MatchesSlotName(BaseName, Slot.CantripBase, Slot.AltBase))
		{
			Out.Kind = FAcCantripClassification::ESlotKind::Skill;
			Out.SlotKey = Slot.SkillId;
			Out.DisplayName = FText::FromString(Slot.CantripBase);
			Out.DefaultIconDid = Slot.IconDid;
			return true;
		}
	}

	// Any other beneficial Minor..Legendary cantrip (Blood Thirst, Impenetrability, Banes, Defender, etc.).
	Out.Kind = FAcCantripClassification::ESlotKind::OtherBonus;
	Out.OtherKey = TEXT("Other:") + FString(BaseName).ToLower();
	Out.DisplayName = FText::FromString(FString(BaseName));
	Out.DefaultIconDid = Spell.IconId > 0 ? static_cast<uint32>(Spell.IconId) : 0u;
	return true;
}

FAcCantripReport AcCharacterCantrips::BuildReport(const UAcCharacterModel* Character,
	const UAcUiInventoryModel* Inventory, const UAcMagicModel* Magic)
{
	FAcCantripReport Report;

	TArray<FAcCharacterSkillValue> SpecializedSkills;
	TArray<FAcCharacterSkillValue> TrainedSkills;
	TMap<int32, FString> AllSkillNames;
	TSet<int32> ListedSkillIds;
	if (Character && Character->IsValid())
	{
		for (const FAcCharacterSkillValue& Skill : Character->GetSkills())
		{
			if ((Skill.Flags & AC_CHARACTER_RECORD_UNAVAILABLE) != 0)
			{
				continue;
			}
			AllSkillNames.Add(Skill.Id, Skill.Name);
			if (Skill.AdvancementClass == EAcCharacterAdvancementClass::Specialized)
			{
				SpecializedSkills.Add(Skill);
				ListedSkillIds.Add(Skill.Id);
			}
			else if (Skill.AdvancementClass == EAcCharacterAdvancementClass::Trained)
			{
				TrainedSkills.Add(Skill);
				ListedSkillIds.Add(Skill.Id);
			}
		}
		auto BySkillName = [](const FAcCharacterSkillValue& Left, const FAcCharacterSkillValue& Right)
		{
			const int32 Compared = Left.Name.Compare(Right.Name, ESearchCase::IgnoreCase);
			return Compared != 0 ? Compared < 0 : Left.Id < Right.Id;
		};
		SpecializedSkills.Sort(BySkillName);
		TrainedSkills.Sort(BySkillName);
	}

	FCantripAccumulator AttributeAccums[UE_ARRAY_COUNT(GAcAttributeCantrips)];
	FCantripAccumulator WardAccums[UE_ARRAY_COUNT(GAcWardCantrips)];
	FCantripAccumulator EssenceAccums[UE_ARRAY_COUNT(GAcEssenceCantrips)];
	TMap<int32, FCantripAccumulator> SkillAccums;
	struct FOtherBonusEntry
	{
		FText Name;
		uint32 DefaultIconDid = 0u;
		int32 SkillId = 0;
		FCantripAccumulator Accum;
	};
	TMap<FString, FOtherBonusEntry> OtherAccums;
	struct FSetAccum
	{
		int32 SetId = 0;
		FText Name;
		TArray<FAcCantripSourceEntry> Pieces;
	};
	TMap<int32, FSetAccum> SetAccums;

	if (Inventory && Inventory->IsValid())
	{
		TArray<FAcUiInventoryItem> Equipped = Inventory->GetEquippedItems();
		// Deterministic source-item order across rebuilds.
		Algo::StableSort(Equipped, [](const FAcUiInventoryItem& Left, const FAcUiInventoryItem& Right)
		{
			if (Left.CurrentWieldLocation != Right.CurrentWieldLocation)
			{
				return Left.CurrentWieldLocation < Right.CurrentWieldLocation;
			}
			return Left.Iid < Right.Iid;
		});

		for (const FAcUiInventoryItem& Item : Equipped)
		{
			if (!Item.bWielded || AcCantripTier::IsContainer(Item))
			{
				continue;
			}
			const FAcUiInventoryDetail* Detail = Inventory->FindItemDetail(Item.Iid);
			if (!Detail || Detail->MagicState != static_cast<int32>(AC_ITEM_DETAIL_KNOWN))
			{
				if ((Item.UiEffects & AcCantripTier::MagicalUiEffect) != 0)
				{
					++Report.UnappraisedEquippedCount;
				}
				continue;
			}
			// Equipment set membership from the same appraisal detail.
			if (Detail->HasValue(AC_ITEM_DETAIL_VALUE_EQUIPMENT_SET))
			{
				const int32 SetId = Detail->Values[AC_ITEM_DETAIL_VALUE_EQUIPMENT_SET];
				const FText SetName = SetId > 0 ? AcItemTooltipText::SetName(SetId) : FText::GetEmpty();
				if (!SetName.IsEmpty())
				{
					FSetAccum& SetEntry = SetAccums.FindOrAdd(SetId);
					SetEntry.SetId = SetId;
					SetEntry.Name = SetName;
					FAcCantripSourceEntry Piece;
					Piece.ItemIid = Item.Iid;
					Piece.ItemName = Item.Name;
					Piece.Rank = 1;
					SetEntry.Pieces.Add(MoveTemp(Piece));
				}
			}
			if (!Magic)
			{
				continue;
			}
			for (const int64 Listed : Detail->Spells)
			{
				if ((Listed & GAcCantripListEnchantmentFlag) != 0)
				{
					continue;
				}
				const FAcMagicSpellValue* Spell = Magic->FindSpell(Listed);
				if (!Spell || Spell->Name.IsEmpty())
				{
					continue;
				}
				FAcCantripClassification Class;
				if (!ClassifySpell(*Spell, Class))
				{
					continue;
				}
				switch (Class.Kind)
				{
				case FAcCantripClassification::ESlotKind::Attribute:
					if (Class.SlotKey >= 0 && Class.SlotKey < UE_ARRAY_COUNT(AttributeAccums))
					{
						RecordContribution(AttributeAccums[Class.SlotKey], Item, *Spell, Class);
					}
					break;
				case FAcCantripClassification::ESlotKind::ArmorOrWard:
					if (Class.SlotKey >= 0 && Class.SlotKey < UE_ARRAY_COUNT(WardAccums))
					{
						RecordContribution(WardAccums[Class.SlotKey], Item, *Spell, Class);
					}
					break;
				case FAcCantripClassification::ESlotKind::EssenceOrVitality:
					if (Class.SlotKey >= 0 && Class.SlotKey < UE_ARRAY_COUNT(EssenceAccums))
					{
						RecordContribution(EssenceAccums[Class.SlotKey], Item, *Spell, Class);
					}
					break;
				case FAcCantripClassification::ESlotKind::Skill:
					if (ListedSkillIds.Contains(Class.SlotKey))
					{
						RecordContribution(SkillAccums.FindOrAdd(Class.SlotKey), Item, *Spell, Class);
					}
					else
					{
						// Equipped cantrip for an untrained or unavailable skill goes under Other Bonuses.
						const FString Key = FString::Printf(TEXT("Skill:%d"), Class.SlotKey);
						FOtherBonusEntry& Entry = OtherAccums.FindOrAdd(Key);
						if (Entry.Name.IsEmpty())
						{
							const FString* KnownName = AllSkillNames.Find(Class.SlotKey);
							Entry.Name = KnownName && !KnownName->IsEmpty()
								? FText::FromString(*KnownName) : Class.DisplayName;
							Entry.DefaultIconDid = Class.DefaultIconDid;
							Entry.SkillId = Class.SlotKey;
						}
						RecordContribution(Entry.Accum, Item, *Spell, Class);
					}
					break;
				case FAcCantripClassification::ESlotKind::OtherBonus:
				{
					FOtherBonusEntry& Entry = OtherAccums.FindOrAdd(Class.OtherKey);
					if (Entry.Name.IsEmpty())
					{
						Entry.Name = Class.DisplayName;
						Entry.DefaultIconDid = Class.DefaultIconDid;
					}
					RecordContribution(Entry.Accum, Item, *Spell, Class);
					break;
				}
				default:
					break;
				}
			}
		}
	}

	auto AddFixedGroup = [&Report](EAcCantripGroup GroupKind, FName Key, const FText& Title,
		const FFixedCantripSlot* Slots, int32 Count, FCantripAccumulator* Accums)
	{
		FAcCantripGroupEntries Group;
		Group.Group = GroupKind;
		Group.SectionKey = Key;
		Group.Title = Title;
		Group.Rows.Reserve(Count);
		for (int32 Index = 0; Index < Count; ++Index)
		{
			FAcCantripRow Row;
			Row.RowId = Slots[Index].RowId;
			Row.Group = GroupKind;
			Row.Name = FText::FromString(Slots[Index].Name);
			Row.IconDid = Slots[Index].IconDid;
			FinalizeRow(Row, &Accums[Index]);
			Group.Rows.Add(MoveTemp(Row));
		}
		Report.Groups.Add(MoveTemp(Group));
	};

	auto AddSkillGroup = [&Report, &SkillAccums](EAcCantripGroup GroupKind, FName Key, const FText& Title,
		const TArray<FAcCharacterSkillValue>& Skills)
	{
		if (Skills.IsEmpty())
		{
			return;
		}
		FAcCantripGroupEntries Group;
		Group.Group = GroupKind;
		Group.SectionKey = Key;
		Group.Title = Title;
		Group.Rows.Reserve(Skills.Num());
		for (const FAcCharacterSkillValue& Skill : Skills)
		{
			FAcCantripRow Row;
			Row.RowId = 1000 + Skill.Id;
			Row.Group = GroupKind;
			Row.Name = FText::FromString(Skill.Name);
			Row.SkillId = Skill.Id;
			Row.IconDid = DefaultSkillSpellIconDid(Skill.Id);
			FinalizeRow(Row, SkillAccums.Find(Skill.Id));
			Group.Rows.Add(MoveTemp(Row));
		}
		Report.Groups.Add(MoveTemp(Group));
	};

	AddFixedGroup(EAcCantripGroup::Attributes, FName(TEXT("Cantrips.Attributes")),
		LOCTEXT("CantripsGroupAttributes", "Attributes"),
		GAcAttributeCantrips, UE_ARRAY_COUNT(GAcAttributeCantrips), AttributeAccums);

	AddFixedGroup(EAcCantripGroup::ArmorAndWards, FName(TEXT("Cantrips.ArmorAndWards")),
		LOCTEXT("CantripsGroupArmorAndWards", "Armor and Wards"),
		GAcWardCantrips, UE_ARRAY_COUNT(GAcWardCantrips), WardAccums);

	AddSkillGroup(EAcCantripGroup::SpecializedSkills, FName(TEXT("Cantrips.SpecializedSkills")),
		LOCTEXT("CantripsGroupSpecializedSkills", "Specialized Skills"), SpecializedSkills);

	AddSkillGroup(EAcCantripGroup::TrainedSkills, FName(TEXT("Cantrips.TrainedSkills")),
		LOCTEXT("CantripsGroupTrainedSkills", "Trained Skills"), TrainedSkills);

	AddFixedGroup(EAcCantripGroup::EssenceAndVitality, FName(TEXT("Cantrips.EssenceAndVitality")),
		LOCTEXT("CantripsGroupEssenceAndVitality", "Essence and Vitality"),
		GAcEssenceCantrips, UE_ARRAY_COUNT(GAcEssenceCantrips), EssenceAccums);

	if (!SetAccums.IsEmpty())
	{
		TArray<FSetAccum> SortedSets;
		SetAccums.GenerateValueArray(SortedSets);
		Algo::Sort(SortedSets, [](const FSetAccum& Left, const FSetAccum& Right)
		{
			const int32 Compared = Left.Name.ToString().Compare(Right.Name.ToString(), ESearchCase::IgnoreCase);
			return Compared != 0 ? Compared < 0 : Left.SetId < Right.SetId;
		});
		FAcCantripGroupEntries SetsGroup;
		SetsGroup.Group = EAcCantripGroup::Sets;
		SetsGroup.SectionKey = FName(TEXT("Cantrips.Sets"));
		SetsGroup.Title = LOCTEXT("CantripsGroupSets", "Sets");
		for (FSetAccum& SetEntry : SortedSets)
		{
			FAcCantripRow Row;
			Row.RowId = 2000 + SetEntry.SetId;
			Row.Group = EAcCantripGroup::Sets;
			Row.Name = SetEntry.Name;
			Row.bActive = true;
			Row.BestCount = SetEntry.Pieces.Num();
			Row.LevelText = FText::Format(
				LOCTEXT("CantripSetPieces", "{0} {0}|plural(one=piece,other=pieces)"),
				FText::AsNumber(SetEntry.Pieces.Num()));
			if (SetEntry.Pieces.Num() == 1)
			{
				Row.SourceText = FText::FromString(SetEntry.Pieces[0].ItemName);
			}
			else if (SetEntry.Pieces.Num() > 1)
			{
				Row.SourceText = FText::Format(
					LOCTEXT("CantripSetSourceMore", "{0} (+{1} more)"),
					FText::FromString(SetEntry.Pieces[0].ItemName),
					FText::AsNumber(SetEntry.Pieces.Num() - 1));
			}
			Row.Sources = MoveTemp(SetEntry.Pieces);
			SetsGroup.Rows.Add(MoveTemp(Row));
		}
		Report.Groups.Add(MoveTemp(SetsGroup));
	}

	if (!OtherAccums.IsEmpty())
	{
		TArray<FOtherBonusEntry> SortedOther;
		OtherAccums.GenerateValueArray(SortedOther);
		Algo::Sort(SortedOther, [](const FOtherBonusEntry& Left, const FOtherBonusEntry& Right)
		{
			return Left.Name.ToString().Compare(Right.Name.ToString(), ESearchCase::IgnoreCase) < 0;
		});
		FAcCantripGroupEntries OtherGroup;
		OtherGroup.Group = EAcCantripGroup::OtherBonuses;
		OtherGroup.SectionKey = FName(TEXT("Cantrips.OtherBonuses"));
		OtherGroup.Title = LOCTEXT("CantripsGroupOtherBonuses", "Other Bonuses");
		for (int32 Index = 0; Index < SortedOther.Num(); ++Index)
		{
			FOtherBonusEntry& Entry = SortedOther[Index];
			FAcCantripRow Row;
			Row.RowId = 3000 + Index;
			Row.Group = EAcCantripGroup::OtherBonuses;
			Row.Name = Entry.Name;
			Row.IconDid = Entry.DefaultIconDid;
			Row.SkillId = Entry.SkillId;
			FinalizeRow(Row, &Entry.Accum);
			OtherGroup.Rows.Add(MoveTemp(Row));
		}
		Report.Groups.Add(MoveTemp(OtherGroup));
	}

	return Report;
}

#undef LOCTEXT_NAMESPACE
