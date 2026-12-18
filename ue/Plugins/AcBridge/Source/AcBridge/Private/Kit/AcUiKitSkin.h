#pragma once

#include "AcUiSkin.h"
#include "Kit/AcUiKitTypes.h"

#include "Styling/SlateBrush.h"
#include "UObject/NameTypes.h"

/**
 * #8689: how the kit's controls ask the skin in effect (AcUiSkin) for their art: which family a control draws
 * from and which state it is in, in ACUI's manifest vocabulary. Every lookup is null under Mattekar's theme (no
 * skin), under Classic (whose skin has none of these families) and for a missing piece, and then the control keeps
 * its token or Classic drawing, unchanged. Game thread only.
 */
namespace AcUiKitSkin
{
	/** What the pointer is doing to a control, strongest first: disabled, pressed, hovered, at rest. */
	enum class EInteraction : uint8
	{
		Ready,
		Hover,
		Pressed,
		Disabled,
	};

	EInteraction GetInteraction(bool bEnabled, bool bPressed, bool bHovered);

	/** A button's or a drop-down's state: ready, hover, pressed, disabled. */
	FName PressState(EInteraction Interaction);
	/** The same where the family calls a press "held" (window buttons, slider and scroll parts, stepper arrows). */
	FName HeldState(EInteraction Interaction);
	/** A check box's, radio's or toggle's: off, off_hover, off_held, on, ..., disabled_off, disabled_on. */
	FName OnOffState(bool bOn, EInteraction Interaction);
	/** A gem's: off, off_hover, held, on, on_hover, on_held, disabled. */
	FName GemState(bool bOn, EInteraction Interaction);
	/** A sign's over its gem: on while the gem is lit, else off. */
	FName SignState(bool bOn);

	/** A box shorter than this many units takes a button's low piece (ACUI's 24 high key cells). */
	inline constexpr float LowButtonHeight = 28.0f;

	/** The plated button family for Role at BoxHeight (button_red, button_grey_low, ...); none for the other roles. */
	FName ButtonFamily(EAcUiButtonRole Role, float BoxHeight);
	/** A gem family for a gem Side units across: gem (38), gem_sm (28) or gem_xs (26). */
	FName GemFamily(float Side);
	/** The check-box family for Look: check, radio or toggle. */
	FName CheckFamily(EAcUiCheckBoxLook Look);

	/** True when the skin in effect has Family (its resting picture loads): a control then draws from it. */
	bool HasFamily(FName Family);

	/**
	 * Piece drawn whole in a square of the smaller side, centred in the box at Position of Size (a gem, a window
	 * button), grown by its pad as AcUiSkin::Draw does.
	 */
	void DrawCentredSquare(const AcUiSkin::FPiece& Piece, FSlateWindowElementList& OutDrawElements, int32 LayerId,
		const FGeometry& Geometry, const FVector2f& Position, const FVector2f& Size, ESlateDrawEffect Effect,
		const FLinearColor& Tint);

	/**
	 * Piece drawn whole at its own box aspect ratio (scaled down uniformly only if larger than Size), centred in the
	 * box at Position of Size (e.g. non-square page arrows), grown by its pad as AcUiSkin::Draw does.
	 */
	void DrawCentredBox(const AcUiSkin::FPiece& Piece, FSlateWindowElementList& OutDrawElements, int32 LayerId,
		const FGeometry& Geometry, const FVector2f& Position, const FVector2f& Size, ESlateDrawEffect Effect,
		const FLinearColor& Tint);

	/**
	 * A brush for a style slot that cannot draw outside its box (a scroll bar's thumb, a text box's ground): Piece with
	 * its glow padding cut away, at its box size. Its nine-slice margins keep their size in layout units.
	 */
	FSlateBrush MakeBoxedBrush(const AcUiSkin::FPiece& Piece);

	/** A brush that draws nothing, of Size (a style slot the skin paints over). */
	FSlateBrush MakeNoDrawBrush(const FVector2D& Size = FVector2D::ZeroVector);
}
