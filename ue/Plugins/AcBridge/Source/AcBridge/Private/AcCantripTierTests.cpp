// #8221: Color Items by Cantrip -- an item's tier from its spells' names (AcCantripTier), and the kit item slot's mark
// for it (UAcUiItemSlot::SetLootTier).

#include "AcCantripTier.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcMagicModel.h"
#include "AcUiInventoryModel.h"
#include "AcUiModelTestAccess.h"
#include "AcUiTheme.h"
#include "Kit/AcUiItemSlot.h"
#include "Kit/SAcUiItemSlot.h"
#include "ac_bridge_protocol.h"

#include "Blueprint/WidgetTree.h"
#include "Engine/Texture2D.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "UObject/Package.h"

struct FAcUiItemSlotLootTestAccess
{
	static const FAcUiItemSlotSlatePaint& Paint(const UAcUiItemSlot& ItemSlot) { return ItemSlot.MySlot->GetPaint(); }
};

namespace AcCantripTierTests
{
	FAcMagicSpellValue Spell(int64 SpellId, const TCHAR* Name)
	{
		FAcMagicSpellValue Value;
		Value.SpellId = SpellId;
		Value.Name = Name;
		return Value;
	}

	FAcUiInventoryDetail KnownDetail(TArray<int64> Spells)
	{
		FAcUiInventoryDetail Detail;
		Detail.Iid = 0x80000001;
		Detail.MagicState = static_cast<int32>(AC_ITEM_DETAIL_KNOWN);
		Detail.Spells = MoveTemp(Spells);
		return Detail;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcCantripTierResolveTest,
	"Mattekar.UI.CantripTier.Resolve",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcCantripTierResolveTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace AcCantripTierTests;
	using AcCantripTier::FromSpellName;
	using AcCantripTier::Resolve;
	TestEqual(TEXT("Minor Strength is Minor"), FromSpellName(TEXT("Minor Strength")), EAcUiLootTier::Minor);
	TestEqual(TEXT("Moderate Coordination is Moderate"), FromSpellName(TEXT("Moderate Coordination")), EAcUiLootTier::Moderate);
	TestEqual(TEXT("Major Thew is Major"), FromSpellName(TEXT("Major Thew")), EAcUiLootTier::Major);
	TestEqual(TEXT("Epic Prowess is Epic"), FromSpellName(TEXT("Epic Prowess")), EAcUiLootTier::Epic);
	TestEqual(TEXT("Legendary Willpower is Legendary"), FromSpellName(TEXT("Legendary Willpower")), EAcUiLootTier::Legendary);
	TestEqual(TEXT("an ordinary spell is no cantrip"), FromSpellName(TEXT("Strength Other VI")), EAcUiLootTier::Plain);
	TestEqual(TEXT("a word that only starts like a tier is none"), FromSpellName(TEXT("Majorly Odd")), EAcUiLootTier::Plain);
	TestEqual(TEXT("a lower-case word is none"), FromSpellName(TEXT("minor Strength")), EAcUiLootTier::Plain);

	UAcMagicModel* Magic = NewObject<UAcMagicModel>(GetTransientPackage());
	FAcUiModelTestAccess::SetMagic(*Magic, {Spell(1, TEXT("Minor Strength")), Spell(2, TEXT("Epic Prowess")),
		Spell(3, TEXT("Blood Drinker VI")), Spell(4, TEXT("Legendary Willpower")), Spell(5, TEXT(""))});
	constexpr int64 Magical = AcCantripTier::MagicalUiEffect;
	const FAcUiInventoryDetail Mixed = KnownDetail({3, 1, 2});
	TestEqual(TEXT("the best of an item's cantrips wins"), Resolve(Magical, false, &Mixed, Magic), EAcUiLootTier::Epic);
	// An enchantment cast on the item (the active flag) is not the item's own: a Legendary one does not count.
	const FAcUiInventoryDetail Enchanted = KnownDetail({1, 4 | 0x80000000ll});
	TestEqual(TEXT("an enchantment on the item is not its cantrip"), Resolve(Magical, false, &Enchanted, Magic),
		EAcUiLootTier::Minor);
	const FAcUiInventoryDetail NoCantrip = KnownDetail({3});
	TestEqual(TEXT("an appraised item with no cantrip is plain"), Resolve(Magical, false, &NoCantrip, Magic),
		EAcUiLootTier::Plain);
	const FAcUiInventoryDetail Unnamed = KnownDetail({3, 99});
	TestEqual(TEXT("a spell not named yet keeps it unexamined"), Resolve(Magical, false, &Unnamed, Magic),
		EAcUiLootTier::Unexamined);
	TestEqual(TEXT("as does no spell catalog"), Resolve(Magical, false, &Mixed, nullptr), EAcUiLootTier::Unexamined);
	const FAcUiInventoryDetail NamedAndUnnamed = KnownDetail({2, 99});
	TestEqual(TEXT("a spell waiting for its name may outrank a named cantrip, so it stays unexamined"),
		Resolve(Magical, false, &NamedAndUnnamed, Magic), EAcUiLootTier::Unexamined);
	const FAcUiInventoryDetail NamedAndBlank = KnownDetail({2, 5});
	TestEqual(TEXT("so does a spell the catalog lists with no name read yet"),
		Resolve(Magical, false, &NamedAndBlank, Magic), EAcUiLootTier::Unexamined);
	const FAcUiInventoryDetail LegendaryAndUnnamed = KnownDetail({4, 99});
	TestEqual(TEXT("but nothing outranks a named Legendary"),
		Resolve(Magical, false, &LegendaryAndUnnamed, Magic), EAcUiLootTier::Legendary);
	TestEqual(TEXT("a magical item not appraised is unexamined"), Resolve(Magical, false, nullptr, Magic),
		EAcUiLootTier::Unexamined);
	FAcUiInventoryDetail Pending = Mixed;
	Pending.MagicState = static_cast<int32>(AC_ITEM_DETAIL_UNKNOWN);
	TestEqual(TEXT("so is one whose spells are not read yet"), Resolve(Magical, false, &Pending, Magic),
		EAcUiLootTier::Unexamined);
	TestEqual(TEXT("an item that is not magical is plain"), Resolve(0, false, nullptr, Magic), EAcUiLootTier::Plain);
	TestEqual(TEXT("a container is never marked"), Resolve(Magical, true, &Mixed, Magic), EAcUiLootTier::None);

	TestEqual(TEXT("an Epic name is loot.epic"), AcCantripTier::TitleColorToken(EAcUiLootTier::Epic), FName(TEXT("loot.epic")));
	TestTrue(TEXT("a plain or unexamined name keeps its colour"),
		AcCantripTier::TitleColorToken(EAcUiLootTier::Plain).IsNone() &&
		AcCantripTier::TitleColorToken(EAcUiLootTier::Unexamined).IsNone());
	return true;
}

// The slot's mark: a glow in the tier's loot.* colour, a dashed color.textMuted edge for an unexamined item, nothing
// for a plain one or an empty slot; ClearArt (a pooled slot shown empty) forgets it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcCantripTierSlotTest,
	"Mattekar.UI.Kit.ItemSlot.LootTier",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcCantripTierSlotTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWidgetTree* Tree = NewObject<UWidgetTree>(GetTransientPackage());
	UAcUiItemSlot* ItemSlot = Tree->ConstructWidget<UAcUiItemSlot>(UAcUiItemSlot::StaticClass(), TEXT("KitTestLootSlot"));
	FAcUiItemArt Art;
	Art.Base = NewObject<UTexture2D>(GetTransientPackage());
	ItemSlot->SetArt(Art);
	ItemSlot->TakeWidget();
	ON_SCOPE_EXIT { ItemSlot->ReleaseSlateResources(true); };
	const auto Paint = [ItemSlot]() { return FAcUiItemSlotLootTestAccess::Paint(*ItemSlot); };
	TestTrue(TEXT("an unmarked slot draws no mark"), !Paint().bLootGlow && !Paint().bLootUnexamined);

