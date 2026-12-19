#pragma once

#include "Components/PanelSlot.h"
#include "Layout/Margin.h"

#include "AcUiHeadedListSlot.generated.h"

class SAcUiHeadedList;
class FBasicLayoutWidgetSlot;

/** A UAcUiHeadedList child's slot: the padding that places an overlay in the rows' area (#8779). */
UCLASS()
class ACBRIDGE_API UAcUiHeadedListSlot final : public UPanelSlot
{
	GENERATED_BODY()

public:
	void SetPadding(const FMargin& InPadding);

	/** Add Content to Panel in this slot. */
	void BuildSlot(SAcUiHeadedList& Panel);

	void SynchronizeProperties() override;
	void ReleaseSlateResources(bool bReleaseChildren) override;

private:
	FMargin Padding = FMargin(0.0f);
	FBasicLayoutWidgetSlot* SlateSlot = nullptr;
};
