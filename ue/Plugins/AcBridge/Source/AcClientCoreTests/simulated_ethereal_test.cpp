#include "AcCore/AcCreateObject.h"
#include "AcCore/AcInboundMessages.h"
#include "AcCore/AcPhysicsMessages.h"
#include "AcCore/AcRemoteMovement.h"
#include "AcCore/AcShadowState.h"
#include "AcCore/AcSimulatedEthereal.h"

#include <cassert>
#include <initializer_list>
#include <optional>
#include <vector>

namespace AcCore
{
namespace
{
	constexpr uint32_t Door = 0x7A9B4017u;
	constexpr uint32_t Other = 0x7A9B4018u;
	constexpr uint32_t Open = 0x404u; // Ethereal | Gravity
	constexpr uint32_t Closed = 0x400u;

	struct FWorld
	{
		FShadowState State;

		void Deliver(std::initializer_list<uint32_t> Values)
		{
			std::vector<uint8_t> Bytes;
			for (const uint32_t Value : Values)
			{
				for (int Shift = 0; Shift < 32; Shift += 8)
				{
					Bytes.push_back(static_cast<uint8_t>(Value >> Shift));
				}
			}
			FInboundMessage Message{};
			const EInboundDecode Result = State.Consume(Bytes.data(), Bytes.size(), Message);
			assert(Result == EInboundDecode::Decoded);
			(void)Result;
		}

		void Create(uint32_t Id, uint32_t PhysicsState, uint16_t Instance)
		{
			Deliver({CreateObjectMessageType, Id, 0x11, PhysicsDescFlags::HasPosition | PhysicsDescFlags::HasSetup,
				PhysicsState, 0xAABB0001, 0, 0, 0, 0x3F800000, 0, 0, 0, 0x02000001, 1, 0, 0, 0, Instance, 0, 0, 1, 0x10,
				0});
		}
	};

	FRemoteMovementSnapshot Hook(uint32_t Id, uint16_t Instance, std::optional<bool> bEthereal)
	{
		FRemoteMovementSnapshot Snapshot;
		Snapshot.ObjectId = Id;
		Snapshot.Instance = Instance;
		Snapshot.HookEthereal = bEthereal;
		return Snapshot;
	}

	struct FMirror
	{
		FSimulatedEtherealMirror Mirror;
		std::vector<FSimulatedEtherealChange> Changes;

		// The changes as (id, ethereal) pairs packed into one word each, for a compact comparison.
		std::vector<uint64_t> Update(const FWorld& World, const std::vector<FRemoteMovementSnapshot>& Remote,
			const std::vector<uint32_t>& Held = {})
		{
			Mirror.Update(World.State, Remote, Held, Changes);
			std::vector<uint64_t> Result;
			for (const FSimulatedEtherealChange& Change : Changes)
			{
				Result.push_back((static_cast<uint64_t>(Change.ObjectId) << 1) | (Change.bEthereal ? 1u : 0u));
			}
			return Result;
		}
	};

	uint64_t Ethereal(uint32_t Id) { return (static_cast<uint64_t>(Id) << 1) | 1u; }
	uint64_t Solid(uint32_t Id) { return static_cast<uint64_t>(Id) << 1; }

	// A GDLE door opens and closes by its animation's Ethereal hook while the server's word stays as it was.
	void TestHookOverServerWord()
	{
		FWorld World;
		World.Create(Door, Closed, 1);
		FMirror Mirror;
		// Nothing differs from the server yet: nothing goes out.
		assert(Mirror.Update(World, {}).empty());
		assert(Mirror.Update(World, {Hook(Door, 1, false)}).empty());
		// The open animation's hook makes it passable.
		assert((Mirror.Update(World, {Hook(Door, 1, true)}) == std::vector<uint64_t>{Ethereal(Door)}));
		assert(Mirror.Update(World, {Hook(Door, 1, true)}).empty());
		// The close animation's hook makes it solid again, which goes out even though the server's word agrees.
		assert((Mirror.Update(World, {Hook(Door, 1, false)}) == std::vector<uint64_t>{Solid(Door)}));
		assert(Mirror.Update(World, {Hook(Door, 1, false)}).empty());
		// A hook from another instance says nothing about this one.
		assert(Mirror.Update(World, {Hook(Door, 2, true)}).empty());
	}

	// A newer SetState resets the hook (FPhysicsShadowRemote), so the server's word wins and the sidecar follows it.
	void TestServerWordAfterHook()
	{
		FWorld World;
		World.Create(Door, Closed, 1);
		FMirror Mirror;
		assert((Mirror.Update(World, {Hook(Door, 1, true)}) == std::vector<uint64_t>{Ethereal(Door)}));
		World.Deliver({SetStateMessageType, Door, Closed, (1u << 16) | 1u});
		assert((Mirror.Update(World, {Hook(Door, 1, std::nullopt)}) == std::vector<uint64_t>{Solid(Door)}));
		// The sidecar keeps the last word it was sent over the server's, so a later server change goes out too.
		World.Deliver({SetStateMessageType, Door, Open, (2u << 16) | 1u});
		assert((Mirror.Update(World, {}) == std::vector<uint64_t>{Ethereal(Door)}));
		assert(Mirror.Update(World, {}).empty());
	}

	// #9103: a door that closed on the player stays passable until they are clear of it.
	void TestHeldEthereal()
	{
		FWorld World;
		World.Create(Door, Closed, 1);
		World.Create(Other, Closed, 1);
		FMirror Mirror;
		assert((Mirror.Update(World, {Hook(Door, 1, false)}, {Door}) == std::vector<uint64_t>{Ethereal(Door)}));
		assert(Mirror.Update(World, {Hook(Door, 1, false)}, {Door}).empty());
		assert((Mirror.Update(World, {Hook(Door, 1, false)}) == std::vector<uint64_t>{Solid(Door)}));
		// Changes for several objects go out in id order.
		assert((Mirror.Update(World, {Hook(Door, 1, true)}, {Other}) ==
			std::vector<uint64_t>{Ethereal(Door), Ethereal(Other)}));
	}

	// A new instance is a new object in the sidecar, which starts from the server's word; a removed one is forgotten.
	void TestInstancesAndRemoval()
	{
		FWorld World;
		World.Create(Door, Closed, 1);
		FMirror Mirror;
		assert((Mirror.Update(World, {Hook(Door, 1, true)}) == std::vector<uint64_t>{Ethereal(Door)}));
		World.Create(Door, Closed, 2);
		assert(Mirror.Update(World, {Hook(Door, 1, true)}).empty());
		assert((Mirror.Update(World, {Hook(Door, 2, true)}) == std::vector<uint64_t>{Ethereal(Door)}));
		World.Deliver({DeleteObjectMessageType, Door, 2});
		assert(Mirror.Update(World, {}).empty());
		// Back at the server's word, nothing differs; the mirror holds nothing from before.
		World.Create(Door, Closed, 2);
		assert(Mirror.Update(World, {}).empty());
		assert((Mirror.Update(World, {Hook(Door, 2, true)}) == std::vector<uint64_t>{Ethereal(Door)}));
		Mirror.Mirror.Reset();
		assert(Mirror.Update(World, {Hook(Door, 2, false)}).empty());
	}
}
}

int main()
{
	AcCore::TestHookOverServerWord();
	AcCore::TestServerWordAfterHook();
	AcCore::TestHeldEthereal();
	AcCore::TestInstancesAndRemoval();
	return 0;
}
