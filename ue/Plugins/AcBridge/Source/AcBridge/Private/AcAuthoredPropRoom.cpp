#include "AcAuthoredPropComponent.h"

#include "AcAuthoredPropPolicy.h"
#include "AcDungeonFrame.h"
#include "AcOlthoiWholeRoom.h"
#include "AcOlthoiTunnel.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Materials/MaterialInterface.h"

bool UAcAuthoredPropComponent::IsRoomAllowed() const
{
	const AcAuthoredProp::ERole Role = AcAuthoredProp::Role(Identity);
	if (!AcAuthoredProp::IsOlthoiRoomFixture(Role)) { return true; }
	// Recomputed every update: the kit binds its room asynchronously, and World Art Classic or a
	// cell streaming out hands the room, and so this fixture, back to retail.
	const UMeshComponent* Shell = RoomShell.Get();
	if (!Shell || !AcOlthoiWholeRoom::OwnsLighting(*Shell)) { return false; }
	if (AcAuthoredProp::RequiresOlthoiCellPlacement(Role))
	{
		return Source->IsA<UStaticMeshComponent>() && !Source->IsA<UInstancedStaticMeshComponent>();
	}
	if (Role == AcAuthoredProp::ERole::OlthoiFlowstonePair) { return Shell->ComponentHasTag(AcOlthoiTunnel::BendTag); }
	if (Role == AcAuthoredProp::ERole::OlthoiCeilingFan)
	{
		return Shell->ComponentHasTag(AcOlthoiTunnel::JunctionTag) || Shell->ComponentHasTag(AcOlthoiTunnel::SingleArmYTag);
	}
	return true;
}

void UAcAuthoredPropComponent::RefreshFrameFinish()
{
	// Generation can finish after the post streams in. Rebuild on a change so
	// the normal material tier and weather bindings wrap the room's finish.
	const UMeshComponent* Shell = RoomShell.Get();
	UMaterialInterface* Finish = Shell && AcDungeonFrame::IsTimber(Identity) ? UAcDungeonFrameFinish::Find(*Shell) : nullptr;
	if (FrameFinish == Finish) { return; }
	if (!Parts.IsEmpty())
	{
		Restore();
		ClearParts();
		bLoadAttempted = false;
	}
	FrameFinish = Finish;
}
