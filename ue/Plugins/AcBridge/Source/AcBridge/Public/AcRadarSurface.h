#pragma once

#include "CoreMinimal.h"
#include "Components/Widget.h"
#include "Fonts/SlateFontInfo.h"
#include "AcRadarSurface.generated.h"

class SAcRadarSurface;
class SButton;
class UAcRadarWidget;
class UMattekarMapSubsystem;
namespace AcCompassLand { struct FLandView; }
struct FAcUiRadarState;
struct FAcDungeonMapView;
namespace AcCompassNavigation { struct FGuidance; }
namespace AcCompassView { struct FView; }

/**
 * The hovered contact's name label (#2565), in the surface's local units: a plate sized from the
 * name as drawn (its font, at the current Text Scale) plus the padding, near the radar's bottom
 * edge and inside the surface. A name too wide for the surface shrinks its font to fit, down to
 * three quarters of its size, and past that keeps what fits and ends in an ellipsis.
 */
struct FAcRadarHoverLabel
{
	/** The room between the plate's edge and the text, on each side. */
	static constexpr float PaddingX = 10.0f;
	static constexpr float PaddingY = 4.0f;

	/** The words drawn: the name, or its start and an ellipsis. */
	FString Text;
	FVector2f PlatePosition{FVector2f::ZeroVector};
	FVector2f PlateSize{FVector2f::ZeroVector};
	FVector2f TextPosition{FVector2f::ZeroVector};
	FSlateFontInfo Font;
};

/**
 * UMG host for the radar's native Slate paint surface. The semantic data stays in UAcUiModel;
 * this widget owns only efficient per-frame drawing, hover hit testing, and pointer consumption.
 */
UCLASS()
class ACBRIDGE_API UAcRadarSurface : public UWidget
{
	GENERATED_BODY()

public:
	UAcRadarSurface(const FObjectInitializer& ObjectInitializer);

	void SetRadarWidget(class UAcRadarWidget* InRadarWidget);
	/** What the disc draws: the Compass view (zoom and rotation) when the radar domain has one, else the model's. */
	const FAcUiRadarState* GetRadarState() const;
	/** #8743: the Compass's zoom and rotation as of this frame, or null without a radar domain. */
	const AcCompassView::FView* GetCompassView() const;
	/** The wheel over the map. */
	void StepCompassZoom(int32 Notches) const;
	/** #8743: the ACUI ring's size across, whether its band may be dragged now, and the drag's size. */
	float GetRingDiameter() const;
	bool CanResizeRing() const;
	void SetRingDiameter(float Diameter, bool bSave) const;
	void DiscardRingDiameter() const;
	FVector2D GetRingCentreShift(float FromDiameter, float ToDiameter) const;
	/** ADR 0058: the dungeon map to draw under the blips; false outside an enclosed area. */
	bool GetDungeonView(FAcDungeonMapView& OutView) const;
	/** #8743 (AcRadarLand.cpp): the ACUI Compass's land map this frame, or null without a radar domain. */
	const AcCompassLand::FLandView* GetCompassLand() const;
	UMattekarMapSubsystem* GetMapSubsystem() const;
	void SelectRadarObject(int64 ObjectIid) const;
	/** A right-click on the disc away from a contact: the Compass's menu at ScreenPosition (absolute). */
	void OpenCompassMenu(const FVector2D& ScreenPosition) const;
	/** #8743: the way to the destination as of this frame (its mark on the disc), or null. */
	const AcCompassNavigation::FGuidance* GetCompassGuidance() const;

	/**
	 * Where the hover label for Name goes on a surface of SurfaceSize (what OnPaint draws). The text is
	 * measured as Slate rasterizes it at LayoutScale (the geometry's scale: UI Scale times DPI).
	 */
	static FAcRadarHoverLabel LayoutHoverLabel(const FString& Name, const FVector2f& SurfaceSize,
		float LayoutScale = 1.0f);

	//~ UWidget
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;
	virtual void SynchronizeProperties() override;

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	UPROPERTY(Transient)
	TObjectPtr<UAcRadarWidget> RadarWidget;

	TSharedPtr<SAcRadarSurface> RadarSlate;
	TSharedPtr<SButton> AccessibleHost;
};
