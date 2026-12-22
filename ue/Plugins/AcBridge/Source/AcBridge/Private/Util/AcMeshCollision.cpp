#include "Util/AcMeshCollision.h"

#include "AcBridgeLog.h"
#include "AcFoliageCanopy.h"
#include "AcFoliageTrunkCore.h"
#include "AcStretchedHideComponent.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/HitResult.h"
#include "Engine/StaticMesh.h"
#include "MaterialShared.h"
#include "Materials/MaterialInterface.h"
#include "PhysicsEngine/BodySetup.h"
#include "StaticMeshResources.h"
#include "UObject/Package.h"
#include "UObject/UObjectIterator.h"

namespace AcUtil
{
	bool IsHiddenCameraBody(const UPrimitiveComponent& Component)
	{
		return Component.ComponentHasTag(CameraProxyTag) || Component.ComponentHasTag(ArtPreviewCameraBodyTag);
	}

	void PrepareCameraBodySetup(UStaticMesh* StaticMesh)
	{
		UBodySetup* BodySetup = StaticMesh ? StaticMesh->GetBodySetup() : nullptr;
		if (!BodySetup)
		{
			return;
		}
		// A saved simple-as-complex body is the mesh's deliberate camera core, an empty one included: a
		// foliage mesh with no trunk thick enough to stop the camera (AcFoliageCameraCore) saves it so.
		const bool bAuthoredCore = BodySetup->CollisionTraceFlag == CTF_UseSimpleAsComplex;
		if (!bAuthoredCore && BodySetup->CollisionTraceFlag != CTF_UseComplexAsSimple)
		{
			BodySetup->CollisionTraceFlag = CTF_UseComplexAsSimple;
		}
		if (!BodySetup->bDoubleSidedGeometry)
		{
			BodySetup->bDoubleSidedGeometry = true;
		}
	}

	// Removing simple hulls on import still leaves the triangle query above. Keep that query
	// (or an authored core) for weather, but let the camera pass through thin WorldArt on
	// every placement route, including scenery instances. Never infer this from blend mode.
	static bool IsThinDressing(const UStaticMesh* Mesh)
	{
		if (!Mesh || Mesh->HasAnyFlags(RF_Transient))
		{
			return false;
		}
		const FNameBuilder PackageName(Mesh->GetOutermost()->GetFName());
		const FStringView Path = PackageName.ToView();
		constexpr FStringView Root = TEXTVIEW("/Game/Mattekar/Rendition/WorldArt/");
		if (!Path.StartsWith(Root))
		{
			return false;
		}
		// Vines and other trunkless foliage already save an empty camera core. Make the
		// component policy agree with the absence of a body, including for the camera audit.
		const UBodySetup* Body = Mesh->GetBodySetup();
		if (Body && Body->CollisionTraceFlag == CTF_UseSimpleAsComplex && Body->AggGeom.GetElementCount() == 0)
		{
			return true;
		}
		const FStringView Asset = Path.RightChop(Root.Len());
		return Asset.StartsWith(TEXTVIEW("HangingRoots/")) || Asset.StartsWith(TEXTVIEW("SilkWebs/")) ||
			Asset.StartsWith(TEXTVIEW("SilkPods/")) || Asset.StartsWith(TEXTVIEW("TornHangings/")) ||
			Asset.StartsWith(TEXTVIEW("AcademyBanner/")) || Asset.StartsWith(TEXTVIEW("Stains/")) ||
			Asset.StartsWith(TEXTVIEW("FlowerStalks/")) || Asset.StartsWith(TEXTVIEW("MossBlooms/")) ||
			Asset.StartsWith(TEXTVIEW("FringedBulbs/")) ||
			(Asset.StartsWith(TEXTVIEW("SpottedFans/Plants/")) && Asset.EndsWith(TEXTVIEW("Fin"))) ||
			(Asset.StartsWith(TEXTVIEW("CloudScenery/Plants/")) && !Asset.EndsWith(TEXTVIEW("Palm")) &&
				!Asset.EndsWith(TEXTVIEW("Tree")));
	}

	void EnableCameraCollision(UStaticMeshComponent* Mesh)
	{
		if (Mesh == nullptr)
		{
			return;
		}
		PrepareCameraBody(*Mesh);
		Mesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		Mesh->SetCollisionResponseToChannel(ECC_GameTraceChannel1, ECR_Block); // WeatherBlocker
		// Existing registered components already built a body using their earlier defaults and must
		// recreate it. A streaming component configured before RegisterComponent has no body yet;
		// registration will build it once with the final flags and responses, avoiding a duplicate
		// synchronous complex-collision build on the game thread.
		if (Mesh->IsRegistered())
		{
			Mesh->RecreatePhysicsState();
		}
	}

