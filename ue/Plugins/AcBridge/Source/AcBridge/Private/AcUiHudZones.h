#pragma once

#include "AcUiHudZoneOptions.h"
#include "Containers/ArrayView.h"
#include "Math/Box2D.h"
#include "Math/Vector2D.h"
#include "UObject/NameTypes.h"
#include "Widgets/Layout/Anchors.h"

class UCanvasPanelSlot;

/**
 * ADR 0046 section 4: one HUD panel's default canvas slot on a viewport, in layout units. A point
 * anchor (normalized), the offset from it, the frame's alignment on it, and the size the zone
 * reserves for the frame (the frame's real size may differ; the reservation is what the zones keep
 * disjoint).
 */
struct FAcUiHudZoneSlot
{
	FVector2D Anchor = FVector2D::ZeroVector;
	FVector2D Offset = FVector2D::ZeroVector;
	FVector2D Alignment = FVector2D::ZeroVector;
	FVector2D Reserved = FVector2D::ZeroVector;
};

/**
 * ADR 0046 P4: the one owner of the HUD panels' default places (the zones). Stateless: every answer
 * is computed for a viewport. The panels (UAcHudPanel::ApplyHudZoneDefault), the window zone
 * (UAcUiWindowManager::GetDefaultWindowZone) and the layout check all read it, so they cannot drift.
 *
 * Zoned ids: Vitals, Effects, EffectPins (#2190), Fellowship, Radar, LinkStatus, Target, Notifications, Chat,
 * ActionBar, JumpBar, MenuBar, ItemShortcuts, WorldTooltip and Experience. None is reserved now: a zone added ahead of
 * its panel is reserved here only, with no registry row until its widget lands. The world tooltip
 * (#2209) takes no HUD layout: it places itself on its zone (AcWorldTooltipPlacement).
 *
 * The narrow rule: the combat cluster (ActionBar, JumpBar) is centred on the viewport, slid right as far as it must
 * to clear the chat and the bottom-right stack (the item shortcuts over the menu bar, the user's call of 2026-11-16).
 * Too narrow for both (under 1584 units, so 1080p at UI Scale 1.25, 1536, now lifts it) the chat lifts above the
 * cluster instead. Under 1146 units (#8764, IsCornerLifted) the bottom-right stack lifts above the cluster's top and
 * the cluster centres between the margins; where the target frame then has no room between the radar and the lifted
 * stack (720 units tall) it sits beside the radar (IsTargetBesideRadar). A saved layout is never moved.
 *
 * #2402: the vitals' Horizontal layout is one row (FAcUiHudZoneOptions): 426 units wide, or as wide as fits a column
 * gap left of the notifications' zone (312.8 at 1280x720), 96 tall, and the effects indicator and pinned effects sit
 * under the row. The window zone stays the stacked column's band whatever the layout, so the row's right end reaches
 * into the band's top-left corner (a documented gap: windows open centred in the band, and a HUD option never moves
 * a window).
 *
 * #2454: the vitals' Compact style (no name row, the numbers inside thin bars) makes their zone shorter: 108 tall
 * stacked, 42 as the row (each its Text Scale 1.5 height), and the column under it moves up by what that saves.
 */
namespace AcUiHudZones
{
	/** The viewport the authored slots are written for (1080p at UI Scale 1.0). */
	inline const FVector2D GReferenceViewport(1920.0, 1080.0);

	/** Every zoned id, the reserved ones included. */
	TConstArrayView<FName> GetZonedIds();
	/** The id is reserved for a panel that does not exist yet (none since the menu bar, #2225). */
	bool IsReservedId(FName Id);
	/**
	 * The zone Id's zone sits inside by design, or NAME_None (#2248: the link status dot sits in the empty
	 * top-right corner of the radar's square, clear of its round plate). Every other pair of zones is disjoint,
	 * but for one documented gap: at 1280x720 the lifted chat reaches into the pinned effects' row (#2190, 4b(a)).
	 */
	FName GetHostId(FName Id);
	/**
	 * The room the radar's top row leaves at its right for the link status dot: unlocked, the radar's drag grip
	 * ends this far in from its right edge, so the dot never covers it.
	 */
	double GetRadarCornerReserve();
	/**
	 * How far a radar panel PanelWidth wide, GrowthBelow taller than its zone (a larger ring, the destination rows), at
	 * the element Size ElementScale, reaches past its zone: X to the left, Y below (FAcUiHudZoneOptions' RadarExtentLeft
	 * and RadarExtentBelow), in whole units. The Size scales the whole panel about the zone's top-right corner.
	 */
	FVector2D GetRadarExtents(double PanelWidth, double GrowthBelow, double ElementScale);
	/**
	 * #8836: how far an action bar frame FrameHeight tall, at the element Size ElementScale, reaches above its zone
	 * (FAcUiHudZoneOptions::ActionBarExtentAbove), in whole units. The Size scales the frame about the zone's bottom
	 * centre, so it grows up.
	 */
	double GetActionBarExtentAbove(double FrameHeight, double ElementScale);

