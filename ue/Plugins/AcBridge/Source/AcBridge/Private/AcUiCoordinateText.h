#pragma once

// How many decimals a coordinate readout shows ("12.34N, 45.67E"), shared by every window that prints one.

#include "AcRadarAcui.h"

namespace AcUiCoordinateText
{
	/**
	 * #8689: two under ACUI (gvbz standards/03_text.md), the same switch #8769's compass rows use; one for every
	 * other theme. Display only: stored, sent and parsed coordinates never depend on it.
	 */
	inline int32 Decimals()
	{
		return AcRadarAcui::IsActive() ? 2 : 1;
	}
}
