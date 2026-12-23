#pragma once

#include "Components/Widget.h"
#include "UObject/WeakObjectPtr.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SBoxPanel.h"

/**
 * The Slate root of a kit control that keeps its handles while its tree is alive (UAcUiSection,
 * UAcUiConfirmation). UMG releases a removed window from inside its own Slate destructor, while the
 * control's tree still exists, so the control keeps its handles then; this root lets them go when the
 * tree is really destroyed. Kept for good, they hold the content's Slate, whose user widgets are
 * garbage collection roots, and with it the whole removed window (#9366).
 */
class SAcUiKitRoot final : public SVerticalBox
{
public:
	SLATE_BEGIN_ARGS(SAcUiKitRoot)
	{
		_Visibility = EVisibility::SelfHitTestInvisible;
	}
		SLATE_ARGUMENT(TWeakObjectPtr<UWidget>, Owner)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs)
	{
		Owner = InArgs._Owner;
		SVerticalBox::Construct(SVerticalBox::FArguments());
	}

	virtual ~SAcUiKitRoot() override
	{
		if (UWidget* Widget = Owner.Get())
		{
			Widget->ReleaseSlateResources(true);
		}
	}

private:
	TWeakObjectPtr<UWidget> Owner;
};
