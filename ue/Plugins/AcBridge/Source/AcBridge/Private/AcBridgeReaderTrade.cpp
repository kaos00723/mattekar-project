// #3019 (v144): the secure trade session, read for UE; requests go through FAcBridgeInputWriter::SubmitTradeRequest.

#include "AcBridgeReader.h"
#include "AcBridgeReaderHelpers.h"
#include "AcBridgeReaderTypes.h"
#include "HAL/PlatformMisc.h"
#include "Templates/UniquePtr.h"

static bool CopyTradeList(TConstArrayView<AcInventoryNode> Nodes, TArray<FAcInventoryNodeState>& Out)
{
	Out.Reset(Nodes.Num());
	TSet<uint32> Seen;
	for (int32 Index = 0; Index < Nodes.Num(); ++Index)
	{
		const AcInventoryNode& Node = Nodes[Index];
		bool bDuplicate = false;
		Seen.Add(Node.iid, &bDuplicate);
		if (Node.iid == 0u || bDuplicate ||
			(Node.slot_kind != AC_INVENTORY_SLOT_ITEM && Node.slot_kind != AC_INVENTORY_SLOT_CONTAINER))
		{
			return false;
		}
		FAcInventoryNodeState& Copy = Out.AddDefaulted_GetRef();
		Copy.Iid = Node.iid;
		Copy.Wcid = Node.wcid;
		Copy.SlotKind = Node.slot_kind;
		Copy.Ordinal = Index;
		Copy.ItemType = Node.item_type;
		Copy.ClientFlags = Node.client_flags;
		Copy.CurrentWieldLocation = Node.current_wield_location;
		Copy.ValidWieldLocations = Node.valid_wield_locations;
		Copy.ItemCapacity = Node.item_capacity;
		Copy.ContainerCapacity = Node.container_capacity;
		Copy.StackSize = Node.stack_size;
		Copy.MaxStackSize = Node.max_stack_size;
		Copy.BaseBurden = Node.base_burden;
		Copy.BaseValue = Node.base_value;
		Copy.Material = Node.material;
		Copy.Workmanship = Node.workmanship;
		Copy.BaseIconDid = Node.base_icon_did;
		Copy.UnderlayIconDid = Node.underlay_icon_did;
		Copy.OverlayIconDid = Node.overlay_icon_did;
		Copy.Useability = Node.useability;
		Copy.ActionEligibility = Node.action_eligibility;
		Copy.MetadataFlags = Node.metadata_flags;
		Copy.UiEffects = Node.ui_effects;
		Copy.RareId = Node.rare_id;
		if ((Node.metadata_flags & AC_INVENTORY_META_STRUCTURE) != 0u)
		{
			Copy.Structure = Node.structure;
			Copy.MaxStructure = Node.max_structure;
		}
		if ((Node.metadata_flags & AC_INVENTORY_META_COOLDOWN) != 0u)
		{
			Copy.CooldownId = Node.cooldown_id;
		}
		if ((Node.metadata_flags & AC_INVENTORY_META_CLOTHING_PRIORITY) != 0u)
		{
			Copy.ClothingPriority = Node.clothing_priority;
		}
		if ((Node.metadata_flags & AC_INVENTORY_META_NAME) != 0u)
		{
			Copy.Name = AcCopyInlineName(Node.name, AC_INVENTORY_NAME_MAX);
		}
	}
	return true;
}

bool FAcBridgeReader::ReadBridgeTradeSession(uint32& InOutSeq, FAcTradeSessionState& Out) const
{
	if (Shared == nullptr || Shared->control.magic != AC_BRIDGE_MAGIC ||
		Shared->control.version != AC_BRIDGE_PROTOCOL_VERSION)
	{
		return false;
	}
	const AcTradeSession& Session = Shared->trade.session;
	// 49 KB: copied to the heap, and only when the session changed.
	TUniquePtr<AcTradeSession> Copy;
	for (int32 Attempt = 0; Attempt < 8; ++Attempt)
	{
		const uint32 Seq = Session.seq;
		if (Seq == 0u || (Seq & 1u) != 0u)
		{
			continue;
		}
		if (Seq == InOutSeq)
		{
			return false;
		}
		if (!Copy)
		{
			Copy = MakeUnique<AcTradeSession>();
		}
		FPlatformMisc::MemoryBarrier();
		FMemory::Memcpy(Copy.Get(), &Session, sizeof(AcTradeSession));
		FPlatformMisc::MemoryBarrier();
		if (Session.seq != Seq)
		{
			continue;
		}
		InOutSeq = Seq;
		// Counts past the arrays are malformed, and read as empty lists that the counts disagree with.
		const bool bFits = Copy->self_count <= AC_TRADE_MAX_ITEMS && Copy->partner_count <= AC_TRADE_MAX_ITEMS;
		return DecodeTradeSnapshot(*Copy, MakeArrayView(Copy->self_items, bFits ? Copy->self_count : 0u),
			MakeArrayView(Copy->partner_items, bFits ? Copy->partner_count : 0u), Out);
	}
	return false;
}

bool FAcBridgeReader::DecodeTradeSnapshot(const AcTradeSession& Snapshot,
	TConstArrayView<AcInventoryNode> SelfItems, TConstArrayView<AcInventoryNode> PartnerItems, FAcTradeSessionState& Out)
{
	if (Snapshot.schema != AC_TRADE_SCHEMA)
	{
		return false;
	}
	FAcTradeSessionState Tmp;
	Tmp.bValid = (Snapshot.flags & AC_TRADE_SESSION_VALID) != 0u;
	Tmp.BridgeEpoch = Snapshot.bridge_epoch;
	Tmp.SessionGeneration = Snapshot.session_generation;
	Tmp.LastRequestSeq = Snapshot.last_request_seq;
	Tmp.LastResult = Snapshot.last_result;
	Tmp.LastRefusal = Snapshot.last_refusal;
	const bool bOpen = Tmp.bValid && (Snapshot.flags & AC_TRADE_SESSION_OPEN) != 0u;
	// An open trade names its partner and its counts match its lists; a malformed one reads as no trade.
	if (bOpen && Snapshot.partner_iid != 0u && Snapshot.self_count == static_cast<uint32>(SelfItems.Num()) &&
		Snapshot.partner_count == static_cast<uint32>(PartnerItems.Num()) &&
		CopyTradeList(SelfItems, Tmp.SelfItems) && CopyTradeList(PartnerItems, Tmp.PartnerItems))
	{
		Tmp.bOpen = true;
		Tmp.bInitiator = (Snapshot.flags & AC_TRADE_SESSION_INITIATOR) != 0u;
		Tmp.bAccepted = (Snapshot.flags & AC_TRADE_SESSION_ACCEPTED) != 0u;
		Tmp.bPartnerAccepted = (Snapshot.flags & AC_TRADE_SESSION_PARTNER_ACCEPTED) != 0u;
		Tmp.bSelfOverflow = (Snapshot.flags & AC_TRADE_SESSION_SELF_OVERFLOW) != 0u;
		Tmp.bPartnerOverflow = (Snapshot.flags & AC_TRADE_SESSION_PARTNER_OVERFLOW) != 0u;
		Tmp.PartnerIid = Snapshot.partner_iid;
		Tmp.PartnerName = AcCopyInlineName(Snapshot.partner_name, AC_INVENTORY_NAME_MAX);
	}
	else
	{
		Tmp.SelfItems.Reset();
		Tmp.PartnerItems.Reset();
	}
	Out = MoveTemp(Tmp);
	return true;
}
