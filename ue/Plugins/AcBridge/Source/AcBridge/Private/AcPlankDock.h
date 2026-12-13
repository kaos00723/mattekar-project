#pragma once

#include "Containers/ArrayView.h"

struct FAcScenePlacement;
class UStaticMeshComponent;

namespace AcPlankDock
{
	/** Returns the dock's shore ramp, if any, for sampling the climate on land. */
	const FAcScenePlacement* Bind(UStaticMeshComponent& Source, const FAcScenePlacement& Piece,
		TConstArrayView<FAcScenePlacement> Block);
}
