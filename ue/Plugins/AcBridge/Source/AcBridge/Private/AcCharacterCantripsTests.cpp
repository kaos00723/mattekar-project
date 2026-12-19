// #8746: Cantrips page mapping, aggregation, duplicate counting, and live updates on equip/unequip.

#include "AcCharacterCantrips.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcCharacterSheet.h"
#include "AcCharacterSheetInternal.h"
#include "AcCharacterSheetTestAccess.h"
#include "AcMagicModel.h"
#include "AcUiInventoryModel.h"
#include "AcUiModelTestAccess.h"
#include "Kit/AcUiListRow.h"
#include "Kit/AcUiRichTooltip.h"

#include "Blueprint/WidgetTree.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "UObject/Package.h"

THIRD_PARTY_INCLUDES_START
#include "ac_bridge_protocol.h"
THIRD_PARTY_INCLUDES_END

namespace AcCharacterCantripsTests
{
	FAcMagicSpellValue MakeSpell(int64 SpellId, const TCHAR* Name, int64 Category, bool bHelpful = true,
		int64 IconId = 0x06001389ll, int32 Power = 0, const TCHAR* Description = TEXT(""))
	{
		FAcMagicSpellValue Spell;
		Spell.SpellId = SpellId;
		Spell.Name = Name;
		Spell.Category = Category;
		Spell.bHelpful = bHelpful;
		Spell.IconId = IconId;
		Spell.Power = Power;
		Spell.Description = Description;
		return Spell;
	}

	FAcUiInventoryItem MakeItem(int64 Iid, const TCHAR* Name, bool bWielded)
	{
		FAcUiInventoryItem Item;
		Item.Iid = Iid;
		Item.Name = Name;
		Item.bWielded = bWielded;
		Item.CurrentWieldLocation = bWielded ? 1 : 0;
		Item.UiEffects = 1;
		return Item;
	}

	FAcUiInventoryDetail MakeDetail(int64 Iid, TArray<int64> Spells, int32 SetId = 0)
	{
		FAcUiInventoryDetail Detail;
		Detail.Iid = Iid;
		Detail.PlayerEpoch = 1;
		Detail.State = EAcUiInventoryDetailState::Known;
		Detail.AppraisalState = EAcUiInventoryDetailState::Known;
		Detail.MagicState = static_cast<int32>(AC_ITEM_DETAIL_KNOWN);
		Detail.Spells = MoveTemp(Spells);
		if (SetId > 0)
		{
			Detail.Values.SetNumZeroed(AC_ITEM_DETAIL_VALUE_COUNT);
			Detail.Values[AC_ITEM_DETAIL_VALUE_EQUIPMENT_SET] = SetId;
			Detail.ValuePresentMask = 1 << AC_ITEM_DETAIL_VALUE_EQUIPMENT_SET;
		}
		return Detail;
	}

	void SetInventoryItems(UAcUiInventoryModel& Inventory, uint64 Generation, TArray<FAcUiInventoryItem> Items)
	{
		int32 EquippedCount = 0;
		for (const FAcUiInventoryItem& Item : Items)
		{
			EquippedCount += Item.bWielded ? 1 : 0;
		}
		Inventory.ReplaceSnapshot(true, true, 0u, 1u, 1u, 0x50000001u, Generation,
			100, 1000, 0, 100, 0, 102, 7, Items.Num(), EquippedCount, Items.Num(), MoveTemp(Items));
	}

