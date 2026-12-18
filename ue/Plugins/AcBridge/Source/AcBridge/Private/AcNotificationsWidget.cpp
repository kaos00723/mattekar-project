#include "AcNotificationsWidget.h"

#include "AcTextStyle.h"
#include "AcUiHudZones.h"
#include "AcUiPresentation.h"
#include "AcUiSkin.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Styling/SlateBrush.h"

/** Retail's spew box is 450 wide on a 800-wide view; ours reads at arm's length on wider screens. */
static constexpr float NotificationsMaxWidth = 600.0f;
static constexpr int32 NotificationsTextSize = 15;
/** #8689: ACUI toast piece reserves 16 horizontal units per side around a bold 17 label. */
static constexpr int32 NotificationsToastTextSize = 17;
static constexpr float NotificationsToastPadX = 16.0f;
static constexpr float NotificationsToastPadY = 10.0f;
static constexpr float NotificationsToastGap = 8.0f;

UAcNotificationsWidget::UAcNotificationsWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	HudPanelId = TEXT("Notifications");
	SetIsFocusable(false);
}

TSharedRef<SWidget> UAcNotificationsWidget::RebuildWidget()
{
	if (WidgetTree->RootWidget == nullptr)
	{
		UCanvasPanel* Canvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("RootCanvas"));
		WidgetTree->RootWidget = Canvas;

		USizeBox* Frame = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("NotificationsFrame"));
		Frame->SetMaxDesiredWidth(NotificationsMaxWidth);
		if (UCanvasPanelSlot* FrameSlot = Canvas->AddChildToCanvas(Frame))
		{
			// Top centre, at its zone (ADR 0046 P4). It takes no HUD layout, so nothing re-places it; its
			// slot is the same on every viewport (Mattekar.UI.HudZones.NotificationsFixed).
			AcUiHudZones::ApplySlot(*FrameSlot, GetHudPanelId(), AcUiHudZones::GReferenceViewport);
			FrameSlot->SetAutoSize(true);
		}

		Plate = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("NotificationsPlate"));
		Plate->SetPadding(FMargin(10.0f, 4.0f));
		Frame->AddChild(Plate);

		UVerticalBox* Stack = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("NotificationsLines"));
		Plate->SetContent(Stack);

		LineBoxes.Reset();
		LineBlocks.Reset();
		LineSeverities.Init(EAcNotificationSeverity::Info, FAcNotificationStack::MaxLines);
		LineOpacities.Init(0.0f, FAcNotificationStack::MaxLines);
		for (int32 Index = 0; Index < FAcNotificationStack::MaxLines; ++Index)
		{
			UBorder* Box = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(),
				FName(*FString::Printf(TEXT("NotificationToast%d"), Index)));
			Box->SetBrush(FSlateNoResource());
			Box->SetPadding(FMargin(0.0f));
			Box->SetHorizontalAlignment(HAlign_Center);
			Box->SetVerticalAlignment(VAlign_Center);
			Box->SetVisibility(ESlateVisibility::Collapsed);

			UTextBlock* Block = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(),
				FName(*FString::Printf(TEXT("NotificationLine%d"), Index)));
			// One colour for every line (F6b Q3): the horn gold nearest retail's yellow.
			AcTextStyle::RegisterTextColor(Block, AcTextStyle::EAcPaletteRole::Accent);
			Block->SetJustification(ETextJustify::Center);
			// A fixed wrap width: auto-wrap follows the block's last allotted width, which in an
			// auto-sized, centred stack is the widest line so far (a short first line wraps later ones).
			Block->SetWrapTextAt(NotificationsMaxWidth - 20.0f);
			Block->SetShadowOffset(FVector2D(1.0f, 1.0f));
			Block->SetShadowColorAndOpacity(FLinearColor(0.0f, 0.0f, 0.0f, 0.85f));
			Block->SetVisibility(ESlateVisibility::Collapsed);
			Box->SetContent(Block);
			if (UVerticalBoxSlot* LineSlot = Stack->AddChildToVerticalBox(Box))
			{
				LineSlot->SetHorizontalAlignment(HAlign_Center);
			}
			LineBoxes.Add(Box);
			LineBlocks.Add(Block);
		}
		PaintPlate();
	}
	return Super::RebuildWidget();
}

const AcUiSkin::FPiece* UAcNotificationsWidget::FindToastPiece(EAcNotificationSeverity Severity)
{
	static const FName ToastFamily(TEXT("toast"));
	static const FName WarningFamily(TEXT("toast_warning"));
	if (Severity == EAcNotificationSeverity::Warning)
	{
		if (const AcUiSkin::FPiece* Warning = AcUiSkin::Find(WarningFamily))
		{
			return Warning;
		}
	}
	return AcUiSkin::Find(ToastFamily);
}

bool UAcNotificationsWidget::IsSkinDrawn()
{
	return FindToastPiece(EAcNotificationSeverity::Info) != nullptr;
}

void UAcNotificationsWidget::NativeConstruct()
{
	Super::NativeConstruct();
	// The plate follows a live High Contrast toggle.
	AcTextStyle::OnPresentationRefresh().RemoveAll(this);
	AcTextStyle::OnPresentationRefresh().AddWeakLambda(this, [this]() { PaintPlate(); });
	PaintPlate();
}

void UAcNotificationsWidget::NativeDestruct()
{
	AcTextStyle::OnPresentationRefresh().RemoveAll(this);
	Super::NativeDestruct();
}

