#pragma once

/**
 * #2402: what the zones follow besides the viewport: the HUD's own options that change a zoned frame's size. The
 * live values are the window manager's (UAcUiWindowManager::GetHudZoneOptions); the default is the shipped HUD.
 */
struct FAcUiHudZoneOptions
{
	/**
	 * The vitals are one row (their Layout option, Horizontal): their zone is the row's, as wide as fits left of the
	 * notifications' zone up to its full width, and the player column under it (Effects, EffectPins) moves up.
	 */
	bool bVitalsHorizontal = false;
	/**
	 * #2454: the vitals are Compact (their Style option): no name row, the numbers inside each thin bar, so their zone
	 * is shorter (stacked or in a row) and the player column under it moves up.
	 */
	bool bVitalsCompact = false;
	/**
	 * #2660: the experience bar's width as a share of the viewport's (its Edit HUD grip; two thirds by default), kept
	 * to what fits (AcUiHudZones::ClampExperienceWidthShare).
	 */
	double ExperienceWidthShare = 2.0 / 3.0;
	/** #8324: the experience bar shows XP and luminance as two stacked bars, so its zone is taller. */
	bool bExperienceSplit = false;
	/**
	 * #8743: layout units the radar draws below its reserved zone now (a destination's lower plate and distance), while
	 * it sits at its zone: the Target's zone follows the radar's bottom by as much.
	 */
	double RadarExtentBelow = 0.0;
	/** #8743: layout units a ring sized past the theme's reaches left of the radar's zone, while it sits there. */
	double RadarExtentLeft = 0.0;
	/**
	 * #8836: layout units the action bar draws above its reserved zone now (its combat pane at a Text Scale over 1.0,
	 * or its Size), while it sits at its zone: the jump meter's zone follows the bar's top by as much.
	 */
	double ActionBarExtentAbove = 0.0;

	bool operator==(const FAcUiHudZoneOptions& Other) const
	{
		return bVitalsHorizontal == Other.bVitalsHorizontal && bVitalsCompact == Other.bVitalsCompact &&
			ExperienceWidthShare == Other.ExperienceWidthShare && bExperienceSplit == Other.bExperienceSplit &&
			RadarExtentBelow == Other.RadarExtentBelow && RadarExtentLeft == Other.RadarExtentLeft &&
			ActionBarExtentAbove == Other.ActionBarExtentAbove;
	}
	bool operator!=(const FAcUiHudZoneOptions& Other) const { return !(*this == Other); }
};
