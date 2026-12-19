#pragma once

#include "Containers/Array.h"
#include "Internationalization/Text.h"
#include "Kit/AcUiItemSlot.h"
#include "Kit/AcUiKitTypes.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"
#include "UObject/ObjectPtr.h"

class SBorder;
class SWidget;
class UMaterialInterface;
class UTexture2D;
struct FSlateBrush;

/** One key/value (or standalone) row on a hover card (main figures, properties, requirements, trade). */
struct ACBRIDGE_API FAcUiHoverCardRow
{
	FText Label;
	FText Value;
	EAcUiTone Tone = EAcUiTone::Normal;
	bool bLargeValue = false;
	bool bStandalone = false;
	TObjectPtr<UTexture2D> Icon = nullptr;
	/** A muted line right-aligned under the value (a weapon's damage types, "Slashing/Piercing"); empty for none. */
	FText SubValue;

	bool operator==(const FAcUiHoverCardRow& Other) const
	{
		return Tone == Other.Tone && bLargeValue == Other.bLargeValue && bStandalone == Other.bStandalone &&
			Icon == Other.Icon && Label.EqualTo(Other.Label) && Value.EqualTo(Other.Value) &&
			SubValue.EqualTo(Other.SubValue);
	}
};

/** One framed metric cell (e.g., caster spell damage vs. monsters/players, or a rating tile). */
struct ACBRIDGE_API FAcUiHoverCardCell
{
	FText Value;
	FText Label;
	EAcUiTone ValueTone = EAcUiTone::Normal;

	bool operator==(const FAcUiHoverCardCell& Other) const
	{
		return ValueTone == Other.ValueTone && Value.EqualTo(Other.Value) && Label.EqualTo(Other.Label);
	}
};

/** One protection entry in the 2-column armor protection grid. */
struct ACBRIDGE_API FAcUiHoverCardProtection
{
	TObjectPtr<UTexture2D> Icon = nullptr;
	/** Damage type name for plain-text / accessibility readout (not drawn beside the icon). */
	FText DamageName;
	FText RatingWord;
	EAcUiTone WordTone = EAcUiTone::Normal;
	FText ValueText;
	EAcUiTone ValueTone = EAcUiTone::Normal;

	bool operator==(const FAcUiHoverCardProtection& Other) const
	{
		return Icon == Other.Icon && WordTone == Other.WordTone && ValueTone == Other.ValueTone &&
			DamageName.EqualTo(Other.DamageName) && RatingWord.EqualTo(Other.RatingWord) &&
			ValueText.EqualTo(Other.ValueText);
	}
};

struct FAcUiHoverCardData;

/** One own-spell row inside the Spells section of an item hover card. */
struct ACBRIDGE_API FAcUiHoverCardSpellRow
{
	TObjectPtr<UTexture2D> Icon = nullptr;
	TObjectPtr<UMaterialInterface> IconRim = nullptr;
	FText Name;
	FText RightNote;
	bool bNameMuted = false;
	/** #8750: the spell's own card, shown beside a Shift-held item card; null when the game has no such spell. */
	TSharedPtr<const FAcUiHoverCardData> SpellCard;

	bool operator==(const FAcUiHoverCardSpellRow& Other) const;
};

/** #8750: one enchantment on an item, as the Enchantments side window lists it. */
struct ACBRIDGE_API FAcUiHoverCardEnchantment
{
	FText Name;
	/** A short line of what it does; the spell's description, which the window cuts to two lines. */
	FText EffectLine;

	bool operator==(const FAcUiHoverCardEnchantment& Other) const
	{
		return Name.EqualTo(Other.Name) && EffectLine.EqualTo(Other.EffectLine);
	}
};

/** One body text paragraph (inscription, description, appraisal status or hint). */
struct ACBRIDGE_API FAcUiHoverCardNote
{
	FText Text;
	EAcUiTone Tone = EAcUiTone::Normal;

	bool operator==(const FAcUiHoverCardNote& Other) const
	{
		return Tone == Other.Tone && Text.EqualTo(Other.Text);
	}
};

