#pragma once

#include "Components/MultiLineEditableTextBox.h"
#include "Kit/AcUiKitTypes.h"

#include "AcUiTextArea.generated.h"

class SMultiLineEditableTextBox;
class FSlateWindowElementList;
enum class ESlateDrawEffect : uint8;

/**
 * ADR 0046 P3 kit: the multi-line text area (notes, a letter). It paints itself from the theme as
 * the text field does (the well control.fieldFill with a control.fieldEdge hairline, a 2 px
 * color.accent edge while it holds the keyboard, body text in color.text, the kit's list scroll
 * bar), and wraps its text by default. On a vellum page (SetSurface(Vellum)) it paints from the
 * document group, as the field does.
 *
 * It takes keyboard focus: typing into it is text entry, and Escape hands the keyboard back to the
 * game with the text kept. Enter inserts a new line (it does not hand the keyboard back, unlike a
 * single-line field).
 *
 * Repaints itself on a High Contrast, Text Scale or theme change. Name it `<Window><Control>`
 * (JournalNotes). Stable (ADR 0046 Contracts: its reflected surface changes only additively).
 */
UCLASS(meta = (DisplayName = "Text Area (Mattekar)"))
class ACBRIDGE_API UAcUiTextArea : public UMultiLineEditableTextBox
{
	GENERATED_BODY()

public:
	UAcUiTextArea(const FObjectInitializer& ObjectInitializer);

	/** What the area is drawn on: a panel (the default) or a vellum page. */
	UFUNCTION(BlueprintCallable, Category = "Mattekar|Kit|Text Area")
	void SetSurface(EAcUiSurface InSurface);

	UFUNCTION(BlueprintPure, Category = "Mattekar|Kit|Text Area")
	EAcUiSurface GetSurface() const { return Surface; }

	/** #8714: draw this area's scroll bar with the skin's chain bar (e.g. an item's inscription), when skinned. */
	void SetUseChainScrollBar(bool bInUseChainScrollBar);
	bool UsesChainScrollBar() const { return bUseChainScrollBar; }
	/** True when an internal Slate scroll bar carries an active skin painter (tests). */
	bool IsScrollBarSkinFitted() const;
	/** #8689: true when the active skin paints the input well behind this area. */
	bool IsSkinDrawn() const;

	/**
	 * Show InText while the player may be typing: the caret keeps its line and column (clamped to the new
	 * text). The area hands its text back with Windows line ends, so text that differs only in those is
	 * already shown and left alone. Returns whether the text changed. A handler of OnTextChanged that
	 * filters what was typed puts the kept text back through this, never SetText, which moves the caret
	 * to the end (MATTEKAR-2F).
	 */
	bool SetTextKeepingCursor(const FText& InText);

	/**
	 * Show InText as new text (another book page, say) with the caret at its end, even when the text is the same as
	 * what is shown, since the caret's old place belonged to other text. Returns whether the text changed.
	 */
	bool SetTextCursorAtEnd(const FText& InText);

	//~ UWidget
	virtual void SynchronizeProperties() override;
#if WITH_EDITOR
	virtual const FText GetPaletteCategory() override;
#endif

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	/** Paint the well, its edges, the text and the scroll bar from the current theme and contrast. */
	void ApplyTheme();
	/** #8689: paint the active skin's input well over Box's paint geometry. */
	int32 PaintSkinWell(const SMultiLineEditableTextBox& Box, FSlateWindowElementList& OutDrawElements,
		int32 LayerId, ESlateDrawEffect Effect, const FLinearColor& Tint) const;
	/** Fit or silence the skin scroll bar painter on the internal Slate scroll bars. */
	void SyncScrollBars(bool bSkinScroll);

	UPROPERTY(EditAnywhere, Category = "Text Area", meta = (AllowPrivateAccess = "true"))
	EAcUiSurface Surface = EAcUiSurface::Panel;

	FDelegateHandle PresentationRefreshHandle;
	bool bUseChainScrollBar = false;
	bool bScrollBarSkinned = false;
};
