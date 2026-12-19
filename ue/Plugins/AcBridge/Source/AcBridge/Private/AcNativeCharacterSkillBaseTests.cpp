#include "AcCoreCharacterProjection.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcCore/AcShadowState.h"
#include "AcNativeCharacterData.h"
#include "Misc/AutomationTest.h"

#include <bit>

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcNativeCharacterSkillBaseTest,
	"Mattekar.UI.OriginalView.CharacterSheet.NativeSkillBase",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// #8810: a skill's Base is retail's raw skill (InqSkill raw = 1). A gear Coordination buff raises Melee Defense's
// Effective and its helpful side, never its Base, which is what a base-skill wield requirement checks.
bool FAcNativeCharacterSkillBaseTest::RunTest(const FString& Parameters)
{
	constexpr uint32 Player = 0x50001234;
	constexpr uint32 Quickness = 3;
	constexpr uint32 Coordination = 4;
	constexpr uint32 MeleeDefense = 6;
	constexpr uint32 ItemSpell = 2000;
	constexpr uint32 JackOfAllTrades = 326;

	FAcNativeCharacterData Source{};
	Source.PlayerId = Player;
	Source.Qualities.Attributes.WireMask = 0x1FF;
	for (AcCore::FPlayerDescriptionAttribute& Attribute : Source.Qualities.Attributes.Attributes)
	{
		Attribute.InitialLevel = 100;
	}
	Source.Qualities.Attributes.Attributes[Quickness - 1].InitialLevel = 310;
	Source.Qualities.Attributes.Attributes[Coordination - 1].InitialLevel = 290;
	AcCore::FPlayerDescriptionSkill& Record = Source.Qualities.Skills.Entries[MeleeDefense];
	Record.AdvancementClass = AC_CHARACTER_CLASS_TRAINED;
	Record.WireVersion = 1;
	Record.WireInitialLevel = 5;

	FAcCoreCharacterTables Tables{};
	for (AcCore::FQualityFormula& Formula : Tables.Qualities.VitalFormulas)
	{
		Formula.Divisor = 1;
	}
	AcCore::FSkillFormula& Skill = Tables.Qualities.Skills[MeleeDefense];
	Skill.MinimumClass = AC_CHARACTER_CLASS_UNTRAINED;
	Skill.Formula = {0, 1, 1, 3, Coordination, Quickness};
	Tables.Spells[ItemSpell].Flags = 0x04u; // helpful

	AcCore::FShadowState State{};
	AcCore::FInboundMessage Decoded{};
	uint32 Sequence = 0;
	const uint32 PlayerDescription[] = {0xF7B0, Player, ++Sequence, 0x0013, 0, 1, 0, Player, 0, 0, 0, 0, 0};
	if (!TestTrue(TEXT("Player description initializes the enchantment state"),
		State.Consume(reinterpret_cast<const uint8*>(PlayerDescription), sizeof(PlayerDescription), Decoded) ==
			AcCore::EInboundDecode::Decoded))
	{
		return false;
	}
	// An item's Coordination +42 (additive attribute modifier, key 4, indefinite duration).
	const uint32 ItemBuff[] = {0xF7B0, Player, ++Sequence, 0x02C2, ItemSpell, 0x0123, 1, 0, 0, 0, 0xBFF00000,
		Player, 0, 0, 0, 0, 0x00008001, Coordination, std::bit_cast<uint32>(42.0f)};
	if (!TestTrue(TEXT("The item enchantment decodes"),
		State.Consume(reinterpret_cast<const uint8*>(ItemBuff), sizeof(ItemBuff), Decoded) ==
			AcCore::EInboundDecode::Decoded))
	{
		return false;
	}
	Source.Enchantments = State.GetEnchantmentRegistry();

	const auto Project = [&](uint32& OutBase, uint32& OutEffective, FAcCharacterBuffSplitRecordState& OutSplit)
	{
		FAcCharacterSnapshotState Projected{};
		FAcCharacterBuffSplitState Split{};
		if (!TestTrue(TEXT("Native character projection is available"),
			AcProjectNativeCharacter(Source, Tables, 1, Sequence, Projected, Split, AcCore::RetailClientRules.Vitae)))
		{
			return false;
		}
		TestTrue(TEXT("The split is known"), Split.bValid);
		const FAcCharacterSkillState* Projection = Projected.Skills.FindByPredicate(
			[](const FAcCharacterSkillState& Candidate) { return Candidate.Id == MeleeDefense; });
		const FAcCharacterBuffSplitRecordState* Record = Split.Skills.FindByPredicate(
			[](const FAcCharacterBuffSplitRecordState& Candidate) { return Candidate.Id == MeleeDefense; });
		if (!TestNotNull(TEXT("Melee Defense is projected"), Projection) ||
			!TestNotNull(TEXT("Melee Defense has a split"), Record))
		{
			return false;
		}
		OutBase = Projection->BaseValue;
		OutEffective = Projection->EffectiveValue;
		OutSplit = *Record;
		return true;
	};

	uint32 Base = 0;
	uint32 Effective = 0;
	FAcCharacterBuffSplitRecordState Split{};
	if (Project(Base, Effective, Split))
	{
		// (290 + 310) / 3 + 5 = 205; with Coordination 332, (332 + 310) / 3 + 5 = 219.
		TestEqual(TEXT("Base uses the unbuffed attributes"), Base, 205u);
		TestEqual(TEXT("Effective carries the Coordination buff"), Effective, 219u);
		TestEqual(TEXT("The split starts from the base"), Split.NeutralValue, 205);
		TestEqual(TEXT("The helpful side carries the attribute buff"), Split.HelpfulDelta, 14);
		TestEqual(TEXT("Nothing is harmful"), Split.HarmfulDelta, 0);
		TestTrue(TEXT("The split adds up"), Split.bExact);
	}

	// Jack of All Trades is part of the buffed skill only (InqSkill raw = 0), so it shows with the buffs.
	Source.Qualities.Properties.Integers.Entries[JackOfAllTrades] = 1;
	if (Project(Base, Effective, Split))
	{
		TestEqual(TEXT("Jack of All Trades leaves the base alone"), Base, 205u);
		TestEqual(TEXT("Effective adds Jack of All Trades"), Effective, 224u);
		TestEqual(TEXT("The helpful side carries both"), Split.HelpfulDelta, 19);
		TestEqual(TEXT("Still nothing harmful"), Split.HarmfulDelta, 0);
		TestTrue(TEXT("The split still adds up"), Split.bExact);
	}
	return true;
}

#endif
