#pragma once

#include "DatTestFile.h"

#include "AcCore/AcPhysicsMessages.h"
#include "AcCore/AcPlayerMovement.h"
#include "AcCore/AcShadowState.h"

#include <algorithm>
#include <cassert>
#include <cstdio>

namespace AcCoreTest
{
	// #8813: a ground item (Ethereal, as a dropped item's wire state is) never blocks the player; a solid object
	// does until it departs the world, and a server message for it while it is away does not put its collision back.
	inline void CheckDepartedObjectCollision(const std::filesystem::path& Folder, uint32_t SetupId, uint32_t Cell,
		uint32_t PropSetupId)
	{
		using namespace AcCore;
		constexpr uint32_t PlayerId = 0x50000001u;
		constexpr uint32_t GroundItemId = 0x80008F21u;
		constexpr uint32_t ObstacleId = 0x80008F22u;
		constexpr uint32_t DroppedItemState = 0x414u; // Ethereal | ReportCollisions | Gravity
		constexpr uint32_t SolidState = 0x400u;
		constexpr uint32_t Ten = 0x41200000u;
		constexpr uint32_t Twenty = 0x41A00000u;
		constexpr uint32_t TwentyOneAndHalf = 0x41AC0000u;
		constexpr uint32_t TwentyFour = 0x41C00000u;
		constexpr uint32_t Quarter = 0x3E800000u;
		constexpr uint32_t One = 0x3F800000u;
		FShadowState World;
		FPlayerMovement Movement;
		const auto Deliver = [&](std::initializer_list<uint32_t> Words, double Time)
		{
			std::vector<uint8_t> Bytes;
			AppendWords(Bytes, Words);
			FInboundMessage Message{};
			assert(World.Consume(Bytes.data(), Bytes.size(), Message, Time) == EInboundDecode::Decoded);
			Movement.Observe(World, Message, Time);
		};
		const auto Create = [&](uint32_t Id, uint32_t State, uint32_t Y, uint32_t Setup, double Time)
		{
			Deliver({CreateObjectMessageType, Id, 0x11, PhysicsDescFlags::HasPosition | PhysicsDescFlags::HasSetup,
				State, Cell, Ten, Y, Quarter, One, 0, 0, 0, Setup, 0, 0, 0, 0, 1, 0, 0, 1, 0x10, 0}, Time);
		};
		{
			std::vector<uint8_t> Bytes;
			AppendWords(Bytes, {CreatePlayerMessageType, PlayerId});
			FInboundMessage Message{};
			assert(World.Consume(Bytes.data(), Bytes.size(), Message) == EInboundDecode::Decoded);
		}
		Create(PlayerId, SolidState, Twenty, SetupId, 1.0);
		assert(Movement.Open(Folder));
		Create(GroundItemId, DroppedItemState, TwentyOneAndHalf, PropSetupId, 1.0);
		Create(ObstacleId, SolidState, TwentyFour, PropSetupId, 1.0);
		Movement.Advance(World, 1.0);
		assert(Movement.GetSnapshot().bGrounded);
		double Time = 1.0;
		const auto Walk = [&](double Seconds)
		{
			Movement.ApplyInput({1, 0, 0, false, false, true, {}}, Time);
			for (const double End = Time + Seconds; Time < End;)
			{
				Time += 0.1;
				Movement.Advance(World, Time);
			}
			Movement.ApplyInput({}, Time);
			Movement.Advance(World, Time);
			return Movement.GetSnapshot().Position.Origin.Y;
		};

		// The player walks through the dropped item and stops at the solid object.
		const float Blocked = Walk(4.0);
		if (!(Blocked > 22.5f && Blocked < 23.5f))
		{
			std::fprintf(stderr, "Expected the obstacle at Y=24 to stop the player, who reached Y=%f\n", Blocked);
		}
		assert(Blocked > 22.5f && Blocked < 23.5f);

		// The obstacle departs (the player's view moves away); the session forgets its collision.
		const uint32_t DistantCell = Cell ^ 0x20000000u;
		const FObjectVisibilityChanges Away = World.UpdateObjectVisibility(DistantCell, 0, Time);
		assert(std::count(Away.Departed.begin(), Away.Departed.end(), ObstacleId) == 1);
		for (const uint32_t Id : Away.Departed)
		{
			Movement.UpdateCollisionObject(Id, nullptr);
		}
		// The server still speaks about the departed object: its position, unchanged.
		Deliver({UpdatePositionMessageType, ObstacleId, 0x70, Cell, Ten, TwentyFour, Quarter, One,
			(1u << 16) | 1u, 1u}, Time);
		assert(World.GetObjects().at(ObstacleId).VisibilityExpiry);
		const float Through = Walk(2.0);
		if (!(Through > 24.5f))
		{
			std::fprintf(stderr, "A departed obstacle still blocked the player at Y=%f\n", Through);
		}
		assert(Through > 24.5f);

		// It returns with its object: the session restores the collision, and it blocks again.
		const FObjectVisibilityChanges Back = World.UpdateObjectVisibility(Cell, 0, Time);
		assert(std::count(Back.Returned.begin(), Back.Returned.end(), ObstacleId) == 1);
		for (const uint32_t Id : Back.Returned)
		{
			Movement.UpdateCollisionObject(Id, &World.GetObjects().at(Id).Description);
		}
		FPositionPack Start;
		Start.CellId = Cell;
		Start.Origin = {10.0f, 20.0f, 0.25f};
		Start.Rotation.W = 1.0f;
		Start.InstanceTimestamp = 1;
		Start.PositionTimestamp = 1;
		Start.ForcePositionTimestamp = 1;
		Movement.Observe(World, {{UpdatePositionMessageType, 0}, PlayerId, nullptr,
			FUpdatePosition{PlayerId, Start}}, Time);
		assert(Movement.GetSnapshot().Position.Origin.Y == 20.0f);
		const float BlockedAgain = Walk(4.0);
		assert(BlockedAgain > 22.5f && BlockedAgain < 23.5f);
	}
}
