#pragma once

#include "Components/Border.h"

#include "AcUiSkinPanel.generated.h"

/**
 * #8689: a card the skin in effect dresses as a window (the System Menu and Settings): under a skin with window art
 * (AcUiSkinFrame::IsShown) it paints the skin's shadow, ground, title bar and frame (AcUiSkinFrame::PaintWindow) in
 * place of its brush, the title bar reaching just below the first visible of its title widgets; otherwise it is a
 * plain border, its brush drawn as given.
 */
UCLASS(meta = (DisplayName = "Skin Panel (Mattekar)"))
class ACBRIDGE_API UAcUiSkinPanel final : public UBorder
{
	GENERATED_BODY()

public:
	/** The widgets the title bar sits behind, the first visible one used (none visible: no bar). */
	void SetTitleWidgets(const TArray<UWidget*>& InTitleWidgets);

	/** The title bar's height over Geometry (the card's own), from the frame band to below the title; 0 without one. */
	float GetTitleHeight(const FGeometry& Geometry) const;

#if WITH_EDITOR
	const FText GetPaletteCategory() override;
#endif

protected:
	TSharedRef<SWidget> RebuildWidget() override;

private:
	/** True while Widget and every container between it and this card are visible. */
	bool IsShownInPanel(const UWidget& Widget) const;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UWidget>> TitleWidgets;
};
