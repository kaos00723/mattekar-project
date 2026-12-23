#pragma once

#include "AcCore/AcCoreApi.h"
#include <cstddef>
#include <cstdint>
#include <list>
#include <map>
#include <tuple>
#include <vector>

// The native Decal sidecar's late-attach replay log (#5578): the records that define the session's current
// state, in their original order, so a sidecar that attaches after the message ring wrapped can replay them
// instead of the session it missed. Rules: re/wire/native-decal-actions.md "Late attach: the replay log".
namespace AcCore
{
	struct FMagicCombatEvent;
	struct FPlayerDescriptionEnchantment;
	struct FPlayerDescriptionQualities;

	struct FReplayRecord
	{
		uint32_t Sequence = 0;
		uint8_t Direction = 0;
		uint16_t Queue = 0;
		std::vector<uint8_t> Bytes;
	};

	class FDecalReplayLog final
	{
	public:
		// Capacity bounds the records' framed size (as ring records); past it the log overflows until Reset.
		explicit FDecalReplayLog(size_t InCapacity = SIZE_MAX) : Capacity(InCapacity) {}

		// Every record the transport writes, in ring order. Direction is the ring's: 1 inbound, 2 outbound,
		// 3 a local notice (a vendor close and an object's simulated ethereal bit are state).
		AC_CORE_API void Observe(uint32_t Sequence, uint8_t Direction, uint16_t Queue, const uint8_t* Bytes, size_t Size);
		AC_CORE_API void Reset();
		AC_CORE_API std::vector<const FReplayRecord*> GetRecords() const;
		size_t GetRecordCount() const { return Entries.size(); }
		size_t GetPayloadBytes() const { return PayloadBytes; }
		bool IsOverflowed() const { return bOverflowed; }

	private:
		enum class EKey : uint8_t
		{
			WorldInfo,
			Logoff,
			ObjectUpdate,
			QualityDelta,
			PlayerDescription,
			PrivateQuality,
			Placement,
			StackSize,
			Contents,
			Vendor,
			Appraisal,
			Action,
			CombatMode,
			CloseContainer,
			Remover,
			Motion,
			Ethereal,
			Spell,
			Effect,
			Fellow,
		};
		using FKey = std::tuple<EKey, uint32_t, uint32_t, uint32_t>;

		struct FEntry
		{
			FReplayRecord Record;
			uint32_t ObjectId = 0; // the object whose removal drops this record
			bool bKeyed = false;
			FKey Key{};
			bool bCharacterList = false;
			bool bCreate = false;
			// A quality update's timestamp: a later update replaces it only if the sidecar would accept it.
			bool bStamped = false;
			uint8_t Stamp = 0;
			// The items this record places: a placement event's one item, or a contents list's or player
			// description's items (bList). The sidecar's placements are additive, so a superseded list stays
			// while it is still some item's latest placement.
			std::vector<uint32_t> PlacedIds;
			bool bList = false;
			bool bSuperseded = false;
			uint32_t LatestPlacements = 0;
			// No rule says when this record stops mattering: only the latest MaxOtherBytes of these are kept.
			bool bOther = false;
		};
		using FIterator = std::list<FEntry>::iterator;
		enum class EEffectKind : uint8_t
		{
			Multiplicative,
			Additive,
			Cooldown,
			Vitae,
		};
		// One enchantment as the sidecar's registry (FEnchantmentRegistry) holds it.
		struct FEffect
		{
			uint32_t Id = 0; // the spell, and its layer in the high word
			EEffectKind Kind = EEffectKind::Additive;
			bool bTimed = false; // another layer of its spell can replace it
			bool bReplacesTimed = false;
			bool bPurgeable = false;
			bool bHelpful = false;
			// A kept record besides its own (a list, usually) starts it, so what ends it must be replayed too.
			bool bListed = false;
			uint32_t BaseId = 0; // as that record left it
			bool bBaseTimed = false;
			bool bHasRecord = false;
			FIterator Record; // its latest own update, if bHasRecord
			bool bOtherLayerChanged = false; // since that update, another entry of its spell changed or ended

			FEffect(const FPlayerDescriptionEnchantment& Enchantment, EEffectKind InKind);
			uint32_t GetSpell() const { return Id & 0xFFFFu; }
			// The records that made it what it is now stay; its next update comes after them.
			void KeepAsBase()
			{
				bListed = true;
				BaseId = Id;
				bBaseTimed = bTimed;
				bHasRecord = false;
			}
		};

		void ObserveInbound(FEntry Entry);
		void ObserveOutbound(FEntry Entry);
		void ObserveNotice(FEntry Entry);
		void ObserveMagic(const FMagicCombatEvent& Event, FEntry Entry);
		void ObserveEffect(const FPlayerDescriptionEnchantment& Enchantment, FEntry Entry);
		// Puts the enchantment where the registry does: in the place of the one it replaces, or first.
		FEffect* PlaceEffect(const FPlayerDescriptionEnchantment& Enchantment);
		void NoteLayerChange(const FEffect& Changed);
		void ListEffects(const FPlayerDescriptionQualities& Qualities);
		// Ends an enchantment; true if the record that ended it must be kept.
		bool EndEffect(std::list<FEffect>::iterator Effect);
		void Add(FEntry Entry);
		void Supersede(FIterator It);
		void Erase(FIterator It);
		void DropObject(uint32_t ObjectId);
		void RefreshObject(uint32_t ObjectId);
		void DropKind(EKey Kind);
		bool IsPlacedByList(uint32_t ObjectId) const;
		void SetPlacer(uint32_t ItemId, FIterator It);
		void ForgetPlacement(uint32_t ItemId);
		void ReleasePlacer(FIterator It);

		std::list<FEntry> Entries;
		std::map<FKey, FIterator> Latest;
		std::multimap<uint32_t, FIterator> ByObject;
		std::map<uint32_t, uint16_t> Instances; // each live object's instance, as the sidecar's world holds it
		std::map<uint32_t, uint16_t> StateStamps; // each live object's physics state timestamp, likewise
		std::map<uint32_t, uint32_t> ListedPlacements; // kept list records that place each item
		std::map<uint32_t, FIterator> LatestPlacer; // the kept record that last placed each item
		std::list<FEffect> Effects; // the active enchantments, each kind in the registry's order
		bool bEffectsPresent = false; // the sidecar's character has a registry
		uint32_t EffectRecords = 0; // numbers the kept enchantment records, so that each has its own key
		std::list<FIterator> Others; // the kept bOther records, oldest first
		size_t OtherBytes = 0;
		uint32_t CharacterId = 0; // the character EnterWorld named
		uint32_t VendorId = 0;    // the vendor the sidecar has open
		size_t PayloadBytes = 0;
		size_t FramedBytes = 0;
		size_t Capacity = SIZE_MAX;
		bool bOverflowed = false;
	};
}