void UAcNotificationsWidget::PaintPlate()
{
	if (Plate == nullptr)
	{
		return;
	}
	const bool bSkinned = IsSkinDrawn();
	// Normal contrast: the text's shadow carries it against the world. High Contrast: a plate.
	// Under a skin that provides toast pieces, each line carries its own frame, ground and shadow.
	const bool bHighContrast = AcUiPresentation::IsHighContrast();
	Plate->SetPadding(bSkinned ? FMargin(0.0f) : FMargin(10.0f, 4.0f));
	Plate->SetBrushColor(AcTextStyle::Color(AcTextStyle::EAcPaletteRole::PanelInset,
		(!bSkinned && bHighContrast) ? 0.88f : 0.0f));

	const FSlateFontInfo LineFont = bSkinned
		? AcTextStyle::Font(AcTextStyle::EAcTextRole::Heading, AcTextStyle::EAcTextSurface::Hud, NotificationsToastTextSize)
		: AcTextStyle::Font(AcTextStyle::EAcTextRole::Body, AcTextStyle::EAcTextSurface::Hud, NotificationsTextSize);
	const float WrapWidth = NotificationsMaxWidth - (bSkinned ? NotificationsToastPadX * 2.0f : 20.0f);
	for (int32 Index = 0; Index < LineBlocks.Num(); ++Index)
	{
		if (LineBoxes.IsValidIndex(Index) && LineBoxes[Index] != nullptr)
		{
			LineBoxes[Index]->SetPadding(bSkinned ? FMargin(NotificationsToastPadX, NotificationsToastPadY) : FMargin(0.0f));
			if (UVerticalBoxSlot* LineSlot = Cast<UVerticalBoxSlot>(LineBoxes[Index]->Slot))
			{
				LineSlot->SetPadding(FMargin(0.0f, (bSkinned && Index > 0) ? NotificationsToastGap : 0.0f, 0.0f, 0.0f));
			}
		}
		if (UTextBlock* Block = LineBlocks[Index])
		{
			Block->SetFont(LineFont);
			Block->SetWrapTextAt(WrapWidth);
		}
	}
}

void UAcNotificationsWidget::ShowLines(const TArray<FAcNotificationLine>& Lines)
{
	if (LineSeverities.Num() != LineBlocks.Num())
	{
		LineSeverities.Init(EAcNotificationSeverity::Info, LineBlocks.Num());
	}
	if (LineOpacities.Num() != LineBlocks.Num())
	{
		LineOpacities.Init(0.0f, LineBlocks.Num());
	}
	for (int32 Index = 0; Index < LineBlocks.Num(); ++Index)
	{
		UBorder* Box = LineBoxes.IsValidIndex(Index) ? LineBoxes[Index].Get() : nullptr;
		UTextBlock* Block = LineBlocks[Index];
		if (Block == nullptr)
		{
			continue;
		}
		if (Lines.IsValidIndex(Index))
		{
			const float Opacity = FAcNotificationStack::Opacity(Lines[Index]);
			LineSeverities[Index] = Lines[Index].Severity;
			LineOpacities[Index] = Opacity;
			Block->SetText(Lines[Index].Text);
			Block->SetRenderOpacity(Opacity);
			Block->SetVisibility(ESlateVisibility::HitTestInvisible);
			if (Box != nullptr)
			{
				Box->SetVisibility(ESlateVisibility::HitTestInvisible);
			}
		}
		else
		{
			LineSeverities[Index] = EAcNotificationSeverity::Info;
			LineOpacities[Index] = 0.0f;
			Block->SetVisibility(ESlateVisibility::Collapsed);
			if (Box != nullptr)
			{
				Box->SetVisibility(ESlateVisibility::Collapsed);
			}
		}
	}
	SetVisibility(Lines.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
}

int32 UAcNotificationsWidget::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry,
	const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
	int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	if (!IsSkinDrawn())
	{
		return Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle,
			bParentEnabled);
	}
	// Paint the text on LayerId + 1 first so every visible toast box has its current-frame paint geometry, then draw
	// each toast's nine-slice piece underneath on LayerId.
	const int32 TopLayer = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId + 1,
		InWidgetStyle, bParentEnabled);
	for (int32 Index = 0; Index < LineBoxes.Num(); ++Index)
	{
		const UBorder* Box = LineBoxes[Index];
		if (Box == nullptr || !Box->IsVisible() || !LineOpacities.IsValidIndex(Index) || LineOpacities[Index] <= 0.0f)
		{
			continue;
		}
		const EAcNotificationSeverity Severity = LineSeverities.IsValidIndex(Index)
			? LineSeverities[Index] : EAcNotificationSeverity::Info;
		const AcUiSkin::FPiece* Piece = FindToastPiece(Severity);
		const TSharedPtr<SWidget> SlateBox = Box->GetCachedWidget();
		if (Piece == nullptr || !SlateBox.IsValid())
		{
			continue;
		}
		const FGeometry& BoxGeometry = SlateBox->GetPaintSpaceGeometry();
		const FVector2f BoxSize = BoxGeometry.GetLocalSize();
		if (BoxSize.X <= 0.0f || BoxSize.Y <= 0.0f)
		{
			continue;
		}
		FLinearColor Tint = InWidgetStyle.GetColorAndOpacityTint();
		Tint.A *= LineOpacities[Index];
		AcUiSkin::Draw(*Piece, OutDrawElements, LayerId, BoxGeometry, FVector2f::ZeroVector, BoxSize,
			ESlateDrawEffect::None, Tint);
	}
	return TopLayer;
}
