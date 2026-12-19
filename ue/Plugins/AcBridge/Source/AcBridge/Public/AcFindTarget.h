#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "Math/Vector.h"

/**
 * #8743: Find Target's rules, free of any widget or session (find_target.md "Watch List", "Detection", "Alerts").
 * The watch reads the objects the radar knows, matches them against the player's watched names, and says which
 * targets are new; the alert line and its queue are here too. UAcFindTargetDomain runs it.
 */
namespace AcFindTarget
{
	inline constexpr int32 MaxWatchNames = 128;
	inline constexpr int32 MaxNameLength = 256;
	inline constexpr int32 MinDetectionRange = 5;
	inline constexpr int32 MaxDetectionRange = 240;
	inline constexpr int32 DetectionRangeStep = 5;
	/** A look at most twice a second. */
	inline constexpr double LookIntervalSeconds = 0.5;
	/** A target not detected for this long is new again. */
	inline constexpr double NewnessSeconds = 30.0;
	/** Alert lines go out one a second; a ninth waiting drops the oldest. */
	inline constexpr double AlertIntervalSeconds = 1.0;
	inline constexpr int32 MaxQueuedAlerts = 8;
	/** The names one alert line spells out before "+k More". */
	inline constexpr int32 AlertNamesShown = 3;
	/** The Compass marks the nearest this many targets, and so do the world marks. */
	inline constexpr int32 MaxCompassMarks = 16;
	/** The world marks are placed again ten times a second. */
	inline constexpr double WorldMarkIntervalSeconds = 0.1;
	/** A world mark's diamond, and how far over the body it sits, in centimeters (find_target.md "World marks"). */
	inline constexpr double WorldMarkWidthCm = 28.0;
	inline constexpr double WorldMarkHeightCm = 32.0;
	inline constexpr double WorldMarkLiftCm = 35.0;
	inline constexpr double WorldMarkMinBodyCm = 30.0;
	inline constexpr double WorldMarkUnknownLiftCm = 220.0;
	/** Alert Volume: 0 to 100 percent by 5, 70 at first. */
	inline constexpr int32 MaxAlertVolume = 100;
	inline constexpr int32 AlertVolumeStep = 5;
	inline constexpr int32 DefaultAlertVolume = 70;
	/** The longest sound name kept (a file's name, shown beside Sound Alert). */
	inline constexpr int32 MaxSoundNameLength = 128;

	/** One watched name: contained in, or (bExact) equal to, an object's name, case ignored. */
	struct FWatchName
	{
		FString Text;
		bool bExact = false;
		bool bEnabled = true;

		bool operator==(const FWatchName& Other) const
		{
			return Text == Other.Text && bExact == Other.bExact && bEnabled == Other.bEnabled;
		}
	};

	/** How the Nearby tab orders its rows (find_target.md "Orders"); saved by name. */
	enum class ENearbyOrder : uint8
	{
		Default,
		Distance,
		Name,
		Relevance,
	};

	/** The options the Options and Nearby tabs set, saved per character with the list. */
	struct FOptions
	{
		bool bWatch = true;
		int32 DetectionRange = MaxDetectionRange;
		bool bChatAlert = true;
		/** #8790: the chat tab the alert line goes to (find_target.md's chat window); empty: Main Chat. */
		FString ChatTabId;
		ENearbyOrder NearbyOrder = ENearbyOrder::Relevance;
		bool bExpandAll = false;
		bool bShowPlayers = false;
		bool bShowMonsters = false;
		bool bShowOther = true;
		bool bMarkInWorld = false;
		bool bSoundAlert = false;
		int32 AlertVolume = DefaultAlertVolume;
		/** The chosen sound's file name; empty: the default chime. The client keeps its own copy of the file. */
		FString SoundName;

		bool operator==(const FOptions& Other) const
		{
			return bWatch == Other.bWatch && DetectionRange == Other.DetectionRange && bChatAlert == Other.bChatAlert &&
				ChatTabId.Equals(Other.ChatTabId, ESearchCase::CaseSensitive) && NearbyOrder == Other.NearbyOrder && bExpandAll == Other.bExpandAll &&
				bShowPlayers == Other.bShowPlayers && bShowMonsters == Other.bShowMonsters &&
				bShowOther == Other.bShowOther && bMarkInWorld == Other.bMarkInWorld &&
				bSoundAlert == Other.bSoundAlert && AlertVolume == Other.AlertVolume && SoundName == Other.SoundName;
		}
	};

