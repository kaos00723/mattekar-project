#include "Kit/SAcUiWindowFrame.h"

#include "AcUiClassicArt.h"
#include "AcUiPanelRegistry.h"
#include "AcUiPresentation.h"
#include "AcUiSkin.h"
#include "AcUiTheme.h"
#include "Kit/AcUiSkinFrame.h"

#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"

// Layout of the frame's rows, in layout units.
static const FMargin GAcUiFrameTitlePadding(14.0f, 6.0f, 6.0f, 2.0f);
/**
 * #7687 Classic: the title box starts under the frame's top moulding (5 units) and reaches over the rule band
 * (RuleBandHeight) below the row, so the row's content is centred in it with 7 units above and below. Its right end is
 * the art's (GetTitleRowPadding): past the moulding and the box's cut corner, then this gap.
 */
static const FMargin GAcUiFrameClassicTitlePadding(14.0f, 12.0f, 0.0f, 0.0f);
static constexpr float GAcUiFrameClassicCornerGap = 4.0f;
/** The header actions sit clear of the title and a little apart from the close control. */
static const FMargin GAcUiFrameHeaderActionsPadding(8.0f, 0.0f, 4.0f, 0.0f);
static const FMargin GAcUiFrameTabsPadding(10.0f, 0.0f, 10.0f, 2.0f);
static const FMargin GAcUiFrameBodyPadding(10.0f, 4.0f, 10.0f, 10.0f);
/** The footer under the body (status, then actions): in from the title's left edge, clear of the resize grip. */
static const FMargin GAcUiFrameStatusPadding(14.0f, 0.0f, 24.0f, 8.0f);
/** The footer actions sit clear of the status line. */
static const FMargin GAcUiFrameFooterActionsPadding(8.0f, 0.0f, 0.0f, 0.0f);
/** The double rule's inset from the frame's sides, and the gap between its two lines. */
static constexpr float GAcUiFrameRuleInset = 10.0f;
static constexpr float GAcUiFrameRuleGap = 3.0f;

static TSharedRef<SWidget> AcUiFrameSlotOrNull(const TSharedPtr<SWidget>& Widget)
{
	return Widget.IsValid() ? Widget.ToSharedRef() : SNullWidget::NullWidget;
}

void SAcUiWindowFrame::Construct(const FArguments& InArgs)
{
	StatusWidget = InArgs._Status;
	TabsWidget = InArgs._Tabs;
	CloseWidget = InArgs._Close;
	FillBrush.DrawAs = ESlateBrushDrawType::RoundedBox;
	FillBrush.OutlineSettings.Width = 1.0f;
	FillBrush.OutlineSettings.CornerRadii = FVector4(CornerRadius, CornerRadius, CornerRadius, CornerRadius);
	FillBrush.OutlineSettings.RoundingType = ESlateBrushRoundingType::FixedRadius;
	ChildSlot
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SAssignNew(TitleRow, SBox)
			.Padding(this, &SAcUiWindowFrame::GetTitleRowPadding)
			.MinDesiredHeight(this, &SAcUiWindowFrame::GetTitleRowMinHeight)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				.VAlign(VAlign_Center)
				[
					// #7636: Classic centres its title across the title bar: as much room on its left as the
					// header actions and the close control take on its right.
					SNew(SBox)
					.Padding(this, &SAcUiWindowFrame::GetTitlePadding)
					[
						AcUiFrameSlotOrNull(InArgs._Title)
					]
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(GAcUiFrameHeaderActionsPadding)
				[
					// Collapsed while empty, so a frame without header actions keeps its title row.
					SAssignNew(HeaderActionsBox, SBox)
					.Visibility(InArgs._HeaderActions.IsValid() ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed)
					[
						AcUiFrameSlotOrNull(InArgs._HeaderActions)
					]
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					AcUiFrameSlotOrNull(InArgs._Close)
				]
			]
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SSpacer)
			.Size(FVector2D(1.0f, RuleBandHeight))
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(TAttribute<FMargin>::CreateSP(this, &SAcUiWindowFrame::GetTabsPadding))
		[
			AcUiFrameSlotOrNull(InArgs._Tabs)
		]
		+ SVerticalBox::Slot()
		.FillHeight(1.0f)
		.Padding(TAttribute<FMargin>::CreateSP(this, &SAcUiWindowFrame::GetBodyPadding))
		[
			SAssignNew(BodyBox, SBox)
		]
		// The footer: the status line, then the window's actions. With neither it collapses and
		// takes no room, its padding included (SBoxPanel skips it).
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(GAcUiFrameStatusPadding)
		[
			SNew(SHorizontalBox)
			.Visibility(this, &SAcUiWindowFrame::GetFooterVisibility)
			// The status fills what the actions leave.
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			[
				SAssignNew(StatusBox, SBox)
				[
					AcUiFrameSlotOrNull(InArgs._Status)
				]
			]
			// With a status: sized by its content, never wider than the footer. Without one: the
			// footer's width, the content kept to the right (a prompt's question wraps there, not
			// at the width it last had).
			+ SHorizontalBox::Slot()
			.Expose(FooterActionsSlot)
			.AutoWidth()
			.HAlign(HAlign_Right)
			.VAlign(VAlign_Center)
			.Padding(GAcUiFrameFooterActionsPadding)
			[
				SAssignNew(FooterActionsBox, SBox)
				.MaxDesiredWidth(this, &SAcUiWindowFrame::GetFooterActionsMaxWidth)
				.Visibility(InArgs._FooterActions.IsValid() ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed)
				[
					AcUiFrameSlotOrNull(InArgs._FooterActions)
				]
			]
		]
	];
}

