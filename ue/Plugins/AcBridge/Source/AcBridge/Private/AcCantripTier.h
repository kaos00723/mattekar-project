#pragma once

#include "Containers/StringView.h"
#include "HAL/Platform.h"
#include "Kit/AcUiItemSlot.h"

class UAcMagicModel;
struct FAcUiInventoryDetail;
struct FAcUiInventoryItem;

/**
 * #8221: an item's best cantrip tier, which Interface > Experimental's Color Items by Cantrip shows on its slots and as
 * its tooltip's name. Stateless: the Inventory domain caches the answers and says when they change.
 *
 * A cantrip's tier is only in its spell's name: the spell table has no flag for it, cantrips share their categories
 * with other item spells, and their power overlaps level I and II spells (the 2015 table: 86 Minor, 35 Moderate, 76
 * Major, 79 Epic, 69 Legendary spells). An item's spells are known only from its appraisal; before one, a create
 * message's Magical UI effect says whether it may have any.
 */
namespace AcCantripTier
{
	/** Retail's UI effect bit for a magical item (the client's UI_EFFECT_MAGICAL), in FAcUiInventoryItem::UiEffects. */
	inline constexpr int64 MagicalUiEffect = 0x1;

	/** The tier a spell's name says ("Epic Strength" is Epic), or Plain for a spell that is not a cantrip. */
	EAcUiLootTier FromSpellName(FStringView Name);

	/**
	 * The tier an item shows: None for a container (packs and chests are never marked); the best of its own spells'
	 * tiers once its appraisal has read them (Plain with none), never an enchantment cast on it; before that,
	 * Unexamined for a magical item and Plain for any other. Magic names the spells; while any of its own spells has
	 * no name yet (no Magic, or the catalog not caught up) the item stays Unexamined, since that spell could be a
	 * higher cantrip, unless a named one is already Legendary.
	 */
	EAcUiLootTier Resolve(int64 UiEffects, bool bContainer, const FAcUiInventoryDetail* Detail, const UAcMagicModel* Magic);

	/** The item is a container (a pack, a chest, a corpse), which no tier marks. */
	bool IsContainer(const FAcUiInventoryItem& Item);

	/** The theme colour an item's tooltip name takes for Tier (loot.minor ... loot.legendary); None below Minor. */
	FName TitleColorToken(EAcUiLootTier Tier);
}
