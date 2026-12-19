#pragma once

#include "AcHudPanel.h"
#include "AcRemoteArrowWidget.generated.h"

class UAcCompassArrow;
class USizeBox;
class UTextBlock;
namespace AcCompassNavigation { struct FGuidance; }

/**
 * #8743: the Remote Arrow (gvbz's ACUI guide/features/compass.md "Remote Arrow"): the Compass's destination arrow at
 * three times its size as a free-standing HUD element, with the distance centred under it (bold 18,
 * radar.remoteArrowDistance with a radar.remoteArrowDistanceEdge edge; no frame and no ground). It draws what the
 * Compass's arrow would: nothing without a destination, grey with no distance where it cannot point. Its place is its
 * own Edit HUD placement, first centred across with its top at 12% of the screen's height. UAcRemoteArrowDomain owns
 * it and shows it while the Radar's Remote Arrow option is on.
 */
UCLASS()
class ACBRIDGE_API UAcRemoteArrowWidget final : public UAcHudPanel
{
	GENERATED_BODY()

public:
	/** Room across for the distance line ("48,960 m" in bold 18 at Text Scale 1.5). */
	static constexpr float FrameWidth = 190.0f;

	UAcRemoteArrowWidget(const FObjectInitializer& ObjectInitializer);

	/** Show the way to the destination this frame (null: no destination). */
	void ShowGuidance(const AcCompassNavigation::FGuidance* Guidance);

	const UAcCompassArrow* GetArrowForDiagnostics() const { return Arrow; }
	/** The distance line as shown ("" while none shows; its room is kept). */
	FString GetDistanceTextForDiagnostics() const;

	/** Its whole frame is the world's while the HUD layout is locked: it draws only an arrow and a line, never a control. */
	bool IsWorldRoomAt(const FVector2D& ScreenPosition) const override;

protected:
	TSharedRef<SWidget> RebuildWidget() override;
	void NativeConstruct() override;
	void NativeDestruct() override;
	void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	/** The theme's arrow size, distance face and colours (each Interface theme from its own tokens). */
	void ApplyTheme();

	UPROPERTY(Transient)
	TObjectPtr<USizeBox> Frame = nullptr;
	UPROPERTY(Transient)
	TObjectPtr<USizeBox> ArrowBox = nullptr;
	UPROPERTY(Transient)
	TObjectPtr<UAcCompassArrow> Arrow = nullptr;
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> DistanceText = nullptr;

	FString LastDistance;
	/** The theme the arrow and the distance were last styled for (ACUI's vector Compass or not). */
	TOptional<bool> AppliedAcui;
	FDelegateHandle PresentationRefreshHandle;
};
