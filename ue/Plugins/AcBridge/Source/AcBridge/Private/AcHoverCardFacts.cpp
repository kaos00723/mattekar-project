#include "AcHoverCardFacts.h"

#include "AcCharacterModel.h"
#include "AcInventoryHelpers.h"
#include "AcItemExamineLines.h"
#include "AcItemTooltipText.h"
#include "AcPaperDollPortrait.h"
#include "AcUiInventoryModel.h"
#include "ac_bridge_protocol.h"

#define LOCTEXT_NAMESPACE "MattekarHoverCard"

namespace AcHoverCardFacts
{
	bool IsStatPresent(const FAcUiInventoryDetail& Detail, EAcComparableStat Stat)
	{
		const FAcComparableStatDesc* Desc = UAcUiInventoryModel::GetComparableStatDescriptors().FindByPredicate(
			[Stat](const FAcComparableStatDesc& Candidate) { return Candidate.StatId == Stat; });
		return Desc != nullptr && Desc->Present(Detail);
	}

	int32 DetailValueOr(const FAcUiInventoryDetail& Detail, int32 Slot, int32 Fallback)
	{
		return Detail.HasValue(Slot) ? Detail.Values[Slot] : Fallback;
	}

	static FText CoverageSummary(const FAcItemLines& Lines)
	{
		if (!Lines.ClothingPriority.IsSet())
		{
			return FText::GetEmpty();
		}
		struct FCoverageRegion
		{
			uint32 Locations;
			uint32 Layers;
			FText Name;
		};
		static const FCoverageRegion Regions[] = {
			{AcPaperDollPortrait::HeadRegion, 0, LOCTEXT("CovHead", "Head")},
			{AcPaperDollPortrait::ChestRegion, 0x0408u, LOCTEXT("CovChest", "Chest")},
			{AcPaperDollPortrait::AbdomenRegion, 0x0810u, LOCTEXT("CovAbdomen", "Abdomen")},
			{AcPaperDollPortrait::UpperArmsRegion, 0x1020u, LOCTEXT("CovUpperArms", "Upper Arms")},
			{AcPaperDollPortrait::LowerArmsRegion, 0x2040u, LOCTEXT("CovLowerArms", "Lower Arms")},
			{AcPaperDollPortrait::HandsRegion, 0, LOCTEXT("CovHands", "Hands")},
			{AcPaperDollPortrait::UpperLegsRegion, 0x4002u, LOCTEXT("CovUpperLegs", "Upper Legs")},
			{AcPaperDollPortrait::LowerLegsRegion, 0x8004u, LOCTEXT("CovLowerLegs", "Lower Legs")},
			{AcPaperDollPortrait::FeetRegion, 0x10000u, LOCTEXT("CovFeet", "Feet")},
		};
		const uint32 Priority = Lines.ClothingPriority.GetValue();
		TArray<FText> Covered;
		for (const FCoverageRegion& Region : Regions)
		{
			if ((Lines.ValidLocations & Region.Locations) && (!Region.Layers || (Priority & Region.Layers)))
			{
				// "Upper Arms" stays on one line; a long list wraps after a comma.
				Covered.Add(FText::AsCultureInvariant(Region.Name.ToString().Replace(TEXT(" "), TEXT("\u00A0"))));
			}
		}
		return Covered.IsEmpty() ? FText::GetEmpty()
			: FText::Format(LOCTEXT("Covers", "Covers {0}"), FText::Join(LOCTEXT("CovSep", ", "), Covered));
	}

	static FText ItemKindLabel(const FAcUiInventoryItem& Item, const FAcUiInventoryDetail* Detail)
	{
		if (Detail != nullptr)
		{
			const FAcItemLines& Lines = Detail->Extras.Lines;
			if (Lines.Has(AC_ITEM_LINES_SALVAGED))
			{
				return LOCTEXT("KindSalvage", "Salvage");
			}
			if (Lines.Has(AC_ITEM_LINES_EQUIP) && (Lines.ValidLocations & ShieldLocation) != 0u)
			{
				return LOCTEXT("KindShield", "Shield");
			}
			if (IsStatPresent(*Detail, EAcComparableStat::ArmorLevel) && Detail->ArmorLevel > 0)
			{
				return LOCTEXT("KindArmor", "Armor");
			}
			if (IsStatPresent(*Detail, EAcComparableStat::WeaponDamage))
			{
				if (Lines.Has(AC_ITEM_LINES_EQUIP) && (Lines.ValidLocations & MissileWeaponLocation) != 0u)
				{
					return LOCTEXT("KindMissileWeapon", "Missile Weapon");
				}
				if (Lines.Has(AC_ITEM_LINES_EQUIP) && (Lines.ValidLocations & MissileAmmoLocation) != 0u)
				{
					return LOCTEXT("KindAmmo", "Ammunition");
				}
				return LOCTEXT("KindWeapon", "Weapon");
			}
		}
		if ((Item.ItemType & 0x00008000) != 0)
		{
			return LOCTEXT("KindCaster", "Magic Caster");
		}
		if ((Item.ItemType & 0x00000002) != 0)
		{
			return LOCTEXT("KindArmor", "Armor");
		}
		if ((Item.ItemType & 0x00000001) != 0)
		{
			return LOCTEXT("KindMelee", "Melee Weapon");
		}
		if ((Item.ItemType & 0x00000100) != 0)
		{
			return LOCTEXT("KindMissile", "Missile Weapon");
		}
		if ((Item.ItemType & 0x00000004) != 0)
		{
			return LOCTEXT("KindClothing", "Clothing");
		}
		if ((Item.ItemType & 0x00000008) != 0)
		{
			return LOCTEXT("KindJewelry", "Jewelry");
		}
		if ((Item.ItemType & 0x00000020) != 0)
		{
			return LOCTEXT("KindFood", "Food");
		}
		if ((Item.ItemType & 0x00000080) != 0)
		{
			return LOCTEXT("KindMisc", "Miscellaneous");
		}
		if ((Item.ItemType & 0x00000200) != 0)
		{
			return LOCTEXT("KindContainer", "Container");
		}
		if ((Item.ItemType & 0x00000800) != 0)
		{
			return LOCTEXT("KindGem", "Gem");
		}
		if ((Item.ItemType & 0x00001000) != 0)
		{
			return LOCTEXT("KindSpellComponent", "Spell Component");
		}
		if ((Item.ItemType & 0x00002000) != 0)
		{
			return LOCTEXT("KindKey", "Key");
		}
		if ((Item.ItemType & 0x00040000) != 0)
		{
			return LOCTEXT("KindManaStone", "Mana Stone");
		}
		if ((Item.ItemType & 0x00200000) != 0)
		{
			return LOCTEXT("KindScroll", "Scroll");
		}
		if ((Item.ItemType & 0x40000000) != 0)
		{
			return LOCTEXT("KindSalvage", "Salvage");
		}
		return LOCTEXT("KindItem", "Item");
	}