void SAcUiWindowFrame::SetBody(const TSharedRef<SWidget>& Body)
{
	if (BodyBox.IsValid())
	{
		BodyBox->SetContent(Body);
	}
}

void SAcUiWindowFrame::SetHeaderActions(const TSharedRef<SWidget>& HeaderActions)
{
	if (HeaderActionsBox.IsValid())
	{
		HeaderActionsBox->SetContent(HeaderActions);
		HeaderActionsBox->SetVisibility(HeaderActions == SNullWidget::NullWidget
			? EVisibility::Collapsed : EVisibility::SelfHitTestInvisible);
	}
}

void SAcUiWindowFrame::SetFooterActions(const TSharedRef<SWidget>& FooterActions)
{
	if (FooterActionsBox.IsValid())
	{
		FooterActionsBox->SetContent(FooterActions);
		FooterActionsBox->SetVisibility(FooterActions == SNullWidget::NullWidget
			? EVisibility::Collapsed : EVisibility::SelfHitTestInvisible);
	}
}

void SAcUiWindowFrame::SetStatusShown(bool bShown)
{
	if (StatusBox.IsValid())
	{
		StatusBox->SetVisibility(bShown ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed);
	}
	if (FooterActionsSlot == nullptr)
	{
		return;
	}
	if (bShown)
	{
		FooterActionsSlot->SetAutoWidth();
	}
	else
	{
		FooterActionsSlot->SetFillWidth(1.0f);
	}
}

bool SAcUiWindowFrame::SetLayoutWidth(float Width)
{
	if (FMath::IsNearlyEqual(LayoutWidth, Width, 0.5f))
	{
		return false;
	}
	LayoutWidth = Width;
	Invalidate(EInvalidateWidgetReason::Layout);
	return true;
}

void SAcUiWindowFrame::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);
	// This paint's width (a resize no settle pass saw takes it here, a frame late, as before).
	SetLayoutWidth(static_cast<float>(AllottedGeometry.GetLocalSize().X));
}

FOptionalSize SAcUiWindowFrame::GetFooterActionsMaxWidth() const
{
	// #2475 S2: the width this paint lays the frame out at once a settle pass gave it, not the last paint's (none on
	// a first paint, when a long question took its whole line and wrapped a frame later).
	const float Width = LayoutWidth;
	if (Width <= 0.0f)
	{
		return FOptionalSize();
	}
	return FMath::Max(0.0f, Width - GAcUiFrameStatusPadding.Left - GAcUiFrameStatusPadding.Right -
		GAcUiFrameFooterActionsPadding.Left);
}

EVisibility SAcUiWindowFrame::GetFooterVisibility() const
{
	const bool bStatus = StatusWidget.IsValid() && StatusWidget->GetVisibility() != EVisibility::Collapsed;
	const bool bActions = FooterActionsBox.IsValid() && FooterActionsBox->GetVisibility() != EVisibility::Collapsed;
	return bStatus || bActions ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
}

void SAcUiWindowFrame::SetPaint(const FAcUiWindowFramePaint& InPaint)
{
	Paint = InPaint;
	FillBrush.TintColor = FSlateColor(Paint.Fill);
	FillBrush.OutlineSettings.Color = FSlateColor(Paint.Edge);
	Invalidate(EInvalidateWidgetReason::Paint);
}

void SAcUiWindowFrame::SetSeams(TConstArrayView<FAcUiFrameSeam> InSeams, bool bInDrawsSeamLine)
{
	Seams = TArray<FAcUiFrameSeam>(InSeams);
	bDrawsSeamLine = bInDrawsSeamLine;
	// A seam side's tab row runs to the edge (GetTabsPadding).
	Invalidate(EInvalidateWidgetReason::Layout);
}

void SAcUiWindowFrame::SetDockTarget(const FAcUiFrameSeam* InTarget)
{
	bHasDockTarget = InTarget != nullptr;
	DockTarget = InTarget != nullptr ? *InTarget : FAcUiFrameSeam();
	Invalidate(EInvalidateWidgetReason::Paint);
}

namespace AcUiFrameSeams
{
	/** A seam reaches a corner when its span comes within the corner's radius of that end of its side. */
	FVector4 CornerRadii(TConstArrayView<FAcUiFrameSeam> Seams, const FVector2D& Size, float Radius)
	{
		// Slate's order: top-left, top-right, bottom-right, bottom-left.
		FVector4 Radii(Radius, Radius, Radius, Radius);
		for (const FAcUiFrameSeam& Seam : Seams)
		{
			const bool bHorizontal = Seam.Side == EAcUiFrameSide::Top || Seam.Side == EAcUiFrameSide::Bottom;
			const double Length = bHorizontal ? Size.X : Size.Y;
			const bool bStart = Seam.From <= Radius;
			const bool bEnd = Seam.To >= Length - Radius;
			switch (Seam.Side)
			{
			case EAcUiFrameSide::Top: Radii.X = bStart ? 0.0 : Radii.X; Radii.Y = bEnd ? 0.0 : Radii.Y; break;
			case EAcUiFrameSide::Bottom: Radii.W = bStart ? 0.0 : Radii.W; Radii.Z = bEnd ? 0.0 : Radii.Z; break;
			case EAcUiFrameSide::Left: Radii.X = bStart ? 0.0 : Radii.X; Radii.W = bEnd ? 0.0 : Radii.W; break;
			case EAcUiFrameSide::Right: Radii.Y = bStart ? 0.0 : Radii.Y; Radii.Z = bEnd ? 0.0 : Radii.Z; break;
			}
		}
		return Radii;
	}

