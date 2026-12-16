#include "AcCombatBand.h"

#include "AcBridgeSubsystem.h"
#include "AcCharacterDomain.h"
#include "AcCharacterModel.h"
#include "AcCombatPanelRetailLayout.h"
#include "AcCore/AcClientRuleProfile.h"
#include "AcLobbyDomain.h"
#include "AcMessageShadowDomain.h"
#include "AcUiModel.h"
#include "HAL/IConsoleManager.h"
#include "MattekarPlayerSettings.h"

/** #8553: a capture's override of Show Recklessness on Missile, never saved: -1 the player's setting, 0 off, 1 on. */
static TAutoConsoleVariable<int32> CVarAcUiRecklessnessOnMissile(TEXT("ac.UI.RecklessnessOnMissile"), -1,
	TEXT("Show Recklessness on Missile for this session: -1 the player's setting (default), 0 off, 1 on. Not saved."));

bool AcCombatBand::IsInBand(float Power)
{
	return Power >= Low && Power <= High;
}

bool AcCombatBand::IsSkillShown(const UAcBridgeSubsystem& Subsystem, uint32 PlayerId)
{
	const UAcLobbyDomain* Lobby = Subsystem.GetDomain<UAcLobbyDomain>();
	const AcCore::FClientRuleProfile& Rules = Lobby ? Lobby->GetNativeClientRules() : AcCore::RetailClientRules;
	if (Rules.CombatBand.SkillId != AcCore::RetailClientRules.CombatBand.SkillId ||
		Rules.CombatBand.MinimumAdvancementClass != AcCore::RetailClientRules.CombatBand.MinimumAdvancementClass)
	{
		// The character model normalizes wire advancement classes to the retail range.
		const UAcMessageShadowDomain* Shadow = Subsystem.GetDomain<UAcMessageShadowDomain>();
		const AcCore::FPlayerDescriptionQualities* Qualities = Shadow ? Shadow->FindPlayerQualities(PlayerId) : nullptr;
		return Qualities && Rules.CombatBand.IsVisible(*Qualities);
	}
	const UAcCharacterDomain* Character = Subsystem.GetDomain<UAcCharacterDomain>();
	const UAcCharacterModel* Model = Character ? Character->GetModel() : nullptr;
	FAcCharacterSkillValue Skill;
	return Model && Model->FindSkill(AcCombatPanelRetail::RecklessnessSkill, Skill) &&
		Skill.AdvancementClass >= EAcCharacterAdvancementClass::Trained;
}

bool AcCombatBand::IsMissileBandOn()
{
	if (const int32 Override = CVarAcUiRecklessnessOnMissile.GetValueOnGameThread(); Override >= 0)
	{
		return Override != 0;
	}
	const UMattekarPlayerSettings* Settings = UMattekarPlayerSettings::Get();
	return Settings && Settings->GetRecklessnessOnMissile();
}

AcCombatBand::FView AcCombatBand::MakeView(const FAcUiCombatBarState& Combat, bool bMelee, bool bSkillShown,
	bool bMissileBandOn)
{
	FView View;
	View.bShowBand = bSkillShown && (bMelee || bMissileBandOn);
	View.bShowCharge = Combat.bBuilding || Combat.bRequestHeld || Combat.bAutomatic;
	View.ShownPower = FMath::Clamp(Combat.DesiredPower, 0.0f, 1.0f);
	if (View.bShowBand)
	{
		View.Chip = IsInBand(View.ShownPower) ? EChip::Lit : EChip::Dim;
	}
	return View;
}

bool AcCombatBand::IsReleased(const FAcUiCombatBarState& Previous, const FAcUiCombatBarState& Current)
{
	return Previous.bBuilding && !Current.bBuilding && (Current.bAttackInProgress || Current.bServerPending);
}

FText AcCombatBand::Readout(float Power, bool bMelee)
{
	const int32 Percent = FMath::RoundToInt(FMath::Clamp(Power, 0.0f, 1.0f) * 100.0f);
	return bMelee
		? FText::Format(NSLOCTEXT("MattekarActionBar", "PowerReadout", "{0}% power"), FText::AsNumber(Percent))
		: FText::Format(NSLOCTEXT("MattekarActionBar", "AccuracyReadout", "{0}% accuracy"), FText::AsNumber(Percent));
}
