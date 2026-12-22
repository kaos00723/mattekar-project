#pragma once

#include "Containers/Array.h"
#include "Containers/BitArray.h"
#include "Components/StaticMeshComponent.h"
#include "Math/Transform.h"
#include "Misc/CoreMiscDefines.h"
#include "UObject/WeakObjectPtrTemplates.h"

class UStaticMesh;

/**
 * A grid of rays square to a wall, looking from the room at a hanging, and how far drawn geometry stands out
 * along each (#9097). It reads a mesh's triangles directly, so stone that is drawn without a query body
 * (AcUtil::OptOutOfCameraCollision) is measured without ever giving it one: nothing can collide with it.
 * A room's stone is milliseconds of reading, so Add only lists a mesh and Read works through the list, over as
 * many frames as its caller likes (#9177). The list keeps where each mesh stood, so nothing that moves or goes
 * between two calls, the world's origin included, disturbs a reading.
 */
class FAcWallReliefDepth
{
public:
	/** No drawn surface on a ray. */
	static constexpr float Nothing = -UE_BIG_NUMBER;

	/** Frame's X runs across the wall, Z up and Y out into the room, in cm; Min and Max bound the rays in X
	 *  and Z, and depths are read from Y = Behind (into the wall) to Y = Reach. */
	FAcWallReliefDepth(const FTransform& InFrame, const FVector2D& InMin, const FVector2D& InMax, double InSpacing,
		double InBehind, double InReach);
	~FAcWallReliefDepth();
	UE_NONCOPYABLE(FAcWallReliefDepth);
	int32 Num() const { return Depths.Num(); }
	/** The farthest a surface added so far stands out on this ray, or Nothing. */
	double GetDepth(int32 Index) const { return Depths[Index]; }
	/** List a drawn mesh's opaque surfaces for reading. An instanced component lists each of its instances
	 *  where it stands. */
	void Add(const UStaticMeshComponent& Mesh);
	/** One copy of the mesh, as if it stood at ToWorld. bWithCutouts reads its masked surfaces too, whole: a cloth
	 *  cut from a painted sheet is still what the wall must not cover. */
	void Add(const UStaticMeshComponent& Mesh, const FTransform& ToWorld, bool bWithCutouts = false);
	/** Read what is listed until FPlatformTime::Seconds() passes UntilSeconds; true once all of it is read. A
	 *  mesh with CPU-readable triangles (every one built at run time) is rasterized; another saved mesh is ray
	 *  cast, more coarsely, through its cooked triangle geometry. */
	bool Read(double UntilSeconds = UE_BIG_NUMBER);
	/** Whether any mesh so far could be read either way. */
	bool HasRead() const { return bHasRead; }

private:
	friend class FAcClothClearanceUnloadTest;
	/** One copy of a mesh still to be read, and how far through it the reading is. */
	struct FPiece
	{
		TWeakObjectPtr<UStaticMesh> Mesh;
		FTransform ToWorld;
		/** Which material slots are solid. */
		TBitArray<> Solid;
		/** The section and triangle, or the cooked geometry and row of rays, to go on from. */
		int32 Part = 0;
		int32 Next = 0;
		/** The grid row to go on from in that triangle. */
		int32 Row = 0;
	};
	void Raise(int32 Index, double Depth) { Depths[Index] = FMath::Max(Depths[Index], static_cast<float>(Depth)); }
	FVector GetFramePoint(int32 Index, double Depth) const;
	/** What the grid covers, in the space of a mesh standing at ToWorld. */
	FBox GetRegion(const FTransform& ToWorld) const;
	/** Each reads on through Piece until the time is up; true once there is no more of it. */
	bool ReadTriangles(FPiece& Piece, const UStaticMesh& Mesh, double UntilSeconds);
	bool ReadCookedGeometry(FPiece& Piece, UStaticMesh& Mesh, double UntilSeconds);
	/** Raise the rays that cross one triangle, given in the frame's space, from NextRow on. Adds the rays it looks
	 *  at to InOutWork and stops once that is due a look at the clock; true once there are no more rows. */
	bool AddTriangle(const FVector& P, const FVector& Q, const FVector& R, int32& NextRow, int32& InOutWork);

	FTransform Frame;
	FVector2D Min;
	FVector2D Step;
	double Behind = 0.0;
	double Reach = 0.0;
	int32 Columns = 0;
	int32 Rows = 0;
	TArray<float> Depths;
	TArray<FPiece> Pieces;
	/** The first piece not yet read through. */
	int32 Current = 0;
	bool bHasRead = false;
};
