#pragma once

#include "Components/Widget.h"

#include "AcPreWorldSnowfall.generated.h"

/**
 * #8196: a few snowflakes falling over character select's backdrop while it is Winter. Drawn by Slate (a handful of
 * soft dots, AcPreWorldSeasons::FlakeAt), not Niagara: the pre-world is an opaque UI over no world, so a particle
 * system would need a scene capture of its own to show, and this costs a few boxes a frame. The pointer passes
 * through it.
 */
UCLASS(NotBlueprintable)
class ACBRIDGE_API UAcPreWorldSnowfall final : public UWidget
{
	GENERATED_BODY()

public:
	/** The flakes' colour (their opacity is each flake's own). */
	void SetFlakeColor(const FLinearColor& Color);

	void ReleaseSlateResources(bool bReleaseChildren) override;

protected:
	TSharedRef<SWidget> RebuildWidget() override;

private:
	FLinearColor FlakeColor = FLinearColor::White;
	TSharedPtr<class SAcPreWorldSnowfall> Snowfall;
};
