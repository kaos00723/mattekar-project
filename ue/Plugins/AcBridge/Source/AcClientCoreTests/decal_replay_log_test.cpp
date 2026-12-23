#include "AcCore/AcCreateObject.h"
#include "AcCore/AcDecalReplayLog.h"
#include "AcCore/AcEnchantmentRegistry.h"
#include "AcCore/AcInboundMessages.h"
#include "AcCore/AcInventoryEvents.h"
#include "AcCore/AcLoginMessages.h"
#include "AcCore/AcMagicCombatEvents.h"
#include "AcCore/AcMotionMessages.h"
#include "AcCore/AcPhysicsMessages.h"

#include <cassert>
#include <cstring>
#include <array>
#include <initializer_list>
#include <vector>

namespace AcCore
{
namespace
{
	constexpr uint8_t In = 1;
	constexpr uint8_t Out = 2;
	constexpr uint8_t Notice = 3;
	constexpr uint32_t Player = 0x50001234;

	std::vector<uint8_t> Words(std::initializer_list<uint32_t> Values)
	{
		std::vector<uint8_t> Bytes;
		for (const uint32_t Value : Values)
		{
			for (int Shift = 0; Shift < 32; Shift += 8)
			{
				Bytes.push_back(static_cast<uint8_t>(Value >> Shift));
			}
		}
		return Bytes;
	}

	std::vector<uint8_t> Create(uint32_t Id, uint16_t Instance)
	{
		return Words({CreateObjectMessageType, Id, 0x11, PhysicsDescFlags::HasPosition | PhysicsDescFlags::HasSetup, 0,
			0xAABB0001, 0, 0, 0, 0x3F800000, 0, 0, 0, 0x02000001, 1, 0, 0, 0, Instance, 0, 0, 1, 0x10, 0});
	}

	std::vector<uint8_t> PrivateDelta(uint32_t Opcode, uint32_t Key, uint32_t Value, uint8_t Stamp = 1)
	{
		std::vector<uint8_t> Bytes = Words({Opcode});
		Bytes.push_back(Stamp);
		const std::vector<uint8_t> Rest = Words({Key, Value});
		Bytes.insert(Bytes.end(), Rest.begin(), Rest.end());
		return Bytes;
	}

	std::vector<uint8_t> PlayerDescription()
	{
		return Words({0xF7B0, Player, 1, 0x0013, 0, 1, 0, Player, 0, 0, 0, 0, 0});
	}

	std::vector<uint8_t> Position(uint32_t Id, uint16_t Instance)
	{
		return Words({UpdatePositionMessageType, Id, 0x70, 0xAABB0001, 0, 0, 0, 0x3F800000, (1u << 16) | Instance, 1});
	}

	std::vector<uint8_t> SetState(uint32_t Id, uint32_t State, uint16_t Instance, uint16_t Stamp)
	{
		return Words({SetStateMessageType, Id, State, (static_cast<uint32_t>(Stamp) << 16) | Instance});
	}

	std::vector<uint8_t> PutInContainer(uint32_t Item, uint32_t Container)
	{
		return Words({0xF7B0, Player, 1, 0x0022, Item, Container, 0, 0});
	}

	std::vector<uint8_t> ViewContents(uint32_t Container, std::initializer_list<uint32_t> Items)
	{
		std::vector<uint8_t> Bytes = Words({0xF7B0, Player, 1, 0x0196, Container, static_cast<uint32_t>(Items.size())});
		for (const uint32_t Item : Items)
		{
			const std::vector<uint8_t> Profile = Words({Item, 0});
			Bytes.insert(Bytes.end(), Profile.begin(), Profile.end());
		}
		return Bytes;
	}

	std::vector<uint8_t> VendorInfo(uint32_t Vendor)
	{
		return Words({0xF7B0, Player, 1, 0x0062, Vendor, 0, 0, 0, 0, 0x3F800000, 0x3F800000, 0, 0, 0, 0});
	}

	// The local notice a vendor's close records (direction 3): kind 1, the vendor.
	std::vector<uint8_t> VendorClosed(uint32_t Vendor)
	{
		return Words({1, Vendor});
	}