	/**
	 * The parts of the band [Min, Max] along one side that no seam on it covers. A seam leaves the
	 * other sides' ends of the band (the corner Band units) drawn, so the neighbouring side's hairline
	 * runs on to the seam.
	 */
	void KeptSpans(TConstArrayView<FAcUiFrameSeam> Seams, EAcUiFrameSide Side, double Min, double Max, double Band,
		TArray<FVector2D>& OutSpans)
	{
		TArray<FVector2D> Cuts;
		for (const FAcUiFrameSeam& Seam : Seams)
		{
			if (Seam.Side == Side)
			{
				Cuts.Emplace(FMath::Max<double>(Seam.From, Band), FMath::Min<double>(Seam.To, Max + Min - Band));
			}
		}
		Cuts.Sort([](const FVector2D& A, const FVector2D& B) { return A.X < B.X; });
		double Start = Min;
		for (const FVector2D& Cut : Cuts)
		{
			if (Cut.Y <= Cut.X)
			{
				continue;
			}
			if (Cut.X > Start)
			{
				OutSpans.Emplace(Start, Cut.X);
			}
			Start = FMath::Max(Start, Cut.Y);
		}
		if (Max > Start)
		{
			OutSpans.Emplace(Start, Max);
		}
	}
}

/**
 * #7636 (the Classic theme): retail's panel ground tiled under the window and its locked frame around it,
 * from the player's DATs. The corners draw at their own size and the edges stretch between them.
 */
static void AcUiPaintClassicFrame(const AcUiClassicArt::FWindowArt& Art, const FSlateBrush& Ground,
	bool bInventoryGround, float TitleHeight, const FGeometry& AllottedGeometry,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, ESlateDrawEffect Effect, const FLinearColor& Tint)
{
	using AcUiClassicArt::EFramePiece;
	const FVector2f Size = FVector2f(AllottedGeometry.GetLocalSize());
	const auto PieceSize = [&Art](EFramePiece Piece)
	{
		return FVector2f(Art.Pieces[static_cast<int32>(Piece)]->ImageSize);
	};
	const auto DrawWithTint = [&](const FSlateBrush* Brush, FVector2f Position, FVector2f Extent, const FLinearColor& BrushTint)
	{
		if (Extent.X > 0.0f && Extent.Y > 0.0f)
		{
			FSlateDrawElement::MakeBox(OutDrawElements, LayerId,
				AllottedGeometry.ToPaintGeometry(Extent, FSlateLayoutTransform(Position)), Brush, Effect, BrushTint);
		}
	};
	const auto Draw = [&](const FSlateBrush* Brush, FVector2f Position, FVector2f Extent)
	{
		DrawWithTint(Brush, Position, Extent, Tint);
	};
	// Inventory keeps its solid dark stone cave; standard Classic panels read as near-black with a subtle
	// translucency over the world (like retail's floating panels), staying opaque in High Contrast.
	const bool bHighContrast = AcUiPresentation::IsHighContrast();
	if (bInventoryGround || bHighContrast)
	{
		FLinearColor Backing = AcUiTheme::Get().Get(TEXT("color.panel"), bHighContrast);
		Backing.A = 1.0f;
		FSlateDrawElement::MakeBox(OutDrawElements, LayerId, AllottedGeometry.ToPaintGeometry(),
			FCoreStyle::Get().GetBrush("WhiteBrush"), Effect, Backing * FLinearColor(1.0f, 1.0f, 1.0f, Tint.A));
		Draw(&Ground, FVector2f::ZeroVector, Size);
	}
	else
	{
		static constexpr float ClassicPanelGroundAlpha = 0.90f;
		DrawWithTint(&Ground, FVector2f::ZeroVector, Size,
			FLinearColor(Tint.R, Tint.G, Tint.B, Tint.A * ClassicPanelGroundAlpha));
	}
	const FVector2f TopLeft = PieceSize(EFramePiece::TopLeft);
	const FVector2f TopRight = PieceSize(EFramePiece::TopRight);
	const FVector2f BottomLeft = PieceSize(EFramePiece::BottomLeft);
	const FVector2f BottomRight = PieceSize(EFramePiece::BottomRight);
	const float TopHeight = PieceSize(EFramePiece::Top).Y;
	const float BottomHeight = PieceSize(EFramePiece::Bottom).Y;
	const float LeftWidth = PieceSize(EFramePiece::Left).X;
	const float RightWidth = PieceSize(EFramePiece::Right).X;
	const auto Piece = [&Art](EFramePiece Which) { return Art.Pieces[static_cast<int32>(Which)]; };
	Draw(Piece(EFramePiece::Top), FVector2f(TopLeft.X, 0.0f), FVector2f(Size.X - TopLeft.X - TopRight.X, TopHeight));
	Draw(Piece(EFramePiece::Bottom), FVector2f(BottomLeft.X, Size.Y - BottomHeight),
		FVector2f(Size.X - BottomLeft.X - BottomRight.X, BottomHeight));
	Draw(Piece(EFramePiece::Left), FVector2f(0.0f, TopLeft.Y), FVector2f(LeftWidth, Size.Y - TopLeft.Y - BottomLeft.Y));
	Draw(Piece(EFramePiece::Right), FVector2f(Size.X - RightWidth, TopRight.Y),
		FVector2f(RightWidth, Size.Y - TopRight.Y - BottomRight.Y));
	// The title's box inside the frame, behind the title row (retail's TitleBackground).
	Draw(Art.TitleBar, FVector2f(LeftWidth, TopHeight), FVector2f(Size.X - LeftWidth - RightWidth, TitleHeight));
	Draw(Piece(EFramePiece::TopLeft), FVector2f::ZeroVector, TopLeft);
	Draw(Piece(EFramePiece::TopRight), FVector2f(Size.X - TopRight.X, 0.0f), TopRight);
	Draw(Piece(EFramePiece::BottomLeft), FVector2f(0.0f, Size.Y - BottomLeft.Y), BottomLeft);
	Draw(Piece(EFramePiece::BottomRight), FVector2f(Size.X - BottomRight.X, Size.Y - BottomRight.Y), BottomRight);
}

