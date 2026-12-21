#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Math/Vector.h"

struct FKConvexElem;

/**
 * The trunk a plant stops the follow camera with. Leaf cards, fronds and needles never close, so a
 * horizontal cut through them encloses almost nothing; trunks and their large forks are closed tubes.
 * The core is convex hulls along the closed cross-sections that rise from the base, used as the mesh's
 * simple-as-complex camera body. Remastered foliage saves it (AcFoliageCameraCore, on editor save);
 * native DAT-exported foliage derives it on first placement (AcUtil::UseNativeFoliageCameraCore).
 */
namespace AcFoliageTrunkCore
{
	/** Element name of a derived core, so a later derivation replaces it and never touches an authored one. */
	inline constexpr const TCHAR* DerivedElementName = TEXT("MattekarTrunkCore");

	/** Thinnest cross-section (equivalent radius, mesh units) that still counts as trunk. */
	inline constexpr double MinTrunkRadius = 8.0;

	/**
	 * The trunk core of a triangle soup (mesh space, Z up): convex hulls along every closed cross-section
	 * chain that starts in the lowest quarter of the mesh and is at least MinTrunkRadius thick. Empty when
	 * nothing qualifies.
	 */
	ACBRIDGE_API TArray<FKConvexElem> DeriveTrunkCore(TConstArrayView<FVector3f> Positions, TConstArrayView<uint32> Indices);
}