	std::vector<uint8_t> EnterWorld()
	{
		std::vector<uint8_t> Bytes = Words({0xF657, Player});
		Bytes.insert(Bytes.end(), {3, 0, 'a', 'c', 'c', 0, 0, 0});
		return Bytes;
	}

	struct FLog
	{
		FDecalReplayLog Log;
		uint32_t Sequence = 0;

		uint32_t Observe(uint8_t Direction, const std::vector<uint8_t>& Bytes)
		{
			Log.Observe(++Sequence, Direction, 0, Bytes.data(), Bytes.size());
			return Sequence;
		}

		std::vector<uint32_t> Sequences() const
		{
			std::vector<uint32_t> Result;
			for (const FReplayRecord* Record : Log.GetRecords())
			{
				Result.push_back(Record->Sequence);
			}
			return Result;
		}
	};

	void TestLoginAndObjects()
	{
		FLog Log;
		const uint32_t List = Log.Observe(In, Words({CharacterListMessageType, 0, 0}));
		const uint32_t World = Log.Observe(In, Words({WorldInfoMessageType, 0x1234, 0xFEDCBA98u}));
		Log.Observe(In, Words({WorldInfoMessageType, 0x1235, 0xFEDCBA98u}));
		const uint32_t LatestWorld = Log.Sequence;
		assert(World != LatestWorld);
		const uint32_t Enter = Log.Observe(Out, EnterWorld());
		const uint32_t Description = Log.Observe(In, PlayerDescription());
		Log.Observe(In, Create(0x80000001, 1));
		const uint32_t Kept = Log.Observe(In, Create(0x80000002, 1));
		// A re-created object keeps only its latest description.
		const uint32_t Recreated = Log.Observe(In, Create(0x80000001, 2));
		// A deleted object leaves nothing behind.
		Log.Observe(In, Create(0x80000003, 1));
		Log.Observe(In, Words({DeleteObjectMessageType, 0x80000003, 1}));
		// An unknown message is kept.
		const uint32_t Unknown = Log.Observe(In, Words({0x12345678, 1, 2}));
		const uint32_t Complete = Log.Observe(Out, Words({0xF7B1, 9, 0xA1}));
		assert((Log.Sequences() == std::vector<uint32_t>{List, LatestWorld, Enter, Description, Kept, Recreated,
			Unknown, Complete}));

		// A new EnterWorld keeps only the character list and world.
		const uint32_t Again = Log.Observe(Out, EnterWorld());
		assert((Log.Sequences() == std::vector<uint32_t>{List, LatestWorld, Again}));

		// A new character list starts over, keeping the world the sidecar keeps.
		const uint32_t NextList = Log.Observe(In, Words({CharacterListMessageType, 0, 0}));
		assert((Log.Sequences() == std::vector<uint32_t>{LatestWorld, NextList}));
	}

	void TestInstances()
	{
		constexpr uint32_t Item = 0x80000001;
		constexpr uint32_t Listed = 0x80000002;
		FLog Log;
		const uint32_t Created = Log.Observe(In, Create(Item, 2));
		// The sidecar ignores a delete or a position for another instance.
		Log.Observe(In, Words({DeleteObjectMessageType, Item, 1}));
		Log.Observe(In, Position(Item, 1));
		const uint32_t Moved = Log.Observe(In, Position(Item, 2));
		const uint32_t Placed = Log.Observe(In, PutInContainer(Item, Player));
		assert((Log.Sequences() == std::vector<uint32_t>{Created, Moved, Placed}));

		// A create at the same instance refreshes the description and position; the placement survives.
		const uint32_t Refreshed = Log.Observe(In, Create(Item, 2));
		assert((Log.Sequences() == std::vector<uint32_t>{Placed, Refreshed}));

		// A contents list's placement survives the item's removal, so the record that removes it again stays.
		const uint32_t Contents = Log.Observe(In, ViewContents(0x80000009, {Listed}));
		const uint32_t First = Log.Observe(In, Create(Listed, 1));
		const uint32_t Second = Log.Observe(In, Create(Listed, 2));
		assert((Log.Sequences() == std::vector<uint32_t>{Placed, Refreshed, Contents, First, Second}));
		const uint32_t Deleted = Log.Observe(In, Words({DeleteObjectMessageType, Listed, 2}));
		assert((Log.Sequences() == std::vector<uint32_t>{Placed, Refreshed, Contents, Deleted}));

		// Without a list, a removal leaves nothing behind.
		Log.Observe(In, Words({DeleteObjectMessageType, Item, 2}));
		assert((Log.Sequences() == std::vector<uint32_t>{Contents, Deleted}));
	}

