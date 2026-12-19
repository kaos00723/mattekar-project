#pragma once

#include "Containers/UnrealString.h"
#include "Templates/SharedPointer.h"

class FSlateFontMeasure;
struct FSlateFontInfo;

namespace AcUiHoverCardText
{
	/** How many lines Text takes when wrapped at MaxWidth in Font (a word wider than the line breaks inside). */
	int32 CountWrappedLines(const FString& Text, float MaxWidth, const FSlateFontInfo& Font,
		const TSharedRef<FSlateFontMeasure>& Measure);
}
