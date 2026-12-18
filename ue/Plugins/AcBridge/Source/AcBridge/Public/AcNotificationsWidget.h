#pragma once

#include "AcHudPanel.h"
#include "AcNotificationStack.h"
#include "AcNotificationsWidget.generated.h"

class UBorder;
class UTextBlock;
class UVerticalBox;

namespace AcUiSkin
{
	struct FPiece;
}

/**
 * F6b: the centre-screen lines (retail's spew box): up to four lines near the top of the view,
 * horizontally centred, newest on top, each fading as it expires. One colour for every line (the
 * horn gold nearest retail's yellow); High Contrast puts a plate behind them. It takes no part in
 * the HUD layout, takes no focus and passes every pointer through (HitTestInvisible), and follows
 * the HUD's visibility.
 */
UCLASS()
class ACBRIDGE_API UAcNotificationsWidget final : public UAcHudPanel
{
	GENERATED_BODY()

public:
	UAcNotificationsWidget(const FObjectInitializer& ObjectInitializer);

	/** Newest first; collapses the widget when there is nothing to show. */
	void ShowLines(const TArray<FAcNotificationLine>& Lines);

	/** #8689: the active skin's toast piece for Severity (toast_warning for Warning, else toast), or null. */
	static const AcUiSkin::FPiece* FindToastPiece(EAcNotificationSeverity Severity);
	/** #8689: true when the active skin draws notification toasts instead of bare text over an optional plate. */
	static bool IsSkinDrawn();

	virtual bool TakesHudLayout() const override { return false; }

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry,
		const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
		int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

private:
	void PaintPlate();

	UPROPERTY(Transient)
	TArray<TObjectPtr<UBorder>> LineBoxes;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextBlock>> LineBlocks;
	UPROPERTY(Transient)
	TObjectPtr<UBorder> Plate = nullptr;
	TArray<EAcNotificationSeverity> LineSeverities;
	TArray<float> LineOpacities;
};