	ItemSlot->SetLootTier(EAcUiLootTier::Legendary);
	TestTrue(TEXT("a Legendary item glows in loot.legendary"), Paint().bLootGlow && !Paint().bLootUnexamined &&
		Paint().LootColor == AcUiTheme::Get().Get(TEXT("loot.legendary"), false));
	ItemSlot->SetLootTier(EAcUiLootTier::Moderate);
	TestTrue(TEXT("a Moderate one in loot.moderate"), Paint().bLootGlow &&
		Paint().LootColor == AcUiTheme::Get().Get(TEXT("loot.moderate"), false));
	ItemSlot->SetLootTier(EAcUiLootTier::Unexamined);
	TestTrue(TEXT("an unexamined item has a dashed muted edge, no glow"), Paint().bLootUnexamined && !Paint().bLootGlow &&
		Paint().LootColor == AcUiTheme::Get().Get(TEXT("color.textMuted"), false));
	ItemSlot->SetLootTier(EAcUiLootTier::Plain);
	TestTrue(TEXT("a plain item has no mark"), !Paint().bLootGlow && !Paint().bLootUnexamined);

	ItemSlot->SetLootTier(EAcUiLootTier::Epic);
	ItemSlot->ClearArt();
	TestEqual(TEXT("ClearArt forgets the tier"), ItemSlot->GetLootTier(), EAcUiLootTier::None);
	TestTrue(TEXT("and an empty slot draws no mark"), !Paint().bLootGlow && !Paint().bLootUnexamined);
	return true;
}

#endif
