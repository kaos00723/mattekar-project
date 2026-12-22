#include "AcWallReliefDepth.h"

#include "Chaos/TriangleMeshImplicitObject.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "HAL/PlatformTime.h"
#include "Materials/MaterialInterface.h"
#include "PhysicsEngine/BodySetup.h"
#include "StaticMeshResources.h"
#include "Util/AcMeshCollision.h"

/** Rays through cooked geometry are this many grid steps apart. */
static constexpr int32 CookedStride = 3;
/** A reading looks at the clock each time it has passed this many triangles or grid points: a few microseconds. */
static constexpr int32 WorkPerClockCheck = 1024;

/** The memory of the last grid let go. One is needed for every cloth measured, and taking a block this size from
 *  the system and giving it back can hold the game thread for 2 ms while a room streams in (#9177). */
static TArray<float> GSpareDepths;

/** Solid: not a flame, a leaf card, or a surface a kit hides behind its own stone. */
static bool IsSolidSlot(const UStaticMeshComponent& Mesh, int32 Slot, bool bWithCutouts)
{
	const UMaterialInterface* Material = Mesh.GetMaterial(Slot);
	const EBlendMode Blend = Material ? Material->GetBlendMode() : BLEND_Opaque;
	return Blend == BLEND_Opaque || (bWithCutouts && Blend == BLEND_Masked);
}

FAcWallReliefDepth::FAcWallReliefDepth(const FTransform& InFrame, const FVector2D& InMin, const FVector2D& InMax,
	double InSpacing, double InBehind, double InReach)
	: Frame(InFrame), Min(InMin), Behind(InBehind), Reach(InReach)
{
	const FVector2D Size = InMax - InMin;
	// Grids of one hanging turned different ways compare ray by ray, so rounding must not give one an extra row.
	Columns = FMath::Clamp(FMath::CeilToInt32(Size.X / InSpacing - UE_KINDA_SMALL_NUMBER), 1, 600) + 1;
	Rows = FMath::Clamp(FMath::CeilToInt32(Size.Y / InSpacing - UE_KINDA_SMALL_NUMBER), 1, 600) + 1;
	Step = FVector2D(Size.X / (Columns - 1), Size.Y / (Rows - 1));
	check(IsInGameThread());
	Depths = MoveTemp(GSpareDepths);
	Depths.SetNumUninitialized(Columns * Rows, EAllowShrinking::No);
	for (float& Depth : Depths)
	{
		Depth = Nothing;
	}
}

FAcWallReliefDepth::~FAcWallReliefDepth()
{
	// The collector may let the last holder go from another thread.
	if (IsInGameThread() && Depths.Max() > GSpareDepths.Max())
	{
		GSpareDepths = MoveTemp(Depths);
	}
}

FVector FAcWallReliefDepth::GetFramePoint(int32 Index, double Depth) const
{
	return FVector(Min.X + Step.X * (Index % Columns), Depth, Min.Y + Step.Y * (Index / Columns));
}

FBox FAcWallReliefDepth::GetRegion(const FTransform& ToWorld) const
{
	const FBox Region(FVector(Min.X, Behind, Min.Y), FVector(Min.X + Step.X * (Columns - 1), Reach, Min.Y + Step.Y * (Rows - 1)));
	return Region.TransformBy(Frame.ToMatrixWithScale() * ToWorld.ToInverseMatrixWithScale());
}

void FAcWallReliefDepth::Add(const UStaticMeshComponent& Mesh)
{
	const UInstancedStaticMeshComponent* Instances = Cast<UInstancedStaticMeshComponent>(&Mesh);
	if (!Instances || !Mesh.GetStaticMesh())
	{
		Add(Mesh, Mesh.GetComponentTransform());
		return;
	}
	const FBox Box = Mesh.GetStaticMesh()->GetBoundingBox();
	for (int32 Index = 0; Index < Instances->GetInstanceCount(); ++Index)
	{
		FTransform ToWorld;
		// Most of a room's repeated stones stand nowhere near this wall.
		if (Instances->GetInstanceTransform(Index, ToWorld, /*bWorldSpace=*/true) && Box.Intersect(GetRegion(ToWorld)))
		{
			Add(Mesh, ToWorld);
		}
	}
}