	// #8615: the session forgets an object 31 s out of sight and tells the plugin hosts with an InventoryRemoveObject,
	// as the server's own. A late-attaching host must not get the forgotten object back from the replay.
	void TestForgottenObjects()
	{
		constexpr uint32_t Corpse = 0x80000E8A;
		constexpr uint32_t Loot = 0x80000E8B;
		constexpr uint32_t Kept = 0x80000E8C;
		const auto Forget = [](uint32_t Id)
		{
			const std::array<uint8_t, 8> Bytes = EncodeInventoryRemoveObject(Id);
			return std::vector<uint8_t>(Bytes.begin(), Bytes.end());
		};
		FInboundMessage Message;
		const std::vector<uint8_t> Remove = Forget(Corpse);
		assert(DecodeInboundMessage(Remove.data(), Remove.size(), Message) == EInboundDecode::Decoded);
		const FInventoryEvent* Event = std::get_if<FInventoryEvent>(&Message.Payload);
		assert(Event && Event->Type == EInventoryEventType::Remove && !Event->Envelope.EventType);
		assert(std::get<uint32_t>(Event->Payload) == Corpse);

		FLog Log;
		Log.Observe(In, Create(Corpse, 1));
		Log.Observe(In, Position(Corpse, 1));
		const uint32_t KeptCreate = Log.Observe(In, Create(Kept, 1));
		const uint32_t Contents = Log.Observe(In, ViewContents(Corpse, {Loot}));
		Log.Observe(In, Create(Loot, 1));
		// The forgotten corpse leaves nothing behind; its listed loot leaves the record that removes it again.
		Log.Observe(In, Forget(Corpse));
		const uint32_t LootForgotten = Log.Observe(In, Forget(Loot));
		assert((Log.Sequences() == std::vector<uint32_t>{KeptCreate, Contents, LootForgotten}));
		// The server creates it again when the player comes back, at the same instance.
		const uint32_t Back = Log.Observe(In, Create(Corpse, 1));
		assert((Log.Sequences() == std::vector<uint32_t>{KeptCreate, Contents, LootForgotten, Back}));
	}

	void TestStates()
	{
		constexpr uint32_t Door = 0x80000001;
		FLog Log;
		const uint32_t Created = Log.Observe(In, Create(Door, 2));
		const uint32_t Opened = Log.Observe(In, SetState(Door, 0x0001001C, 2, 5));
		// The sidecar rejects an older state timestamp or another instance, so the accepted update stays.
		Log.Observe(In, SetState(Door, 0x00010018, 2, 4));
		Log.Observe(In, SetState(Door, 0x00010018, 1, 6));
		assert((Log.Sequences() == std::vector<uint32_t>{Created, Opened}));
		// An equal timestamp is accepted, and a later one supersedes it.
		const uint32_t Repeated = Log.Observe(In, SetState(Door, 0x0001001C, 2, 5));
		assert((Log.Sequences() == std::vector<uint32_t>{Created, Repeated}));
		const uint32_t Closed = Log.Observe(In, SetState(Door, 0x00010018, 2, 0x8004));
		assert((Log.Sequences() == std::vector<uint32_t>{Created, Closed}));
		// Timestamps wrap: 0x0003 is less than half the range after 0x8004, so it is newer; 0x0005 is not.
		Log.Observe(In, SetState(Door, 0x0001001C, 2, 0x0005));
		assert((Log.Sequences() == std::vector<uint32_t>{Created, Closed}));
		const uint32_t Wrapped = Log.Observe(In, SetState(Door, 0x0001001C, 2, 0x0003));
		assert((Log.Sequences() == std::vector<uint32_t>{Created, Wrapped}));
		// A new instance starts from its create's state timestamp.
		const uint32_t Recreated = Log.Observe(In, Create(Door, 3));
		const uint32_t Fresh = Log.Observe(In, SetState(Door, 0x0001001C, 3, 1));
		assert((Log.Sequences() == std::vector<uint32_t>{Recreated, Fresh}));
	}

