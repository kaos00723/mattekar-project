#pragma once

#include "Containers/Array.h"
#include "CoreTypes.h"
#include <vector>

namespace AcCore
{
	struct FHouseAccessRestrictions;
	struct FHousePayment;
}
struct FAcHousingAccessState;
struct FAcHousingPaymentState;

/** The payment rows as the server sent them: a free one, or one paid past its price, is a paid row (#9047). */
void AcProjectNativeHousePayments(const std::vector<AcCore::FHousePayment>& Wire, TArray<FAcHousingPaymentState>& Out);
/** The house's access flags and its whole guest list, however long. */
void AcProjectNativeHouseAccess(const AcCore::FHouseAccessRestrictions& Access, FAcHousingAccessState& InOutAccess);
