// character_buff_split_policy_test.cpp -- the v107 buff-split rules (#1926) and the v107
// item-detail packers (#1915).
#include "character_buff_split_policy.h"
#include "item_detail_extras.h"

int main() {
    // Each side keeps only its own enchantments; neutral keeps none. A skill's attribute
    // enchantments split the same way, since its base is the raw skill (#8810).
    if (AcBuffSplit_KeepNode(AC_BUFF_SPLIT_PASS_NEUTRAL, true)) return 1;
    if (AcBuffSplit_KeepNode(AC_BUFF_SPLIT_PASS_NEUTRAL, false)) return 2;
    if (!AcBuffSplit_KeepNode(AC_BUFF_SPLIT_PASS_HELPFUL, true)) return 3;
    if (AcBuffSplit_KeepNode(AC_BUFF_SPLIT_PASS_HELPFUL, false)) return 4;
    if (!AcBuffSplit_KeepNode(AC_BUFF_SPLIT_PASS_HARMFUL, false)) return 5;
    if (AcBuffSplit_KeepNode(AC_BUFF_SPLIT_PASS_HARMFUL, true)) return 6;

    // Vitae is harmful only.
    if (AcBuffSplit_KeepVitae(AC_BUFF_SPLIT_PASS_NEUTRAL) || AcBuffSplit_KeepVitae(AC_BUFF_SPLIT_PASS_HELPFUL) ||
        !AcBuffSplit_KeepVitae(AC_BUFF_SPLIT_PASS_HARMFUL)) return 11;

    // The live sample: Strength 100 with Strength Other VI (+35) and Weakness Self VI (-35).
    AcCharacterBuffSplitRecord record{};
    AcBuffSplit_FillRecord(1u, 100u, 100u, 135u, 65u, &record);
    if (record.id != 1u || record.neutral_value != 100 || record.helpful_delta != 35 ||
        record.harmful_delta != -35) return 12;
    if (record.flags != (AC_CHARACTER_BUFF_SPLIT_RECORD_VALID | AC_CHARACTER_BUFF_SPLIT_RECORD_EXACT)) return 13;

    // The sides interact (a floor or a multiplier): the deltas stand, EXACT does not.
    AcBuffSplit_FillRecord(44u, 12u, 20u, 30u, 10u, &record);
    if (record.helpful_delta != 10 || record.harmful_delta != -10) return 14;
    if (record.flags & AC_CHARACTER_BUFF_SPLIT_RECORD_EXACT) return 15;

    // No enchantment and no vitae: nothing to split, and the record is exact.
    AcBuffSplit_FillUnenchanted(6u, 42u, &record);
    if (record.neutral_value != 42 || record.helpful_delta != 0 || record.harmful_delta != 0 ||
        !(record.flags & AC_CHARACTER_BUFF_SPLIT_RECORD_EXACT)) return 16;

    // A skill starts from its raw base (#8810): Melee Defense 200 raw, a Coordination item buff
    // adds 14, Jack of All Trades adds 5 (in every non-raw pass), a harmful spell takes 10.
    AcBuffSplit_FillSkillRecord(6u, 209u, 200u, 205u, 219u, 195u, &record);
    if (record.neutral_value != 200 || record.helpful_delta != 19 || record.harmful_delta != -10 ||
        !(record.flags & AC_CHARACTER_BUFF_SPLIT_RECORD_EXACT)) return 18;
    // An unenchanted skill with Jack of All Trades: the +5 still shows as helpful.
    AcBuffSplit_FillSkillRecord(6u, 205u, 200u, 205u, 205u, 205u, &record);
    if (record.neutral_value != 200 || record.helpful_delta != 5 || record.harmful_delta != 0 ||
        !(record.flags & AC_CHARACTER_BUFF_SPLIT_RECORD_EXACT)) return 19;

    // A delta saturates rather than wrapping.
    if (AcBuffSplit_Delta(0xFFFFFFFFu, 0u) != INT32_MAX) return 17;

    // Item detail: requirement words, retail's mana rounding, clamps.
    if (AcItemDetail_PackRequirement(7, 44) != (7u | (44u << 8))) return 30;
    int32_t seconds = 0;
    if (!AcItemDetail_ManaRateSeconds(-1.0 / 12.0, &seconds) || seconds != 12) return 31;
    // |1 / rate| = 2.5 -> 2.5 + 0.5 = 3.0 -> 3 (half rounds up, as retail's +0.5 then _ftol).
    if (!AcItemDetail_ManaRateSeconds(-0.4, &seconds) || seconds != 3) return 32;
    // 2.4 + 0.5 = 2.9 -> 2 (truncation).
    if (!AcItemDetail_ManaRateSeconds(-1.0 / 2.4, &seconds) || seconds != 2) return 33;
    if (AcItemDetail_ManaRateSeconds(0.0, &seconds)) return 34;
    if (AcItemDetail_ClampRating(40000) != INT16_MAX || AcItemDetail_ClampRating(-3) != -3) return 35;
    if (AcItemDetail_ClampLevel(-1) != 0 || AcItemDetail_ClampLevel(70000) != UINT16_MAX) return 36;
    if (AcItemDetail_PackSignedByte(-2, AC_ITEM_DETAIL_ITEM_BONDED_SHIFT) != (0xFEu << 16)) return 37;
    if (!AcItemDetail_IsUnenchantable(9999) || AcItemDetail_IsUnenchantable(9998)) return 38;
    return 0;
}