/**
 * A guest's clips for drawing its edge everywhere but along its seams, where its host's edge is the one line between
 * them: the inside, and each side's band less its seams, reaching Outset units outside the frame (a skin frame's
 * overhang). A side is Band units deep, or Depth units where it has a seam (a skin frame's inner shade as well as its
 * line), so the guest draws none of its frame beside a seam. The clips never overlap: a translucent edge drawn twice
 * would show.
 */
static void AcUiGuestEdgeClips(TConstArrayView<FAcUiFrameSeam> Seams, const FVector2D& Size, double Band, double Outset,
	double Depth, TArray<FBox2D>& OutClips)
{
	const auto SideDepth = [&Seams, Band, Depth](EAcUiFrameSide Side)
	{
		for (const FAcUiFrameSeam& Seam : Seams)
		{
			if (Seam.Side == Side)
			{
				return FMath::Max(Band, Depth);
			}
		}
		return Band;
	};
	const double Left = SideDepth(EAcUiFrameSide::Left);
	const double Top = SideDepth(EAcUiFrameSide::Top);
	const double Right = SideDepth(EAcUiFrameSide::Right);
	const double Bottom = SideDepth(EAcUiFrameSide::Bottom);
	OutClips.Emplace(FVector2D(Left, Top), Size - FVector2D(Right, Bottom));
	// A span reaching a corner reaches past it by the outset too, so the corner's overhang draws.
	const auto Widen = [Outset](const FVector2D& Span, double Min, double Max)
	{
		return FVector2D(Span.X <= Min ? Span.X - Outset : Span.X, Span.Y >= Max ? Span.Y + Outset : Span.Y);
	};
	TArray<FVector2D> Spans;
	AcUiFrameSeams::KeptSpans(Seams, EAcUiFrameSide::Top, 0.0, Size.X, Band, Spans);
	for (const FVector2D& Span : Spans)
	{
		const FVector2D Wide = Widen(Span, 0.0, Size.X);
		OutClips.Emplace(FVector2D(Wide.X, -Outset), FVector2D(Wide.Y, Top));
	}
	Spans.Reset();
	AcUiFrameSeams::KeptSpans(Seams, EAcUiFrameSide::Bottom, 0.0, Size.X, Band, Spans);
	for (const FVector2D& Span : Spans)
	{
		const FVector2D Wide = Widen(Span, 0.0, Size.X);
		OutClips.Emplace(FVector2D(Wide.X, Size.Y - Bottom), FVector2D(Wide.Y, Size.Y + Outset));
	}
	// The sides run between the top and bottom bands.
	const auto Between = [Top, Bottom, &Size](const FVector2D& Span)
	{
		return FVector2D(FMath::Max(Span.X, Top), FMath::Min(Span.Y, Size.Y - Bottom));
	};
	Spans.Reset();
	AcUiFrameSeams::KeptSpans(Seams, EAcUiFrameSide::Left, Band, Size.Y - Band, Band, Spans);
	for (const FVector2D& Span : Spans)
	{
		const FVector2D Kept = Between(Span);
		OutClips.Emplace(FVector2D(-Outset, Kept.X), FVector2D(Left, Kept.Y));
	}
	Spans.Reset();
	AcUiFrameSeams::KeptSpans(Seams, EAcUiFrameSide::Right, Band, Size.Y - Band, Band, Spans);
	for (const FVector2D& Span : Spans)
	{
		const FVector2D Kept = Between(Span);
		OutClips.Emplace(FVector2D(Size.X - Right, Kept.X), FVector2D(Size.X + Outset, Kept.Y));
	}
}