void FAcWallReliefDepth::Add(const UStaticMeshComponent& Mesh, const FTransform& ToWorld, bool bWithCutouts)
{
	if (!Mesh.GetStaticMesh())
	{
		return;
	}
	FPiece& Piece = Pieces.AddDefaulted_GetRef();
	Piece.Mesh = Mesh.GetStaticMesh();
	Piece.ToWorld = ToWorld;
	for (int32 Slot = 0; Slot < Mesh.GetNumMaterials(); ++Slot)
	{
		Piece.Solid.Add(IsSolidSlot(Mesh, Slot, bWithCutouts));
	}
}

bool FAcWallReliefDepth::Read(double UntilSeconds)
{
	for (; Current < Pieces.Num(); ++Current)
	{
		FPiece& Piece = Pieces[Current];
		UStaticMesh* Mesh = Piece.Mesh.Get();
		// The flag decides, not the data: the editor keeps every CPU copy, a cooked build only the flagged ones.
		if (Mesh && !(Mesh->bAllowCPUAccess ? ReadTriangles(Piece, *Mesh, UntilSeconds) : ReadCookedGeometry(Piece, *Mesh, UntilSeconds)))
		{
			return false;
		}
	}
	return true;
}

bool FAcWallReliefDepth::ReadTriangles(FPiece& Piece, const UStaticMesh& Mesh, double UntilSeconds)
{
	const FStaticMeshRenderData* Data = Mesh.GetRenderData();
	if (!Data || Data->LODResources.IsEmpty())
	{
		return true;
	}
	const FStaticMeshLODResources& Lod = Data->LODResources[0];
	const FPositionVertexBuffer& Positions = Lod.VertexBuffers.PositionVertexBuffer;
	if (!Positions.GetVertexData() || !Lod.IndexBuffer.GetAllowCPUAccess())
	{
		return true;
	}
	bHasRead = true;
	const FMatrix ToFrame = Piece.ToWorld.ToMatrixWithScale() * Frame.ToInverseMatrixWithScale();
	const FBox3f Near(GetRegion(Piece.ToWorld));
	const FIndexArrayView Indices = Lod.IndexBuffer.GetArrayView();
	int32 Work = 0;
	for (; Piece.Part < Lod.Sections.Num(); ++Piece.Part, Piece.Next = 0)
	{
		const FStaticMeshSection& Section = Lod.Sections[Piece.Part];
		if (Piece.Solid.IsValidIndex(Section.MaterialIndex) && !Piece.Solid[Section.MaterialIndex])
		{
			continue;
		}
		const int32 End = FMath::Min<int32>(Section.FirstIndex + Section.NumTriangles * 3, Indices.Num());
		for (int32 First = Section.FirstIndex + Piece.Next * 3; First + 2 < End; First += 3)
		{
			if (Work >= WorkPerClockCheck)
			{
				Work = 0;
				if (FPlatformTime::Seconds() >= UntilSeconds)
				{
					Piece.Next = (First - Section.FirstIndex) / 3;
					return false;
				}
			}
			++Work;
			const FVector3f& A = Positions.VertexPosition(Indices[First]);
			const FVector3f& B = Positions.VertexPosition(Indices[First + 1]);
			const FVector3f& C = Positions.VertexPosition(Indices[First + 2]);
			// A room's stone is hundreds of thousands of triangles; almost all of them stop here.
			if (FBox3f(FVector3f::Min3(A, B, C), FVector3f::Max3(A, B, C)).Intersect(Near))
			{
				const FVector P = ToFrame.TransformPosition(FVector(A));
				const FVector Q = ToFrame.TransformPosition(FVector(B));
				const FVector R = ToFrame.TransformPosition(FVector(C));
				while (!AddTriangle(P, Q, R, Piece.Row, Work))
				{
					Work = 0;
					if (FPlatformTime::Seconds() >= UntilSeconds)
					{
						Piece.Next = (First - Section.FirstIndex) / 3;
						return false;
					}
				}
				Piece.Row = 0;
			}
		}
	}
	return true;
}

