#include "AcCharacterSheetTestAccess.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcCharacterModel.h"
#include "AcUiModelTestAccess.h"

#include "Misc/AutomationTest.h"

// #8679: a raise the game couldn't confirm paused raising for good. The pause ended only when the XP balance
// dropped by exactly the raise's cost, which XP earned meanwhile (or a Decal plugin's raise) never lets happen,
// and nothing else ended it. It now ends when the target's own values show the raise, or after a bounded wait.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcCharacterOperationQuarantineTest,
	"Mattekar.UI.CharacterSheet.RaisePauseEnds",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

static const TCHAR* const GPausedText = TEXT("Raising is paused until the game confirms what happened.");

// The character with Stamina (vital 3) at Base, InvestedXp in it, and AvailableXp to spend: a new snapshot.
static void SetStamina(UAcCharacterModel& Model, int32 Base, int64 InvestedXp, int64 AvailableXp)
{
	using namespace AcCharacterSheetTestData;
	FAcCharacterStatValue Stamina = Stat(EAcCharacterStatKind::Vital, 3, TEXT("Stamina"), Base, Base, Base);
	Stamina.InvestedXp = InvestedXp;
	TArray<int64> Thresholds;
	for (int32 Level = 0; Level <= 11; ++Level)
	{
		Thresholds.Add(Level * 50);
	}
	FAcUiModelTestAccess::SetCharacter(Model, 10, 600, AvailableXp, 6,
		{Stat(EAcCharacterStatKind::Primary, 1, TEXT("Strength"), 100, 100)},
		{Stat(EAcCharacterStatKind::Vital, 1, TEXT("Health"), 100, 100, 100), Stamina},
		{}, {}, Thresholds);
}

// The character with one skill (Alchemy, 34) in Class with InvestedXp in it: a new snapshot.
static void SetAlchemy(UAcCharacterModel& Model, EAcCharacterAdvancementClass Class, int64 InvestedXp)
{
	using namespace AcCharacterSheetTestData;
	FAcCharacterSkillValue Alchemy = Skill(34, TEXT("Alchemy"), Class, 1, 40, 40);
	Alchemy.InvestedXp = InvestedXp;
	FAcUiModelTestAccess::SetCharacter(Model, 10, 600, 300, 6,
		{Stat(EAcCharacterStatKind::Primary, 1, TEXT("Strength"), 100, 100)},
		{Stat(EAcCharacterStatKind::Vital, 1, TEXT("Health"), 100, 100, 100)}, {Alchemy}, {}, {0, 50, 100});
}

bool FAcCharacterOperationQuarantineTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UAcCharacterDomain* Domain = FAcUiModelTestAccess::MakeCharacterDomain();
	UAcCharacterModel& Model = *Domain->GetModel();
	const auto RaiseReason = [&Model]()
	{
		FString Reason;
		Model.CanRequestRaise1(EAcCharacterAdvancementTarget::Vital, 3, Reason);
		return Reason;
	};
	const auto PauseStaminaRaise = [&]()
	{
		const uint32 Operation = FAcUiModelTestAccess::BeginCharacterRaise(*Domain, EAcCharacterAdvancementTarget::Vital, 3);
		FAcUiModelTestAccess::AnswerCharacterRaise(*Domain, Operation, 3, AC_CHARACTER_TERMINAL_INDETERMINATE,
			AC_CHARACTER_ERROR_TIMEOUT);
	};

	// The raise landed (Stamina +1, its cost invested), but XP earned meanwhile left the balance off by 75.
	SetStamina(Model, 150, 5000, 250);
	PauseStaminaRaise();
	TestTrue(TEXT("an unconfirmed raise pauses raising"), Model.IsAdvancementQuarantined());
	TestEqual(TEXT("and +1 says why"), RaiseReason(), FString(GPausedText));
	SetStamina(Model, 151, 5120, 250 - 120 + 75);
	FAcUiModelTestAccess::ReconcileCharacterOperation(*Domain);
	TestFalse(TEXT("the raised Stamina ends the pause though the balance moved"), Model.IsAdvancementQuarantined());
	TestNotEqual(TEXT("and +1 no longer says it is paused"), RaiseReason(), FString(GPausedText));
	TestEqual(TEXT("the raise counts as done"), Model.GetOperationStatus(), EAcCharacterOperationStatus::Succeeded);

	// #9040: a custom server took its own price for the raise, not the DAT's.
	PauseStaminaRaise();
	SetStamina(Model, 152, 5121, 205);
	FAcUiModelTestAccess::ReconcileCharacterOperation(*Domain);
	TestFalse(TEXT("a raise at the server's own price ends the pause"), Model.IsAdvancementQuarantined());

	// Endurance rose and took Stamina with it: that is not the paused raise.
	PauseStaminaRaise();
	SetStamina(Model, 153, 5121, 205);
	FAcUiModelTestAccess::ReconcileCharacterOperation(*Domain);
	TestTrue(TEXT("a value risen without investment keeps the pause"), Model.IsAdvancementQuarantined());

	// The server's values never show the raise: the pause holds for its bounded wait, then ends.
	PauseStaminaRaise();
	SetStamina(Model, 153, 5121, 300);
	FAcUiModelTestAccess::ReconcileCharacterOperation(*Domain);
	FAcUiModelTestAccess::TickCharacterQuarantine(*Domain);
	TestTrue(TEXT("unchanged Stamina keeps raising paused for now"), Model.IsAdvancementQuarantined());
	TestEqual(TEXT("and +1 still says why"), RaiseReason(), FString(GPausedText));
	FAcUiModelTestAccess::TickPastCharacterQuarantine(*Domain);
	TestFalse(TEXT("the bounded wait ends the pause"), Model.IsAdvancementQuarantined());
	TestNotEqual(TEXT("so +1 no longer says it is paused"), RaiseReason(), FString(GPausedText));
	TestEqual(TEXT("quietly"), Model.GetOperationStatus(), EAcCharacterOperationStatus::Idle);

	// #9040: a custom server trained the skill with XP already in it.
	SetAlchemy(Model, EAcCharacterAdvancementClass::Untrained, 0);
	const uint32 Train =
		FAcUiModelTestAccess::BeginCharacterRaise(*Domain, EAcCharacterAdvancementTarget::Skill, 34, true);
	FAcUiModelTestAccess::AnswerCharacterRaise(*Domain, Train, 34, AC_CHARACTER_TERMINAL_INDETERMINATE,
		AC_CHARACTER_ERROR_TIMEOUT);
	SetAlchemy(Model, EAcCharacterAdvancementClass::Untrained, 0);
	FAcUiModelTestAccess::ReconcileCharacterOperation(*Domain);
	TestTrue(TEXT("a skill still untrained keeps the pause"), Model.IsAdvancementQuarantined());
	SetAlchemy(Model, EAcCharacterAdvancementClass::Trained, 526);
	FAcUiModelTestAccess::ReconcileCharacterOperation(*Domain);
	TestFalse(TEXT("a skill trained with XP in it ends the pause"), Model.IsAdvancementQuarantined());
	return true;
}

#endif