	/** #8790: a chat tab the alert may go to, as the Options tab offers it: its id and the player's name for it. */
	struct FChatTabChoice
	{
		FString TabId;
		FString Name;
	};

	/** What a watched name added now would be: added, or why not. */
	enum class EAddResult : uint8
	{
		Added,
		Empty,
		TooLong,
		Duplicate,
		Full,
	};

	/** An object the watch may see: its id, name and offset from the character in meters. */
	struct FCandidate
	{
		int64 ObjectIid = 0;
		FString Name;
		FVector Relative{FVector::ZeroVector};
	};

	/** A detected target, nearest first in a look's list. */
	struct FTarget
	{
		int64 ObjectIid = 0;
		FString Name;
		/** Straight-line meters, height included. */
		double DistanceMeters = 0.0;
	};

	/** Range clamped to 5..240 m in steps of 5. */
	int32 ClampDetectionRange(int32 Meters);
	/** Alert Volume clamped to 0..100 in steps of 5. */
	int32 ClampAlertVolume(int32 Percent);
	/** "70%". */
	FString FormatPercent(int32 Percent);
	/**
	 * Where a world mark sits over an object, in centimeters: 0.35 m over the top of its body (at least 0.30 m
	 * high) when its model's bounds are known, else 2.2 m over its position.
	 */
	FVector PlaceWorldMark(bool bHasBounds, const FVector& BoundsMin, const FVector& BoundsMax, const FVector& Position);
	/** Whole meters, rounded down: "38 m". */
	FString FormatDistance(double Meters);
	/** Watch matches ObjectName (both trimmed, case ignored). An off name matches nothing. */
	bool Matches(const FWatchName& Watch, const FString& ObjectName);
	/** Whether Text (trimmed) may join List as bExact. */
	EAddResult CanAdd(TConstArrayView<FWatchName> List, const FString& Text, bool bExact);
	/** Add Text (trimmed, on, at the end) when CanAdd allows it. */
	EAddResult Add(TArray<FWatchName>& List, const FString& Text, bool bExact);

	/**
	 * The saved document: {"version":1,"options":{...},"names":[{"text","exact","on"}]}. The options are watch, range,
	 * chat, and Nearby's order ("default", "distance", "name", "relevance"), expand_all, players, monsters, other, then
	 * world_marks, sound_alert, volume and sound (the chosen sound's name; absent for the default chime), then chat_tab
	 * (#8790: the alert's chat tab id; absent for Main Chat).
	 */
	FString Encode(TConstArrayView<FWatchName> List, const FOptions& Options);
	/** False on a document that is not one; a bad name or option is dropped or clamped, never fatal. */
	bool Decode(const FString& Text, TArray<FWatchName>& OutList, FOptions& OutOptions);

	/** "Target Detected: A (38 m), B (40 m), C (41 m), +2 More" for a look's new targets, nearest first. */
	FString FormatAlert(TConstArrayView<FTarget> NewTargets);

	/**
	 * The watch: each look takes the candidates, keeps the targets (in range, matching an on name), nearest first,
	 * and returns those that are new: not detected in the last 30 s, or renamed since.
	 */
	class FWatch
	{
	public:
		/** Look at Now (seconds); OutNew gets this look's new targets, nearest first. */
		void Look(double Now, TConstArrayView<FCandidate> Candidates, TConstArrayView<FWatchName> List,
			const FOptions& Options, TArray<FTarget>& OutNew);
		/** Every target of the last look, nearest first. */
		TConstArrayView<FTarget> GetTargets() const { return Targets; }
		/** Forget every target and when it was seen: each is new again. */
		void Reset();

	private:
		struct FSeen
		{
			FString Name;
			double LastSeconds = 0.0;
		};
		TArray<FTarget> Targets;
		TMap<int64, FSeen> Seen;
	};

	/** The chat lines waiting: at most 8, one out a second. */
	class FAlertQueue
	{
	public:
		void Push(const FString& Line);
		/** The next line when one may go out at Now, else false. */
		bool Pop(double Now, FString& OutLine);
		void Clear() { Lines.Reset(); }
		int32 Num() const { return Lines.Num(); }

	private:
		TArray<FString> Lines;
		double LastSentSeconds = -1.0e9;
	};
}