bool FAcWallReliefDepth::AddTriangle(const FVector& P, const FVector& Q, const FVector& R, int32& NextRow, int32& InOutWork)
{
	const double Area = (Q.X - P.X) * (R.Z - P.Z) - (R.X - P.X) * (Q.Z - P.Z);
	if (FMath::Abs(Area) < UE_KINDA_SMALL_NUMBER)
	{
		return true;
	}
	const int32 FirstColumn = FMath::Max(0, FMath::CeilToInt32((FMath::Min3(P.X, Q.X, R.X) - Min.X) / Step.X));
	const int32 LastColumn = FMath::Min(Columns - 1, FMath::FloorToInt32((FMath::Max3(P.X, Q.X, R.X) - Min.X) / Step.X));
	const int32 FirstRow = FMath::Max(NextRow, FMath::CeilToInt32((FMath::Min3(P.Z, Q.Z, R.Z) - Min.Y) / Step.Y));
	const int32 LastRow = FMath::Min(Rows - 1, FMath::FloorToInt32((FMath::Max3(P.Z, Q.Z, R.Z) - Min.Y) / Step.Y));
	for (int32 Row = FirstRow; Row <= LastRow; ++Row)
	{
		if (InOutWork >= WorkPerClockCheck)
		{
			NextRow = Row;
			return false;
		}
		InOutWork += FMath::Max(0, LastColumn - FirstColumn + 1);
		for (int32 Column = FirstColumn; Column <= LastColumn; ++Column)
		{
			const int32 Index = Row * Columns + Column;
			const FVector Point = GetFramePoint(Index, 0.0);
			const double V = ((Point.X - P.X) * (R.Z - P.Z) - (R.X - P.X) * (Point.Z - P.Z)) / Area;
			const double W = ((Q.X - P.X) * (Point.Z - P.Z) - (Point.X - P.X) * (Q.Z - P.Z)) / Area;
			if (V < 0.0 || W < 0.0 || V + W > 1.0)
			{
				continue;
			}
			const double Depth = P.Y + V * (Q.Y - P.Y) + W * (R.Y - P.Y);
			if (Depth >= Behind && Depth <= Reach)
			{
				Raise(Index, Depth);
			}
		}
	}
	return true;
}

bool FAcWallReliefDepth::ReadCookedGeometry(FPiece& Piece, UStaticMesh& Mesh, double UntilSeconds)
{
	AcUtil::PrepareCameraBodySetup(&Mesh);
	UBodySetup* Body = Mesh.GetBodySetup();
	if (!Body || Piece.Solid.Contains(false))
	{
		return true;
	}
	Body->CreatePhysicsMeshes();
	for (; Piece.Part < Body->TriMeshGeometries.Num(); ++Piece.Part, Piece.Next = 0)
	{
		const Chaos::FTriangleMeshImplicitObjectPtr& Geometry = Body->TriMeshGeometries[Piece.Part];
		if (!Geometry)
		{
			continue;
		}
		bHasRead = true;
		for (int32& Row = Piece.Next; Row < Rows; Row += CookedStride)
		{
			if (FPlatformTime::Seconds() >= UntilSeconds)
			{
				return false;
			}
			for (int32 Column = 0; Column < Columns; Column += CookedStride)
			{
				// The ray stands for the block of grid points it is the middle of.
				const int32 LastRow = FMath::Min(Row + CookedStride, Rows) - 1;
				const int32 LastColumn = FMath::Min(Column + CookedStride, Columns) - 1;
				const int32 Middle = (Row + LastRow) / 2 * Columns + (Column + LastColumn) / 2;
				const FVector Start = Piece.ToWorld.InverseTransformPosition(Frame.TransformPosition(GetFramePoint(Middle, Reach)));
				const FVector Ray = Piece.ToWorld.InverseTransformPosition(Frame.TransformPosition(GetFramePoint(Middle, Behind))) - Start;
				const double Length = Ray.Size();
				Chaos::FReal Time = 0.0;
				Chaos::FVec3 Position;
				Chaos::FVec3 Normal;
				int32 Face = INDEX_NONE;
				if (Length <= UE_KINDA_SMALL_NUMBER ||
					!Geometry->Raycast(Start, Ray / Length, Length, 0.0, Time, Position, Normal, Face))
				{
					continue;
				}
				const double Depth = FMath::Lerp(Reach, Behind, Time / Length);
				for (int32 Y = Row; Y <= LastRow; ++Y)
				{
					for (int32 X = Column; X <= LastColumn; ++X)
					{
						Raise(Y * Columns + X, Depth);
					}
				}
			}
		}
	}
	return true;
}
