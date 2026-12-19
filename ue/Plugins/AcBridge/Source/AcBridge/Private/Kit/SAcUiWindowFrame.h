#pragma once

#include "Kit/AcUiWindowFrame.h"
#include "Layout/SlateRect.h"
#include "Types/SlateStructs.h"
#include "Styling/SlateBrush.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"

class SBox;

/**
 * The Slate side of UAcUiWindowFrame: a title row (title, header actions, close), the horn double
 * rule under it, the tab row, the body, and the footer under the body: the status line and the
 * footer actions right of it (it takes no room while both are empty), over the panel fill; the resize grip in the bottom-right corner when the window
 * is resizable. The title, close control, tabs and status line are UMG widgets the frame owns, and
 * the header actions are the panel's; the fill, rules and grip are painted here.
 */
class SAcUiWindowFrame final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAcUiWindowFrame) {}
		SLATE_ARGUMENT(TSharedPtr<SWidget>, Title)
		SLATE_ARGUMENT(TSharedPtr<SWidget>, HeaderActions)
		SLATE_ARGUMENT(TSharedPtr<SWidget>, Close)
		SLATE_ARGUMENT(TSharedPtr<SWidget>, Tabs)
		SLATE_ARGUMENT(TSharedPtr<SWidget>, Status)
		SLATE_ARGUMENT(TSharedPtr<SWidget>, FooterActions)
	SLATE_END_ARGS()

	/** The band under the title row that holds the double rule (layout units). */
	static constexpr float RuleBandHeight = 7.0f;
	/** The resize grip's square in the bottom-right corner (layout units). */
	static constexpr float GripSize = 18.0f;

	void Construct(const FArguments& InArgs);

	void SetBody(const TSharedRef<SWidget>& Body);
	void SetHeaderActions(const TSharedRef<SWidget>& HeaderActions);
	void SetFooterActions(const TSharedRef<SWidget>& FooterActions);
	/** The status line shows: the footer actions keep to their content beside it, else take its room. */
	void SetStatusShown(bool bShown);
	void SetPaint(const FAcUiWindowFramePaint& InPaint);
	void SetShowResizeGrip(bool bShow);
	/** UAcUiWindowFrame::SetDockedEdges. */
	void SetSeams(TConstArrayView<FAcUiFrameSeam> InSeams, bool bInDrawsSeamLine);
	/** UAcUiWindowFrame::SetDockTarget and ClearDockTarget (null). */
	void SetDockTarget(const FAcUiFrameSeam* InTarget);
	/**
	 * #2475 S2: the width the frame is laid out at in the paint about to arrange it (a HUD panel's settle pass), which
	 * the footer's actions keep within. True when it changed. The frame's own tick keeps it from then on.
	 */
	bool SetLayoutWidth(float Width);
	/**
	 * #7636: the window's panel, for the Classic theme's ground where retail gives that panel its own; #8689: and a HUD
	 * panel's frame takes a skin's thin border rather than its window frame.
	 */
	void SetClassicPanel(FName PanelId);

	/** The corner radius of a frame corner no seam reaches (layout units). */
	static constexpr float CornerRadius = 3.0f;

	/** The title row and the rule band under it, in absolute (desktop) space; empty before layout. */
	FSlateRect GetTitleBarRect() const;
	/** The resize grip's square in absolute space; empty without a grip or before layout. */
	FSlateRect GetResizeGripRect() const;
	/**
	 * #8689: how far the tab row's skin line reaches past the row's ends to run on under a skin frame's rail (Left and
	 * Right); none without a skin's window frame or on a docked seam side. For UAcUiTabStrip::SetBaselineOverhang.
	 */
	FMargin GetTabsBaselineOverhang() const;

	//~ SWidget
	void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry,
		const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId,
		const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

private:
	/** The footer collapses while it has neither a status nor actions to show. */
	EVisibility GetFooterVisibility() const;
	/** The footer actions are never wider than the footer: a longer prompt wraps within it. */
	FOptionalSize GetFooterActionsMaxWidth() const;
	/** The title row's height in local units (its desired height; it is auto-sized). */
	float GetTitleRowHeight() const;
	/** Post-child skin border/frame pass scheduled by PaintFill. */
	enum class ESkinOverlay : uint8
	{
		None,
		WindowFrame,
		HudThinBorder
	};

	/**
	 * The frame's panel fill and hairline for a frame of Size, its seams' corners square, on layers from LayerId up; the
	 * highest in OutTopLayer (a skin's window art takes several). Sets OutSkinOverlay when a skin painted the ground
	 * and its outer frame or HUD thin border must be painted after children.
	 */
	void PaintFill(const FGeometry& AllottedGeometry, FSlateWindowElementList& OutDrawElements, int32 LayerId,
		ESlateDrawEffect Effect, const FLinearColor& Tint, int32& OutTopLayer, ESkinOverlay& OutSkinOverlay) const;

	TSharedPtr<SBox> TitleRow;
	TSharedPtr<SBox> HeaderActionsBox;
	TSharedPtr<SBox> FooterActionsBox;
	TSharedPtr<SBox> StatusBox;
	SHorizontalBox::FSlot* FooterActionsSlot = nullptr;
	/** The status line (the frame's text block), which the footer row follows. */
	TSharedPtr<SWidget> StatusWidget;
	TSharedPtr<SWidget> TabsWidget;
	TSharedPtr<SBox> BodyBox;
	FAcUiWindowFramePaint Paint;
	FSlateBrush FillBrush;
	bool bShowResizeGrip = false;
	TArray<FAcUiFrameSeam> Seams;
	bool bDrawsSeamLine = true;
	FAcUiFrameSeam DockTarget;
	bool bHasDockTarget = false;
	/** The width the frame was last laid out at (0 before its first paint or settle pass). */
	float LayoutWidth = 0.0f;
	/** The Classic theme's inventory ground in place of the shared one (SetClassicPanel). */
	bool bClassicInventoryGround = false;
	/** A HUD element's frame (SetClassicPanel): a skin draws its thin border. */
	bool bHudPanel = false;
	/** True while the window takes Classic's frame: the Classic theme, with no other skin forced over it. */
	bool IsClassicFrame() const;
	/** True while this paint draws retail's frame (the Classic theme with its art). */
	bool IsClassicArtShown() const;
	/** True while this paint draws an art frame (Classic's, or a skin's) with its own title line: no horn rule then. */
	bool IsArtFrameShown() const;
	/** The title's padding: in Classic, balanced against the controls right of it, so it centres in the bar. */
	FMargin GetTitlePadding() const;
	/** The title row's padding: Classic's art centres the row in its title box, which reaches over the rule band. */
	FMargin GetTitleRowPadding() const;
	FMargin GetBodyPadding() const;
	/** The tab row's padding: a skin's window frame starts it at the frame's inside edge (#8689). */
	FMargin GetTabsPadding() const;
	/** True while a skin draws this window's frame (PaintFill's window art: not Classic's, not a HUD panel's border). */
	bool IsSkinWindowFrame() const;
	/** True when a seam whose frame is left to the host (no seam line) runs along Side somewhere in From..To. */
	bool IsSeamAlong(EAcUiFrameSide Side, float From, float To) const;
	/** Minimum height for the title row from the theme's `size.titleBarHeight` (unset when 0). */
	FOptionalSize GetTitleRowMinHeight() const;
	/** The close control, which Classic's title centring measures. */
	TSharedPtr<SWidget> CloseWidget;
};