	// #9099: the session's simulated ethereal bit for an object (notice kinds 6 and 7). The sidecar keeps the latest
	// for the object instance it has: a same-instance create keeps it, a new instance or a removal drops it.
	void TestSimulatedEthereal()
	{
		constexpr uint32_t Door = 0x80000001;
		FLog Log;
		// Nothing to keep for an object the sidecar does not have.
		Log.Observe(Notice, Words({6, Door}));
		assert(Log.Sequences().empty());
		const uint32_t Created = Log.Observe(In, Create(Door, 2));
		Log.Observe(Notice, Words({6, Door}));
		const uint32_t Solid = Log.Observe(Notice, Words({7, Door}));
		assert((Log.Sequences() == std::vector<uint32_t>{Created, Solid}));
		const uint32_t Refreshed = Log.Observe(In, Create(Door, 2));
		assert((Log.Sequences() == std::vector<uint32_t>{Solid, Refreshed}));
		const uint32_t Recreated = Log.Observe(In, Create(Door, 3));
		assert((Log.Sequences() == std::vector<uint32_t>{Recreated}));
		Log.Observe(Notice, Words({6, Door}));
		Log.Observe(In, Words({DeleteObjectMessageType, Door, 3}));
		assert(Log.Sequences().empty());
	}

	void TestLists()
	{
		constexpr uint32_t Chest = 0x80000009;
		constexpr uint32_t A = 0x80000001;
		constexpr uint32_t B = 0x80000002;
		FLog Log;
		// The sidecar's placements are additive: a later list without A leaves A where the first list put it.
		const uint32_t Both = Log.Observe(In, ViewContents(Chest, {A, B}));
		const uint32_t OnlyB = Log.Observe(In, ViewContents(Chest, {B}));
		assert((Log.Sequences() == std::vector<uint32_t>{Both, OnlyB}));
		// Once A is placed again, the first list places nothing the sidecar still holds.
		const uint32_t Moved = Log.Observe(In, PutInContainer(A, Player));
		assert((Log.Sequences() == std::vector<uint32_t>{OnlyB, Moved}));
		const uint32_t Empty = Log.Observe(In, ViewContents(Chest, {}));
		assert((Log.Sequences() == std::vector<uint32_t>{OnlyB, Moved, Empty}));
		// Removing B clears its placement, so the superseded list goes with it and no removal needs keeping.
		Log.Observe(In, Words({DeleteObjectMessageType, B, 0}));
		assert((Log.Sequences() == std::vector<uint32_t>{Moved, Empty}));
	}

	void TestStampsAndVendor()
	{
		FLog Log;
		const uint32_t Enter = Log.Observe(Out, EnterWorld()); // Names the character whose vendor counts.
		const uint32_t Accepted = Log.Observe(In, PrivateDelta(0x02E9, 2, 15, 10));
		// The shadow rejects an older timestamp, so the accepted update stays.
		Log.Observe(In, PrivateDelta(0x02E9, 2, 14, 9));
		assert((Log.Sequences() == std::vector<uint32_t>{Enter, Accepted}));
		const uint32_t Later = Log.Observe(In, PrivateDelta(0x02E9, 2, 16, 11));
		assert((Log.Sequences() == std::vector<uint32_t>{Enter, Later}));

		// A vendor close is state only for the vendor the sidecar has open.
		constexpr uint32_t Vendor = 0x80000005;
		Log.Observe(Notice, VendorClosed(Vendor));
		const uint32_t Open = Log.Observe(In, VendorInfo(Vendor));
		Log.Observe(Notice, VendorClosed(Vendor + 1));
		assert((Log.Sequences() == std::vector<uint32_t>{Enter, Later, Open}));
		const uint32_t Closed = Log.Observe(Notice, VendorClosed(Vendor));
		assert((Log.Sequences() == std::vector<uint32_t>{Enter, Later, Closed}));
		// A chat offer is never state.
		Log.Observe(Notice, Words({2, 7, 0x00410041}));
		assert((Log.Sequences() == std::vector<uint32_t>{Enter, Later, Closed}));
	}

