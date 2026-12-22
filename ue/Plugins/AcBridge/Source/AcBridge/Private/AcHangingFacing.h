#pragma once

#include "Math/Quat.h"

struct FAcEnvCell;
struct FAcScenePlacement;
class UStaticMesh;

namespace AcHangingFacing
{
	/** Return the presentation rotation in AC space. A placement without a containing room keeps its frame. */
	FQuat PresentationRotation(const FAcScenePlacement& Placement, const FAcEnvCell* Cell, const UStaticMesh& Mesh);
}