bool SAcUiWindowFrame::IsClassicFrame() const
{
	// #8689: Classic's art unless the developer switch (ac.Ui.Skin) puts another skin, or none, over it.
	return AcUiTheme::GetStyle() == EAcUiStyle::Classic && AcUiSkin::GetActiveSkin() == FName(TEXT("classic"));
}

void SAcUiWindowFrame::PaintFill(const FGeometry& AllottedGeometry, FSlateWindowElementList& OutDrawElements,
	int32 LayerId, ESlateDrawEffect Effect, const FLinearColor& Tint, int32& OutTopLayer,
	ESkinOverlay& OutSkinOverlay) const
{
	OutTopLayer = LayerId;
	OutSkinOverlay = ESkinOverlay::None;
	const FVector2D Size = FVector2D(AllottedGeometry.GetLocalSize());
	if (IsClassicFrame())
	{
		const AcUiClassicArt::FWindowArt* Art = AcUiClassicArt::FindWindowArt();
		const FSlateBrush* Ground = AcUiClassicArt::FindGround(
			bClassicInventoryGround ? AcUiClassicArt::EGround::Inventory : AcUiClassicArt::EGround::Panel);
		if (Art && Ground)
		{
			AcUiPaintClassicFrame(*Art, *Ground, bClassicInventoryGround, GetTitleRowHeight() + 2.0f,
				AllottedGeometry, OutDrawElements, LayerId, Effect, Tint);
			return;
		}
	}
	else if (bHudPanel)
	{
		if (AcUiSkinFrame::PaintHudPlateGround(AllottedGeometry, OutDrawElements, LayerId, Effect, Tint, OutTopLayer))
		{
			// #8689: a skin's thin border on a HUD panel, painted after children in OnPaint.
			OutSkinOverlay = ESkinOverlay::HudThinBorder;
			return;
		}
	}
	else
	{
		// #8689: the skin's window art (ACUI's frame, title bar and stone). Docked, it casts no shadow, and a guest's
		// frame leaves its seams to the host's.
		TArray<FBox2D> FrameClips;
		if (!Seams.IsEmpty() && !bDrawsSeamLine)
		{
			AcUiGuestEdgeClips(Seams, Size, AcUiSkinFrame::FrameBand, AcUiSkinFrame::FrameOverhang,
				AcUiSkinFrame::GetFrameDepth(), FrameClips);
		}
		if (AcUiSkinFrame::PaintWindowGround(AllottedGeometry, OutDrawElements, LayerId, Effect, Tint,
			GetTitleRowHeight() + 2.0f, Seams.IsEmpty(), FrameClips, OutTopLayer))
		{
			OutSkinOverlay = ESkinOverlay::WindowFrame;
			return;
		}
	}
	const FLinearColor FillTint = FillBrush.TintColor.GetSpecifiedColor() * Tint;
	if (Seams.IsEmpty())
	{
		FSlateDrawElement::MakeBox(OutDrawElements, LayerId, AllottedGeometry.ToPaintGeometry(), &FillBrush, Effect, FillTint);
		return;
	}
	// ADR 0046 P3 docking: square where a seam reaches a corner.
	FSlateBrush Brush = FillBrush;
	Brush.OutlineSettings.CornerRadii = AcUiFrameSeams::CornerRadii(Seams, Size, CornerRadius);
	if (bDrawsSeamLine)
	{
		FSlateDrawElement::MakeBox(OutDrawElements, LayerId, AllottedGeometry.ToPaintGeometry(), &Brush, Effect, FillTint);
		return;
	}
	// A guest: the fill, then its hairline everywhere but along its seams, where its host's hairline
	// is the one line between them. The hairline is drawn once per clip: the inside (the rounded
	// corners' curves) and each side's band less its seams.
	FSlateBrush FillOnly = Brush;
	FillOnly.OutlineSettings.Width = 0.0f;
	FSlateDrawElement::MakeBox(OutDrawElements, LayerId, AllottedGeometry.ToPaintGeometry(), &FillOnly, Effect, FillTint);
	TArray<FBox2D> Clips;
	const double HairlineBand = FillBrush.OutlineSettings.Width + 0.5;
	AcUiGuestEdgeClips(Seams, Size, HairlineBand, 0.0, HairlineBand, Clips);
	for (const FBox2D& Clip : Clips)
	{
		const FVector2D ClipSize = Clip.GetSize();
		if (ClipSize.X <= 0.0 || ClipSize.Y <= 0.0)
		{
			continue;
		}
		OutDrawElements.PushClip(FSlateClippingZone(AllottedGeometry.ToPaintGeometry(
			FVector2f(ClipSize), FSlateLayoutTransform(FVector2f(Clip.Min)))));
		FSlateDrawElement::MakeBox(OutDrawElements, LayerId, AllottedGeometry.ToPaintGeometry(), &Brush, Effect,
			FLinearColor::Transparent);
		OutDrawElements.PopClip();
	}
}

void SAcUiWindowFrame::SetClassicPanel(FName PanelId)
{
	const bool bInventory = PanelId == FName(TEXT("Inventory"));
	const FAcUiPanelDescriptor* Descriptor = PanelId.IsNone() ? nullptr : AcUiPanels::FindDescriptor(PanelId);
	const bool bHud = Descriptor && Descriptor->Tier == EAcUiTier::Hud;
	if (bClassicInventoryGround != bInventory || bHudPanel != bHud)
	{
		bClassicInventoryGround = bInventory;
		bHudPanel = bHud;
		Invalidate(EInvalidateWidgetReason::Layout);
	}
}