	void TestOverflow()
	{
		FDecalReplayLog Log(300);
		uint32_t Sequence = 0;
		const std::vector<uint8_t> World = Words({WorldInfoMessageType, 0x1234, 0xFEDCBA98u});
		Log.Observe(++Sequence, In, 0, World.data(), World.size());
		for (uint32_t Item = 1; Item <= 4; ++Item)
		{
			const std::vector<uint8_t> Placed = PutInContainer(Item, Player);
			Log.Observe(++Sequence, In, 0, Placed.data(), Placed.size());
		}
		assert(!Log.IsOverflowed() && Log.GetRecordCount() == 5);
		const std::vector<uint8_t> Last = PutInContainer(5, Player);
		Log.Observe(++Sequence, In, 0, Last.data(), Last.size());
		// Past its capacity the log keeps only the latest WorldInfo until a character list starts it over.
		assert(Log.IsOverflowed() && Log.GetRecordCount() == 1 && Log.GetPayloadBytes() == World.size());
		Log.Observe(++Sequence, In, 0, Last.data(), Last.size());
		Log.Observe(++Sequence, In, 0, World.data(), World.size());
		const uint32_t LatestWorld = Sequence;
		assert(Log.IsOverflowed() && Log.GetRecordCount() == 1 && Log.GetRecords()[0]->Sequence == LatestWorld);
		const std::vector<uint8_t> List = Words({CharacterListMessageType, 0, 0});
		Log.Observe(++Sequence, In, 0, List.data(), List.size());
		assert(!Log.IsOverflowed() && Log.GetRecordCount() == 2 && Log.GetRecords()[0]->Sequence == LatestWorld);
	}

	std::vector<uint8_t> GameEvent(uint32_t Type, std::initializer_list<uint32_t> Payload)
	{
		std::vector<uint8_t> Bytes = Words({0xF7B0, Player, 1, Type});
		const std::vector<uint8_t> Rest = Words(Payload);
		Bytes.insert(Bytes.end(), Rest.begin(), Rest.end());
		return Bytes;
	}

	constexpr uint32_t Additive = 0x8000;
	constexpr uint32_t Helpful = 0x2000000;
	constexpr uint32_t Cooldown = 0x1000000;

	constexpr uint32_t Minute = 0x404E0000; // the high word of a duration of 60 seconds
	constexpr uint32_t Endless = 0xBFF00000;
	constexpr uint32_t Unordered = 0x7FF80000;

	// One enchantment as the wire carries it.
	std::vector<uint8_t> Enchantment(uint32_t Id, uint32_t Type = Additive, uint32_t Duration = Minute)
	{
		return Words({Id, 1, 100, 0, 0, 0, Duration, Player, 0, 0, 0, 0, Type, 1, 0x3F800000});
	}

	std::vector<uint8_t> Enchant(uint32_t Id, uint32_t Type = Additive, uint32_t Duration = Minute)
	{
		std::vector<uint8_t> Bytes = GameEvent(0x02C2, {});
		const std::vector<uint8_t> Effect = Enchantment(Id, Type, Duration);
		Bytes.insert(Bytes.end(), Effect.begin(), Effect.end());
		return Bytes;
	}

	std::vector<uint8_t> EnchantBoth(uint32_t First, uint32_t Second)
	{
		std::vector<uint8_t> Bytes = GameEvent(0x02C4, {2});
		for (const uint32_t Id : {First, Second})
		{
			const std::vector<uint8_t> Effect = Enchantment(Id);
			Bytes.insert(Bytes.end(), Effect.begin(), Effect.end());
		}
		return Bytes;
	}

	void RequireDecoded(const std::vector<uint8_t>& Bytes)
	{
		FInboundMessage Message;
		assert(DecodeInboundMessage(Bytes.data(), Bytes.size(), Message) == EInboundDecode::Decoded);
	}

