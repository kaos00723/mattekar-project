#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Engine/AssetUserData.h"
#include "Math/Box.h"
#include "Math/Vector.h"
#include "AcFoliageCanopy.generated.h"

/**
 * Where a foliage mesh's leaves are, as weather sees them. A plant's camera body is only its trunk (the
 * camera passes through leaves), but its canopy still keeps the rain off: the weather shelter test and
 * the rain drops find a tree by its trunk body and then test this canopy (FAcWeatherCanopies). A coarse
 * grid over the mesh's leaf footprint holds, per cell, the lowest and highest leaf in that column.
 * Saving a foliage mesh under /Game/Mattekar/Rendition derives it (AcFoliageCameraCore); a mesh with no
 * leaf triangles (a bare winter tree) saves an empty one.
 */
UCLASS()
class ACBRIDGE_API UAcFoliageCanopy final : public UAssetUserData
{
	GENERATED_BODY()

public:
	/** Cells along each axis of the leaf footprint. */
	static constexpr int32 GridSize = 16;

	/** Builds the canopy from the triangles of a mesh's foliage sections (mesh space, Z up). */
	void Build(TConstArrayView<FVector3f> Positions, TConstArrayView<uint32> FoliageIndices);

	bool IsEmpty() const;
	bool IsSameAs(const UAcFoliageCanopy& Other) const;

	/** The leaves' mesh-space bounds; invalid when empty. */
	FBox GetBounds() const;

	/**
	 * The earliest fraction of the mesh-space segment Start -> End that lies inside a leaf column (between
	 * that cell's lowest and highest leaf). False when the segment never enters one.
	 */
	bool IntersectSegment(const FVector& Start, const FVector& End, double& OutFraction) const;

private:
	int32 CellIndex(int32 X, int32 Y) const { return Y * GridSize + X; }

	UPROPERTY()
	FVector3f Min{FVector3f::ZeroVector};

	UPROPERTY()
	FVector3f Max{FVector3f::ZeroVector};

	/** Per cell, row-major: the lowest and highest leaf. A cell whose top is below its bottom has none. */
	UPROPERTY()
	TArray<float> CellBottom;

	UPROPERTY()
	TArray<float> CellTop;
};
