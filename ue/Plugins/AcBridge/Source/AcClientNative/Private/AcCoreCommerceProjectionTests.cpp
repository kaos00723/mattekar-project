#include "AcCoreCommerceProjection.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "AcCore/AcShadowState.h"
#include "Misc/AutomationTest.h"
#include "Templates/UniquePtr.h"
#include "ac_bridge_protocol.h"
#include <initializer_list>

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcCoreTradeProjectionReplay,
	"Mattekar.NativeCore.Gameplay.Commerce.TradeProjectionReplay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcCoreTradeProjectionReplay::RunTest(const FString& Parameters)
{
	constexpr uint32 Player = 0x50001234;
	constexpr uint32 Partner = 0x50004321;
	constexpr uint32 FirstItem = 0x80000072;
	constexpr uint32 SecondItem = 0x80000041;
	AcCore::FShadowState World;
	const auto Apply = [this, &World](std::initializer_list<uint32> Words)
	{
		AcCore::FInboundMessage Message;
		TestTrue(TEXT("Trade replay record decodes"),
			World.Consume(reinterpret_cast<const uint8*>(Words.begin()), Words.size() * sizeof(uint32),
				Message) == AcCore::EInboundDecode::Decoded);
	};
	TUniquePtr<AcTradeSession> Projection = MakeUnique<AcTradeSession>();
	TArray<AcInventoryNode> SelfItems;
	TArray<AcInventoryNode> PartnerItems;
	Apply({0xF7B0, Player, 1, 0x13, 0, 1, 0, Player, 0, 0, 0, 0, 0});
	Apply({0xF7B0, Player, 2, 0x01FD, Player, Partner, 0, 0x40080000});
	Apply({0xF7B0, Player, 3, 0x0200, FirstItem, 2, 0});
	Apply({0xF7B0, Player, 4, 0x0200, SecondItem, 2, 1});
	Apply({0xF7B0, Player, 5, 0x0202, Partner});
	AcProjectCoreTrade(World, *Projection, SelfItems, PartnerItems);
	TestEqual(TEXT("Partner identity"), Projection->partner_iid, Partner);
	TestEqual(TEXT("Offer size"), Projection->partner_count, 2u);
	TestEqual(TEXT("First wire slot"), PartnerItems[0].iid, FirstItem);
	TestEqual(TEXT("Second wire slot"), PartnerItems[1].iid, SecondItem);
	TestTrue(TEXT("Partner acceptance"), (Projection->flags & AC_TRADE_SESSION_PARTNER_ACCEPTED) != 0);

	Apply({0xF7B0, Player, 6, 0x0201, FirstItem, 2});
	AcProjectCoreTrade(World, *Projection, SelfItems, PartnerItems);
	TestEqual(TEXT("Remaining offer size"), Projection->partner_count, 1u);
	TestEqual(TEXT("Remaining row is repacked"), PartnerItems[0].iid, SecondItem);
	Apply({0xF7B0, Player, 7, 0x0208});
	AcProjectCoreTrade(World, *Projection, SelfItems, PartnerItems);
	TestFalse(TEXT("Server clear removes acceptance"), (Projection->flags & AC_TRADE_SESSION_PARTNER_ACCEPTED) != 0);

	// #9048: retail's trade holds 6666 items a side, past the bridge's AC_TRADE_MAX_ITEMS rows.
	constexpr uint32 Many = AC_TRADE_MAX_ITEMS + 72u;
	uint32 Sequence = 8;
	for (uint32 Index = 0; Index < Many; ++Index)
	{
		Apply({0xF7B0, Player, Sequence++, 0x0200, 0x80010000u + Index, 1, Index});
		Apply({0xF7B0, Player, Sequence++, 0x0200, 0x80020000u + Index, 2, Index});
	}
	AcProjectCoreTrade(World, *Projection, SelfItems, PartnerItems);
	TestEqual(TEXT("Every item of a long offer is listed"), SelfItems.Num(), static_cast<int32>(Many));
	TestEqual(TEXT("The count agrees"), Projection->self_count, Many);
	TestEqual(TEXT("The partner's long offer is listed too"), PartnerItems.Num(), static_cast<int32>(Many));
	TestEqual(TEXT("The last item keeps its place"), SelfItems.Last().iid, 0x80010000u + Many - 1u);
	TestEqual(TEXT("A long offer is not an overflow"),
		Projection->flags & (AC_TRADE_SESSION_SELF_OVERFLOW | AC_TRADE_SESSION_PARTNER_OVERFLOW), 0u);
	return true;
}
#endif
