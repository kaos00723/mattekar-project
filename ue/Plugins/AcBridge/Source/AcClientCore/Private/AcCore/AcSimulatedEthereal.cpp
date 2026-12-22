#include "AcCore/AcSimulatedEthereal.h"

#include "AcCore/AcObjectUpdate.h"
#include "AcCore/AcRemoteMovement.h"
#include "AcCore/AcShadowState.h"

#include <algorithm>
#include <set>

namespace AcCore
{
	void FSimulatedEtherealMirror::Update(const FShadowState& World, const std::vector<FRemoteMovementSnapshot>& Remote,
		const std::vector<uint32_t>& HeldEthereal, std::vector<FSimulatedEtherealChange>& OutChanges)
	{
		OutChanges.clear();
		std::set<uint32_t> Candidates(HeldEthereal.begin(), HeldEthereal.end());
		for (const FRemoteMovementSnapshot& Snapshot : Remote)
		{
			if (Snapshot.HookEthereal)
			{
				Candidates.insert(Snapshot.ObjectId);
			}
		}
		for (const auto& [Id, Entry] : Published)
		{
			Candidates.insert(Id);
		}
		const std::map<uint32_t, FShadowObject>& Objects = World.GetObjects();
		for (const uint32_t Id : Candidates)
		{
			const auto Found = Objects.find(Id);
			if (Found == Objects.end())
			{
				Published.erase(Id);
				continue;
			}
			const FPhysicsDesc& Physics = Found->second.Description.Physics;
			const uint16_t Instance = Physics.Timestamps[8];
			const bool bServerEthereal = (Physics.State & ObjectPhysics::Ethereal) != 0;
			bool bEthereal = bServerEthereal;
			const auto Snapshot = std::lower_bound(Remote.begin(), Remote.end(), Id,
				[](const FRemoteMovementSnapshot& Item, uint32_t Key) { return Item.ObjectId < Key; });
			if (Snapshot != Remote.end() && Snapshot->ObjectId == Id && Snapshot->Instance == Instance &&
				Snapshot->HookEthereal)
			{
				bEthereal = *Snapshot->HookEthereal;
			}
			bEthereal |= std::binary_search(HeldEthereal.begin(), HeldEthereal.end(), Id);
			auto Sent = Published.find(Id);
			if (Sent != Published.end() && Sent->second.Instance != Instance)
			{
				// The sidecar made a new object for the new instance, which starts from the server's word.
				Published.erase(Sent);
				Sent = Published.end();
			}
			const bool bSidecarEthereal = Sent != Published.end() ? Sent->second.bEthereal : bServerEthereal;
			if (bEthereal != bSidecarEthereal)
			{
				OutChanges.push_back({Id, bEthereal});
				Published[Id] = {Instance, bEthereal};
			}
		}
	}
}