FMargin SAcUiWindowFrame::GetTabsPadding() const
{
	// #8689: a skin's window frame starts its tab rows at the frame's inside edge, as gvbz's main menu window does
	// (standards/windows/main_menu_window.md: "Tabs start at the inside's left", the row line "across the whole
	// width"): the first tab's side meets the frame and tab_line runs frame to frame, with no bare strip or second
	// gold line between them.
	if (!IsSkinWindowFrame())
	{
		return GAcUiFrameTabsPadding;
	}
	// A docked guest leaves its seam sides to its host's frame (PaintWindowFrame's clips): where a seam runs past the
	// tab row there is no frame, so the row runs to that edge.
	const float RowTop = GetTitleRowHeight() + RuleBandHeight;
	const float RowBottom = RowTop + (TabsWidget ? static_cast<float>(TabsWidget->GetDesiredSize().Y) : 0.0f);
	const auto SideInset = [this, RowTop, RowBottom](EAcUiFrameSide Side)
	{
		return IsSeamAlong(Side, RowTop, RowBottom) ? 0.0f : AcUiSkinFrame::FrameBand;
	};
	return FMargin(SideInset(EAcUiFrameSide::Left), GAcUiFrameTabsPadding.Top, SideInset(EAcUiFrameSide::Right),
		GAcUiFrameTabsPadding.Bottom);
}

FMargin SAcUiWindowFrame::GetTabsBaselineOverhang() const
{
	if (!IsSkinWindowFrame())
	{
		return FMargin(0.0f);
	}
	// #8689: the tab line runs on under the rail, half the band, so it meets the rail's inner edge at every texture set
	// (the denser sets' rail is a little narrower than the band) and never reaches past the window. A seam side's row
	// already runs to the edge.
	const FMargin Padding = GetTabsPadding();
	return FMargin(Padding.Left * 0.5f, 0.0f, Padding.Right * 0.5f, 0.0f);
}

bool SAcUiWindowFrame::IsSeamAlong(EAcUiFrameSide Side, float From, float To) const
{
	if (bDrawsSeamLine)
	{
		return false;
	}
	for (const FAcUiFrameSeam& Seam : Seams)
	{
		if (Seam.Side == Side && Seam.From < To && Seam.To > From)
		{
			return true;
		}
	}
	return false;
}

bool SAcUiWindowFrame::IsSkinWindowFrame() const
{
	return !bHudPanel && !IsClassicFrame() && AcUiSkinFrame::IsShown();
}

FMargin SAcUiWindowFrame::GetBodyPadding() const
{
	const float Inset = AcUiTheme::Get().Refs.Size.PagePadding;
	if (bHudPanel || Inset <= 0.0f)
	{
		return GAcUiFrameBodyPadding;
	}

	// Measure from the inside edge of the frame, or from the footer when it bounds the page.
	const float Side = AcUiSkinFrame::FrameBand + Inset;
	const float Bottom = GetFooterVisibility() == EVisibility::Collapsed ? Side : Inset;
	// A tabless strip can still occupy its slot padding. The rule band also extends one unit
	// below the painted title (FrameBand + GetTitleRowHeight() + 2).
	const bool bStrip = TabsWidget && TabsWidget->GetVisibility() != EVisibility::Collapsed;
	const float TabGap = bStrip ? GAcUiFrameTabsPadding.Bottom : 0.0f;
	const float RuleGap = bStrip && TabsWidget->GetDesiredSize().Y > 0.0f
		? 0.0f : RuleBandHeight - AcUiSkinFrame::FrameBand - 2.0f;
	return FMargin(Side, FMath::Max(0.0f, Inset - TabGap - RuleGap), Side, Bottom);
}

FMargin SAcUiWindowFrame::GetTitlePadding() const
{
	// As the title's centring (UAcUiWindowFrame::ApplyTheme), with or without retail's art.
	if (!IsClassicFrame())
	{
		return FMargin(0.0f);
	}
	float Right = 0.0f;
	if (HeaderActionsBox.IsValid() && HeaderActionsBox->GetVisibility() != EVisibility::Collapsed)
	{
		Right += static_cast<float>(HeaderActionsBox->GetDesiredSize().X) +
			GAcUiFrameHeaderActionsPadding.GetTotalSpaceAlong<Orient_Horizontal>();
	}
	if (CloseWidget.IsValid() && CloseWidget->GetVisibility() != EVisibility::Collapsed)
	{
		Right += static_cast<float>(CloseWidget->GetDesiredSize().X);
	}
	// The title row's own padding is wider on the left: take the difference off, so the title centres on the frame.
	const FMargin RowPadding = GetTitleRowPadding();
	const float Balance = Right - (RowPadding.Left - RowPadding.Right);
	return FMargin(FMath::Max(0.0f, Balance), 0.0f, FMath::Max(0.0f, -Balance), 0.0f);
}

