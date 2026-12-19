#pragma once

#include "Containers/UnrealString.h"
#include "Fonts/SlateFontInfo.h"
#include "Math/Vector2D.h"

class FSlateWindowElementList;
class UMattekarMapSubsystem;
class UBorder;
class USizeBox;
class UTextBlock;
class UVerticalBoxSlot;
struct FAcUiRadarState;
struct FGeometry;
namespace AcCompassLand { struct FLandView; }

/**
 * #8689: client-drawn vector Compass restyle for gvbz's ACUI theme (standards/windows/compass.md,
 * layouts/windows/compass/holtburg.json, pinned 6bbd12e). Active only under ACUI; Mattekar and
 * Classic keep their existing radar paths pixel-identical.
 */
namespace AcRadarAcui
{
	/**
	 * Compass ring diameter in layout units (compass.md: 248 to 500 across). Sized at 273 so
	 * RingDesiredSize (273) + PlateTopGap (15) + PlateMinHeight (28) = 316, matching the HUD's
	 * reserved Radar height (AcUiHudZones GAcZoneRadarSize.Y = 316) and preserving the full 8-unit
	 * clearance above the Target HUD.
	 */
	inline constexpr float RingDesiredSize = 273.0f;
	/** Width of the metallic gold compass ring band in layout units (compass.md: 15 wide). */
	inline constexpr float RingBandWidth = 15.0f;
	/** Outer rim allowance inside the radar square so the dark edge and AA never clip. */
	inline constexpr float RingOuterRimInset = 1.0f;
	/** Coordinates plate metrics (compass.md: 132x28, 15 under the ring, corners 4, bold 15 px text). */
	inline constexpr float PlateMinWidth = 132.0f;
	inline constexpr float PlateMinHeight = 28.0f;
	inline constexpr float PlateTopGap = 15.0f;
	inline constexpr float PlateCornerRadius = 4.0f;
	/** Design-pixel sizes converted to Slate points at 96 DPI (3/4 pt per design px). */
	inline constexpr float CardinalFontPoints = 9.75f; // 13 design px bold
	inline constexpr float PlateFontPoints = 11.25f;   // 15 design px bold
	/** #8743: the distance line under the plates (holtburg.json: 14 px text on a 19 line). */
	inline constexpr float DistanceFontPoints = 10.5f;

	/** gvbz's functional face, bold, at Points (the plates, the letters and the distance). */
	FSlateFontInfo MakeBoldFont(float Points);

	/**
	 * True when the active interface theme draws the vector compass: its `size.compassRing` is above 0 (#8743: a
	 * theme token, not a skin name) and no Classic radar art is in effect.
	 */
	bool IsActive();

	/** The ring's diameter in layout units: the theme's `size.compassRing` (RingDesiredSize under ACUI). */
	float RingDiameter();

	/** Outer radius of the gold compass ring inside a radar surface of Size. */
	float OuterRadius(const FVector2f& Size);

	/** Inner radius of the gold compass ring (the map disc boundary). */
	float InnerRadius(const FVector2f& Size);

	/** Radius inside which radar contacts and dungeon underlay draw (clear of the inner rim). */
	float ContactRadius(const FVector2f& Size);

	/**
	 * Graduation tick geometry at Degree (0..359, clockwise from north): false at N/E/S/W or
	 * non-5-degree bearings; 8.0x1.8 at NE/SE/SW/NW, 5.5x1.4 every 15 deg, 3.2x1.1 every 5 deg.
	 */
	bool GetGraduationTick(int32 Degree, float& OutLength, float& OutWidth);

	/**
	 * Coordinates string for the ACUI top plate: two decimals outdoors ("42.10N, 33.60E"),
	 * or "Dungeon" indoors when coordinates are not valid.
	 */
	FString FormatCoordinates(bool bCoordinatesValid, float EastWest, float NorthSouth);

	/** Draw the dark map disc inside the gold ring (radar.discFill). */
	void DrawDisc(FSlateWindowElementList& OutDrawElements, int32 LayerId, const FGeometry& Geometry,
		const FVector2f& Center, float DiscRadius, float Opacity);

	/**
	 * Draw the 15-wide beveled gold ring band, dark graduations, and green bold N/E/S/W letters
	 * rotated with the radar's heading. Uses layers LayerId through LayerId + 2.
	 */
	void DrawRingAndCompass(const FAcUiRadarState& Radar, FSlateWindowElementList& OutDrawElements,
		int32 LayerId, const FGeometry& Geometry, const FVector2f& Center, float Opacity);

	/**
	 * Draw the gold character facing arrow (#FFB020 with #281D0E edge) at the centre pointing up
	 * (heading-up). Uses LayerId (fill) and LayerId + 1 (outline).
	 */
	void DrawPlayerArrow(FSlateWindowElementList& OutDrawElements, int32 LayerId, const FGeometry& Geometry,
		const FVector2f& Center, float DiscRadius, float Opacity, float TurnDegrees = 0.0f);

	/**
	 * #8743 (AcRadarLand.cpp): the land map under the disc, outdoors: the world map's tiles, then Compass Impassable
	 * Terrain and Compass Contour Lines, turned so HeadingDegrees is up, at the blips' scale (RangeMeters out on
	 * ContactRadius), clipped to DiscRadius. Uses LayerId through LayerId + 2; returns the next free layer.
	 */
	int32 DrawLand(const AcCompassLand::FLandView& Land, UMattekarMapSubsystem* Map, float HeadingDegrees,
		float RangeMeters, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FGeometry& Geometry,
		const FVector2f& Center, float ContactRadius, float DiscRadius, float Opacity);

	/** #8743: the view cone (radar.viewCone), 24 degrees each side of FacingDegrees (clockwise from up). */
	void DrawViewCone(FSlateWindowElementList& OutDrawElements, int32 LayerId, const FGeometry& Geometry,
		const FVector2f& Center, float DiscRadius, float FacingDegrees, float Opacity);

	/** compass.md: a ring gem is 28 across, 38 from the next along the band's middle. */
	inline constexpr float RingGemSize = 28.0f;
	inline constexpr float RingGemSpacing = 38.0f;
	/**
	 * Where ring gem Step sits on a ring Diameter across, from the ring square's top-left: Remote Arrow at NW (0),
	 * Lock Interface one step toward W (-1), Find Target one step toward N (1), on the band's middle.
	 */
	FVector2f RingGemCentre(float Diameter, int32 Step);

	/** #8743: Offset turned clockwise on screen by Degrees (a north-up Compass's player arrow). */
	FVector2f TurnOffset(const FVector2f& Offset, float Degrees);

	/**
	 * Apply or clear ACUI coordinates plate styling (132x28 min size, #020203 fill, 1u thin_line
	 * border with dark outer edge, corners 4, bold 15 px #F9F9F3 text, 15u gap below ring).
	 */
	void ApplyCoordinatesChrome(bool bAcui, USizeBox* PlateFrame, UBorder* PlateOuter, UBorder* PlateInner,
		UTextBlock* CoordinatesText, UVerticalBoxSlot* CoordinatesSlot);
}
