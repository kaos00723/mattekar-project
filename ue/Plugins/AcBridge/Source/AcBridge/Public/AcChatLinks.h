#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "HAL/Platform.h"

enum class EAcChatLinkKind : uint8
{
	/** Retail's <Tell:IIDString:id:text>label<\Tell> markup, which Decal plugins write. */
	Plugin,
	/** A map coordinate in chat text (e.g. "61.4S, 82.5E"); a click sends signed NS/EW to plugins (#8495). */
	Coordinate,
};

/**
 * A clickable link in a chat line: either retail's <Tell:IIDString:id:text>label<\Tell> markup (#5489)
 * or a plain-text map coordinate (#8495).
 */
struct FAcChatLink
{
	/** The label's first character and length in the line as shown. */
	int32 Start = 0;
	int32 Length = 0;
	uint32 Id = 0;
	/** What the plugin reads on a click: the tag's string after the id (it may hold more colons). */
	FString Text;
	EAcChatLinkKind Kind = EAcChatLinkKind::Plugin;
	/** Signed map coordinates for Coordinate links: north/east positive, south/west negative. */
	double NorthSouth = 0.0;
	double EastWest = 0.0;
};

namespace AcChatLinks
{
	/**
	 * The line as shown, its links' labels in place of their markup, into OutShown, and each link into OutLinks.
	 * False (both left empty) when Raw holds no well-formed link; markup that is not well formed is left as written.
	 * The id is decimal or 0x-prefixed hex, as retail writes it.
	 * The closing tag accepts one or two literal backslashes, as used by Decal plugins.
	 */
	ACBRIDGE_API bool Parse(const FString& Raw, FString& OutShown, TArray<FAcChatLink>& OutLinks);

	/**
	 * Finds plain-text map coordinates (N/S then E/W, e.g. "61.4S, 82.5E") in Text, returning signed
	 * NorthSouth (S negative) and EastWest (W negative) links in order. False when none are found.
	 */
	ACBRIDGE_API bool FindCoordinates(const FString& Text, TArray<FAcChatLink>& OutLinks);

	/**
	 * Appends coordinate links found in Shown to InOutLinks, skipping any span that overlaps an existing
	 * link or the excluded speaker range [ExcludedStart, ExcludedStart + ExcludedLength), and keeps
	 * InOutLinks sorted by Start.
	 */
	ACBRIDGE_API void AppendCoordinates(const FString& Shown, TArray<FAcChatLink>& InOutLinks,
		int32 ExcludedStart = 0, int32 ExcludedLength = 0);
}