FMargin SAcUiWindowFrame::GetTitleRowPadding() const
{
	const AcUiClassicArt::FWindowArt* Art = IsClassicFrame() ? AcUiClassicArt::FindWindowArt() : nullptr;
	if (!Art)
	{
		if (!IsClassicFrame() && !bHudPanel && AcUiTheme::Get().Refs.Size.TitleBarHeight > 0.0f)
		{
			// #8689: centre the 24 px close control and title in the themed titlebar (4 px frame + 7 px top, 8 px side).
			return FMargin(12.0f, 11.0f, 12.0f, 3.0f);
		}
		return GAcUiFrameTitlePadding;
	}
	// The close control keeps clear of the box's slanted right end: the moulding, then the box's cut corner (its
	// stretch margin, as the box draws it), then a gap.
	FMargin Padding = GAcUiFrameClassicTitlePadding;
	const FSlateBrush* Moulding = Art->Pieces[static_cast<int32>(AcUiClassicArt::EFramePiece::Right)];
	const float MouldingWidth = Moulding ? static_cast<float>(Moulding->ImageSize.X) : 0.0f;
	const float Corner = Art->TitleBar ? static_cast<float>(Art->TitleBar->Margin.Right * Art->TitleBar->ImageSize.X) : 0.0f;
	Padding.Right = MouldingWidth + Corner + GAcUiFrameClassicCornerGap;
	return Padding;
}

FOptionalSize SAcUiWindowFrame::GetTitleRowMinHeight() const
{
	if (IsClassicFrame() || bHudPanel)
	{
		return FOptionalSize();
	}
	const float TitleBarHeight = AcUiTheme::Get().Refs.Size.TitleBarHeight;
	// PaintFill paints the title bar at GetTitleRowHeight() + 2.0f, so reserve TitleBarHeight - 2.0f here.
	return TitleBarHeight > 0.0f ? FOptionalSize(FMath::Max(0.0f, TitleBarHeight - 2.0f)) : FOptionalSize();
}

bool SAcUiWindowFrame::IsClassicArtShown() const
{
	return IsClassicFrame() && AcUiClassicArt::FindWindowArt() != nullptr;
}

bool SAcUiWindowFrame::IsArtFrameShown() const
{
	return IsClassicArtShown() || (!IsClassicFrame() && AcUiSkinFrame::IsShown());
}

void SAcUiWindowFrame::SetShowResizeGrip(bool bShow)
{
	if (bShowResizeGrip != bShow)
	{
		bShowResizeGrip = bShow;
		Invalidate(EInvalidateWidgetReason::Paint);
	}
}

float SAcUiWindowFrame::GetTitleRowHeight() const
{
	return TitleRow.IsValid() ? static_cast<float>(TitleRow->GetDesiredSize().Y) : 0.0f;
}

FSlateRect SAcUiWindowFrame::GetTitleBarRect() const
{
	const FGeometry& Geometry = GetTickSpaceGeometry();
	const FVector2D Size = FVector2D(Geometry.GetLocalSize());
	if (Size.X <= 0.0 || Size.Y <= 0.0)
	{
		return FSlateRect(0.0f, 0.0f, 0.0f, 0.0f);
	}
	const double Height = FMath::Min(Size.Y, static_cast<double>(GetTitleRowHeight() + RuleBandHeight));
	const FVector2D TopLeft = FVector2D(Geometry.LocalToAbsolute(FVector2D::ZeroVector));
	const FVector2D BottomRight = FVector2D(Geometry.LocalToAbsolute(FVector2D(Size.X, Height)));
	return FSlateRect(TopLeft, BottomRight);
}

FSlateRect SAcUiWindowFrame::GetResizeGripRect() const
{
	const FGeometry& Geometry = GetTickSpaceGeometry();
	const FVector2D Size = FVector2D(Geometry.GetLocalSize());
	if (!bShowResizeGrip || Size.X <= GripSize || Size.Y <= GripSize)
	{
		return FSlateRect(0.0f, 0.0f, 0.0f, 0.0f);
	}
	const FVector2D TopLeft = FVector2D(Geometry.LocalToAbsolute(Size - FVector2D(GripSize, GripSize)));
	const FVector2D BottomRight = FVector2D(Geometry.LocalToAbsolute(Size));
	return FSlateRect(TopLeft, BottomRight);
}

