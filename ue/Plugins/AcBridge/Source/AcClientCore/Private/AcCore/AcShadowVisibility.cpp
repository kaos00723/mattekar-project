#include "AcCore/AcShadowState.h"

#include <algorithm>
#include <cstdlib>
#include <iterator>

namespace AcCore
{
	// Outdoors, and from a cell that sees outside, the server tracks only the player's landblock and its eight
	// neighbours (ACE's ObjCell::IsVisible and GetBlockDist <= 1; GDLE's ExchangePVS sends those when the player enters
	// a landblock). Past that it forgets an object and sends no delete when it decays, so the client forgets it too.
	// Retail kept its whole LScape (mid_radius 5), but against these servers that left corpses ghosting (#8244).
	static constexpr int32_t VisibilityLandblockRadius = 1;
	// CObjectMaint::AddObjectToBeDestroyed waits 25 s. ACE forgets an object only on the player's next heartbeat (about
	// 5 s) after that, and an object it still knows is not sent again when it comes back into view, so the client waits
	// longer than the server: 25 s, plus the heartbeat, plus the client's own 1 s check. GDLE re-sends any object it has
	// not sent in the last 25 s, so the longer wait is safe there too.
	static constexpr double VisibilityGraceSeconds = 31.0;

	static bool IsOutsideVisibility(uint32_t Cell, uint32_t Center, const std::vector<uint16_t>* EnclosedVisibleCells)
	{
		// CEnvCell::grab_visible_cells keeps only an enclosed cell and its stab list; flush_cells releases every
		// other interior cell. ACE mirrors it and sends no delete for a corpse that decays there (#8244).
		constexpr uint32_t FirstInteriorCell = 0x0100u;
		if (EnclosedVisibleCells && (Cell & 0xFFFFu) >= FirstInteriorCell && Cell != Center)
		{
			return (Cell >> 16) != (Center >> 16) || std::find(EnclosedVisibleCells->begin(),
				EnclosedVisibleCells->end(), static_cast<uint16_t>(Cell)) == EnclosedVisibleCells->end();
		}
		const int32_t East = static_cast<int32_t>(Cell >> 24) - static_cast<int32_t>(Center >> 24);
		const int32_t North = static_cast<int32_t>((Cell >> 16) & 0xFFu) -
			static_cast<int32_t>((Center >> 16) & 0xFFu);
		return std::abs(East) > VisibilityLandblockRadius || std::abs(North) > VisibilityLandblockRadius;
	}

	FObjectVisibilityChanges FShadowState::UpdateObjectVisibility(uint32_t PlayerCell, uint32_t OpenContainer, double Now,
		const std::vector<uint16_t>* EnclosedVisibleCells)
	{
		FObjectVisibilityChanges Changes;
		if (!PlayerId || !PlayerCell)
		{
			return Changes;
		}

		const auto FindParent = [this](uint32_t Id)
		{
			if (const auto Item = Items.find(Id); Item != Items.end() && Item->second.ParentId)
			{
				return Item->second.ParentId;
			}
			const auto Object = Objects.find(Id);
			return Object == Objects.end() ? 0u : Object->second.Description.Physics.Parent.ObjectId;
		};
		std::set<uint32_t> PlayerParents;
		for (uint32_t Parent = FindParent(PlayerId); Parent && PlayerParents.insert(Parent).second; Parent = FindParent(Parent))
		{
		}
		const auto FindDepartureExpiry = [&](uint32_t Id) -> std::optional<double>
		{
			// Resolve containment before using a pose, which can still be from before pickup. Include
			// unplaced attachments to departing NPCs, and preserve entire player-owned or open pack trees.
			for (size_t Remaining = Objects.size() + Items.size(); Id && Remaining > 0; --Remaining)
			{
				if (Id == PlayerId || Id == OpenContainer || PlayerParents.count(Id) ||
					Trade.SelfItems.count(Id) || Trade.PartnerItems.count(Id))
				{
					return std::nullopt;
				}
				const uint32_t Parent = FindParent(Id);
				if (!Parent)
				{
					const auto Object = Objects.find(Id);
					const uint32_t Cell = Object == Objects.end() ? 0u : Object->second.Description.Physics.Position.CellId;
					return Cell && IsOutsideVisibility(Cell, PlayerCell, EnclosedVisibleCells)
						? Object->second.VisibilityExpiry.value_or(Now + VisibilityGraceSeconds)
						: std::optional<double>{};
				}
				Id = Parent;
			}
			return std::nullopt;
		};

		for (auto Entry = RecentlyExpiredObjects.begin(); Entry != RecentlyExpiredObjects.end();)
		{
			Entry = Entry->second.ForgetAt <= Now ? RecentlyExpiredObjects.erase(Entry) : std::next(Entry);
		}
		// Resolve every ancestry chain while all its links are still available.
		for (auto& [Id, Object] : Objects)
		{
			if (const std::optional<double> Expiry = FindDepartureExpiry(Id))
			{
				if (!Object.VisibilityExpiry)
				{
					Changes.Departed.push_back(Id);
				}
				Object.VisibilityExpiry = Expiry;
				if (Now >= *Expiry)
				{
					Changes.Expired.push_back(Id);
				}
			}
			else if (Object.VisibilityExpiry)
			{
				Object.VisibilityExpiry.reset();
				Changes.Returned.push_back(Id);
			}
		}
		for (const uint32_t Id : Changes.Expired)
		{
			const auto Object = Objects.find(Id);
			RecentlyExpiredObjects.insert_or_assign(Id,
				FExpiredObjectInstance{Object->second.Description.Physics.Timestamps[8], Now + VisibilityGraceSeconds});
			ForgetObject(Object, {});
		}
		if (!Changes.Expired.empty())
		{
			DeferredPhysics.remove_if([&](const FDeferredPhysicsEvent& Event)
			{
				return std::binary_search(Changes.Expired.begin(), Changes.Expired.end(), Event.Target.ObjectId) ||
					std::binary_search(Changes.Expired.begin(), Changes.Expired.end(), Event.Target.ChildId);
			});
		}
		return Changes;
	}
}
