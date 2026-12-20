#pragma once

#include "AcCore/AcRynthLink.h"
#include "AcNativeRynthUi.h"
#include "Containers/Array.h"
#include "Math/Color.h"
#include "Math/IntVector.h"
#include "Math/Matrix.h"
#include "Math/Vector.h"

class UProceduralMeshComponent;

/**
 * Rynth's shapes in the world (RynthLink's "draw3d"; re/wire/native-rynthlink.md "Shapes in the world") as UE
 * geometry, and the camera Rynth projects its labels with. No session; only FillShapeMesh touches a component.
 */
namespace AcRynthWorld
{
	/** One colour's triangles, in UE world space (the current origin subtracted). */
	struct FMesh
	{
		FColor Color = FColor::White;
		TArray<FVector> Vertices;
		TArray<int32> Indices;
	};

	// As Rynth's own renderer draws them: a line's wall rises this far, and a ring is this many segments.
	inline constexpr float LineWallMeters = 0.15f;
	inline constexpr int32 RingSegments = 32;

	/** A point in Landblock's frame (D3D axes: X east, Y up, Z north, metres from its south-west corner) to UE. */
	FVector ToUe(uint32 Landblock, float X, float Y, float Z, const FIntVector& OriginCm);

	/**
	 * The DRAW3D's shapes as triangles, one mesh per colour, as Rynth's renderer draws them: a line is a flat strip
	 * Values[6] metres either side of it plus a low wall along it, a ring a flat band on the ground plus a wall of its
	 * height, a triangle itself. Every face is emitted both ways round, so it shows from either side.
	 */
	TArray<FMesh> BuildMeshes(const AcCore::RynthLink::FDraw3D& Shapes, const FIntVector& OriginCm);

	/**
	 * Replaces ShapeMesh's section 0 with the shapes, coloured per vertex with their ARGB, placed for the world origin
	 * OriginCm. The vertices already carry the placement, so the component goes back to the identity transform: a
	 * world origin rebase moves an owner-less component of the world (UWorld::SetNewWorldOrigin), and left there it
	 * would shift the next set by the rebase a second time (#8906). Returns the number of meshes (colours) drawn.
	 */
	int32 FillShapeMesh(UProceduralMeshComponent& ShapeMesh, const AcCore::RynthLink::FDraw3D& Shapes, const FIntVector& OriginCm);

	/**
	 * CAMERA from UE's view-projection (world to clip, reversed Z): the landblock under the view origin, and the
	 * matrix that takes a point in that landblock's frame to clip space with depth 0 at the near plane and w far away.
	 */
	FAcNativeRynthCamera MakeCamera(const FMatrix& UeViewProjection, const FVector& ViewOriginUe, const FIntVector& OriginCm,
		float Width, float Height);
}