	// A description that lists these additive enchantments.
	std::vector<uint8_t> PlayerDescriptionWith(std::initializer_list<uint32_t> Ids)
	{
		std::vector<uint8_t> Bytes = Words({0xF7B0, Player, 1, 0x0013, 0, 1, 0x200, Player, 2, static_cast<uint32_t>(Ids.size())});
		for (const uint32_t Id : Ids)
		{
			const std::vector<uint8_t> Effect = Enchantment(Id);
			Bytes.insert(Bytes.end(), Effect.begin(), Effect.end());
		}
		const std::vector<uint8_t> Rest = Words({0, 0, 0, 0, 0});
		Bytes.insert(Bytes.end(), Rest.begin(), Rest.end());
		return Bytes;
	}

	void TestEnchantments()
	{
		RequireDecoded(Enchant(5));
		RequireDecoded(EnchantBoth(5, 6));
		FLog Log;
		const uint32_t Description = Log.Observe(In, PlayerDescriptionWith({}));
		Log.Observe(In, Enchant(5));
		const uint32_t Other = Log.Observe(In, Enchant(6));
		// A recast, or another layer of the spell: only the latest stays, in the first one's place.
		Log.Observe(In, Enchant(5));
		const uint32_t Again = Log.Observe(In, Enchant(0x10005));
		assert((Log.Sequences() == std::vector<uint32_t>{Description, Again, Other}));
		// It ends, by expiry or a dispel, and nothing of it is left.
		Log.Observe(In, GameEvent(0x02C3, {0x10005}));
		assert((Log.Sequences() == std::vector<uint32_t>{Description, Other}));
		Log.Observe(In, GameEvent(0x02C7, {6}));
		assert((Log.Sequences() == std::vector<uint32_t>{Description}));
		// A new description lists what is active itself, so what ended a listed one goes with the old one.
		Log.Observe(In, GameEvent(0x02C1, {99, 0}));
		const uint32_t Listing = Log.Observe(In, PlayerDescriptionWith({7, 8}));
		assert((Log.Sequences() == std::vector<uint32_t>{Listing}));
		const uint32_t Ended = Log.Observe(In, GameEvent(0x02C3, {7}));
		Log.Observe(In, GameEvent(0x02C3, {9})); // Not active.
		const uint32_t Purged = Log.Observe(In, GameEvent(0x02C6, {}));
		Log.Observe(In, GameEvent(0x02C6, {})); // Nothing left to purge.
		assert((Log.Sequences() == std::vector<uint32_t>{Listing, Ended, Purged}));
		const uint32_t Next = Log.Observe(In, PlayerDescriptionWith({1, 0x10001}));
		assert((Log.Sequences() == std::vector<uint32_t>{Next}));
		// Two layers were active: once one has ended, recasts of the spell compact again.
		Log.Observe(In, GameEvent(0x02C3, {0x10001}));
		for (uint32_t Cast = 0; Cast < 100; ++Cast)
		{
			Log.Observe(In, Enchant(1 | ((Cast % 3) << 16)));
		}
		assert(Log.Log.GetRecordCount() < 6);
	}

	void Apply(FEnchantmentRegistry& Registry, const std::vector<uint8_t>& Bytes)
	{
		FInboundMessage Message;
		assert(DecodeInboundMessage(Bytes.data(), Bytes.size(), Message) == EInboundDecode::Decoded);
		if (const auto* Description = std::get_if<FPlayerDescription>(&Message.Payload))
		{
			Registry.Reset(Description->Qualities, 0.0);
		}
		else
		{
			Registry.Apply(std::get<FMagicCombatEvent>(Message.Payload), 0.0);
		}
	}

	std::vector<uint32_t> ActiveIds(const FEnchantmentRegistry& Registry)
	{
		std::vector<uint32_t> Ids;
		for (const FActiveEnchantment& Effect : Registry.CopyEffectRecords())
		{
			Ids.push_back(Effect.Record.EnchantmentId);
		}
		for (const FActiveEnchantment& Effect : Registry.CopyCooldownRecords())
		{
			Ids.push_back(Effect.Record.EnchantmentId);
		}
		return Ids;
	}

