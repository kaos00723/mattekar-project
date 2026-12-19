#pragma once

#include "Containers/Array.h"
#include "Containers/StringView.h"
#include "Containers/UnrealString.h"
#include "HAL/Platform.h"
#include "Internationalization/Text.h"
#include "Kit/AcUiItemSlot.h"

class UAcCharacterModel;
class UAcMagicModel;
class UAcUiInventoryModel;
struct FAcMagicSpellValue;

/** The Cantrips page's grouped sections, in display order. */
enum class EAcCantripGroup : uint8
{
	Attributes = 0,
	ArmorAndWards = 1,
	SpecializedSkills = 2,
	TrainedSkills = 3,
	EssenceAndVitality = 4,
	Sets = 5,
	OtherBonuses = 6,
};

/** One equipped item contributing to a cantrip or set row (ordered strongest first for the tooltip). */
struct FAcCantripSourceEntry
{
	int64 ItemIid = 0;
	FString ItemName;
	FString SpellName;
	FText LevelLabel;
	int32 Rank = 0;
};

/** One row on the Character window's Cantrips page. */
struct FAcCantripRow
{
	int32 RowId = 0;
	EAcCantripGroup Group = EAcCantripGroup::Attributes;
	FText Name;
	uint32 IconDid = 0u;
	int32 SkillId = 0;
	EAcUiLootTier Tier = EAcUiLootTier::Plain;
	bool bActive = false;
	int32 BestCount = 0;
	FText LevelText;
	FText SourceText;
	FString ActiveSpellName;
	FString ActiveSpellDescription;
	TArray<FAcCantripSourceEntry> Sources;
};

/** One heading and its rows on the Cantrips page. */
struct FAcCantripGroupEntries
{
	EAcCantripGroup Group = EAcCantripGroup::Attributes;
	FName SectionKey;
	FText Title;
	TArray<FAcCantripRow> Rows;
};

/** Complete snapshot of equipped item cantrips, sets, and other bonuses for the Cantrips page. */
struct FAcCantripReport
{
	TArray<FAcCantripGroupEntries> Groups;
	int32 UnappraisedEquippedCount = 0;

	const FAcCantripRow* FindRow(int32 RowId) const;
};

/** How one spell from an equipped item classifies into a Cantrips page slot. */
struct FAcCantripClassification
{
	enum class ESlotKind : uint8
	{
		None = 0,
		Attribute,
		ArmorOrWard,
		Skill,
		EssenceOrVitality,
		OtherBonus,
	};

	ESlotKind Kind = ESlotKind::None;
	/** Attribute index (0..5), Armor/Ward index (0..7), SkillId, or Essence/Vitality index (0..4). */
	int32 SlotKey = 0;
	/** Canonical key and display name when Kind == OtherBonus. */
	FString OtherKey;
	FText DisplayName;
	EAcUiLootTier Tier = EAcUiLootTier::Plain;
	/** Comparable strength within the slot (higher wins). */
	int32 Rank = 0;
	FText LevelLabel;
	uint32 DefaultIconDid = 0u;
};

/**
 * #8746: maps item cantrip spells on wielded and worn items to the Character window's Cantrips page slots,
 * taking the strongest tier per slot, counting duplicate items at that tier, and naming the source item.
 */
namespace AcCharacterCantrips
{
	/** Display label for a cantrip tier ("Minor" .. "Legendary"), or empty below Minor. */
	FText TierLabel(EAcUiLootTier Tier);

	/** Formats an active level label with "(N)" when Count > 1, or "-" when Label is empty. */
	FText FormatLevel(const FText& Label, int32 Count);

	/** Classify one item spell into its Cantrips slot and strength; false when the spell is not a cantrip/bonus. */
	bool ClassifySpell(const FAcMagicSpellValue& Spell, FAcCantripClassification& OutClassification);

	/** Default cantrip spell icon DID for a retail skill id (0 when the skill has no entry). */
	uint32 DefaultSkillSpellIconDid(int32 SkillId);

	/** Build the full grouped Cantrips report from the character, inventory, and magic models. */
	FAcCantripReport BuildReport(const UAcCharacterModel* Character, const UAcUiInventoryModel* Inventory,
		const UAcMagicModel* Magic);
}
