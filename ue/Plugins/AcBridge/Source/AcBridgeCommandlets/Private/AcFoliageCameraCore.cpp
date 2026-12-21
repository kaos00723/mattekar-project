#include "AcFoliageCameraCore.h"

#include "AcFoliageCanopy.h"
#include "AcFoliageTrunkCore.h"

#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "PhysicsEngine/AggregateGeom.h"
#include "PhysicsEngine/BodySetup.h"
#include "StaticMeshResources.h"

bool AcFoliageCameraCore::IsFoliageMaterial(const UMaterialInterface* Material)
{
	// Every Remastered tree, palm, fir, fern and shrub shades its foliage so. Two-sided masked alone is not
	// enough: doors, reed window shades and hung town dressing are cut out that way too.
	return Material && Material->GetShadingModels().HasShadingModel(MSM_TwoSidedFoliage);
}

bool AcFoliageCameraCore::IsFoliageMesh(const UStaticMesh& Mesh)
{
	// Any slot, drawn or not: a tree with modelled branches draws more bark than leaves, and its winter
	// build keeps the leaf slot while drawing bark alone.
	for (const FStaticMaterial& Slot : Mesh.GetStaticMaterials())
	{
		if (IsFoliageMaterial(Slot.MaterialInterface))
		{
			return true;
		}
	}
	return false;
}

bool AcFoliageCameraCore::HasAuthoredCore(const UBodySetup& BodySetup)
{
	if (BodySetup.CollisionTraceFlag != CTF_UseSimpleAsComplex)
	{
		return false;
	}
	for (int32 Index = 0; Index < BodySetup.AggGeom.GetElementCount(); ++Index)
	{
		const FKShapeElem* Element = BodySetup.AggGeom.GetElement(Index);
		if (Element && Element->GetName() != FName(AcFoliageTrunkCore::DerivedElementName))
		{
			return true;
		}
	}
	return false;
}


static bool SameCore(const FKAggregateGeom& Current, const TArray<FKConvexElem>& Core)
{
	if (Current.GetElementCount() != Core.Num() || Current.ConvexElems.Num() != Core.Num())
	{
		return false;
	}
	for (int32 Index = 0; Index < Core.Num(); ++Index)
	{
		if (Current.ConvexElems[Index].VertexData != Core[Index].VertexData)
		{
			return false;
		}
	}
	return true;
}

const UAcFoliageCanopy* AcFoliageCameraCore::FindCanopy(const UStaticMesh& Mesh)
{
	if (const TArray<UAssetUserData*>* UserData = Mesh.GetAssetUserDataArray())
	{
		for (const UAssetUserData* Data : *UserData)
		{
			if (const UAcFoliageCanopy* Canopy = Cast<UAcFoliageCanopy>(Data))
			{
				return Canopy;
			}
		}
	}
	return nullptr;
}

// The canopy is the leaves weather sees: the triangles of the mesh's foliage-shaded sections.
static bool ApplyCanopy(UStaticMesh& Mesh, const FStaticMeshLODResources& Lod, TConstArrayView<FVector3f> Positions,
	TConstArrayView<uint32> Indices)
{
	const TArray<FStaticMaterial>& Materials = Mesh.GetStaticMaterials();
	TArray<uint32> FoliageIndices;
	for (const FStaticMeshSection& Section : Lod.Sections)
	{
		if (!Materials.IsValidIndex(Section.MaterialIndex) ||
			!AcFoliageCameraCore::IsFoliageMaterial(Materials[Section.MaterialIndex].MaterialInterface))
		{
			continue;
		}
		const int32 First = static_cast<int32>(Section.FirstIndex);
		const int32 Count = static_cast<int32>(Section.NumTriangles) * 3;
		if (First >= 0 && First + Count <= Indices.Num())
		{
			FoliageIndices.Append(Indices.Slice(First, Count));
		}
	}
	UAcFoliageCanopy* Canopy = NewObject<UAcFoliageCanopy>(&Mesh);
	Canopy->Build(Positions, FoliageIndices);
	const UAcFoliageCanopy* Current = AcFoliageCameraCore::FindCanopy(Mesh);
	if (Current && Current->IsSameAs(*Canopy))
	{
		Canopy->MarkAsGarbage();
		return false;
	}
	Mesh.RemoveUserDataOfClass(UAcFoliageCanopy::StaticClass());
	Mesh.AddAssetUserData(Canopy);
	return true;
}

bool AcFoliageCameraCore::ApplyFoliageCollision(UStaticMesh& Mesh)
{
	if (!IsFoliageMesh(Mesh))
	{
		return false;
	}
	const FStaticMeshRenderData* RenderData = Mesh.GetRenderData();
	if (!RenderData || RenderData->LODResources.IsEmpty())
	{
		return false;
	}
	const FStaticMeshLODResources& Lod = RenderData->LODResources[0];
	const FPositionVertexBuffer& PositionBuffer = Lod.VertexBuffers.PositionVertexBuffer;
	TArray<FVector3f> Positions;
	Positions.Reserve(PositionBuffer.GetNumVertices());
	for (uint32 Vertex = 0; Vertex < PositionBuffer.GetNumVertices(); ++Vertex)
	{
		Positions.Add(PositionBuffer.VertexPosition(Vertex));
	}
	TArray<uint32> Indices;
	Lod.IndexBuffer.GetCopy(Indices);
	const bool bCanopyChanged = ApplyCanopy(Mesh, Lod, Positions, Indices);

	if (!Mesh.GetBodySetup())
	{
		Mesh.CreateBodySetup();
	}
	UBodySetup* BodySetup = Mesh.GetBodySetup();
	if (!BodySetup || HasAuthoredCore(*BodySetup))
	{
		return bCanopyChanged;
	}
	TArray<FKConvexElem> Core = AcFoliageTrunkCore::DeriveTrunkCore(Positions, Indices);
	if (BodySetup->CollisionTraceFlag == CTF_UseSimpleAsComplex && SameCore(BodySetup->AggGeom, Core))
	{
		return bCanopyChanged;
	}
	BodySetup->AggGeom.EmptyElements();
	BodySetup->AggGeom.ConvexElems = MoveTemp(Core);
	BodySetup->CollisionTraceFlag = CTF_UseSimpleAsComplex;
	BodySetup->bNeverNeedsCookedCollisionData = false;
	BodySetup->InvalidatePhysicsData();
	BodySetup->CreatePhysicsMeshes();
	return true;
}