	const FAcCantripRow* FindRowByName(const FAcCantripReport& Report, EAcCantripGroup Group, const TCHAR* Name)
	{
		for (const FAcCantripGroupEntries& GroupEntries : Report.Groups)
		{
			if (GroupEntries.Group != Group)
			{
				continue;
			}
			for (const FAcCantripRow& Row : GroupEntries.Rows)
			{
				if (Row.Name.ToString() == Name)
				{
					return &Row;
				}
			}
		}
		return nullptr;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcCharacterCantripsClassifyAndAggregateTest,
	"Mattekar.UI.CharacterCantrips.ClassifyAndAggregate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcCharacterCantripsClassifyAndAggregateTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace AcCharacterCantripsTests;
	using namespace AcCharacterSheetTestData;

	// Direct classification checks on spelling quirks, dual categories, Essence/Vitality, Other, and exclusions.
	{
		FAcCantripClassification Out;
		TestTrue(TEXT("Epic Bludgeon Ward matches Bludgeoning Ward"),
			AcCharacterCantrips::ClassifySpell(MakeSpell(4684, TEXT("Epic Bludgeon Ward"), 401), Out) &&
			Out.Kind == FAcCantripClassification::ESlotKind::ArmorOrWard && Out.SlotKey == 1 &&
			Out.Tier == EAcUiLootTier::Epic);

		TestTrue(TEXT("Moderate Creature Magic Aptitude matches Creature Enchantment (skill 31)"),
			AcCharacterCantrips::ClassifySpell(MakeSpell(6092, TEXT("Moderate Creature Magic Aptitude"), 251), Out) &&
			Out.Kind == FAcCantripClassification::ESlotKind::Skill && Out.SlotKey == 31 &&
			Out.Tier == EAcUiLootTier::Moderate);

		TestTrue(TEXT("Item Tinkering alternate category 602 maps to skill 18"),
			AcCharacterCantrips::ClassifySpell(MakeSpell(5100, TEXT("Legendary Item Tinkering Expertise"), 602), Out) &&
			Out.Kind == FAcCantripClassification::ESlotKind::Skill && Out.SlotKey == 18 &&
			Out.Tier == EAcUiLootTier::Legendary);

		TestTrue(TEXT("Missile Defense alternate category 654 maps to skill 7"),
			AcCharacterCantrips::ClassifySpell(MakeSpell(5101, TEXT("Legendary Impregnability"), 654), Out) &&
			Out.Kind == FAcCantripClassification::ESlotKind::Skill && Out.SlotKey == 7 &&
			Out.Tier == EAcUiLootTier::Legendary);

		TestTrue(TEXT("Essence Glutton classifies into Essence slot"),
			AcCharacterCantrips::ClassifySpell(MakeSpell(2545, TEXT("Essence Glutton"), 279, true, 0x06001389ll, 30), Out) &&
			Out.Kind == FAcCantripClassification::ESlotKind::EssenceOrVitality && Out.SlotKey == 0 &&
			Out.LevelLabel.ToString() == TEXT("Glutton"));

		TestTrue(TEXT("Greater Warrior's Vitality classifies into Vitality slot"),
			AcCharacterCantrips::ClassifySpell(MakeSpell(2548, TEXT("Greater Warrior's Vitality"), 273, true, 0x06001389ll, 20), Out) &&
			Out.Kind == FAcCantripClassification::ESlotKind::EssenceOrVitality && Out.SlotKey == 1 &&
			Out.LevelLabel.ToString() == TEXT("Greater"));

		TestTrue(TEXT("Major Blood Thirst classifies into Other Bonuses"),
			AcCharacterCantrips::ClassifySpell(MakeSpell(2580, TEXT("Major Blood Thirst"), 303), Out) &&
			Out.Kind == FAcCantripClassification::ESlotKind::OtherBonus &&
			Out.DisplayName.ToString() == TEXT("Blood Thirst") && Out.Tier == EAcUiLootTier::Major);

		TestFalse(TEXT("harmful Minor Evil Thirst is excluded"),
			AcCharacterCantrips::ClassifySpell(MakeSpell(2599, TEXT("Minor Evil Thirst"), 280, false), Out));

		TestFalse(TEXT("harmful tier-prefixed spell outside category 280 is excluded"),
			AcCharacterCantrips::ClassifySpell(MakeSpell(2600, TEXT("Minor Blight"), 999, false), Out));

		TestFalse(TEXT("non-cantrip quest spell sharing a cantrip category is excluded"),
			AcCharacterCantrips::ClassifySpell(MakeSpell(3100, TEXT("Greater Strength of Earth"), 261), Out));

		TestFalse(TEXT("ordinary VI spell is excluded"),
			AcCharacterCantrips::ClassifySpell(MakeSpell(1001, TEXT("Strength Self VI"), 1), Out));
	}

	// Full aggregation: strongest wins, (2) counts only winning tier, enchantments & backpack items ignored,
	// untrained skill cantrip goes to Other Bonuses, equipment sets aggregated.
	UAcCharacterDomain* Domain = FAcUiModelTestAccess::MakeCharacterDomain();
	FAcUiModelTestAccess::SetCharacter(*Domain->GetModel(), 275, 10000, 500, 4,
		{
			Stat(EAcCharacterStatKind::Primary, 1, TEXT("Strength"), 100, 100),
		},
		{},
		{
			Skill(6, TEXT("Melee Defense"), EAcCharacterAdvancementClass::Specialized, 1, 300, 310),
			Skill(14, TEXT("Arcane Lore"), EAcCharacterAdvancementClass::Trained, 2, 150, 150),
			Skill(16, TEXT("Mana Conversion"), EAcCharacterAdvancementClass::Trained, 3, 180, 190),
			Skill(38, TEXT("Alchemy"), EAcCharacterAdvancementClass::Untrained, 4, 40, 40),
		},
		{}, {});
	UAcMagicModel* Magic = NewObject<UAcMagicModel>(GetTransientPackage());
	FAcUiModelTestAccess::SetMagic(*Magic, {
		MakeSpell(1, TEXT("Legendary Strength"), 261, true, 0x06001389ll, 0, TEXT("Increases Strength by 35.")),
		MakeSpell(2, TEXT("Major Strength"), 261, true, 0x06001389ll, 0, TEXT("Increases Strength by 15.")),
		MakeSpell(3, TEXT("Epic Bludgeon Ward"), 401, true, 0x06001390ll, 0, TEXT("Increases Bludgeoning resistance.")),
		MakeSpell(4, TEXT("Legendary Invulnerability"), 351, true, 0x06001391ll, 0, TEXT("Increases Melee Defense by 35.")),
		MakeSpell(5, TEXT("Epic Arcane Prowess"), 335, true, 0x06001392ll, 0, TEXT("Increases Arcane Lore by 25.")),
		MakeSpell(6, TEXT("Minor Alchemical Prowess"), 333, true, 0x06001393ll, 0, TEXT("Increases Alchemy by 5.")),
		MakeSpell(7, TEXT("Major Blood Thirst"), 303, true, 0x06001394ll, 0, TEXT("Increases weapon damage.")),
		MakeSpell(8, TEXT("Legendary Endurance"), 263, true, 0x06001395ll, 0, TEXT("Increases Endurance by 35.")),
		MakeSpell(9, TEXT("Legendary Focus"), 269, true, 0x06001396ll, 0, TEXT("Increases Focus by 35.")),
		MakeSpell(10, TEXT("Essence Glutton"), 279, true, 0x06001397ll, 30, TEXT("Restores mana.")),
		MakeSpell(11, TEXT("Essence Spike"), 279, true, 0x06001397ll, 10, TEXT("Restores mana.")),
	});

	UAcUiInventoryModel* Inventory = NewObject<UAcUiInventoryModel>(GetTransientPackage());
	SetInventoryItems(*Inventory, 1u, {
		MakeItem(101, TEXT("Amulet of Might"), true),
		MakeItem(102, TEXT("Ring of the Titan"), true),
		MakeItem(103, TEXT("Bracelet of Brawn"), true),
		MakeItem(104, TEXT("Yoroi Breastplate"), true),
		MakeItem(105, TEXT("Wand of Wisdom"), true),
		MakeItem(106, TEXT("Pack Ring of Endurance"), false), // Not wielded: must be ignored.
		MakeItem(107, TEXT("Unappraised Cloak"), true), // No detail yet: counted as unappraised.
	});
	// Item 101 lists Major Strength BEFORE Legendary Strength to prove same-item dedup keeps the strongest spell
	// without double-counting the item; item 102 also gives Legendary Strength -> Legendary (2). Cast enchantment on
	// 101 (Legendary Focus with 0x80000000ll active bit) must be ignored.
	Inventory->SetItemDetail(MakeDetail(101, {2, 1, 9 | 0x80000000ll, 4}, 21)); // Wise set (id 21)
	Inventory->SetItemDetail(MakeDetail(102, {1, 5, 11}, 21));
	Inventory->SetItemDetail(MakeDetail(103, {2, 6, 7}));
	Inventory->SetItemDetail(MakeDetail(104, {3, 10}));
	Inventory->SetItemDetail(MakeDetail(105, {}));
	Inventory->SetItemDetail(MakeDetail(106, {8}));

	const FAcCantripReport Report = AcCharacterCantrips::BuildReport(Domain->GetModel(), Inventory, Magic);
	TestEqual(TEXT("unappraised equipped count tracks cloak"), Report.UnappraisedEquippedCount, 1);

	const FAcCantripRow* Strength = FindRowByName(Report, EAcCantripGroup::Attributes, TEXT("Strength"));
	TestTrue(TEXT("Strength shows Legendary (2) and lists three sources (two at winning tier)"),
		Strength != nullptr && Strength->bActive && Strength->BestCount == 2 &&
		Strength->LevelText.ToString() == TEXT("Legendary (2)") &&
		Strength->SourceText.ToString() == TEXT("Amulet of Might") && Strength->Sources.Num() == 3);

	const FAcCantripRow* Endurance = FindRowByName(Report, EAcCantripGroup::Attributes, TEXT("Endurance"));
	TestTrue(TEXT("Endurance ignores unworn pack item"),
		Endurance != nullptr && !Endurance->bActive && Endurance->LevelText.ToString() == TEXT("-") &&
		Endurance->SourceText.IsEmpty());

	const FAcCantripRow* Focus = FindRowByName(Report, EAcCantripGroup::Attributes, TEXT("Focus"));
	TestTrue(TEXT("Focus ignores cast enchantment on worn item"),
		Focus != nullptr && !Focus->bActive && Focus->LevelText.ToString() == TEXT("-"));

	const FAcCantripRow* Bludgeoning = FindRowByName(Report, EAcCantripGroup::ArmorAndWards, TEXT("Bludgeoning Ward"));
	TestTrue(TEXT("Bludgeoning Ward shows Epic from Yoroi Breastplate"),
		Bludgeoning != nullptr && Bludgeoning->bActive && Bludgeoning->LevelText.ToString() == TEXT("Epic") &&
		Bludgeoning->SourceText.ToString() == TEXT("Yoroi Breastplate"));

	const FAcCantripRow* MeleeD = FindRowByName(Report, EAcCantripGroup::SpecializedSkills, TEXT("Melee Defense"));
	TestTrue(TEXT("Specialized Melee Defense shows Legendary"),
		MeleeD != nullptr && MeleeD->bActive && MeleeD->LevelText.ToString() == TEXT("Legendary"));

	const FAcCantripRow* Arcane = FindRowByName(Report, EAcCantripGroup::TrainedSkills, TEXT("Arcane Lore"));
	TestTrue(TEXT("Trained Arcane Lore shows Epic"),
		Arcane != nullptr && Arcane->bActive && Arcane->LevelText.ToString() == TEXT("Epic"));

	const FAcCantripRow* ManaConv = FindRowByName(Report, EAcCantripGroup::TrainedSkills, TEXT("Mana Conversion"));
	TestTrue(TEXT("Trained skill without cantrip shows -"),
		ManaConv != nullptr && !ManaConv->bActive && ManaConv->LevelText.ToString() == TEXT("-"));

	const FAcCantripRow* Essence = FindRowByName(Report, EAcCantripGroup::EssenceAndVitality, TEXT("Essence"));
	TestTrue(TEXT("Essence picks Glutton over Spike"),
		Essence != nullptr && Essence->bActive && Essence->LevelText.ToString() == TEXT("Glutton") &&
		Essence->SourceText.ToString() == TEXT("Yoroi Breastplate"));

	const FAcCantripRow* WiseSet = FindRowByName(Report, EAcCantripGroup::Sets, TEXT("Wise"));
	TestTrue(TEXT("Equipment set aggregates 2 pieces"),
		WiseSet != nullptr && WiseSet->bActive && WiseSet->LevelText.ToString() == TEXT("2 pieces"));

	const FAcCantripRow* AlchemyOther = FindRowByName(Report, EAcCantripGroup::OtherBonuses, TEXT("Alchemy"));
	TestTrue(TEXT("Untrained skill cantrip appears under Other Bonuses"),
		AlchemyOther != nullptr && AlchemyOther->bActive && AlchemyOther->LevelText.ToString() == TEXT("Minor"));

	const FAcCantripRow* BloodThirst = FindRowByName(Report, EAcCantripGroup::OtherBonuses, TEXT("Blood Thirst"));
	TestTrue(TEXT("Weapon cantrip appears under Other Bonuses"),
		BloodThirst != nullptr && BloodThirst->bActive && BloodThirst->LevelText.ToString() == TEXT("Major"));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcCharacterCantripsWidgetUpdateTest,
	"Mattekar.UI.CharacterCantrips.WidgetUpdatesOnEquipUnequip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcCharacterCantripsWidgetUpdateTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace AcCharacterCantripsTests;
	using namespace AcCharacterSheetTestData;
	using Access = FAcCharacterSheetWidgetTestAccess;

	FHudLayoutTestViewport Viewport;
	const FScopedTestPreferences Preferences;
	UAcCharacterDomain* Domain = FAcUiModelTestAccess::MakeCharacterDomain();
	FillCharacter(*Domain->GetModel());
	UAcUiWindowManager* WindowManager = NewObject<UAcUiWindowManager>();
	UAcCharacterSheetWidget* Sheet = MakeSheet(*this, Viewport, *WindowManager, Domain, Preferences);
	if (Sheet == nullptr)
	{
		return false;
	}
	ON_SCOPE_EXIT { Sheet->RemoveFromParent(); };

	UAcMagicModel* Magic = NewObject<UAcMagicModel>(GetTransientPackage());
	FAcUiModelTestAccess::SetMagic(*Magic, {
		MakeSpell(1, TEXT("Legendary Strength"), 261, true, 0x06001389ll, 0, TEXT("Increases Strength by 35.")),
	});
	UAcUiInventoryModel* Inventory = NewObject<UAcUiInventoryModel>(GetTransientPackage());
	SetInventoryItems(*Inventory, 1u, {
		MakeItem(201, TEXT("First Might Ring"), true),
		MakeItem(202, TEXT("Second Might Ring"), true),
	});
	Inventory->SetItemDetail(MakeDetail(201, {1}));
	Inventory->SetItemDetail(MakeDetail(202, {1}));

	Access::SetCantripsModels(*Sheet, Inventory, Magic);
	Sheet->SetCharacterSheetOpen(true);
	Sheet->SelectTab(EAcCharacterSheetTab::Cantrips);

	UAcUiListRow* StrengthRow = Cast<UAcUiListRow>(Sheet->WidgetTree->FindWidget(TEXT("CharacterCantripRow100")));
	if (!TestNotNull(TEXT("Strength cantrip row exists"), StrengthRow))
	{
		return false;
	}
	TestEqual(TEXT("two items show Legendary (2)"), StrengthRow->GetCellText(2).ToString(), FString(TEXT("Legendary (2)")));
	TestEqual(TEXT("active level uses Positive tone"), StrengthRow->GetCellTone(2), EAcUiTone::Positive);
	TestEqual(TEXT("source item shown"), StrengthRow->GetCellText(3).ToString(), FString(TEXT("First Might Ring")));
	TestEqual(TEXT("source uses Muted tone"), StrengthRow->GetCellTone(3), EAcUiTone::Muted);

	const FString TooltipText = Access::RowTooltip(*Sheet, EAcCharacterSheetRowKind::Cantrip, 100).ToText().ToString();
	TestTrue(TEXT("tooltip names both contributing items"),
		TooltipText.Contains(TEXT("First Might Ring")) && TooltipText.Contains(TEXT("Second Might Ring")));

	// Clicking a cantrip row leaves the footer hidden (read-only).
	StrengthRow->OnPayloadClicked().Broadcast(*StrengthRow, StrengthRow->GetPayload());
	TestFalse(TEXT("clicking a cantrip row does not open the footer"), Access::IsFooterShown(*Sheet));

	// Unequip one item -> drops from Legendary (2) to Legendary, updating source to remaining item.
	SetInventoryItems(*Inventory, 2u, {
		MakeItem(201, TEXT("First Might Ring"), false),
		MakeItem(202, TEXT("Second Might Ring"), true),
	});
	TestEqual(TEXT("unequipping one drops duplicate count"), StrengthRow->GetCellText(2).ToString(), FString(TEXT("Legendary")));
	TestEqual(TEXT("remaining item becomes source"), StrengthRow->GetCellText(3).ToString(), FString(TEXT("Second Might Ring")));

	// Unequip both -> drops to muted "-".
	SetInventoryItems(*Inventory, 3u, {
		MakeItem(201, TEXT("First Might Ring"), false),
		MakeItem(202, TEXT("Second Might Ring"), false),
	});
	TestEqual(TEXT("unequipping both shows -"), StrengthRow->GetCellText(2).ToString(), FString(TEXT("-")));
	TestEqual(TEXT("inactive level uses Muted tone"), StrengthRow->GetCellTone(2), EAcUiTone::Muted);
	TestTrue(TEXT("inactive source is empty"), StrengthRow->GetCellText(3).IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcCharacterCantripsLegacyLastTabMigrationTest,
	"Mattekar.UI.CharacterCantrips.LegacyLastTabMigration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcCharacterCantripsLegacyLastTabMigrationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace AcCharacterSheetTestData;

	if (!TestNotNull(TEXT("user config is loaded"), FScopedTestPreferences::File()))
	{
		return false;
	}
	FHudLayoutTestViewport Viewport;
	const FScopedTestPreferences Preferences;
	UAcCharacterDomain* Domain = FAcUiModelTestAccess::MakeCharacterDomain();
	FillCharacter(*Domain->GetModel());

	// Legacy unversioned LastTab=7 belonged to Luminance before Cantrips was inserted ahead of it;
	// unversioned LastTab=6 stays Information.
	GConfig->SetInt(*Preferences.Section, TEXT("LastTab"), 6, UMattekarPlayerSettings::GetUserConfigFilename());
	UAcCharacterSheetWidget* InfoSheet =
		MakeSheet(*this, Viewport, *NewObject<UAcUiWindowManager>(), Domain, Preferences);
	if (InfoSheet == nullptr)
	{
		return false;
	}
	ON_SCOPE_EXIT { InfoSheet->RemoveFromParent(); };
	TestEqual(TEXT("legacy LastTab=6 stays Information"), InfoSheet->GetActiveTab(),
		EAcCharacterSheetTab::Information);

	GConfig->SetInt(*Preferences.Section, TEXT("LastTab"), 7, UMattekarPlayerSettings::GetUserConfigFilename());
	UAcCharacterSheetWidget* LegacySheet =
		MakeSheet(*this, Viewport, *NewObject<UAcUiWindowManager>(), Domain, Preferences);
	if (LegacySheet == nullptr)
	{
		return false;
	}
	ON_SCOPE_EXIT { LegacySheet->RemoveFromParent(); };
	TestEqual(TEXT("legacy LastTab=7 migrates to Luminance"), LegacySheet->GetActiveTab(),
		EAcCharacterSheetTab::Luminance);

	// Version 2 had Cantrips=6 and Luminance=7 before Information was inserted at 6.
	GConfig->SetInt(*Preferences.Section, TEXT("LastTabVersion"), 2, UMattekarPlayerSettings::GetUserConfigFilename());
	GConfig->SetInt(*Preferences.Section, TEXT("LastTab"), 6, UMattekarPlayerSettings::GetUserConfigFilename());
	UAcCharacterSheetWidget* V2CantripsSheet =
		MakeSheet(*this, Viewport, *NewObject<UAcUiWindowManager>(), Domain, Preferences);
	if (V2CantripsSheet == nullptr)
	{
		return false;
	}
	ON_SCOPE_EXIT { V2CantripsSheet->RemoveFromParent(); };
	TestEqual(TEXT("v2 LastTab=6 migrates to Cantrips"), V2CantripsSheet->GetActiveTab(),
		EAcCharacterSheetTab::Cantrips);

	GConfig->SetInt(*Preferences.Section, TEXT("LastTab"), 7, UMattekarPlayerSettings::GetUserConfigFilename());
	UAcCharacterSheetWidget* V2LuminanceSheet =
		MakeSheet(*this, Viewport, *NewObject<UAcUiWindowManager>(), Domain, Preferences);
	if (V2LuminanceSheet == nullptr)
	{
		return false;
	}
	ON_SCOPE_EXIT { V2LuminanceSheet->RemoveFromParent(); };
	TestEqual(TEXT("v2 LastTab=7 migrates to Luminance"), V2LuminanceSheet->GetActiveTab(),
		EAcCharacterSheetTab::Luminance);

	// Selecting Cantrips writes versioned LastTab=7 so subsequent sessions reopen Cantrips.
	LegacySheet->SelectTab(EAcCharacterSheetTab::Cantrips);
	TestEqual(TEXT("saving Cantrips writes LastTab=7"), Preferences.Read(TEXT("LastTab")), FString(TEXT("7")));
	TestEqual(TEXT("and writes LastTabVersion=3"), Preferences.Read(TEXT("LastTabVersion")), FString(TEXT("3")));

	UAcCharacterSheetWidget* VersionedSheet =
		MakeSheet(*this, Viewport, *NewObject<UAcUiWindowManager>(), Domain, Preferences);
	if (VersionedSheet == nullptr)
	{
		return false;
	}
	ON_SCOPE_EXIT { VersionedSheet->RemoveFromParent(); };
	TestEqual(TEXT("versioned LastTab=7 reopens Cantrips"), VersionedSheet->GetActiveTab(),
		EAcCharacterSheetTab::Cantrips);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
