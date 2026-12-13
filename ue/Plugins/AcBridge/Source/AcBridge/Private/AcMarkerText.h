#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector2D.h"

/**
 * #7898: Decal's world text (UtilityBelt's Nametags, VTank's route labels) paints in Slate at output
 * resolution, after the temporal upscaler, instead of as scene text that FSR and XeSS accumulate into
 * history and smear. These helpers size a label from its world height as the camera projects it.
 */
namespace AcMarkerText
{
	/**
	 * Slate's font size is in points at 96 DPI (a 1 pt em is 4/3 local units), and the UI font's line is
	 * about 1.17 em. TextRender's WorldSize is the line height, so a label keeps its world size by
	 * matching the projected line.
	 */
	constexpr float LocalUnitsPerPoint = 96.0f / 72.0f;
	constexpr float LineHeightPerEm = 1.17f;
	/** Smaller than this a label is unreadable dots; it holds this size instead, so it stays legible. */
	constexpr float MinimumFontSize = 7.0f;
	/** A label at the camera's nose is capped, so it never covers the screen. */
	constexpr float MaximumFontSize = 64.0f;

	/** The font size whose line is LineHeightLocal (Slate local units) tall, held in the legible range. */
	inline float FontSizeForLineHeight(float LineHeightLocal)
	{
		const float Size = FMath::Max(0.0f, LineHeightLocal) / (LocalUnitsPerPoint * LineHeightPerEm);
		return FMath::Clamp(Size, MinimumFontSize, MaximumFontSize);
	}

	/**
	 * The label's line height in local units from two projected points, its anchor and one line height
	 * above it along the camera's up axis (viewport pixels), and the pixel-to-local scale.
	 */
	inline float ProjectedLineHeight(const FVector2D& AnchorPixels, const FVector2D& TopPixels, float PixelToLocal)
	{
		return static_cast<float>(FVector2D::Distance(AnchorPixels, TopPixels)) * PixelToLocal;
	}

	/** A label's lines: TextRender breaks a line at "<br>" (and at a newline); empty lines keep their place. */
	inline TArray<FString> SplitLines(const FString& Text)
	{
		TArray<FString> Lines;
		if (Text.IsEmpty())
		{
			return Lines;
		}
		Text.Replace(TEXT("<br>"), TEXT("\n")).ParseIntoArrayLines(Lines, /*bCullEmpty*/ false);
		return Lines;
	}
}