/**
 * Structured data for a theme-driven hover card (item or spell tooltip). Empty sections are omitted
 * along with their divider rules. Section order: head, trade/status banner, main figures, protections,
 * Ratings, Properties, tags, Spells, Requires, Enchantments, text, foot.
 */
struct ACBRIDGE_API FAcUiHoverCardData
{
	/** Head: icon on a framed plate, bold title (up to 2 lines), muted single-line subtitle. */
	FAcUiItemArt HeadIcon;
	FText Title;
	/** Optional theme colour token for the title (e.g. loot.epic); None uses color.accent. */
	FName TitleColorToken;
	FText Subtitle;

	/** Optional vendor/trade rows shown directly below the head rule. */
	TArray<FAcUiHoverCardRow> TradeRows;

	/** Main figures: optional 2-across framed figure cells (e.g. caster spell damage) and label/value rows. */
	FText FigureCellsTitle;
	TArray<FAcUiHoverCardCell> FigureCells;
	TArray<FAcUiHoverCardRow> MainFigures;

	/** Protections: up to 8 entries laid out in 2 columns of 4 (Slashing..Cold left, Fire..Nether right). */
	TArray<FAcUiHoverCardProtection> Protections;

	/** Ratings: 4-across framed cells (value bold over muted label). */
	TArray<FAcUiHoverCardCell> Ratings;

	/** Properties: concise property/usage rows under the Properties heading. */
	TArray<FAcUiHoverCardRow> Properties;

	/** Tags: wrapped small gold plates (Attuned, Bonded, Imbued, Tinkered: N, Set: ..., etc.). */
	TArray<FText> Tags;

	/** Spells: header with optional right Spellcraft text, spell rows, mana bar and cost/cooldown lines. */
	FText SpellcraftText;
	TArray<FAcUiHoverCardSpellRow> Spells;
	FText SpellsMoreNote;
	bool bHasMana = false;
	int32 CurrentMana = 0;
	int32 MaxMana = 0;
	FText ManaValueText;
	FText ManaCostLine;
	FText ManaWarning;
	FText CooldownLine;

	/** Requires: green when met, red when not met, normal when character data is unavailable. */
	TArray<FAcUiHoverCardRow> Requires;

	/** Enchantments: header with "<n> active" right text and one summary line of active enchantment names. */
	int32 ActiveEnchantmentCount = 0;
	FText EnchantmentsSummary;
	FText EnchantmentsNote;
	EAcUiTone EnchantmentsTone = EAcUiTone::Positive;
	/** #8750: each enchantment the summary names, for the Enchantments side window. */
	TArray<FAcUiHoverCardEnchantment> Enchantments;

	/** Text: description/inscription/status notes, capped to MaxBodyLines (3 with Spells/Protections, else 6). */
	TArray<FAcUiHoverCardNote> BodyNotes;
	int32 MaxBodyLines = 6;

	/** Foot: Value (left) and Burden (right). Omitted on spell cards (bShowFoot = false). */
	bool bShowFoot = false;
	FText ValueText;
	FText BurdenText;

	/** Optional viewport room (layout units): if a single column overflows Y, flow whole sections into columns. */
	FVector2D AvailableRoom = FVector2D::ZeroVector;

	/**
	 * #8750: the item an item card describes (its Iid), 0 on any other card. Only an item card holds with Shift, and a
	 * held card closes once its slot's card describes another item.
	 */
	int64 HeldItemId = 0;

	/** #8750: this is the Enchantments side window (title, count and Enchantments), not a card. */
	bool bEnchantmentsWindow = false;

	bool IsEmpty() const
	{
		return Title.IsEmpty() && Subtitle.IsEmpty() && TradeRows.IsEmpty() && FigureCells.IsEmpty() &&
			MainFigures.IsEmpty() && Protections.IsEmpty() && Ratings.IsEmpty() && Properties.IsEmpty() &&
			Tags.IsEmpty() && Spells.IsEmpty() && !bHasMana && Requires.IsEmpty() &&
			EnchantmentsSummary.IsEmpty() && BodyNotes.IsEmpty() && !bShowFoot;
	}

