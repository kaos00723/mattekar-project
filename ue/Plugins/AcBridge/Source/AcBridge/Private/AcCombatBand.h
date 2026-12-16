#pragma once

#include "HAL/Platform.h"
#include "Internationalization/Text.h"

class UAcBridgeSubsystem;
struct FAcUiCombatBarState;

/**
 * #8553: the attack bar's Recklessness band, shared by the Original View power bar and the Modern attack bar.
 *
 * The client's own truth is retail's: gmPowerbarUI and gmCombatUI draw the band at 10%..90% of the bar while the
 * Recklessness skill is trained or specialized, in melee only. Whether the server counts the skill for missile
 * attacks, and by how much, is its own business (ACE: melee and missile, never on a critical hit), so the Modern bar
 * draws it in missile only behind Interface > Experimental's Show Recklessness on Missile, and shows no numbers.
 */
namespace AcCombatBand
{
	/** The band's edges as a fraction of the bar (retail's 70..637 of its 707 px slider; ACE's 0.1..0.9). */
	constexpr float Low = 0.10f;
	constexpr float High = 0.90f;

	/** AttackConditions bit 2 on a combat hit: the server applied Recklessness to it. */
	constexpr int32 RecklessHitCondition = 2;

	/** A power inside the band, edges included (ACE refuses below 0.1 or above 0.9). */
	bool IsInBand(float Power);

	/**
	 * The character draws the band at all: Recklessness trained or better, or the server profile's own band rule
	 * (a custom-world profile names another skill). Off before the character is known.
	 */
	bool IsSkillShown(const UAcBridgeSubsystem& Subsystem, uint32 PlayerId);

	/** Show Recklessness on Missile, or a capture's session override (ac.UI.RecklessnessOnMissile). */
	bool IsMissileBandOn();

	/** The RECKLESS tag beside the readout: hidden with no band, dim outside it, lit inside it. */
	enum class EChip : uint8
	{
		Hidden,
		Dim,
		Lit,
	};

	/** What the Modern attack bar shows for one combat snapshot. */
	struct FView
	{
		bool bShowBand = false;
		/** The charge fill runs (an attack building, a held request, an automatic attack). */
		bool bShowCharge = false;
		/**
		 * The power the readout states and the tag tests: the asked-for power (the notch), never the live charge, so a
		 * repeat's charge restarting at 0 each swing does not drop the tag out of the band and back (the fill shows it).
		 */
		float ShownPower = 0.0f;
		EChip Chip = EChip::Hidden;
	};

	FView MakeView(const FAcUiCombatBarState& Combat, bool bMelee, bool bSkillShown, bool bMissileBandOn);

	/** The charge stopped building because the attack went out (the meter's release flash). */
	bool IsReleased(const FAcUiCombatBarState& Previous, const FAcUiCombatBarState& Current);

	/** "55% power" in melee, "55% accuracy" in missile. */
	FText Readout(float Power, bool bMelee);
}
