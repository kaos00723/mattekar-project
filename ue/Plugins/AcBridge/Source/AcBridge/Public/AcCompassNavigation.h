#pragma once

#include "Containers/UnrealString.h"
#include "Math/Vector2D.h"

/**
 * #8743: the Compass's destination and the way to it (gvbz's ACUI guide/features/compass.md, "Plates and the
 * destination arrow"), as pure rules every interface theme shares. A destination is outdoors (map coordinates) or
 * tied to a dungeon (its landblock and a place in it); the player's place comes from the authoritative pose, not the
 * radar's cell-quantized readout, so arrival within 3 m is real.
 */
namespace AcCompassNavigation
{
	/** Arrival: within this straight map distance of the destination (compass.md: 3 m). */
	inline constexpr double ArrivalMeters = 3.0;
	/** A coordinate value above this is refused (compass.md: "A value over 102 is refused"). */
	inline constexpr double MaxCoordinate = 102.0;
	/** Meters in one map coordinate unit (10 cells of 24 m). */
	inline constexpr double MetersPerCoordinate = 240.0;
	/**
	 * The Remote Arrow's on/off: the Radar panel's option (`panels.Radar.options.remote_arrow`), saved per character,
	 * Hidden (written as no member) at first. Edit HUD's Radar menu and the Compass's ring gem both set it.
	 */
	inline constexpr const TCHAR* RemoteArrowOptionKey = TEXT("remote_arrow");
	inline constexpr const TCHAR* RemoteArrowHidden = TEXT("hidden");
	inline constexpr const TCHAR* RemoteArrowShown = TEXT("shown");

	enum class EDestinationKind : uint8
	{
		None,
		/** Map coordinates: pointable only while the character is outdoors (or in a building on the landscape). */
		Outdoor,
		/** A place in one dungeon's landblock: pointable only from inside that landblock. */
		Dungeon,
	};

	struct FDestination
	{
		EDestinationKind Kind = EDestinationKind::None;
		/** Outdoor: signed map coordinates (east positive, north positive). */
		double EastWest = 0.0;
		double NorthSouth = 0.0;
		/** Dungeon: the landblock word (0xXXYY) and the landblock-local place in meters (east, north). */
		uint32 Landblock = 0;
		FVector2D LocalMeters{FVector2D::ZeroVector};

		bool IsSet() const { return Kind != EDestinationKind::None; }
		bool operator==(const FDestination& Other) const;
		bool operator!=(const FDestination& Other) const { return !(*this == Other); }
	};

	/** Where the character stands this frame. */
	struct FPlayerPlace
	{
		bool bKnown = false;
		/** In a dungeon (an enclosed place with no landscape around it): outdoor destinations cannot be pointed to. */
		bool bInDungeon = false;
		uint32 Landblock = 0;
		FVector2D LocalMeters{FVector2D::ZeroVector};
		/** The character's map coordinates, when it stands on (or in a building on) the landscape. */
		bool bCoordinatesKnown = false;
		double EastWest = 0.0;
		double NorthSouth = 0.0;
	};

	/** The world presentation's signals a place is read from (FWorldPresentationContextV1's, as of a coherent frame). */
	struct FPlaceSignals
	{
		bool bHavePlayerLandblock = false;
		bool bHavePlayerPose = false;
		bool bInEnvCell = false;
		/** Overworld rendering suppressed: an enclosed interior, or a cell not yet classified. */
		bool bSuppressOverworld = false;
		/** The cell is known to be enclosed (no landscape seen from it). */
		bool bEnclosedInteriorKnown = false;
		uint32 PlayerLandblock = 0;
		FVector2D LocalMeters{FVector2D::ZeroVector};
	};

	/**
	 * The character's place: known only with a valid pose; in a dungeon only in a cell known to be enclosed; with map
	 * coordinates outdoors or in a building known to stand on the landscape. A cell not yet classified is neither, so
	 * no destination is pointable from it.
	 */
	FPlayerPlace MakePlayerPlace(const FPlaceSignals& Signals);

	/** The way from the character to the destination, as the plates and arrows draw it. */
	struct FGuidance
	{
		bool bHasDestination = false;
		/** The destination can be pointed to from here; without it the arrow is grey and there is no distance. */
		bool bPointable = false;
		/** The bearing to the destination from the character's facing, clockwise degrees in [0, 360): 0 is ahead. */
		float RelativeBearingDegrees = 0.0f;
		/** The compass bearing to the destination, clockwise degrees from north in [0, 360). */
		float BearingDegrees = 0.0f;
		/** Straight map distance in meters (height ignored). */
		double DistanceMeters = 0.0;
		/** The offset to the destination in meters (east, north). */
		FVector2D OffsetMeters{FVector2D::ZeroVector};
		bool bArrived = false;
		/** The character's place is known: before it is, no arrow and no distance (compass.md "Edge cases"). */
		bool bPlayerKnown = false;
	};

	/** An outdoor destination at map coordinates. */
	FDestination MakeOutdoor(double NorthSouth, double EastWest);
	/** A destination tied to a dungeon's landblock. */
	FDestination MakeDungeon(uint32 Landblock, const FVector2D& LocalMeters);

	/**
	 * compass.md's coordinates box: Text, trimmed, is exactly one pair -- 1 to 3 digits with up to 6 decimals, N or
	 * S, then a comma, semicolon or space, then the same with E or W -- in any case, with spaces around each part.
	 * A value over 102 is refused. False (and nothing written) when Text is not one.
	 */
	bool ParseCoordinates(const FString& Text, double& OutNorthSouth, double& OutEastWest);

	/** "1,234 m": whole meters, rounded down, with thousands separators. */
	FString FormatDistance(double Meters);

	/** The radar's readout: "42.1N, 33.6E", one decimal each. */
	FString FormatCoordinates(double EastWest, double NorthSouth);
	/**
	 * The coordinates box's own text for a destination ("42.1N, 33.625E"): as precise as ParseCoordinates reads (up to 6
	 * decimals, no trailing zeros), so opening the box over a destination and pressing Enter leaves it where it was.
	 */
	FString FormatEntryCoordinates(double EastWest, double NorthSouth);

	/** The way to Destination from Player facing HeadingDegrees (clockwise from north). */
	FGuidance Evaluate(const FPlayerPlace& Player, float HeadingDegrees, const FDestination& Destination);

	/**
	 * The destination as a layout option value (FAcLayoutEntry options: up to 32 of [A-Za-z0-9_-]): "o_<ew>_<ns>" in
	 * ten-thousandths of a coordinate (about 2.4 cm), or "d_<landblock hex>_<east cm>_<north cm>"; empty for none.
	 */
	FString Encode(const FDestination& Destination);
	/** Encode's inverse; false (and OutDestination none) for an empty or unreadable value. */
	bool Decode(const FString& Value, FDestination& OutDestination);
}