	/** A weapon's damage types for the line under its Damage figure: each word capitalized, joined with "/"
	 * ("Slashing/Piercing/Fire"); empty for none. */
	FText DamageTypeLine(int64 DamageTypeMask)
	{
		TArray<FString> Types;
		for (const FText& Name : AcInventoryHelpers::DamageTypeNames(DamageTypeMask))
		{
			FString Word = Name.ToString();
			Word[0] = FChar::ToUpper(Word[0]);
			Types.Add(MoveTemp(Word));
		}
		return Types.IsEmpty() ? FText::GetEmpty() : FText::FromString(FString::Join(Types, TEXT("/")));
	}

	FText ItemSubtitle(const AcItemExamineLines::FContext& Context)
	{
		const FAcUiInventoryItem& Item = Context.Item;
		const FAcUiInventoryDetail* Detail = Context.Detail;
		if (Detail != nullptr)
		{
			const FText Coverage = CoverageSummary(Detail->Extras.Lines);
			if (!Coverage.IsEmpty())
			{
				return Coverage;
			}
		}
		TArray<FText> Parts;
		// Weapon skill, else item kind.
		bool bNamedSkill = false;
		if (Detail != nullptr && IsStatPresent(*Detail, EAcComparableStat::WeaponDamage) &&
			Context.Character != nullptr && Detail->WeaponSkill > 0)
		{
			FAcCharacterSkillValue Skill;
			if (Context.Character->FindSkill(Detail->WeaponSkill, Skill) && !Skill.Name.IsEmpty())
			{
				Parts.Add(FText::FromString(Skill.Name));
				bNamedSkill = true;
			}
		}
		if (!bNamedSkill)
		{
			Parts.Add(ItemKindLabel(Item, Detail));
		}
		// Salvage names its material in its own name: its line is the kind and the average workmanship.
		const bool bSalvage = (Item.ItemType & 0x40000000) != 0 ||
			(Detail != nullptr && Detail->Extras.Lines.Has(AC_ITEM_LINES_SALVAGED));
		if (Detail != nullptr && !bSalvage)
		{
			const FText Material = AcItemTooltipText::MaterialName(
				DetailValueOr(*Detail, AC_ITEM_DETAIL_VALUE_MATERIAL_TYPE, 0));
			if (!Material.IsEmpty())
			{
				Parts.Add(Material);
			}
		}
		const bool bResidentWorkmanship = (Item.MetadataFlags & AC_INVENTORY_META_MATERIAL_WORKMANSHIP) != 0;
		double Workmanship = 0.0;
		if (bResidentWorkmanship && !FMath::IsNearlyEqual(Item.Workmanship, FMath::RoundToFloat(Item.Workmanship)))
		{
			Workmanship = Item.Workmanship;
		}
		else if (Detail != nullptr && IsStatPresent(*Detail, EAcComparableStat::Workmanship))
		{
			Workmanship = Detail->Workmanship;
		}
		else if (bResidentWorkmanship)
		{
			Workmanship = Item.Workmanship;
		}
		if (Detail != nullptr && Detail->Extras.Lines.Has(AC_ITEM_LINES_SALVAGED) &&
			Detail->Extras.Lines.SalvagedCount > 0 && IsStatPresent(*Detail, EAcComparableStat::Workmanship))
		{
			Workmanship = static_cast<double>(Detail->Workmanship) / static_cast<double>(Detail->Extras.Lines.SalvagedCount);
		}
		const FText WorkText = AcItemTooltipText::Workmanship(Workmanship);
		if (!WorkText.IsEmpty())
		{
			Parts.Add(WorkText);
		}
		if (Item.MaxStackSize > 1)
		{
			Parts.Add(FText::Format(LOCTEXT("SubtitleStack", "Stack {0}/{1}"),
				FText::AsNumber(Item.StackSize), FText::AsNumber(Item.MaxStackSize)));
		}
		// ACUI's separator: two spaces, a middle dot, two spaces. Each piece keeps its words together (no-break spaces),
		// so a long line wraps at a dot, never inside "Nearly flawless (6)".
		TArray<FString> Pieces;
		for (const FText& Part : Parts)
		{
			Pieces.Add(Part.ToString().Replace(TEXT(" "), TEXT("\u00A0")));
		}
		return FText::AsCultureInvariant(FString::Join(Pieces, TEXT("  \u00B7  ")));
	}
}

#undef LOCTEXT_NAMESPACE