	bool UseNativeFoliageCameraCore(UStaticMesh& StaticMesh)
	{
		if (StaticMesh.GetAssetUserData<UAcFoliageCanopy>())
		{
			return true;
		}
		// Only a mesh built at run time from the DATs: a saved mesh carries whatever camera body its import
		// or editor save gave it.
		if (!StaticMesh.HasAnyFlags(RF_Transient))
		{
			return false;
		}
		UBodySetup* BodySetup = StaticMesh.GetBodySetup();
		const FStaticMeshRenderData* RenderData = StaticMesh.GetRenderData();
		if (!BodySetup || BodySetup->CollisionTraceFlag == CTF_UseSimpleAsComplex || !RenderData ||
			RenderData->LODResources.IsEmpty())
		{
			return false;
		}
		const FStaticMeshLODResources& Lod = RenderData->LODResources[0];
		if (!Lod.IndexBuffer.GetAllowCPUAccess())
		{
			return false;
		}
		// Native foliage draws its leaves, fronds and needles as cut-out (masked) surfaces. Its trunk may be
		// opaque bark or share the leaves' cut-out texture, so the sections only say that it is a plant: the
		// core comes from the geometry, as for Remastered foliage.
		const TArray<FStaticMaterial>& Materials = StaticMesh.GetStaticMaterials();
		const FIndexArrayView Indices = Lod.IndexBuffer.GetArrayView();
		TArray<uint32> AllIndices;
		TArray<uint32> LeafIndices;
		AllIndices.Reserve(Indices.Num());
		for (const FStaticMeshSection& Section : Lod.Sections)
		{
			const UMaterialInterface* Material = Materials.IsValidIndex(Section.MaterialIndex)
				? Materials[Section.MaterialIndex].MaterialInterface.Get() : nullptr;
			const bool bLeaves = Material && Material->GetBlendMode() == BLEND_Masked;
			const int32 End = FMath::Min<int32>(Section.FirstIndex + Section.NumTriangles * 3, Indices.Num());
			for (int32 Index = Section.FirstIndex; Index < End; ++Index)
			{
				AllIndices.Add(Indices[Index]);
				if (bLeaves)
				{
					LeafIndices.Add(Indices[Index]);
				}
			}
		}
		if (LeafIndices.IsEmpty())
		{
			return false;
		}
		const double StartSeconds = FPlatformTime::Seconds();
		const FPositionVertexBuffer& PositionBuffer = Lod.VertexBuffers.PositionVertexBuffer;
		TArray<FVector3f> Positions;
		Positions.Reserve(PositionBuffer.GetNumVertices());
		for (uint32 Vertex = 0; Vertex < PositionBuffer.GetNumVertices(); ++Vertex)
		{
			Positions.Add(PositionBuffer.VertexPosition(Vertex));
		}
		UAcFoliageCanopy* Canopy = NewObject<UAcFoliageCanopy>(&StaticMesh, NAME_None, RF_Transient);
		Canopy->Build(Positions, LeafIndices);
		StaticMesh.AddAssetUserData(Canopy);
		// Cooked at run time like the trimesh it replaces. A body another placement already built from the
		// render triangles is invalidated; the next one is built from the core.
		const bool bBodyInUse = BodySetup->bCreatedPhysicsMeshes;
		BodySetup->AggGeom.EmptyElements();
		BodySetup->AggGeom.ConvexElems = AcFoliageTrunkCore::DeriveTrunkCore(Positions, AllIndices);
		BodySetup->CollisionTraceFlag = CTF_UseSimpleAsComplex;
		BodySetup->bNeverNeedsCookedCollisionData = false;
		BodySetup->InvalidatePhysicsData();
		BodySetup->CreatePhysicsMeshes();
		// A component already built its body from the render triangles (another placement path sharing the
		// mesh registered first): rebuild it from the core. The scenery path converts before it registers,
		// so this walk is rare.
		if (bBodyInUse)
		{
			for (TObjectIterator<UStaticMeshComponent> It; It; ++It)
			{
				if (It->GetStaticMesh() == &StaticMesh && It->IsPhysicsStateCreated())
				{
					It->RecreatePhysicsState();
				}
			}
		}
		UE_LOG(LogAcCamera, Verbose, TEXT("native foliage camera core: mesh=%s triangles=%d hulls=%d ms=%.2f"),
			*StaticMesh.GetName(), AllIndices.Num() / 3, BodySetup->AggGeom.ConvexElems.Num(),
			(FPlatformTime::Seconds() - StartSeconds) * 1000.0);
		return true;
	}

