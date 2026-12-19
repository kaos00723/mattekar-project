#pragma once

#include "Internationalization/Text.h"

struct FAcUiInventoryDetail;
enum class EAcComparableStat : uint8;

namespace AcItemExamineLines
{
	struct FContext;
}

/** What an item card says about an item before its figures: its kind and subtitle line, and the small facts about
 * its appraisal the card's sections share. */
namespace AcHoverCardFacts
{
	constexpr uint32 ShieldLocation = 0x200000u;
	constexpr uint32 MissileWeaponLocation = 0x400000u;
	constexpr uint32 MissileAmmoLocation = 0x800000u;

	/** Whether the appraisal carries Stat. */
	bool IsStatPresent(const FAcUiInventoryDetail& Detail, EAcComparableStat Stat);
	/** The appraisal's value in Slot, else Fallback. */
	int32 DetailValueOr(const FAcUiInventoryDetail& Detail, int32 Slot, int32 Fallback);
	/** The muted line under the card's name: armor's coverage ("Covers Chest, Upper Arms"), else its kind, material
	 * and workmanship (salvage: kind and average workmanship), joined with ACUI's middle dot. */
	FText ItemSubtitle(const AcItemExamineLines::FContext& Context);
	/** A weapon's damage types for the line under its Damage figure ("Slashing/Piercing/Fire"); empty for none. */
	FText DamageTypeLine(int64 DamageTypeMask);
}