int32 SAcUiWindowFrame::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry,
	const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId,
	const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	const FVector2D Size = FVector2D(AllottedGeometry.GetLocalSize());
	// The painted chrome fades and disables with the window, as its children do (SBorder does
	// the same): an ancestor's opacity or colour tint multiplies every colour here.
	const ESlateDrawEffect Effect = ShouldBeEnabled(bParentEnabled)
		? ESlateDrawEffect::None : ESlateDrawEffect::DisabledEffect;
	const FLinearColor Tint = InWidgetStyle.GetColorAndOpacityTint();
	int32 FillLayer = LayerId;
	ESkinOverlay SkinOverlay = ESkinOverlay::None;
	PaintFill(AllottedGeometry, OutDrawElements, LayerId, Effect, Tint, FillLayer, SkinOverlay);
	const int32 ContentLayer = SCompoundWidget::OnPaint(Args, AllottedGeometry, MyCullingRect,
		OutDrawElements, FillLayer + 1, InWidgetStyle, bParentEnabled);
	int32 ChromeLayer = ContentLayer + 1;
	if (SkinOverlay == ESkinOverlay::WindowFrame)
	{
		// #8689: gvbz draws frame_thin LAST, over window content (guide/03_drawing_slices.md, 07_building_a_window.md):
		// its rail here, its inner line and shade under the content (PaintWindowGround).
		TArray<FBox2D> FrameClips;
		if (!Seams.IsEmpty() && !bDrawsSeamLine)
		{
			AcUiGuestEdgeClips(Seams, Size, AcUiSkinFrame::FrameBand, AcUiSkinFrame::FrameOverhang,
				AcUiSkinFrame::GetFrameDepth(), FrameClips);
		}
		if (AcUiSkinFrame::PaintWindowFrame(AllottedGeometry, OutDrawElements, ChromeLayer, Effect, Tint, FrameClips))
		{
			++ChromeLayer;
		}
	}
	else if (SkinOverlay == ESkinOverlay::HudThinBorder)
	{
		// #8689: paint a HUD panel's thin border edges after children so content cannot cover the border.
		TArray<FBox2D> EdgeClips;
		if (!Seams.IsEmpty() && !bDrawsSeamLine)
		{
			AcUiGuestEdgeClips(Seams, Size, 2.0, 2.0, 2.0, EdgeClips);
		}
		int32 BorderTopLayer = ChromeLayer;
		if (AcUiSkinFrame::PaintThinBorderEdges(AllottedGeometry, OutDrawElements, ChromeLayer, Effect, Tint,
			EdgeClips, BorderTopLayer))
		{
			ChromeLayer = BorderTopLayer + 1;
		}
	}

	// The horn double rule under the title: two 1 px lines on whole pixels, the lower fainter. Classic's title box
	// and a skin's title bar carry their own line instead.
	const FSlateBrush* White = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
	const float RuleWidth = IsArtFrameShown() ? 0.0f : static_cast<float>(Size.X) - 2.0f * GAcUiFrameRuleInset;
	if (RuleWidth > 0.0f)
	{
		const float FirstRuleY = FMath::FloorToFloat(GetTitleRowHeight() + 2.0f);
		for (int32 Line = 0; Line < 2; ++Line)
		{
			FLinearColor Color = Paint.Rule;
			Color.A *= Line == 0 ? 1.0f : 0.55f;
			FSlateDrawElement::MakeBox(OutDrawElements, ChromeLayer,
				AllottedGeometry.ToPaintGeometry(FVector2f(RuleWidth, 1.0f),
					FSlateLayoutTransform(FVector2f(GAcUiFrameRuleInset, FirstRuleY + Line * GAcUiFrameRuleGap))),
				White, Effect, Color * Tint);
		}
	}

	// ADR 0046 P3-17b: the re-dock bar, inside the frame along the span a dragged window would share.
	if (bHasDockTarget)
	{
		const bool bHorizontal = DockTarget.Side == EAcUiFrameSide::Top || DockTarget.Side == EAcUiFrameSide::Bottom;
		const float Length = static_cast<float>(bHorizontal ? Size.X : Size.Y);
		const float From = FMath::Clamp(DockTarget.From, 0.0f, Length);
		const float To = FMath::Clamp(DockTarget.To, 0.0f, Length);
		const float Thickness = FMath::Min(UAcUiWindowFrame::DockTargetThickness,
			static_cast<float>(bHorizontal ? Size.Y : Size.X));
		if (To > From && Thickness > 0.0f)
		{
			FVector2f BarPosition(From, 0.0f);
			FVector2f BarSize(To - From, Thickness);
			switch (DockTarget.Side)
			{
			case EAcUiFrameSide::Top: break;
			case EAcUiFrameSide::Bottom: BarPosition.Y = static_cast<float>(Size.Y) - Thickness; break;
			case EAcUiFrameSide::Left: BarPosition = FVector2f(0.0f, From); BarSize = FVector2f(Thickness, To - From); break;
			case EAcUiFrameSide::Right:
				BarPosition = FVector2f(static_cast<float>(Size.X) - Thickness, From);
				BarSize = FVector2f(Thickness, To - From);
				break;
			}
			FSlateDrawElement::MakeBox(OutDrawElements, ChromeLayer,
				AllottedGeometry.ToPaintGeometry(BarSize, FSlateLayoutTransform(BarPosition)), White, Effect,
				Paint.DockTarget * Tint);
		}
	}

	// The resize grip: three short diagonal strokes in the bottom-right corner. Skipped when the skin draws
	// its window frame or HUD thin border over the corner (the hit zone stays active for dragging).
	if (bShowResizeGrip && SkinOverlay == ESkinOverlay::None && Size.X > GripSize && Size.Y > GripSize)
	{
		const FVector2f Corner(static_cast<float>(Size.X) - 4.0f, static_cast<float>(Size.Y) - 4.0f);
		for (const float Length : {4.0f, 8.0f, 12.0f})
		{
			TArray<FVector2f> Points;
			Points.Add(Corner + FVector2f(0.0f, -Length));
			Points.Add(Corner + FVector2f(-Length, 0.0f));
			FSlateDrawElement::MakeLines(OutDrawElements, ChromeLayer, AllottedGeometry.ToPaintGeometry(),
				Points, Effect, Paint.Grip * Tint, true, 1.5f);
		}
	}
	return ChromeLayer;
}
