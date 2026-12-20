#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Math/Vector.h"

class UAcFoliageCanopy;
class UBodySetup;
class UMaterialInterface;
class UStaticMesh;
struct FKConvexElem;

/**
 * Foliage stops the follow camera only at its trunk. A Remastered tree, bush or plant mostly draws its
 * bark, branches, leaf cards, fronds and needles in one foliage section, and where it splits off a bark
 * section that section holds the branches too, so no material split separates the trunk from the rest. Its camera body is
 * instead a trunk core found in its geometry: the closed horizontal cross-sections that rise from the
 * base (trunks and their large forks are closed tubes; cards, fronds and needles never close), as
 * convex hulls saved as the mesh's simple-as-complex body. A plant with no trunk that thick saves an
 * empty core, so the camera passes through it. Its leaves still keep the rain off: the same save derives
 * a canopy (UAcFoliageCanopy) that the weather shelter test and the rain drops read. Saving a foliage
 * mesh under /Game/Mattekar/Rendition derives both (AcBridgeCommandletsModule); the authored-mesh
 * validator refuses a foliage mesh that still traces its render triangles or has no canopy. An authored
 * core (an importer's own capsule) is kept.
 */
namespace AcFoliageCameraCore
{
	/** Element name of a derived core, so a later save re-derives it and never touches an authored one. */
	inline constexpr const TCHAR* DerivedElementName = TEXT("MattekarTrunkCore");

	/** A material with the two-sided foliage shading model: leaves, fronds, needles and the bark drawn with them. */
	bool IsFoliageMaterial(const UMaterialInterface* Material);

	/**
	 * A plant: a mesh with a foliage-shaded material slot. Its bark and branches count with its leaves (many
	 * trees model their branches in an opaque bark section that outweighs the leaves), so architecture that
	 * wears greenery (ivy on a wall) keeps that greenery in a mesh of its own.
	 */
	bool IsFoliageMesh(const UStaticMesh& Mesh);

	/** True when the body is simple-as-complex with an element this rule did not derive. */
	bool HasAuthoredCore(const UBodySetup& BodySetup);

	/**
	 * The trunk core of a triangle soup (mesh space, Z up): convex hulls along every closed cross-section
	 * chain that starts in the lowest quarter of the mesh and is at least MinTrunkRadius thick. Empty when
	 * nothing qualifies.
	 */
	TArray<FKConvexElem> DeriveTrunkCore(TConstArrayView<FVector3f> Positions, TConstArrayView<uint32> Indices);

	/** Thinnest cross-section (equivalent radius, mesh units) that still counts as trunk. */
	inline constexpr double MinTrunkRadius = 8.0;

	/** The canopy a foliage mesh saved for weather (UAcFoliageCanopy), if any. */
	const UAcFoliageCanopy* FindCanopy(const UStaticMesh& Mesh);

	/**
	 * Saves a foliage mesh's canopy (its leaves, which weather treats as cover) and its derived trunk core
	 * as its simple-as-complex camera body, unless it carries an authored core. True when either changed.
	 * Not foliage: untouched.
	 */
	bool ApplyFoliageCollision(UStaticMesh& Mesh);
}
