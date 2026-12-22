#pragma once

#include "Containers/Array.h"
#include "CoreTypes.h"

namespace AcCore { class FShadowState; }
struct AcInventoryNode;
struct AcTradeSession;
struct AcVendorSnapshot;

/** Project wire-owned commerce data. The caller fills its own session and mailbox metadata. */
ACCLIENTNATIVE_API void AcProjectCoreVendor(const AcCore::FShadowState& World, uint32 ActiveVendor,
	AcVendorSnapshot& Out);
/**
 * The offers go to the two lists, which hold any number of items; Out's own arrays stay empty (they take
 * AC_TRADE_MAX_ITEMS, the bridge's limit), and its counts are the lists'.
 */
ACCLIENTNATIVE_API void AcProjectCoreTrade(const AcCore::FShadowState& World, AcTradeSession& Out,
	TArray<AcInventoryNode>& OutSelfItems, TArray<AcInventoryNode>& OutPartnerItems);