	bool operator==(const FAcUiHoverCardData& Other) const;
	bool operator!=(const FAcUiHoverCardData& Other) const { return !(*this == Other); }
};

/** #8750: what a held card's pointer rests on: a spell row (Index into FAcUiHoverCardData::Spells), the Enchantments line, or neither. */
enum class EAcUiHoverCardHotKind : uint8
{
	None,
	Spell,
	Enchantments,
};

struct ACBRIDGE_API FAcUiHoverCardHot
{
	EAcUiHoverCardHotKind Kind = EAcUiHoverCardHotKind::None;
	int32 Index = INDEX_NONE;

	bool IsNone() const { return Kind == EAcUiHoverCardHotKind::None; }
	bool operator==(const FAcUiHoverCardHot& Other) const { return Kind == Other.Kind && Index == Other.Index; }
	bool operator!=(const FAcUiHoverCardHot& Other) const { return !(*this == Other); }
};

/**
 * #8750: the parts of a built card that take the hot band, so a held card can find which one the pointer rests on and
 * band it: each spell row (in FAcUiHoverCardData::Spells order) and the Enchantments line. Empty on a card without them.
 */
struct ACBRIDGE_API FAcUiHoverCardHotRows
{
	TArray<TSharedPtr<SBorder>> Spells;
	TSharedPtr<SBorder> Enchantments;

	void Reset()
	{
		Spells.Reset();
		Enchantments.Reset();
	}
	bool IsEmpty() const { return Spells.IsEmpty() && !Enchantments.IsValid(); }
};

namespace AcUiHoverCard
{
	/**
	 * Build the Slate widget tree for Data using the active theme's colours, fonts and layout metrics. OutHotRows, when
	 * given, receives the rows a held card bands (#8750).
	 */
	ACBRIDGE_API TSharedRef<SWidget> BuildWidget(const FAcUiHoverCardData& Data,
		TArray<TSharedPtr<FSlateBrush>>& OutBrushes, FAcUiHoverCardHotRows* OutHotRows = nullptr);

	/** #8750: the hot row under AbsolutePoint (desktop space, as the rows were last painted); None when none is. */
	ACBRIDGE_API FAcUiHoverCardHot FindHotAt(const FAcUiHoverCardHotRows& Rows, const FVector2D& AbsolutePoint);

	/** #8750: band Hot's row in the theme's hoverCard.hotBand and clear every other; None clears them all. */
	ACBRIDGE_API void ShowHotBand(const FAcUiHoverCardHotRows& Rows, const FAcUiHoverCardHot& Hot);

	/** #8750: the band's row, or null (None, or a row the card does not have). */
	ACBRIDGE_API TSharedPtr<SBorder> FindHotRow(const FAcUiHoverCardHotRows& Rows, const FAcUiHoverCardHot& Hot);

	/**
	 * #8750: what a held item card's side window shows for Hot: the spell's card, or the Enchantments window built from
	 * the card's Enchantments; null when there is nothing to show (None, an unknown spell, no enchantments).
	 */
	ACBRIDGE_API TSharedPtr<const FAcUiHoverCardData> MakeSideCard(const FAcUiHoverCardData& ItemCard,
		const FAcUiHoverCardHot& Hot);

	/** Plain-text representation for tooling, automation tests and screen readers. */
	ACBRIDGE_API FText ToText(const FAcUiHoverCardData& Data);

	/** Shorten Text to at most MaxLines wrapped lines at MaxWidth with "..." using Font. */
	ACBRIDGE_API FText ShortenToLines(const FText& Text, int32 MaxLines, float MaxWidth, const FSlateFontInfo& Font);

	/**
	 * Lay a dot-separated line ("A  \u00B7  B  \u00B7  C") out at MaxWidth: pieces fill each line, and a line
	 * breaks only between pieces, where the separator is dropped, so no line starts or ends with a dot.
	 */
	ACBRIDGE_API FText BreakAtSeparators(const FText& Text, float MaxWidth, const FSlateFontInfo& Font);
}
