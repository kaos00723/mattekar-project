#include "AcHoverCardPin.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcHoverCardBuilder.h"
#include "AcItemExamineLines.h"
#include "AcMagicModel.h"
#include "AcUiInventoryModel.h"
#include "AcUiPresentation.h"
#include "AcUiTheme.h"
#include "Kit/AcUiHoverCard.h"
#include "Kit/AcUiRichTooltip.h"
#include "ac_bridge_protocol.h"

#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

using AcHoverCardPin::EOutcome;

static FAcUiHoverCardHot SpellHot(int32 Index)
{
	return {EAcUiHoverCardHotKind::Spell, Index};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcHoverCardPinStateTest,
	"Mattekar.UI.HoverCard.Pin.HoldAndRelease",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcHoverCardPinStateTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	AcHoverCardPin::FState State;
	AcHoverCardPin::FInput Input;

	// No Shift: an item card is an ordinary hover.
	Input.bItemCardShown = true;
	TestTrue(TEXT("no Shift, no hold"), AcHoverCardPin::Step(State, Input) == EOutcome::None);
	TestFalse(TEXT("not held"), State.bHeld);

	// Shift on a card that does not hold (a spell's, plain text): nothing.
	Input.bShiftDown = true;
	Input.bItemCardShown = false;
	TestTrue(TEXT("no item card, no hold"), AcHoverCardPin::Step(State, Input) == EOutcome::None);

	// Shift already down when the item card opens: it is held as it opens.
	Input.bItemCardShown = true;
	TestTrue(TEXT("Shift held when the card opens holds it"), AcHoverCardPin::Step(State, Input) == EOutcome::Held);
	TestTrue(TEXT("held"), State.bHeld);
	TestTrue(TEXT("no side window yet"), State.Side.IsNone());

	// The pointer leaves the slot onto the card's second spell row: the card stays and that spell's window opens.
	Input.bPointerOnSource = false;
	Input.Hot = SpellHot(1);
	TestTrue(TEXT("stays held off its slot"), AcHoverCardPin::Step(State, Input) == EOutcome::StaysHeld);
	TestTrue(TEXT("the side window follows the row"), State.Side == SpellHot(1));
	Input.Hot = {EAcUiHoverCardHotKind::Enchantments, INDEX_NONE};
	AcHoverCardPin::Step(State, Input);
	TestTrue(TEXT("moving to the Enchantments line swaps it"), State.Side.Kind == EAcUiHoverCardHotKind::Enchantments);
	Input.Hot = FAcUiHoverCardHot();
	AcHoverCardPin::Step(State, Input);
	TestTrue(TEXT("leaving the rows closes the side window"), State.Side.IsNone());

	// Releasing Shift away from the slot closes the card and its side window.
	Input.Hot = SpellHot(0);
	AcHoverCardPin::Step(State, Input);
	Input.bShiftDown = false;
	TestTrue(TEXT("Shift up off the slot closes the card"), AcHoverCardPin::Step(State, Input) == EOutcome::Close);
	TestFalse(TEXT("let go"), State.bHeld);
	TestTrue(TEXT("side window closed"), State.Side.IsNone());

	// Releasing Shift with the pointer on the card's own slot keeps the card as an ordinary hover.
	Input.bShiftDown = true;
	Input.bPointerOnSource = true;
	AcHoverCardPin::Step(State, Input);
	Input.Hot = SpellHot(0);
	AcHoverCardPin::Step(State, Input);
	Input.bShiftDown = false;
	TestTrue(TEXT("Shift up over its slot lets the card go on"), AcHoverCardPin::Step(State, Input) == EOutcome::Released);
	TestTrue(TEXT("its side window closes"), State.Side.IsNone());
	TestFalse(TEXT("and it is no longer held"), State.bHeld);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcHoverCardPinCloseTest,
	"Mattekar.UI.HoverCard.Pin.HeldCardCloses",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcHoverCardPinCloseTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	const auto HeldState = [](AcHoverCardPin::FInput& OutInput)
	{
		AcHoverCardPin::FState Held;
		OutInput = AcHoverCardPin::FInput();
		OutInput.bShiftDown = true;
		OutInput.bItemCardShown = true;
		AcHoverCardPin::Step(Held, OutInput);
		OutInput.Hot = SpellHot(0);
		AcHoverCardPin::Step(Held, OutInput);
		return Held;
	};

	AcHoverCardPin::FInput Input;
	AcHoverCardPin::FState State = HeldState(Input);
	Input.bAppActive = false;
	TestTrue(TEXT("losing focus closes a held card"), AcHoverCardPin::Step(State, Input) == EOutcome::Close);
	TestFalse(TEXT("let go on focus loss"), State.bHeld);
	// Shift counts as up without the focus: the card does not hold again until the game has it back.
	TestTrue(TEXT("no hold while unfocused"), AcHoverCardPin::Step(State, Input) == EOutcome::None);

	State = HeldState(Input);
	Input.bPointerOnSource = true;
	Input.bAppActive = false;
	TestTrue(TEXT("focus loss closes it even over its slot"), AcHoverCardPin::Step(State, Input) == EOutcome::Close);

	State = HeldState(Input);
	Input.bPressed = true;
	TestTrue(TEXT("a press closes a held card"), AcHoverCardPin::Step(State, Input) == EOutcome::Close);

	State = HeldState(Input);
	Input.bSourceAlive = false;
	TestTrue(TEXT("its slot or item going closes it"), AcHoverCardPin::Step(State, Input) == EOutcome::Close);
	TestTrue(TEXT("and its side window"), State.Side.IsNone());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcHoverCardPinPlacementTest,
	"Mattekar.UI.HoverCard.Pin.SidePlacement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcHoverCardPinPlacementTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	const FVector2D Viewport(1920.0, 1080.0);
	const FVector2D Side(351.0, 260.0);
	const double Gap = 2.0;

	// Room at the right: 2 right of the card, the spell card's top at its anchor.
	const FBox2D Card(FVector2D(400.0, 200.0), FVector2D(751.0, 900.0));
	FVector2D Position = AcHoverCardPin::PlaceSideWindow(Card, Side, Viewport, Gap, false, 487.0);
	TestEqual(TEXT("right of the card"), Position.X, 753.0, 0.01);
	TestEqual(TEXT("at the spell's anchor"), Position.Y, 487.0, 0.01);

	// No room at the right (a card near the right edge): 2 left of it.
	const FBox2D RightCard(FVector2D(1500.0, 200.0), FVector2D(1851.0, 900.0));
	Position = AcHoverCardPin::PlaceSideWindow(RightCard, Side, Viewport, Gap, false, 487.0);
	TestEqual(TEXT("left of the card"), Position.X, 1500.0 - 2.0 - 351.0, 0.01);

	// Exactly enough room at the right stays right.
	const FBox2D EdgeCard(FVector2D(1000.0, 200.0), FVector2D(1567.0, 900.0));
	Position = AcHoverCardPin::PlaceSideWindow(EdgeCard, Side, Viewport, Gap, false, 300.0);
	TestEqual(TEXT("an exact fit stays right"), Position.X, 1569.0, 0.01);

	// No room either side: kept on the screen.
	const FBox2D WideCard(FVector2D(100.0, 0.0), FVector2D(1800.0, 900.0));
	Position = AcHoverCardPin::PlaceSideWindow(WideCard, Side, Viewport, Gap, false, 300.0);
	TestEqual(TEXT("kept on the screen's left"), Position.X, 0.0, 0.01);

	// A spell anchor near the bottom moves up to stay on the screen.
	Position = AcHoverCardPin::PlaceSideWindow(Card, Side, Viewport, Gap, false, 1000.0);
	TestEqual(TEXT("kept above the screen's foot"), Position.Y, 1080.0 - 260.0, 0.01);

	// The Enchantments window: its foot on the card's foot.
	Position = AcHoverCardPin::PlaceSideWindow(Card, Side, Viewport, Gap, true, 0.0);
	TestEqual(TEXT("foot on the card's foot"), Position.Y + Side.Y, 900.0, 0.01);
	// Taller than the card: its top never above the card's.
	const FBox2D ShortCard(FVector2D(400.0, 500.0), FVector2D(751.0, 650.0));
	Position = AcHoverCardPin::PlaceSideWindow(ShortCard, Side, Viewport, Gap, true, 0.0);
	TestEqual(TEXT("top never above the card's top"), Position.Y, 500.0, 0.01);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcHoverCardPinSideCardsTest,
	"Mattekar.UI.HoverCard.Pin.SideCards",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcHoverCardPinSideCardsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	const TSharedRef<const FAcUiResolvedTheme> SavedTheme = AcUiTheme::GetShared();
	const TOptional<float> SavedScale = AcUiPresentation::GetTextScaleOverride();
	ON_SCOPE_EXIT
	{
		AcUiPresentation::SetTextScaleOverride(SavedScale);
		AcUiTheme::Apply(SavedTheme);
	};
	AcUiTheme::Apply(AcUiTheme::LoadFromDisk(EAcUiStyle::Acui));
	AcUiPresentation::SetTextScaleOverride(1.0f);

	FAcMagicSpellValue Blessing;
	Blessing.SpellId = 2101;
	Blessing.Name = TEXT("Adja's Blessing");
	Blessing.School = 4;
	Blessing.Power = 300;
	Blessing.Description = TEXT("Increases the caster's Creature Enchantment skill by 40 points.");

	FAcUiHoverCardData Item;
	Item.Title = FText::FromString(TEXT("Aquamarine Nether Staff"));
	Item.HeldItemId = 0x80002001;
	Item.bShowFoot = true;
	FAcUiHoverCardSpellRow& Known = Item.Spells.AddDefaulted_GetRef();
	Known.Name = FText::FromString(Blessing.Name);
	Known.SpellCard = AcHoverCardBuilder::BuildSpellCard(Blessing, FAcUiItemArt()).HoverCard;
	FAcUiHoverCardSpellRow& Unknown = Item.Spells.AddDefaulted_GetRef();
	Unknown.Name = FText::FromString(TEXT("Unknown spell"));
	Item.ActiveEnchantmentCount = 2;
	Item.EnchantmentsSummary = FText::FromString(TEXT("Legendary Spirit Thirst, Hermetic Link"));
	Item.Enchantments.Add({FText::FromString(TEXT("Legendary Spirit Thirst")), FText::FromString(TEXT("Elemental damage +7%"))});
	Item.Enchantments.Add({FText::FromString(TEXT("Hermetic Link")), FText::GetEmpty()});

	const TSharedPtr<const FAcUiHoverCardData> Spell = AcUiHoverCard::MakeSideCard(Item, SpellHot(0));
	TestTrue(TEXT("a known spell's row opens its card"), Spell.IsValid());
	if (Spell.IsValid())
	{
		TestEqual(TEXT("the spell card's title"), Spell->Title.ToString(), Blessing.Name);
		TestEqual(TEXT("a spell card holds nothing itself"), Spell->HeldItemId, static_cast<int64>(0));
	}
	TestFalse(TEXT("a spell the game does not know opens nothing"), AcUiHoverCard::MakeSideCard(Item, SpellHot(1)).IsValid());
	TestFalse(TEXT("a row past the list opens nothing"), AcUiHoverCard::MakeSideCard(Item, SpellHot(5)).IsValid());
	TestFalse(TEXT("nothing under the pointer opens nothing"),
		AcUiHoverCard::MakeSideCard(Item, FAcUiHoverCardHot()).IsValid());

	const TSharedPtr<const FAcUiHoverCardData> Window =
		AcUiHoverCard::MakeSideCard(Item, {EAcUiHoverCardHotKind::Enchantments, INDEX_NONE});
	TestTrue(TEXT("the Enchantments line opens the window"), Window.IsValid());
	if (Window.IsValid())
	{
		TestTrue(TEXT("it is the Enchantments window"), Window->bEnchantmentsWindow);
		TestEqual(TEXT("with the count"), Window->ActiveEnchantmentCount, 2);
		TestEqual(TEXT("and each enchantment"), Window->Enchantments.Num(), 2);
		const FString Words = AcUiHoverCard::ToText(*Window).ToString();
		TestTrue(TEXT("its words name the count"), Words.Contains(TEXT("Enchantments (2 active)")));
		TestTrue(TEXT("and each effect line"), Words.Contains(TEXT("Elemental damage +7%")));
		FAcUiRichTooltipContent WindowContent;
		WindowContent.HoverCard = Window;
		const FVector2D Size = UAcUiRichTooltip::MeasureContentSize(WindowContent);
		if (Size.X > 0.0)
		{
			TestEqual(TEXT("the window is a card wide"), static_cast<float>(Size.X), 351.0f, 0.5f);
		}
	}
	FAcUiHoverCardData Bare = Item;
	Bare.Enchantments.Reset();
	TestFalse(TEXT("no enchantments, no window"),
		AcUiHoverCard::MakeSideCard(Bare, {EAcUiHoverCardHotKind::Enchantments, INDEX_NONE}).IsValid());

	// The built card hands back a band row per spell row and one for the Enchantments line.
	TArray<TSharedPtr<FSlateBrush>> Brushes;
	FAcUiHoverCardHotRows Rows;
	AcUiHoverCard::BuildWidget(Item, Brushes, &Rows);
	TestEqual(TEXT("a band row per spell row"), Rows.Spells.Num(), 2);
	TestTrue(TEXT("and the Enchantments line's"), Rows.Enchantments.IsValid());
	TestTrue(TEXT("found by its hot"), AcUiHoverCard::FindHotRow(Rows, SpellHot(1)) == Rows.Spells[1]);
	TestFalse(TEXT("none for nothing"), AcUiHoverCard::FindHotRow(Rows, FAcUiHoverCardHot()).IsValid());
	TestTrue(TEXT("nothing hot before the card is painted"), AcUiHoverCard::FindHotAt(Rows, FVector2D(10.0, 10.0)).IsNone());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcHoverCardPinBuilderTest,
	"Mattekar.UI.HoverCard.Pin.ItemCardHolds",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcHoverCardPinBuilderTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FAcUiInventoryItem Item;
	Item.Iid = 0x80003001;
	Item.Name = TEXT("Weeping Wand");
	FAcUiInventoryDetail Detail;
	Detail.Iid = Item.Iid;
	Detail.AppraisalState = EAcUiInventoryDetailState::Known;
	Detail.MagicState = static_cast<int32>(AC_ITEM_DETAIL_KNOWN);
	// One of its own spells and one enchantment on it (the listed id's active flag).
	Detail.Spells = {2101, static_cast<int64>(0x80000000u | 2102u)};
	const auto NoIcon = [](int64, bool) -> UTexture2D* { return nullptr; };
	AcItemExamineLines::FContext Context{Item, &Detail, nullptr, nullptr, nullptr, nullptr, false};
	const FAcUiRichTooltipContent Rich = AcHoverCardBuilder::BuildItemCard(
		Context, FAcUiItemArt(), FAcUiRichTooltipContent(), AcHoverCardBuilder::FItemStatus(), NoIcon);
	TestTrue(TEXT("an item card"), Rich.HoverCard.IsValid());
	if (!Rich.HoverCard.IsValid())
	{
		return false;
	}
	TestEqual(TEXT("an item card names its item, so Shift holds it"), Rich.HoverCard->HeldItemId, Item.Iid);
	TestEqual(TEXT("its own spell is a row"), Rich.HoverCard->Spells.Num(), 1);
	TestFalse(TEXT("with no card for a spell the game has no data for"), Rich.HoverCard->Spells[0].SpellCard.IsValid());
	TestEqual(TEXT("the enchantment is an Enchantments window entry"), Rich.HoverCard->Enchantments.Num(), 1);

	FAcMagicSpellValue Spell;
	Spell.Name = TEXT("Acid Arc I");
	const FAcUiRichTooltipContent SpellCard = AcHoverCardBuilder::BuildSpellCard(Spell, FAcUiItemArt());
	TestEqual(TEXT("a spell's own card does not hold"), SpellCard.HoverCard->HeldItemId, static_cast<int64>(0));
	return true;
}

#endif
