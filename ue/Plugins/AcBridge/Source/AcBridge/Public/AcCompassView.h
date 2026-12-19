#pragma once

#include "AcUiModel.h"
#include "Containers/UnrealString.h"
#include "Templates/Function.h"

/**
 * #8743: the Compass's zoom and rotation (out/acui-ref guide/features/compass.md "Zoom", standards/windows/compass.md):
 * what the radar disc shows, made from the model's radar each frame. Every interface theme draws from it.
 */
namespace AcCompassView
{
	/** The map's width across, in meters: 100 to 1,000, 1.25 times a wheel notch. */
	inline constexpr double MinZoomMeters = 100.0;
	inline constexpr double MaxZoomMeters = 1000.0;
	inline constexpr double ZoomStep = 1.25;

	/**
	 * The width after Notches of the wheel from CurrentMeters (the game's own when no zoom is set): up divides by
	 * 1.25 a notch (closer in), down multiplies, within 100 to 1,000. A notch that would move the other way (zooming in
	 * from a dungeon's 50 m, below the least zoom) leaves the width as it is.
	 */
	double StepZoom(double CurrentMeters, int32 Notches);

	/** The zoom as saved per character: whole meters, or empty for none (the game's own range). */
	FString EncodeZoom(double ZoomMeters);
	/** EncodeZoom's inverse: 0 (none) for an empty or unreadable value, else clamped to 100 to 1,000. */
	double DecodeZoom(const FString& Value);

	/** The ring's size across, in layout units (design pixels): 248 to 500, sized by a drag on its band. */
	inline constexpr float MinRingDiameter = 248.0f;
	inline constexpr float MaxRingDiameter = 500.0f;
	/** The band reaches this far past the ring's outer edge. */
	inline constexpr float RingBandSlack = 2.0f;

	/** A press PointerDistance from the ring's middle is on its band: from the map's edge to 2 past the ring. */
	bool IsOnRingBand(float PointerDistance, float InnerRadius, float OuterRadius);
	/**
	 * The ring's size across while its band is dragged: the whole size, 248 to 500, whose edge (GrabOffset past it, where
	 * the band was pressed) lies under the pointer. PointerDistance gives the pointer's distance from the ring's middle
	 * at a size: constant when the middle stays put, changing when the ring grows from a corner. Of equally good sizes,
	 * the one nearest Current.
	 */
	float FitRing(TFunctionRef<float(float Diameter)> PointerDistance, float GrabOffset, float Current);
	/** The ring as saved per character: whole units, or empty for none (the theme's own size). */
	FString EncodeRing(float Diameter);
	/** EncodeRing's inverse: 0 (none) for an empty or unreadable value, else clamped to 248 to 500. */
	float DecodeRing(const FString& Value);

	/** What the disc draws this frame. */
	struct FView
	{
		/** Range is the disc's radius, Contacts every contact inside it, HeadingDegrees the turn of the letters. */
		FAcUiRadarState Radar;
		/** The player arrow's turn on the disc, clockwise degrees: 0 heading-up, the facing north-up. */
		float PlayerArrowDegrees = 0.0f;
		/** Heading-up: the character's facing is up; else north is. */
		bool bHeadingUp = true;
		/**
		 * Find Target's marks (find_target.md "Alerts"): each target's offset in the disc's frame, as Contacts', in or
		 * past the disc's reach; the disc holds one past it just inside its edge.
		 */
		TArray<FVector> TargetMarks;
	};

	/**
	 * The disc for Source at ZoomMeters across (0: the game's own range), heading-up or north-up. North-up turns every
	 * contact from the character's frame into the map's (east right, north up) and the letters stay still. TargetIids
	 * are the objects Find Target marks: each one Source knows (in range or past it) becomes a TargetMarks entry.
	 */
	void Make(const FAcUiRadarState& Source, double ZoomMeters, bool bHeadingUp, FView& OutView,
		TConstArrayView<int64> TargetIids = {});

	/** A point's place on the disc for a bearing (clockwise from north) and the view: the turn from up. */
	float DiscTurnDegrees(const FView& View, float BearingDegrees, float RelativeBearingDegrees);
}
