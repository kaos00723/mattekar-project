#pragma once

#include "AcTextStyle.h"
#include "HAL/Platform.h"
#include "Kit/AcUiKitTypes.h"

class FText;
class UAcUiButton;
class UTextBlock;
class UVerticalBox;
class UWidget;
class UWidgetTree;

/** #8743: what the Find Target window's pages share (AcFindTargetWidget*.cpp). */
namespace AcFindTargetWidgetParts
{
	/** Between a page's parts, and between rows. */
	inline constexpr float Gap = 8.0f;
	inline constexpr float RowGap = 2.0f;

	/** Add Widget to Stack, Above units under the part before, filling the rest of the height when bFill. */
	void AddStacked(UVerticalBox& Stack, UWidget* Widget, float Above, bool bFill = false);
	/** A HUD text of Role, wrapping, muted when bMuted. */
	UTextBlock* MakeText(UWidgetTree& Tree, const TCHAR* Name, const FText& Text, AcTextStyle::EAcTextRole Role,
		bool bMuted);
	UAcUiButton* MakeButton(UWidgetTree& Tree, const TCHAR* Name, const FText& Label, EAcUiButtonRole Role);
}
