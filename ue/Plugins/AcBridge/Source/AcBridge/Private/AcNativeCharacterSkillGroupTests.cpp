#include "AcCoreCharacterProjection.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcCore/AcShadowState.h"
#include "AcCharacterDomain.h"
#include "AcCharacterModel.h"
#include "AcNativeCharacterData.h"
#include "AcUiModelTestAccess.h"
#include "Misc/AutomationTest.h"

#include <bit>

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcNativeCharacterSkillGroupTest,
	"Mattekar.UI.OriginalView.CharacterSheet.NativeSkillGroup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// #9101: an untrained skill whose skill-table minimum class is Trained is listed as Unusable Untrained, as retail's,
// and stays Untrained so it can still be trained. A flat bonus or a buff on it does not make it usable; training does.
bool FAcNativeCharacterSkillGroupTest::RunTest(const FString& Parameters)
{
	constexpr uint32 Player = 0x50001234;
	constexpr uint32 Quickness = 3;
	constexpr uint32 Coordination = 4;
	constexpr uint32 AssessCreature = 27;
	constexpr uint32 WarMagic = 34;
	constexpr uint32 AllSkillBonus = 365;
	constexpr uint32 SkillCredits = 24;
	constexpr uint32 SkillSpell = 2001;

	FAcNativeCharacterData Source{};
	Source.PlayerId = Player;
	Source.Qualities.Attributes.WireMask = 0x1FF;
	for (AcCore::FPlayerDescriptionAttribute& Attribute : Source.Qualities.Attributes.Attributes)
	{
		Attribute.InitialLevel = 100;
	}
	Source.Qualities.Properties.Integers.Entries[SkillCredits] = 10;

	FAcCoreCharacterTables Tables{};
	for (AcCore::FQualityFormula& Formula : Tables.Qualities.VitalFormulas)
	{
		Formula.Divisor = 1;
	}
	Tables.Qualities.TrainedExperience = {0, 100, 200};
	AcCore::FSkillFormula& Usable = Tables.Qualities.Skills[AssessCreature];
	Usable.MinimumClass = AC_CHARACTER_CLASS_UNTRAINED;
	Usable.Formula = {0, 1, 1, 3, Coordination, Quickness};
	Usable.TrainingCreditCost = 2;
	AcCore::FSkillFormula& NeedsTraining = Tables.Qualities.Skills[WarMagic];
	NeedsTraining.MinimumClass = AC_CHARACTER_CLASS_TRAINED;
	NeedsTraining.Formula = {0, 1, 1, 3, Coordination, Quickness};
	NeedsTraining.TrainingCreditCost = 6;
	Tables.Spells[SkillSpell].Flags = 0x04u; // helpful

	const auto Project = [&](uint32 Id, FAcCharacterSkillState& OutSkill)
	{
		FAcCharacterSnapshotState Projected{};
		FAcCharacterBuffSplitState Split{};
		if (!TestTrue(TEXT("Native character projection is available"),
			AcProjectNativeCharacter(Source, Tables, 1, 1, Projected, Split, AcCore::RetailClientRules.Vitae)))
		{
			return false;
		}
		const FAcCharacterSkillState* Found = Projected.Skills.FindByPredicate(
			[Id](const FAcCharacterSkillState& Candidate) { return Candidate.Id == Id; });
		if (!TestNotNull(TEXT("The skill is projected"), Found))
		{
			return false;
		}
		OutSkill = *Found;
		return true;
	};

	FAcCharacterSkillState Skill{};
	if (Project(AssessCreature, Skill))
	{
		TestEqual(TEXT("A skill usable untrained is untrained"), Skill.AdvancementClass,
			static_cast<uint32>(AC_CHARACTER_CLASS_UNTRAINED));
		TestFalse(TEXT("and needs no training to use"), Skill.bNeedsTraining);
	}
	if (Project(WarMagic, Skill))
	{
		TestEqual(TEXT("A skill that must be trained first stays untrained"), Skill.AdvancementClass,
			static_cast<uint32>(AC_CHARACTER_CLASS_UNTRAINED));
		TestTrue(TEXT("and is marked as needing training"), Skill.bNeedsTraining);
		TestEqual(TEXT("It keeps its training cost"), Skill.TrainCreditCost, 6u);
		TestTrue(TEXT("and can be trained with the credits on hand"), (Skill.Flags & AC_CHARACTER_RECORD_TRAINABLE) != 0);
		TestEqual(TEXT("Without its attribute part it reads 0"), Skill.EffectiveValue, 0u);
	}

	// A flat bonus to every skill and a buff on War Magic itself raise its value, never its group.
	Source.Qualities.Properties.Integers.Entries[AllSkillBonus] = 5;
	AcCore::FShadowState State{};
	AcCore::FInboundMessage Decoded{};
	uint32 Sequence = 0;
	const uint32 PlayerDescription[] = {0xF7B0, Player, ++Sequence, 0x0013, 0, 1, 0, Player, 0, 0, 0, 0, 0};
	const uint32 SkillBuff[] = {0xF7B0, Player, ++Sequence, 0x02C2, SkillSpell, 0x0123, 1, 0, 0, 0, 0xBFF00000,
		Player, 0, 0, 0, 0, 0x00008010, WarMagic, std::bit_cast<uint32>(10.0f)};
	if (!TestTrue(TEXT("The player description decodes"),
			State.Consume(reinterpret_cast<const uint8*>(PlayerDescription), sizeof(PlayerDescription), Decoded) ==
				AcCore::EInboundDecode::Decoded) ||
		!TestTrue(TEXT("The skill buff decodes"),
			State.Consume(reinterpret_cast<const uint8*>(SkillBuff), sizeof(SkillBuff), Decoded) ==
				AcCore::EInboundDecode::Decoded))
	{
		return false;
	}
	Source.Enchantments = State.GetEnchantmentRegistry();
	if (Project(WarMagic, Skill))
	{
		TestEqual(TEXT("The bonus and the buff count"), Skill.EffectiveValue, 15u);
		TestTrue(TEXT("but it still needs training"), Skill.bNeedsTraining);
	}

	// Training it makes it usable.
	AcCore::FPlayerDescriptionSkill& Record = Source.Qualities.Skills.Entries[WarMagic];
	Record.AdvancementClass = AC_CHARACTER_CLASS_TRAINED;
	Record.WireVersion = 1;
	if (Project(WarMagic, Skill))
	{
		TestEqual(TEXT("A trained skill is trained"), Skill.AdvancementClass,
			static_cast<uint32>(AC_CHARACTER_CLASS_TRAINED));
		TestFalse(TEXT("and usable"), Skill.bNeedsTraining);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcNativeCharacterServerSkillsTest,
	"Mattekar.UI.OriginalView.CharacterSheet.ServerSkills",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// #9039: the character has every skill the session's own table lists, past retail's 54 too, under that table's name,
// words and formula. One without a formula reads 0 and leaves the rest of the sheet standing.
bool FAcNativeCharacterServerSkillsTest::RunTest(const FString& Parameters)
{
	constexpr uint32 Recklessness = 50;
	constexpr uint32 Added = 60;
	constexpr uint32 NoFormula = 61;
	constexpr uint32 Nameless = 6;
	FAcNativeCharacterData Source{};
	Source.PlayerId = 0x50001234;
	Source.Qualities.Attributes.WireMask = 0x1FF;
	for (AcCore::FPlayerDescriptionAttribute& Attribute : Source.Qualities.Attributes.Attributes)
	{
		Attribute.InitialLevel = 90;
	}
	FAcCoreCharacterTables Tables{};
	for (AcCore::FQualityFormula& Formula : Tables.Qualities.VitalFormulas)
	{
		Formula.Divisor = 1;
	}
	AcCore::FSkillFormula Renamed{1, {0, 1, 1, 3, 1, 2}, "Abandon", 4, "The server's own words.", 1};
	Tables.Qualities.Skills[Recklessness] = Renamed;
	Tables.Qualities.Skills[Added] = {1, {0, 1, 0, 2, 4, 0}, "Tracking", 4, "Follows a trail.", 2};
	Tables.Qualities.Skills[NoFormula] = {1, {}, "Luck", 4, "", 2};
	Tables.Qualities.Skills[Nameless] = {1, {0, 1, 0, 2, 4, 0}, "", 4, "", 1};

	FAcCharacterSnapshotState Projected{};
	FAcCharacterBuffSplitState Split{};
	if (!TestTrue(TEXT("The character projects"),
		AcProjectNativeCharacter(Source, Tables, 1, 1, Projected, Split, AcCore::RetailClientRules.Vitae)))
	{
		return false;
	}
	UAcCharacterDomain* Domain = FAcUiModelTestAccess::MakeCharacterDomain();
	FAcUiModelTestAccess::ApplyCharacterSnapshot(*Domain, Projected, Split);
	FAcCharacterSkillValue Skill;
	if (TestTrue(TEXT("A skill past retail's last is there"), Domain->GetModel()->FindSkill(Added, Skill)))
	{
		TestEqual(TEXT("with its name"), Skill.Name, FString(TEXT("Tracking")));
		TestEqual(TEXT("and value"), Skill.EffectiveValue, 45);
		TestEqual(TEXT("listed as untrained"), Skill.GetListedClass(), EAcCharacterAdvancementClass::Untrained);
	}
	if (TestTrue(TEXT("A renamed skill is there"), Domain->GetModel()->FindSkill(Recklessness, Skill)))
	{
		TestEqual(TEXT("under the server's name"), Skill.Name, FString(TEXT("Abandon")));
		TestEqual(TEXT("and words"), Skill.Description, FString(TEXT("The server's own words.")));
		TestEqual(TEXT("with the server's formula"), Skill.GoverningAttribute2, 2);
	}
	if (TestTrue(TEXT("A skill without a formula is there"), Domain->GetModel()->FindSkill(NoFormula, Skill)))
	{
		TestEqual(TEXT("and reads 0"), Skill.EffectiveValue, 0);
	}
	if (TestTrue(TEXT("A skill the table leaves nameless is there"), Domain->GetModel()->FindSkill(Nameless, Skill)))
	{
		TestTrue(TEXT("without retail's name"), Skill.Name.IsEmpty());
	}
	return true;
}

#endif
