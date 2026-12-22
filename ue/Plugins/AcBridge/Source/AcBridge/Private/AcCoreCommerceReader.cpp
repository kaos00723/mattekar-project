#include "AcBridgeReader.h"

#include "AcBridgeReaderScratch.h"
#include "AcCore/AcShadowState.h"
#include "AcCore/AcInventoryEvents.h"
#include "AcCoreCommerceProjection.h"
#include "AcDomainSources.h"
#include "Containers/Map.h"

static void ApplyRetailVendorPresentation(const FAcVendorSnapshotState& Retail, FAcVendorSnapshotState& Core)
{
	TMap<uint32, int32> RetailOrder;
	RetailOrder.Reserve(Retail.Items.Num());
	for (int32 Index = 0; Index < Retail.Items.Num(); ++Index)
	{
		RetailOrder.Add(Retail.Items[Index].Iid, Index);
	}
	for (FAcVendorItemState& Item : Core.Items)
	{
		if (const int32* Index = RetailOrder.Find(Item.Iid))
		{
			const FAcVendorItemState& RetailItem = Retail.Items[*Index];
			// The sell list uses retail inventory slots and names formatted by retail
			// can include material prefixes absent from the wire name.
			if (Item.Flags & AC_VENDOR_ITEM_PLAYER_SELL_CANDIDATE)
			{
				Item.StockOrdinal = RetailItem.StockOrdinal;
			}
			if (RetailItem.MetadataFlags & AC_INVENTORY_META_NAME)
			{
				Item.Name = RetailItem.Name;
			}
			Item.MetadataFlags |= RetailItem.MetadataFlags & ~AC_INVENTORY_META_ICONS;
		}
	}
	Core.Items.StableSort([&RetailOrder](const FAcVendorItemState& Left, const FAcVendorItemState& Right)
	{
		const int32* LeftIndex = RetailOrder.Find(Left.Iid);
		const int32* RightIndex = RetailOrder.Find(Right.Iid);
		return (LeftIndex ? *LeftIndex : MAX_int32) < (RightIndex ? *RightIndex : MAX_int32);
	});
}

void FAcBridgeReader::ClearCoreCommerce()
{
	CommerceBridgeEpoch = 0;
	CoreVendor.bValid = false;
	CoreTrade.bValid = false;
}

void FAcBridgeReader::SampleRetailCommerce(uint32 BridgeEpoch)
{
	if (CommerceBridgeEpoch != BridgeEpoch)
	{
		ClearCoreCommerce();
		CommerceBridgeEpoch = BridgeEpoch;
		RetailVendorSequence = 0;
		RetailTradeSequence = 0;
		RetailVendor = {};
		RetailTrade = {};
	}
	if (!AcDomainSources::UsesCore(EAcStoredDomain::Vendor) || ReadBridgeVendor(RetailVendorSequence, RetailVendor))
	{
		CoreVendor.bValid = false;
	}
	if (!AcDomainSources::UsesCore(EAcStoredDomain::Trade) || ReadBridgeTradeSession(RetailTradeSequence, RetailTrade))
	{
		CoreTrade.bValid = false;
	}
}

void FAcBridgeReader::PublishCoreCommerce(const AcCore::FShadowState& State)
{
	if (CommerceBridgeEpoch && AcDomainSources::UsesCore(EAcStoredDomain::Vendor) && !HasCoreVendor())
	{
		PublishCoreVendor(State);
	}
	if (CommerceBridgeEpoch && AcDomainSources::UsesCore(EAcStoredDomain::Trade) && !HasCoreTrade())
	{
		PublishCoreTrade(State);
	}
}

void FAcBridgeReader::PublishCoreVendor(const AcCore::FShadowState& State)
{
	CoreVendor.bValid = false;
	if (!RetailVendor.bValid || !RetailVendor.bComplete || RetailVendor.BridgeEpoch != CommerceBridgeEpoch)
	{
		return;
	}
	// Retail owns the local window close and range exit. Neither needs a server message.
	if (!RetailVendor.bActive)
	{
		CoreVendor = RetailVendor;
		return;
	}
	AcVendorSnapshot& Snapshot = *GetScratch().GetVendor();
	AcProjectCoreVendor(State, RetailVendor.VendorIid, Snapshot);
	if (!(Snapshot.header.flags & AC_VENDOR_SNAPSHOT_ACTIVE))
	{
		return;
	}
	// The retail input mailbox validates against its own session and response generations.
	Snapshot.header.player_epoch = RetailVendor.PlayerEpoch;
	Snapshot.header.generation_lo = static_cast<uint32>(RetailVendor.Generation);
	Snapshot.header.generation_hi = static_cast<uint32>(RetailVendor.Generation >> 32u);
	Snapshot.header.session_generation = RetailVendor.SessionGeneration;
	Snapshot.header.response_generation = RetailVendor.ResponseGeneration;
	if (Snapshot.header.flags & AC_VENDOR_SNAPSHOT_ALTERNATE_CURRENCY)
	{
		// The retail client sent this session's purchases, so the core never saw their charges (#8972); its own
		// balance, trade_num - m_last_sale, is the one retail checks a purchase against.
		Snapshot.header.available_currency = RetailVendor.AvailableCurrency;
	}
	uint32 Sequence = 0;
	if (DecodeVendorSnapshot(&Snapshot, CommerceBridgeEpoch, Sequence, CoreVendor))
	{
		ApplyRetailVendorPresentation(RetailVendor, CoreVendor);
	}
}

void FAcBridgeReader::PublishCoreTrade(const AcCore::FShadowState& State)
{
	CoreTrade.bValid = false;
	if (!RetailTrade.bValid || RetailTrade.BridgeEpoch != CommerceBridgeEpoch ||
		State.GetTrade().PartnerId != RetailTrade.PartnerIid)
	{
		return;
	}
	AcTradeSession& Snapshot = *GetScratch().GetTrade();
	TArray<AcInventoryNode> SelfItems;
	TArray<AcInventoryNode> PartnerItems;
	AcProjectCoreTrade(State, Snapshot, SelfItems, PartnerItems);
	// This is the bridge's trade: it shows as many items as the bridge's own lists hold, and is not accepted past that.
	constexpr int32 BridgeItems = AC_TRADE_MAX_ITEMS;
	SelfItems.SetNum(FMath::Min(SelfItems.Num(), BridgeItems));
	PartnerItems.SetNum(FMath::Min(PartnerItems.Num(), BridgeItems));
	Snapshot.self_count = static_cast<uint32>(SelfItems.Num());
	Snapshot.partner_count = static_cast<uint32>(PartnerItems.Num());
	Snapshot.flags |= RetailTrade.bSelfOverflow ? AC_TRADE_SESSION_SELF_OVERFLOW : 0u;
	Snapshot.flags |= RetailTrade.bPartnerOverflow ? AC_TRADE_SESSION_PARTNER_OVERFLOW : 0u;
	Snapshot.bridge_epoch = CommerceBridgeEpoch;
	Snapshot.session_generation = RetailTrade.SessionGeneration;
	Snapshot.last_request_seq = RetailTrade.LastRequestSeq;
	Snapshot.last_result = RetailTrade.LastResult;
	Snapshot.last_refusal = RetailTrade.LastRefusal;
	DecodeTradeSnapshot(Snapshot, SelfItems, PartnerItems, CoreTrade);
	CoreTrade.bServerClearedOffers = State.GetTrade().Source.Event ==
		static_cast<uint32>(AcCore::EInventoryEventType::ClearTradeAcceptance);
	CoreTrade.bValid &= CoreTrade.bOpen == RetailTrade.bOpen;
}