	// The replayed records leave the sidecar's registry as the whole session does, in the same order.
	void TestEnchantmentReplay()
	{
		uint32_t Seed = 1;
		const auto Pick = [&Seed](uint32_t Count)
		{
			Seed = Seed * 1103515245u + 12345u;
			return (Seed >> 16) % Count;
		};
		for (int Session = 0; Session < 300; ++Session)
		{
			FLog Log;
			FEnchantmentRegistry Whole;
			const auto Observe = [&Log, &Whole](const std::vector<uint8_t>& Bytes)
			{
				Log.Observe(In, Bytes);
				Apply(Whole, Bytes);
			};
			Observe(Session % 3 ? PlayerDescriptionWith({1, 2, 0x10002, 3}) : PlayerDescription());
			for (int Step = 0; Step < 200; ++Step)
			{
				// Spells 1 to 6 in two layers; 5 never ends, 6 is a cooldown and the even ones are helpful.
				const uint32_t Spell = 1 + Pick(6);
				const uint32_t Id = Spell | (Pick(2) << 16);
				const uint32_t Type = (Spell == 6 ? Cooldown : Additive) | (Spell % 2 ? 0 : Helpful);
				switch (Pick(12))
				{
				case 0:
					Observe(GameEvent(0x02C6, {}));
					break;
				case 1:
					Observe(GameEvent(0x0312, {}));
					break;
				case 2:
					Observe(EnchantBoth(1 + Pick(2), (3 + Pick(2)) | (Pick(2) << 16)));
					break;
				case 3:
				case 4:
				case 5:
				case 6:
					Observe(GameEvent(0x02C3, {Id}));
					break;
				default:
					Observe(Enchant(Id, Type, Spell == 5 || !Pick(8) ? Endless : (Pick(8) ? Minute : Unordered)));
					break;
				}
				FEnchantmentRegistry Replayed;
				for (const FReplayRecord* Record : Log.Log.GetRecords())
				{
					Apply(Replayed, Record->Bytes);
				}
				assert(ActiveIds(Replayed) == ActiveIds(Whole));
				assert(Replayed.IsPresent() == Whole.IsPresent());
			}
		}
	}

	// #9332: a day of fighting filled the log with messages that are history, and it lost the session.
	void TestLongSession()
	{
		FDecalReplayLog Log(1024 * 1024);
		uint32_t Sequence = 0;
		const auto Observe = [&](uint8_t Direction, const std::vector<uint8_t>& Bytes)
		{
			Log.Observe(++Sequence, Direction, 0, Bytes.data(), Bytes.size());
			return Sequence;
		};
		const std::vector<std::vector<uint8_t>> History = {
			GameEvent(0x01A7, {0, 0}),                       // attack done
			GameEvent(0x01B8, {}),                           // attack commence
			GameEvent(0x01B3, {0x00640003, 0x00000065}),     // evasion
			GameEvent(0x01C0, {0x80000001, 0x3F800000}),     // health reply
			GameEvent(0x01C7, {0}),                          // UseDone
			GameEvent(0x00A0, {0x80000001, 0}),              // inventory failure
			Words({0xF750, Player, 1, 0x3F800000}),          // sound
			Words({0xF754, Player, 0x33000001}),             // play script
			Words({0xF755, Player, 1, 0x3F800000}),
		};
		for (const std::vector<uint8_t>& Bytes : History)
		{
			RequireDecoded(Bytes);
		}
		const auto Fight = [&](int Rounds)
		{
			for (int Index = 0; Index < Rounds; ++Index)
			{
				Observe(In, History[Index % History.size()]);
			}
		};
		std::vector<uint32_t> Expected;
		Observe(In, Words({CharacterListMessageType, 0, 0}));
		Fight(1000);
		Expected.push_back(1);
		Expected.push_back(Observe(Out, EnterWorld()));
		Expected.push_back(Observe(In, PlayerDescription()));
		Expected.push_back(Observe(In, Create(Player, 1)));
		Expected.push_back(Observe(In, PutInContainer(0x80000001, Player)));
		Expected.push_back(Observe(In, Enchant(5)));
		Fight(500000);
		assert(!Log.IsOverflowed());
		std::vector<uint32_t> Kept;
		for (const FReplayRecord* Record : Log.GetRecords())
		{
			Kept.push_back(Record->Sequence);
		}
		assert(Kept == Expected);

		// Messages the core cannot decode are kept, the latest of them, and never push the session out.
		const std::vector<uint8_t> Unknown = Words({0x12345678, 1, 2, 3, 4, 5, 6, 7});
		for (int Index = 0; Index < 100000; ++Index)
		{
			Observe(In, Unknown);
		}
		assert(!Log.IsOverflowed() && Log.GetRecords().back()->Sequence == Sequence);
		assert(Log.GetRecordCount() > 1000 && Log.GetRecordCount() < 10000);
		for (size_t Index = 0; Index < Expected.size(); ++Index)
		{
			assert(Log.GetRecords()[Index]->Sequence == Expected[Index]);
		}
		// Nor does a list of enchantments go with them while its enchantments are active.
		const uint32_t Both = Observe(In, EnchantBoth(7, 8));
		for (int Index = 0; Index < 100000; ++Index)
		{
			Observe(In, Unknown);
		}
		assert(Log.GetRecords()[Expected.size()]->Sequence == Both);
	}

