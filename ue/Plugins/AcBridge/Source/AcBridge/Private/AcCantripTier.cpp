#include "AcCantripTier.h"

#include "AcMagicModel.h"
#include "AcUiInventoryModel.h"
#include "ac_bridge_protocol.h"

/** A listed spell with this bit is an enchantment cast on the item, not one of its own (AcMagicModel.cpp). */
static constexpr int64 GAcCantripEnchantmentFlag = 0x80000000ll;

EAcUiLootTier AcCantripTier::FromSpellName(FStringView Name)
{
	struct FPrefix
	{
		const TCHAR* Word;
		EAcUiLootTier Tier;
	};
	static const FPrefix Prefixes[] = {
		{TEXT("Minor "), EAcUiLootTier::Minor},
		{TEXT("Moderate "), EAcUiLootTier::Moderate},
		{TEXT("Major "), EAcUiLootTier::Major},
		{TEXT("Epic "), EAcUiLootTier::Epic},
		{TEXT("Legendary "), EAcUiLootTier::Legendary},
	};
	for (const FPrefix& Prefix : Prefixes)
	{
		// The table's own case: "Minor Strength", never "minor".
		if (Name.StartsWith(Prefix.Word, ESearchCase::CaseSensitive))
		{
			return Prefix.Tier;
		}
	}
	return EAcUiLootTier::Plain;
}

FName AcCantripTier::TitleColorToken(EAcUiLootTier Tier)
{
	switch (Tier)
	{
	case EAcUiLootTier::Minor: return TEXT("loot.minor");
	case EAcUiLootTier::Moderate: return TEXT("loot.moderate");
	case EAcUiLootTier::Major: return TEXT("loot.major");
	case EAcUiLootTier::Epic: return TEXT("loot.epic");
	case EAcUiLootTier::Legendary: return TEXT("loot.legendary");
	default: return NAME_None;
	}
}

bool AcCantripTier::IsContainer(const FAcUiInventoryItem& Item)
{
	return Item.ItemCapacity > 0 || Item.ContainerCapacity > 0;
}

EAcUiLootTier AcCantripTier::Resolve(int64 UiEffects, bool bContainer, const FAcUiInventoryDetail* Detail,
	const UAcMagicModel* Magic)
{
	if (bContainer)
	{
		return EAcUiLootTier::None;
	}
	if (Detail && Detail->MagicState == static_cast<int32>(AC_ITEM_DETAIL_KNOWN))
	{
		EAcUiLootTier Best = EAcUiLootTier::Plain;
		bool bUnnamed = false;
		for (const int64 Listed : Detail->Spells)
		{
			if ((Listed & GAcCantripEnchantmentFlag) != 0)
			{
				continue;
			}
			// The catalog learns an appraised item's spell names a snapshot or so after the appraisal, and the
			// bridge may list a spell before its name has been read (an empty name).
			const FAcMagicSpellValue* Spell = Magic ? Magic->FindSpell(Listed) : nullptr;
			if (!Spell || Spell->Name.IsEmpty())
			{
				bUnnamed = true;
				continue;
			}
			const EAcUiLootTier Tier = FromSpellName(Spell->Name);
			if (static_cast<uint8>(Tier) > static_cast<uint8>(Best))
			{
				Best = Tier;
			}
		}
		// A spell with no name yet may be a higher cantrip: until it has one, any answer short of the top
		// tier would be a guess.
		return bUnnamed && Best != EAcUiLootTier::Legendary ? EAcUiLootTier::Unexamined : Best;
	}
	return (UiEffects & MagicalUiEffect) != 0 ? EAcUiLootTier::Unexamined : EAcUiLootTier::Plain;
}
