#pragma once

#include "Components/ProgressBar.h"
#include "Containers/Array.h"
#include "Containers/ContainerAllocationPolicies.h"
#include "Math/Color.h"
#include "UObject/NameTypes.h"

#include "AcUiSkinMeter.generated.h"

class FSlateWindowElementList;
struct FGeometry;

namespace AcUiSkin
{
	struct FPiece;
}

/**
 * #8689: how an interface skin draws a meter. ACUI has two kinds: a vital's full picture in several heights
 * (vital_health_full in states "13" to "25", a 600-unit capsule with rounded end caps at both ends, drawn at its own
 * width and cut at the share over black, keeping both rounded ends whole at 100%), and a meter with empty and full
 * pictures (meter_xp, toolbar_meter_health, meter_vital_sm_health: the empty one over the box, the full one over it
 * cut at the share). Neither is ever scaled to the share.
 */
namespace AcUiSkinMeter
{
	/** The pictures a meter of Family draws for a bar BoxHeight units tall, or none (Full null) under the skin in effect. */
	struct FArt
	{
		const AcUiSkin::FPiece* Empty = nullptr;
		const AcUiSkin::FPiece* Full = nullptr;
		/** The full picture keeps its own width (a vital's), else it fills the box. */
		bool bOwnWidth = false;
		/** High contrast can replace the full picture with a theme colour inside the original track. */
		FName FillToken = NAME_None;
	};

	/** One clipped horizontal draw of Art.Full in local layout units: the piece at DrawX of DrawWidth, clipped to [ClipX, ClipX + ClipWidth]. */
	struct FSlice
	{
		float DrawX = 0.0f;
		float DrawWidth = 0.0f;
		float ClipX = 0.0f;
		float ClipWidth = 0.0f;
	};

	/** One 1-unit vertical bubble divider inside a segmented HUD strip (never stretched across the bar's width). */
	struct FSegmentedDivider
	{
		float X = 0.0f;
		bool bOnFill = false;
	};

	/** The crisp layout of a segmented HUD meter strip over [0, BoxWidth] x [0, BoxHeight]. */
	struct FSegmentedPlan
	{
		float BoxWidth = 0.0f;
		float BoxHeight = 0.0f;
		float FillLeft = 0.0f;
		float FillWidth = 0.0f;
		float DividerWidth = 1.0f;
		TArray<FSegmentedDivider, TInlineAllocator<16>> Dividers;
	};

	/** The height state a vital's full picture is drawn in for a bar BoxHeight tall: the tallest not above it, else the shortest. Pure. */
	FName HeightState(float BoxHeight);

	/** A meter's empty and full pictures for a bar BoxHeight tall: none unless both are there and the bar is at least half the picture's height. Pure. */
	FArt Pair(const AcUiSkin::FPiece* Full, const AcUiSkin::FPiece* Empty, float BoxHeight);

	/** The art for a bar BoxHeight tall; none when the family is missing or its picture would squash below half height. */
	FArt Find(FName Family, float BoxHeight);

	/**
	 * The clipped horizontal draws of Art.Full for Share (0 to 1) over a box at PositionX of BoxWidth: one slice cut at
	 * the share for paired meters or partial vital bars, and a body-plus-trailing-cap split for a full (100%) own-width
	 * vital bar narrower than its picture so both rounded capsule ends show whole (right cap trailing in LTR, left cap
	 * trailing in RTL). Pure.
	 */
	TArray<FSlice, TInlineAllocator<2>> Plan(float FullBoxWidth, float Pad, bool bOwnWidth, float Share,
		bool bRightToLeft, float PositionX, float BoxWidth);

	/** Draw Art for Share (0 to 1) over the box at Position of Size, filling from the leading edge; the top layer used. */
	int32 Paint(const FArt& Art, float Share, bool bRightToLeft, const FGeometry& Geometry,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FVector2f& Position, const FVector2f& Size,
		const FLinearColor& Tint);

	/**
	 * Plan a crisp token-drawn segmented HUD strip of SegmentCount equal bubble divisions (SegmentCount - 1 vertical
	 * dividers snapped to whole output pixels at EffectiveScale from output-pixel OriginX) for Share (0 to 1) across
	 * BoxWidth x BoxHeight: no bitmap is stretched horizontally. Pure.
	 */
	FSegmentedPlan PlanSegmented(float BoxWidth, float BoxHeight, float Share, bool bRightToLeft, int32 SegmentCount,
		float EffectiveScale = 1.0f, float OriginX = 0.0f);

	/**
	 * Paint Plan with a vertical cylindrical FillColor gradient and crisp 1-unit bubble dividers (dark cut over the
	 * filled part, muted thin_line over the empty track); returns the top layer used.
	 */
	int32 PaintSegmented(const FSegmentedPlan& Plan, const FLinearColor& FillColor, bool bHighContrast,
		const FGeometry& Geometry, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FLinearColor& Tint);
}

/**
 * A progress bar that draws from an interface skin's meter family (SetSkinFamily) while the skin in effect has it and it
 * fills left to right, else as the progress bar it is (its style, Classic's art). Its share is its percent.
 */
UCLASS(meta = (DisplayName = "Skin Meter (Mattekar)"))
class ACBRIDGE_API UAcUiSkinMeter : public UProgressBar
{
	GENERATED_BODY()

public:
	/** The meter family (vital_health_full, meter_xp); None draws the progress bar's own style. */
	void SetSkinFamily(FName InFamily);
	FName GetSkinFamily() const { return SkinFamily; }

	/**
	 * #8689: when InSegments > 1 and the skin's HUD frame is active (ACUI), draw a crisp token-driven segmented strip
	 * (FillColor vertical gradient + InSegments - 1 one-unit dividers) instead of stretching a fixed-width meter bitmap.
	 */
	void SetSegmentedHudFill(int32 InSegments, const FLinearColor& InFillColor);
	int32 GetSegmentedHudCount() const { return SegmentedHudCount; }
	FLinearColor GetSegmentedHudFillColor() const { return SegmentedHudFillColor; }

#if WITH_EDITOR
	virtual const FText GetPaletteCategory() override;
#endif

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	FName SkinFamily;
	int32 SegmentedHudCount = 0;
	FLinearColor SegmentedHudFillColor = FLinearColor::White;
};