	void TestQualities()
	{
		FLog Log;
		const uint32_t First = Log.Observe(In, PlayerDescription());
		Log.Observe(In, PrivateDelta(0x02E9, 2, 14));
		const uint32_t OtherKey = Log.Observe(In, PrivateDelta(0x02E9, 1, 25));
		const uint32_t Latest = Log.Observe(In, PrivateDelta(0x02E9, 2, 15));
		assert((Log.Sequences() == std::vector<uint32_t>{First, OtherKey, Latest}));
		assert(Log.Log.GetPayloadBytes() == PlayerDescription().size() + 2 * PrivateDelta(0x02E9, 0, 0).size());

		// A later description supersedes the earlier one and every private update before it.
		const uint32_t Second = Log.Observe(In, PlayerDescription());
		assert((Log.Sequences() == std::vector<uint32_t>{Second}));
		const uint32_t After = Log.Observe(In, PrivateDelta(0x02E9, 2, 16));
		assert((Log.Sequences() == std::vector<uint32_t>{Second, After}));
	}

	void TestActions()
	{
		FLog Log;
		Log.Observe(Out, Words({0xF7B1, 4, 0x36}));
		const uint32_t Latest = Log.Observe(Out, Words({0xF7B1, 5, 0x36}));
		// An unclassified outbound message is kept: plugins see it through the network filters.
		const uint32_t Unknown = Log.Observe(Out, Words({0x12345678}));
		assert((Log.Sequences() == std::vector<uint32_t>{Latest, Unknown}));
		// The latest motion request is kept apart from the action sequence, so a later action does not drop it.
		FMoveToState Move;
		Move.Sequence = 6;
		Log.Observe(Out, EncodeMoveToState(Move));
		Move.Sequence = 7;
		const uint32_t Motion = Log.Observe(Out, EncodeMoveToState(Move));
		const uint32_t After = Log.Observe(Out, Words({0xF7B1, 8, 0x36}));
		assert((Log.Sequences() == std::vector<uint32_t>{Unknown, Motion, After}));
		Log.Log.Reset();
		assert(Log.Log.GetRecordCount() == 0 && Log.Log.GetPayloadBytes() == 0);
	}
}
}

int main()
{
	AcCore::TestLoginAndObjects();
	AcCore::TestInstances();
	AcCore::TestForgottenObjects();
	AcCore::TestStates();
	AcCore::TestSimulatedEthereal();
	AcCore::TestLists();
	AcCore::TestStampsAndVendor();
	AcCore::TestOverflow();
	AcCore::TestEnchantments();
	AcCore::TestEnchantmentReplay();
	AcCore::TestLongSession();
	AcCore::TestQualities();
	AcCore::TestActions();
	return 0;
}
