#include "AcCompositePartArt.h"

#include "AcRuntimeRigidAnimation.h"
#include "AcSetupPartTable.h"
#include "Engine/StaticMesh.h"

FTransform AcCompositePartArt::Fit(uint32 GfxId, const UStaticMesh& Mesh)
{
	// A runtime retail mesh is transient; only a catalog model is an asset.
	if (GfxId == 0x01003693 && Mesh.IsAsset())
	{
		// The model fills the retail card, but the card's painted sprig covers about 70% of it, off centre. Scaled
		// about that patch, with its underside kept on the table.
		return FTransform(FQuat::Identity, FVector(-0.7, -0.5, -0.35), FVector(0.7));
	}
	return FTransform::Identity;
}

void AcCompositePartArt::AddModels(uint32 ModelId, TSet<uint32>& Seen, TArray<uint32>& Models)
{
	bool bAlreadySeen = false;
	Seen.Add(ModelId, &bAlreadySeen);
	if (bAlreadySeen) { return; }
	Models.Add(ModelId);
	const FAcRuntimeRigidRigData* Table = (ModelId >> 24) == 0x02 ? AcSetupPartTable::Find(ModelId) : nullptr;
	if (!Table) { return; }
	for (const FAcRuntimeRigidPart& Part : Table->Parts)
	{
		if (IsPart(Part.GfxId)) { AddModels(Part.GfxId, Seen, Models); }
	}
}
