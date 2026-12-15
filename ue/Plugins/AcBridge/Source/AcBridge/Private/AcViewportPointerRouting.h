#pragma once

#include "Containers/UnrealString.h"

class FSlateUser;
class FWidgetPath;
class SWidget;

namespace AcViewportPointerRouting
{
	/** Empty when the pointer's current Slate hit can act on the game viewport. */
	FString DescribeBlocker(const FWidgetPath& HitPath, const SWidget& Viewport,
		const FSlateUser* User, uint32 PointerIndex);
}
