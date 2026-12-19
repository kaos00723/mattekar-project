#pragma once

#include "Components/Widget.h"
#include "AcCompassArrow.generated.h"

class SAcCompassArrow;
class FSlateWindowElementList;
struct FGeometry;

/**
 * #8743: the Compass's destination arrow (gvbz's ACUI compass.md: left half radar.destinationArrowLeft, right half
 * radar.destinationArrowRight, edge radar.destinationArrowEdge), turned by the bearing from the character's facing so
 * straight up is straight ahead. A destination that cannot be pointed to draws it grey (each colour the average of
 * its three values) at half alpha, pointing up. Every theme draws it from its own tokens; the Remote Arrow draws the
 * same shape at three times the size.
 */
UCLASS()
class ACBRIDGE_API UAcCompassArrow final : public UWidget
{
	GENERATED_BODY()

public:
	/** The arrow's length at Scale 1, tip to back corners, in layout units (126 for the Remote Arrow's 3x). */
	static constexpr float Length = 38.0f;
	/** Its width across the back corners at Scale 1. */
	static constexpr float Width = 30.0f;

	/** Nothing drawn while hidden; otherwise the arrow turned by RelativeBearingDegrees, or grey while !bPointable. */
	void SetArrow(bool bShown, bool bPointable, float RelativeBearingDegrees);
	void SetArrowScale(float InScale);
	bool IsArrowShown() const { return bShown; }
	bool IsArrowPointable() const { return bPointable; }
	float GetBearingDegrees() const { return BearingDegrees; }
	float GetArrowScale() const { return Scale; }

	/** The Compass's own arrow scale in a theme: ACUI's full size, the compact readout's half elsewhere. */
	static float GetCompassScale(bool bAcui) { return bAcui ? 1.0f : 0.5f; }
	/** The Remote Arrow is the Compass's arrow at three times its size (compass.md). */
	static constexpr float RemoteArrowFactor = 3.0f;
	/** The square an arrow at Scale needs at any turn (its longest reach from its centre is a back corner's). */
	static float GetTurnRoom(float Scale);

	/** Draw the arrow centred on Center (local to Geometry). */
	static void Draw(FSlateWindowElementList& OutDrawElements, int32 LayerId, const FGeometry& Geometry,
		const FVector2f& Center, float Scale, bool bPointable, float RelativeBearingDegrees, float Opacity);

	//~ UWidget
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	TSharedPtr<SAcCompassArrow> ArrowSlate;
	bool bShown = false;
	bool bPointable = false;
	float BearingDegrees = 0.0f;
	float Scale = 1.0f;
};