	/** Id's default slot on a viewport of ViewportUnits with the HUD's Options; false for an id with no zone. */
	bool FindSlot(FName Id, const FVector2D& ViewportUnits, FAcUiHudZoneSlot& OutSlot,
		const FAcUiHudZoneOptions& Options = FAcUiHudZoneOptions());
	/** Where a frame of Size sits at Slot on a viewport of ViewportUnits (a point anchor's arithmetic). */
	FBox2D PlaceFrame(const FAcUiHudZoneSlot& Slot, const FVector2D& Size, const FVector2D& ViewportUnits);
	/** Id's reserved rect on a viewport; false for an id with no zone. */
	bool FindReservedRect(FName Id, const FVector2D& ViewportUnits, FBox2D& OutRect,
		const FAcUiHudZoneOptions& Options = FAcUiHudZoneOptions());

	/** #2624: the experience bar's width as a share of the viewport's by default: two thirds. */
	inline constexpr double GExperienceDefaultWidthShare = 2.0 / 3.0;
	/** #2660: the narrowest share its width grip leaves it at. */
	inline constexpr double GExperienceMinimumWidthShare = 0.2;
	/** #2624: one experience bar's height. */
	inline constexpr double GExperienceHeight = 8.0;
	/**
	 * #8324: split, two bars of GExperienceSplitBarHeight a GExperienceSplitGap apart (luminance over XP): 12 tall, so
	 * its top, 4 above the bottom edge, stays at the chat's bottom (16 in) and under every other zone.
	 */
	inline constexpr double GExperienceSplitBarHeight = 5.0;
	inline constexpr double GExperienceSplitGap = 2.0;
	inline constexpr double GExperienceSplitHeight = 2.0 * GExperienceSplitBarHeight + GExperienceSplitGap;
	/**
	 * #2660: Share kept to what a viewport ViewportWidth units wide takes: at least the minimum share, and at most the
	 * width less the zone margin at either end (never under the minimum). A share that is not finite or not above 0
	 * reads as the default.
	 */
	double ClampExperienceWidthShare(double Share, double ViewportWidth);
	/** #2660: the experience bar's width for Share (clamped) on a viewport ViewportWidth units wide, in whole units. */
	double GetExperienceWidth(double Share, double ViewportWidth);

	/** The narrow rule: the chat lifts above the combat cluster on a viewport this narrow. */
	bool IsChatLifted(const FVector2D& ViewportUnits);
	/** The combat cluster's centre across, in layout units from the viewport's left edge. */
	double GetClusterCentre(const FVector2D& ViewportUnits);
	/**
	 * #8764: the compact rule: on a viewport too narrow for the combat cluster beside the bottom-right stack even with
	 * the chat lifted (under 1146 units, as 1024x768 at UI Scale 1.5), the stack (menu bar, item shortcuts, world
	 * tooltip) lifts a column gap above the cluster, beside the lifted chat, and the cluster centres under them.
	 */
	bool IsCornerLifted(const FVector2D& ViewportUnits);
	/**
	 * #8764: the target frame sits left of the radar, at the top, rather than under it: where the lifted bottom-right
	 * stack leaves no room for it under the radar (a short, narrow viewport).
	 */
	bool IsTargetBesideRadar(const FVector2D& ViewportUnits, const FAcUiHudZoneOptions& Options = FAcUiHudZoneOptions());

	/**
	 * The window zone (ADR 0046 section 4), for the stacked vitals whatever their layout (#2402): the band between
	 * the player column (Vitals, Effects) and
	 * the awareness column (Radar with the LinkStatus dot in its corner, Target), from the top margin to above the combat
	 * cluster, each a margin clear. Degenerate (at its left and top) on a viewport too small for a band.
	 */
	FBox2D ComputeWindowZone(const FVector2D& ViewportUnits);

	/**
	 * A frame on a slot with these anchors can take a zone: a point anchor (its offsets' right and bottom
	 * are its size, kept when re-anchored). A skin that stretches its frame keeps its own slot.
	 */
	bool IsZonePlaceable(const FAnchors& Anchors);
	/**
	 * Put Id's slot for ViewportUnits on CanvasSlot: its point anchor, alignment and offset (the slot's
	 * size and auto-size are kept). Sets only what differs. False for an id with no zone, or a stretched
	 * slot (IsZonePlaceable), which is left as it is.
	 */
	bool ApplySlot(UCanvasPanelSlot& CanvasSlot, FName Id, const FVector2D& ViewportUnits,
		const FAcUiHudZoneOptions& Options = FAcUiHudZoneOptions());
}
