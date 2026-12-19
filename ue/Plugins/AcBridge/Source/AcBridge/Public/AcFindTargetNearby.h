#pragma once

#include "AcFindTarget.h"

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "Math/Vector.h"

/**
 * #8743: Find Target's Nearby tab, free of any widget or session (find_target.md "Nearby"): each object's kind, the
 * kind boxes and filter, the groups, the four orders and the relevance score, and when each object was first seen.
 * UAcFindTargetDomain builds it about once a second while the tab is in front.
 */
namespace AcFindTarget
{
	/** Every this many seconds, while the window is open on Nearby. */
	inline constexpr double NearbyBuildSeconds = 1.0;
	/** An object missing from this many builds in a row is forgotten. */
	inline constexpr int32 NearbyForgetAfterMisses = 3;

	/** An object's kind, in the order the tests run (find_target.md "Kinds"). */
	enum class ENearbyKind : uint8
	{
		Fellow,
		Player,
		Corpse,
		Portal,
		Lifestone,
		Vendor,
		Monster,
		Npc,
		Door,
		Sign,
		Other,
	};

	/** One object the Nearby tab may list. */
	struct FNearbyObject
	{
		int64 ObjectIid = 0;
		FString Name;
		/** Offset from the character in its own frame: X right, Y ahead, Z up, meters. */
		FVector Relative{FVector::ZeroVector};
		double DistanceMeters = 0.0;
		uint32 ItemType = 0;
		uint32 DescriptionFlags = 0;
		uint32 IconId = 0;
		uint32 UnderlayIconId = 0;
		uint32 OverlayIconId = 0;
		bool bFellow = false;
		bool bAttackable = false;
		/** A creature with an owner: a pet. */
		bool bPet = false;
	};

	/** What a Nearby row is. */
	enum class ENearbyRowType : uint8
	{
		/** One object of its own. */
		Object,
		/** A group of two or more, open or closed. */
		Group,
		/** One object of an open group, under it. */
		Member,
	};

	/** One row of the Nearby list, as the window draws it. */
	struct FNearbyRow
	{
		ENearbyRowType Type = ENearbyRowType::Object;
		/** "Drudge Skulker", "Fellow: Ann", "Portals (3)". */
		FString Label;
		/** A group's key (OpenGroups), else empty. */
		FString GroupKey;
		bool bOpen = false;
		int32 Count = 1;
		/** The object, or a group's nearest member. */
		int64 ObjectIid = 0;
		double DistanceMeters = 0.0;
		uint32 IconId = 0;
		uint32 UnderlayIconId = 0;
		uint32 OverlayIconId = 0;
	};

	/** The kind of an object, by the first test it passes. */
	ENearbyKind ClassifyNearby(const FNearbyObject& Object);

	/**
	 * The relevance score (find_target.md "Relevance score"). AgeSeconds is how long since it was first seen, negative
	 * when that is not known; bUniqueName is that no other listed object has its name, case ignored.
	 */
	double NearbyRelevance(const FNearbyObject& Object, ENearbyKind Kind, double AgeSeconds, bool bUniqueName);

	/** The Nearby list: the last build's objects, and when each was first seen. */
	class FNearbyList
	{
	public:
		/** Take a build's objects at Now (seconds). An object already there at the first build has no known time. */
		void Build(double Now, TConstArrayView<FNearbyObject> Objects);
		/** Forget the objects and every first-seen time (the window closed). */
		void Reset();
		bool HasBuilt() const { return bBuilt; }
		/** The object of the last build with this id, or null. */
		const FNearbyObject* Find(int64 ObjectIid) const;

		/**
		 * The rows to draw: the objects within DetectionRange whose kind's box Options shows and whose name holds Filter
		 * (trimmed, case ignored), grouped unless Options.bExpandAll, in Options.NearbyOrder. A group in OpenGroups
		 * lists its members after it.
		 */
		TArray<FNearbyRow> MakeRows(double Now, const FOptions& Options, const FString& Filter,
			const TSet<FString>& OpenGroups) const;

	private:
		struct FEntry
		{
			FNearbyObject Object;
			ENearbyKind Kind = ENearbyKind::Other;
		};
		struct FSeen
		{
			FString Name;
			ENearbyKind Kind = ENearbyKind::Other;
			/** Negative: there at the first build, time not known. */
			double FirstSeconds = -1.0;
			int32 Misses = 0;
		};
		TArray<FEntry> Entries;
		TMap<int64, FSeen> Seen;
		bool bBuilt = false;
	};
}
