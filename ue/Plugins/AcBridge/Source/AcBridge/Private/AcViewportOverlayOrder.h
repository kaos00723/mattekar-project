#pragma once

#include "Framework/Application/SlateApplication.h"
#include "Layout/WidgetPath.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SWidget.h"

namespace AcViewportOverlayOrder
{
	/**
	 * True when Path hits a Slate widget painting above OverlayChild inside the game-viewport
	 * SOverlay, or hits a separate popup window / sibling widget outside ViewportOverlay's
	 * ancestor chain. Hits on ViewportOverlay or its ancestors (such as SViewport when clicking
	 * open 3D world space through a HitTestInvisible overlay) return false.
	 */
	inline bool IsHitAboveOverlay(const SWidget& OverlayChild, int32 OverlayZOrder, const FWidgetPath& Path)
	{
		if (!Path.IsValid())
		{
			return false;
		}
		const TSharedPtr<SWidget> ViewportOverlay = OverlayChild.GetParentWidget();
		if (!ViewportOverlay || ViewportOverlay->GetType() != FName(TEXT("SOverlay")))
		{
			return false;
		}
		for (int32 Index = 0; Index + 1 < Path.Widgets.Num(); ++Index)
		{
			if (&Path.Widgets[Index].Widget.Get() != ViewportOverlay.Get())
			{
				continue;
			}
			const SWidget& Hit = Path.Widgets[Index + 1].Widget.Get();
			const FChildren* Slots = ViewportOverlay->GetChildren();
			int32 HitSlotIndex = INDEX_NONE;
			int32 HitZOrder = 0;
			int32 OverlaySlotIndex = INDEX_NONE;
			for (int32 SlotIndex = 0; SlotIndex < Slots->Num(); ++SlotIndex)
			{
				const SWidget& Child = Slots->GetChildAt(SlotIndex).Get();
				if (&Child == &Hit)
				{
					HitSlotIndex = SlotIndex;
					HitZOrder = static_cast<const SOverlay::FOverlaySlot&>(Slots->GetSlotAt(SlotIndex)).GetZOrder();
				}
				if (&Child == &OverlayChild)
				{
					OverlaySlotIndex = SlotIndex;
				}
			}
			if (HitSlotIndex == INDEX_NONE)
			{
				return false;
			}
			return HitZOrder > OverlayZOrder
				|| (HitZOrder == OverlayZOrder && OverlaySlotIndex != INDEX_NONE && HitSlotIndex > OverlaySlotIndex);
		}
		const SWidget& LastWidget = Path.GetLastWidget().Get();
		for (TSharedPtr<SWidget> Ancestor = ViewportOverlay; Ancestor.IsValid(); Ancestor = Ancestor->GetParentWidget())
		{
			if (Ancestor.Get() == &LastWidget)
			{
				return false;
			}
		}
		return true;
	}

	inline bool IsHigherLayerAt(const SWidget& OverlayChild, int32 OverlayZOrder, const FVector2D& ScreenPosition,
		int32 UserIndex)
	{
		if (!FSlateApplication::IsInitialized())
		{
			return false;
		}
		FSlateApplication& Slate = FSlateApplication::Get();
		const FWidgetPath Path = Slate.LocateWindowUnderMouse(ScreenPosition, Slate.GetInteractiveTopLevelWindows(),
			true, UserIndex);
		return IsHitAboveOverlay(OverlayChild, OverlayZOrder, Path);
	}
}
