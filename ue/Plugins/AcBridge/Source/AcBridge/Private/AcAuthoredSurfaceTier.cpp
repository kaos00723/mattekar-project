#include "AcAuthoredSurfaceTier.h"
#include "AcAssetLibrary.h"
#include "AcBridgeSubsystem.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"

UAcAssetLibrary* FAcAuthoredSurfaceTier::BeginRefresh(const UObject& WorldContext)
{
	UAcAssetLibrary* Assets = Library.Get();
	if (!Assets)
	{
		const UWorld* World = WorldContext.GetWorld();
		UAcBridgeSubsystem* Bridge = World ? World->GetSubsystem<UAcBridgeSubsystem>() : nullptr;
		Assets = Bridge ? Bridge->GetDomain<UAcAssetLibrary>() : nullptr;
		Library = Assets;
	}
	if (!Assets || Assets->GetAuthoredSurfaceMaterialGeneration() == Generation) { return nullptr; }
	Generation = Assets->GetAuthoredSurfaceMaterialGeneration();
	return Assets;
}

void FAcAuthoredSurfaceTier::RememberAuthored(const UStaticMeshComponent& Mesh)
{
	const UStaticMesh* Asset = Mesh.GetStaticMesh();
	if (!Asset) { return; }
	for (int32 Slot = 0; Slot < Mesh.GetNumMaterials(); ++Slot)
	{
		if (UMaterialInterface* Authored = Asset->GetMaterial(Slot)) { Remember(Authored, Authored); }
	}
}

void FAcAuthoredSurfaceTier::RefreshMesh(UStaticMeshComponent& Mesh, UAcAssetLibrary& Assets, UMaterialInterface* FirstSlotFinish)
{
	const UStaticMesh* Asset = Mesh.GetStaticMesh();
	if (!Asset) { return; }
	for (int32 Slot = 0; Slot < Mesh.GetNumMaterials(); ++Slot)
	{
		UMaterialInterface* Authored = Slot == 0 && FirstSlotFinish ? FirstSlotFinish : Asset->GetMaterial(Slot);
		UMaterialInterface* Current = Mesh.GetMaterial(Slot);
		if (!Authored || !Current) { continue; }
		// The owner may have assigned the slot a finish other than its mesh's own (the sanctuary's room copy):
		// follow the finish the slot wears, never put the mesh's back over it.
		if (Current != Authored) { Authored = AppliedMaterials.FindRef(Current).Get(); }
		if (!Authored) { continue; }
		UMaterialInterface* Desired = Assets.ResolveSurfaceShaderMaterial(Authored);
		Remember(Authored, Authored);
		Remember(Desired, Authored);
		if (Desired != Current) { Mesh.SetMaterial(Slot, Desired); }
	}
}

bool FAcAuthoredSurfaceTier::IsOwn(const UMaterialInterface* Material, const UMaterialInterface* Authored) const
{
	return Material && Authored && (Material == Authored || AppliedMaterials.FindRef(Material).Get() == Authored);
}
