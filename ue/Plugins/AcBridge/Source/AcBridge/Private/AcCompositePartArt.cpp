#include "AcCompositePartArt.h"

#include "AcRuntimeRigidAnimation.h"
#include "AcSetupPartTable.h"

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
