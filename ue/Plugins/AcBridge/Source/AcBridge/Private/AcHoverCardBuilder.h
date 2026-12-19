#pragma once

#include "Containers/Array.h"
#include "Internationalization/Text.h"
#include "Kit/AcUiItemSlot.h"
#include "Kit/AcUiRichTooltip.h"
#include "Templates/Function.h"

class UTexture2D;
struct FAcMagicEffectValue;
struct FAcMagicSpellValue;

namespace AcItemExamineLines
{
	struct FContext;
}

/**
 * Builds structured FAcUiHoverCardData for items and spells from data the client already holds
 * (inventory items + cached appraisals, magic spellbook/effects). Never adds appraisal or IPC plumbing;
 * empty sections are omitted along with their divider rules.
 */
namespace AcHoverCardBuilder
{
	struct FItemStatus
	{
		bool bHoverAppraised = false;
		bool bRequestPending = false;
		bool bRequestAbandoned = false;
		bool bRequestWaiting = false;
		FText PlaceWarning;
		FText ActionHint;
		FVector2D AvailableRoom = FVector2D::ZeroVector;
	};

	/** Build a rich tooltip carrying a structured item hover card. */
	ACBRIDGE_API FAcUiRichTooltipContent BuildItemCard(const AcItemExamineLines::FContext& Context,
		const FAcUiItemArt& HeadIcon, const FAcUiRichTooltipContent& TradeLines, const FItemStatus& Status,
		TFunctionRef<UTexture2D*(int64 Did, bool bRequired)> ResolveIcon);

	/** Build a rich tooltip carrying a structured spell hover card (no foot). */
	ACBRIDGE_API FAcUiRichTooltipContent BuildSpellCard(const FAcMagicSpellValue& Spell,
		const FAcUiItemArt& HeadIcon, const FText& ExtraNote = FText::GetEmpty(),
		const FVector2D& AvailableRoom = FVector2D::ZeroVector);

	/** Build a spell hover card for an active effect row (uses spell definition when available). */
	ACBRIDGE_API FAcUiRichTooltipContent BuildEffectCard(const FAcMagicEffectValue& Effect,
		const FAcMagicSpellValue* SpellDefinition, const FAcUiItemArt& HeadIcon,
		const FText& RemainingNote = FText::GetEmpty(),
		const FVector2D& AvailableRoom = FVector2D::ZeroVector);

	/** Full school name for the spell card's subtitle ("War Magic", "Creature Enchantment", ...). */
	ACBRIDGE_API FText FullSchoolName(int32 School);

	/** Format a spell's base duration cleanly ("90 minutes", "45 seconds", "1m 30s"). */
	ACBRIDGE_API FText FormatBaseDuration(float DurationSeconds);
}
