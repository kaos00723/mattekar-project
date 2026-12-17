#include "AcCombatBand.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcAttackPowerMeter.h"
#include "AcSettingsModel.h"
#include "AcUiModel.h"
#include "HAL/IConsoleManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "MattekarPlayerSettings.h"
#include "UObject/Package.h"

// #8553: the band shows in melee for a character with the skill, in missile only with the option; the tag is dim
// outside 10%..90% and lit inside it (edges included), testing the asked-for power, not the charge (a repeat's charge
// restarts at 0 every swing and must not blink the tag); a release is the charge
// stopping because the attack went out.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcCombatBandViewTest, "Mattekar.UI.ActionBar.RecklessnessBand.View",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcCombatBandViewTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using AcCombatBand::EChip;
	TestTrue(TEXT("the low edge is in"), AcCombatBand::IsInBand(0.10f));
	TestTrue(TEXT("the high edge is in"), AcCombatBand::IsInBand(0.90f));
	TestFalse(TEXT("under the band"), AcCombatBand::IsInBand(0.09f));
	TestFalse(TEXT("over the band"), AcCombatBand::IsInBand(0.91f));

	FAcUiCombatBarState Combat;
	Combat.DesiredPower = 0.5f;
	AcCombatBand::FView View = AcCombatBand::MakeView(Combat, true, true, false);
	TestTrue(TEXT("melee shows the band"), View.bShowBand);
	TestTrue(TEXT("a middle power lights the tag"), View.Chip == EChip::Lit);
	TestEqual(TEXT("idle, the readout states the asked-for power"), View.ShownPower, 0.5f);

	Combat.DesiredPower = 1.0f;
	View = AcCombatBand::MakeView(Combat, true, true, false);
	TestTrue(TEXT("full power dims the tag"), View.Chip == EChip::Dim);

	View = AcCombatBand::MakeView(Combat, true, false, false);
	TestFalse(TEXT("without the skill there is no band"), View.bShowBand);
	TestTrue(TEXT("without the skill the tag hides"), View.Chip == EChip::Hidden);

	View = AcCombatBand::MakeView(Combat, false, true, false);
	TestFalse(TEXT("missile has no band by default (retail)"), View.bShowBand);
	TestTrue(TEXT("missile hides the tag by default"), View.Chip == EChip::Hidden);
	View = AcCombatBand::MakeView(Combat, false, true, true);
	TestTrue(TEXT("the option shows the band in missile"), View.bShowBand);

	Combat.DesiredPower = 0.5f;
	Combat.bBuilding = true;
	Combat.bRepeating = true;
	Combat.ChargePower = 0.02f;
	View = AcCombatBand::MakeView(Combat, true, true, false);
	TestTrue(TEXT("building shows the charge"), View.bShowCharge);
	TestEqual(TEXT("a repeat's restarted charge leaves the readout on the asked-for power"), View.ShownPower, 0.5f);
	TestTrue(TEXT("a repeat's restarted charge keeps the tag lit"), View.Chip == EChip::Lit);

	FAcUiCombatBarState Released = Combat;
	Released.bBuilding = false;
	Released.bAttackInProgress = true;
	TestTrue(TEXT("the charge stopping as the attack goes out is a release"),
		AcCombatBand::IsReleased(Combat, Released));
	FAcUiCombatBarState Cancelled = Combat;
	Cancelled.bBuilding = false;
	TestFalse(TEXT("a cancelled charge is no release"), AcCombatBand::IsReleased(Combat, Cancelled));
	TestFalse(TEXT("no charge, no release"), AcCombatBand::IsReleased(Released, Released));

	TestEqual(TEXT("melee readout"), AcCombatBand::Readout(0.554f, true).ToString(), FString(TEXT("55% power")));
	TestEqual(TEXT("missile readout"), AcCombatBand::Readout(0.5f, false).ToString(), FString(TEXT("50% accuracy")));

	TestEqual(TEXT("the flash starts full"), UAcAttackPowerMeter::FlashAlpha(10.0, 10.0), 1.0f);
	TestTrue(TEXT("the flash fades"), UAcAttackPowerMeter::FlashAlpha(10.0, 10.2) < 0.5f);
	TestEqual(TEXT("the flash ends"), UAcAttackPowerMeter::FlashAlpha(10.0, 10.0 + UAcAttackPowerMeter::FlashSeconds),
		0.0f);
	TestEqual(TEXT("no flash"), UAcAttackPowerMeter::FlashAlpha(-1.0, 10.0), 0.0f);
	return true;
}

// #8553: Show Recklessness on Missile is off by default, survives the settings round trip, and a capture's session
// override beats it without saving anything.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcCombatBandMissileOptionTest, "Mattekar.UI.ActionBar.RecklessnessBand.MissileOption",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcCombatBandMissileOptionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UMattekarPlayerSettings* Settings = NewObject<UMattekarPlayerSettings>(GetTransientPackage());
	// A new object copies the class defaults, which hold this machine's MattekarUser.ini (#8566): start from the
	// shipped defaults, with the option on first so the reset is what turns it off.
	Settings->SetRecklessnessOnMissile(true);
	Settings->ResetPlayerFacingDefaults();
	TestFalse(TEXT("off by default"), Settings->GetRecklessnessOnMissile());
	FMattekarLocalSettingsValues Values = FMattekarLocalSettingsValues::FromSettings(*Settings);
	TestFalse(TEXT("the draft starts off"), Values.bRecklessnessOnMissile);
	const FMattekarLocalSettingsValues Before = Values;
	Values.bRecklessnessOnMissile = true;
	TestFalse(TEXT("the change makes the draft differ"), Values.Equals(Before));
	Values.ApplyTo(*Settings);
	TestTrue(TEXT("applied"), Settings->GetRecklessnessOnMissile());
	TestTrue(TEXT("read back"), FMattekarLocalSettingsValues::FromSettings(*Settings).bRecklessnessOnMissile);

	IConsoleVariable* Override = IConsoleManager::Get().FindConsoleVariable(TEXT("ac.UI.RecklessnessOnMissile"));
	if (!TestNotNull(TEXT("the session override"), Override))
	{
		return false;
	}
	const int32 Saved = Override->GetInt();
	ON_SCOPE_EXIT { Override->Set(Saved, ECVF_SetByCode); };
	Override->Set(1, ECVF_SetByCode);
	TestTrue(TEXT("the override turns it on"), AcCombatBand::IsMissileBandOn());
	Override->Set(0, ECVF_SetByCode);
	TestFalse(TEXT("the override turns it off"), AcCombatBand::IsMissileBandOn());
	return true;
}

#endif
