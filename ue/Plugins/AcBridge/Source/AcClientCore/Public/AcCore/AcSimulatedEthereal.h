#pragma once

#include "AcCore/AcCoreApi.h"

#include <cstdint>
#include <map>
#include <vector>

namespace AcCore
{
	class FShadowState;
	struct FRemoteMovementSnapshot;

	struct FSimulatedEtherealChange
	{
		uint32_t ObjectId = 0;
		bool bEthereal = false;
	};

	/**
	 * #9099: which objects the session's simulation holds passable or solid against the server's state word, for a
	 * Decal sidecar whose plugins read the ethereal bit (Virindi Tank's door test). A GDLE door opens and closes by
	 * its animation's Ethereal hook alone, and one that closed on the player stays passable until they leave it
	 * (#9103). An object's first word goes out only where the simulation differs from the server; after that every
	 * change goes out, so the sidecar never keeps a stale word. A new instance starts over from the server's word.
	 */
	class FSimulatedEtherealMirror final
	{
	public:
		/** Remote is sorted by object id, as FRemoteMovementScene::CollectSnapshots gives it. HeldEthereal, also
		 *  sorted, are the objects the player's collision keeps passable until the player is clear. */
		AC_CORE_API void Update(const FShadowState& World, const std::vector<FRemoteMovementSnapshot>& Remote,
			const std::vector<uint32_t>& HeldEthereal, std::vector<FSimulatedEtherealChange>& OutChanges);
		void Reset() { Published.clear(); }

	private:
		struct FPublished
		{
			uint16_t Instance = 0;
			bool bEthereal = false;
		};
		std::map<uint32_t, FPublished> Published;
	};
}
