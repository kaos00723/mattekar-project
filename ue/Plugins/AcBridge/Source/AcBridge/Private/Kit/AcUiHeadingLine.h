#pragma once

#include "Components/Widget.h"
#include "UObject/WeakObjectPtr.h"

#include "AcUiHeadingLine.generated.h"

/**
 * #8689: the line of a dressed heading (AcUiKitHeading::Dress). It sits right after its title in the row and takes no
 * room. It paints the skin's `heading_line` from the end of the title's words to the end of the title's slot, so the
 * title keeps its own slot (filling the row, wrapping a long name). It paints nothing under a skin without the piece.
 */
UCLASS(meta = (DisplayName = "Heading Line (Mattekar)"))
class UAcUiHeadingLine final : public UWidget
{
	GENERATED_BODY()

public:
	/** The heading's title, whose words the line starts after. */
	void SetTitle(UWidget& InTitle);

	/** Where the line starts and ends, in this widget's paint space (both left of it); false when nothing is drawn. */
	bool GetLineSpan(const FGeometry& Allotted, float& OutStartX, float& OutEndX, float& OutCenterY) const;

#if WITH_EDITOR
	virtual const FText GetPaletteCategory() override;
#endif

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	TWeakObjectPtr<UWidget> Title = nullptr;
};