	void PrepareCameraBody(UStaticMeshComponent& Mesh)
	{
		PrepareCameraBodySetup(Mesh.GetStaticMesh());
		Mesh.SetCollisionObjectType(ECC_WorldStatic);
		Mesh.SetCollisionResponseToAllChannels(ECR_Ignore);
		if (IsThinDressing(Mesh.GetStaticMesh()))
		{
			OptOutOfCameraCollision(Mesh);
			return;
		}
		Mesh.SetCollisionResponseToChannel(ECC_Camera, ECR_Block);
		Mesh.ComponentTags.Remove(NoCameraCollisionTag);
	}

	void UseCameraCore(UStaticMeshComponent& Mesh, const FKBoxElem& Core)
	{
		UStaticMesh* StaticMesh = Mesh.GetStaticMesh();
		UBodySetup* BodySetup = StaticMesh ? StaticMesh->GetBodySetup() : nullptr;
		if (!BodySetup)
		{
			return;
		}
		if (BodySetup->CollisionTraceFlag == CTF_UseSimpleAsComplex && BodySetup->AggGeom.GetElementCount() > 0)
		{
			return;
		}
		BodySetup->AggGeom.EmptyElements();
		BodySetup->AggGeom.BoxElems.Add(Core);
		BodySetup->CollisionTraceFlag = CTF_UseSimpleAsComplex;
		BodySetup->InvalidatePhysicsData();
		BodySetup->CreatePhysicsMeshes();
		if (Mesh.IsRegistered())
		{
			Mesh.RecreatePhysicsState();
		}
	}

	void UseBoundsAsCameraCore(UStaticMeshComponent& Mesh)
	{
		const UStaticMesh* StaticMesh = Mesh.GetStaticMesh();
		if (!StaticMesh)
		{
			return;
		}
		const FBox Bounds = StaticMesh->GetBoundingBox();
		const FVector Size = Bounds.GetSize();
		FKBoxElem Core(Size.X, Size.Y, Size.Z);
		Core.Center = Bounds.GetCenter();
		UseCameraCore(Mesh, Core);
	}

	void OptOutOfCameraCollision(UPrimitiveComponent& Mesh)
	{
		Mesh.SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
		Mesh.ComponentTags.AddUnique(NoCameraCollisionTag);
	}

	void SetDrawnWithCameraBody(UPrimitiveComponent& Mesh, bool bDrawn)
	{
		Mesh.SetVisibility(bDrawn);
		const ECollisionEnabled::Type Wanted = bDrawn && Mesh.GetCollisionResponseToChannel(ECC_Camera) == ECR_Block
			? ECollisionEnabled::QueryOnly : ECollisionEnabled::NoCollision;
		if (Mesh.GetCollisionEnabled() != Wanted)
		{
			Mesh.SetCollisionEnabled(Wanted);
		}
	}

	void ReleaseSourceCamera(UPrimitiveComponent& Source, bool& bInOutSourceBlockedCamera)
	{
		const ECollisionResponse Response = Source.GetCollisionResponseToChannel(ECC_Camera);
		if (IsHiddenCameraBody(Source) || Response == ECR_Ignore)
		{
			return;
		}
		bInOutSourceBlockedCamera = Response == ECR_Block;
		Source.SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	}

	void RestoreSourceCamera(UPrimitiveComponent& Source, bool& bInOutSourceBlockedCamera)
	{
		if (bInOutSourceBlockedCamera)
		{
			Source.SetCollisionResponseToChannel(ECC_Camera, ECR_Block);
			bInOutSourceBlockedCamera = false;
		}
	}

	bool LacksCameraBody(const UPrimitiveComponent& Mesh)
	{
		if (!Mesh.IsVisible() || Mesh.ComponentHasTag(NoCameraCollisionTag))
		{
			return false;
		}
		return !CollisionEnabledHasQuery(Mesh.GetCollisionEnabled()) ||
			Mesh.GetCollisionResponseToChannel(ECC_Camera) != ECR_Block;
	}

	bool IsOpaqueCameraBlocker(const FHitResult& Hit)
	{
		const UPrimitiveComponent* Component = Hit.GetComponent();
		if (Component == nullptr || (!Component->IsVisible() && !IsHiddenCameraBody(*Component)))
		{
			return false;
		}
		int32 SectionIndex = INDEX_NONE;
		if (UMaterialInterface* Material = Component->GetMaterialFromCollisionFaceIndex(
			Hit.FaceIndex, SectionIndex))
		{
			return !IsTranslucentBlendMode(Material->GetBlendMode()) &&
				!UAcStretchedHideComponent::IsHideSection(*Component, SectionIndex);
		}
		return true;
	}
}
