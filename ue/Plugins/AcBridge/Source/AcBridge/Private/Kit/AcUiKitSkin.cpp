#include "Kit/AcUiKitSkin.h"

#include "Layout/Geometry.h"
#include "Rendering/DrawElements.h"

namespace AcUiKitSkin
{
	EInteraction GetInteraction(bool bEnabled, bool bPressed, bool bHovered)
	{
		if (!bEnabled)
		{
			return EInteraction::Disabled;
		}
		if (bPressed)
		{
			return EInteraction::Pressed;
		}
		return bHovered ? EInteraction::Hover : EInteraction::Ready;
	}

	FName PressState(EInteraction Interaction)
	{
		static const FName Ready(TEXT("ready"));
		static const FName Hover(TEXT("hover"));
		static const FName Pressed(TEXT("pressed"));
		static const FName Disabled(TEXT("disabled"));
		switch (Interaction)
		{
		case EInteraction::Hover: return Hover;
		case EInteraction::Pressed: return Pressed;
		case EInteraction::Disabled: return Disabled;
		case EInteraction::Ready:
		default: return Ready;
		}
	}

	FName HeldState(EInteraction Interaction)
	{
		static const FName Held(TEXT("held"));
		return Interaction == EInteraction::Pressed ? Held : PressState(Interaction);
	}

	FName OnOffState(bool bOn, EInteraction Interaction)
	{
		static const FName States[2][4] = {
			{FName(TEXT("off")), FName(TEXT("off_hover")), FName(TEXT("off_held")), FName(TEXT("disabled_off"))},
			{FName(TEXT("on")), FName(TEXT("on_hover")), FName(TEXT("on_held")), FName(TEXT("disabled_on"))},
		};
		return States[bOn ? 1 : 0][static_cast<int32>(Interaction)];
	}

	FName GemState(bool bOn, EInteraction Interaction)
	{
		static const FName States[2][4] = {
			{FName(TEXT("off")), FName(TEXT("off_hover")), FName(TEXT("held")), FName(TEXT("disabled"))},
			{FName(TEXT("on")), FName(TEXT("on_hover")), FName(TEXT("on_held")), FName(TEXT("disabled"))},
		};
		return States[bOn ? 1 : 0][static_cast<int32>(Interaction)];
	}

	FName SignState(bool bOn)
	{
		static const FName On(TEXT("on"));
		static const FName Off(TEXT("off"));
		return bOn ? On : Off;
	}

	FName ButtonFamily(EAcUiButtonRole Role, float BoxHeight)
	{
		static const FName Red(TEXT("button_red"));
		static const FName RedLow(TEXT("button_red_low"));
		static const FName Grey(TEXT("button_grey"));
		static const FName GreyLow(TEXT("button_grey_low"));
		const bool bLow = BoxHeight > 0.0f && BoxHeight < LowButtonHeight;
		switch (Role)
		{
		case EAcUiButtonRole::Primary:
		case EAcUiButtonRole::Destructive:
			// ACUI's usual button is the red one; an action that gives something up reads from its words.
			return bLow ? RedLow : Red;
		case EAcUiButtonRole::Secondary:
			return bLow ? GreyLow : Grey;
		default:
			return NAME_None;
		}
	}

	FName GemFamily(float Side)
	{
		static const FName Gem(TEXT("gem"));
		static const FName GemSmall(TEXT("gem_sm"));
		static const FName GemExtraSmall(TEXT("gem_xs"));
		// Between ACUI's three sizes (38, 28, 26), the nearer one.
		if (Side >= 33.0f)
		{
			return Gem;
		}
		return Side >= 27.0f ? GemSmall : GemExtraSmall;
	}

	FName CheckFamily(EAcUiCheckBoxLook Look)
	{
		static const FName Check(TEXT("check"));
		static const FName Radio(TEXT("radio"));
		static const FName Toggle(TEXT("toggle"));
		switch (Look)
		{
		case EAcUiCheckBoxLook::Radio: return Radio;
		case EAcUiCheckBoxLook::Toggle: return Toggle;
		case EAcUiCheckBoxLook::Check:
		default: return Check;
		}
	}

	bool HasFamily(FName Family)
	{
		return !Family.IsNone() && AcUiSkin::Find(Family) != nullptr;
	}

	void DrawCentredSquare(const AcUiSkin::FPiece& Piece, FSlateWindowElementList& OutDrawElements, int32 LayerId,
		const FGeometry& Geometry, const FVector2f& Position, const FVector2f& Size, ESlateDrawEffect Effect,
		const FLinearColor& Tint)
	{
		const float Side = FMath::Min(Size.X, Size.Y);
		const FVector2f Square(Side, Side);
		AcUiSkin::Draw(Piece, OutDrawElements, LayerId, Geometry, Position + (Size - Square) * 0.5f, Square, Effect,
			Tint);
	}

	void DrawCentredBox(const AcUiSkin::FPiece& Piece, FSlateWindowElementList& OutDrawElements, int32 LayerId,
		const FGeometry& Geometry, const FVector2f& Position, const FVector2f& Size, ESlateDrawEffect Effect,
		const FLinearColor& Tint)
	{
		const FVector2f Box = FVector2f(Piece.GetBoxSize());
		if (Box.X <= 0.0f || Box.Y <= 0.0f)
		{
			DrawCentredSquare(Piece, OutDrawElements, LayerId, Geometry, Position, Size, Effect, Tint);
			return;
		}
		const float Scale = FMath::Min(1.0f, FMath::Min(Size.X / Box.X, Size.Y / Box.Y));
		const FVector2f Drawn = Box * Scale;
		AcUiSkin::Draw(Piece, OutDrawElements, LayerId, Geometry, Position + (Size - Drawn) * 0.5f, Drawn, Effect,
			Tint);
	}

	FSlateBrush MakeBoxedBrush(const AcUiSkin::FPiece& Piece)
	{
		FSlateBrush Brush = Piece.Brush;
		const FVector2D Display = Piece.Brush.ImageSize;
		const FVector2D Box = Piece.GetBoxSize();
		if (Piece.Pad <= 0.0f || Box.X <= 0.0 || Box.Y <= 0.0 || Display.X <= 0.0 || Display.Y <= 0.0)
		{
			return Brush;
		}
		const FVector2f Cut(static_cast<float>(Piece.Pad / Display.X), static_cast<float>(Piece.Pad / Display.Y));
		Brush.SetUVRegion(FBox2f(Cut, FVector2f(1.0f, 1.0f) - Cut));
		Brush.ImageSize = Box;
		// A margin is a share of the region drawn, so it covers the same texels as before, less the padding cut away.
		// A style slot draws it at one texel a unit (it cannot be scaled as AcUiSkin::Draw scales), so a pair of margins
		// that would not fit the box is dropped and that axis stretches whole.
		const FMargin& Whole = Piece.Brush.Margin;
		const auto Share = [&Piece](float WholeShare, double DisplaySide, double BoxSide)
		{
			return static_cast<float>(FMath::Max(0.0, (WholeShare * DisplaySide - Piece.Pad) / BoxSide));
		};
		if (Brush.DrawAs == ESlateBrushDrawType::Box)
		{
			FMargin Margin(Share(Whole.Left, Display.X, Box.X), Share(Whole.Top, Display.Y, Box.Y),
				Share(Whole.Right, Display.X, Box.X), Share(Whole.Bottom, Display.Y, Box.Y));
			const FVector2D Texels = Display * FMath::Max(Piece.TexelsPerUnit, 1.0f);
			if ((Margin.Left + Margin.Right) * Texels.X >= Box.X)
			{
				Margin.Left = 0.0f;
				Margin.Right = 0.0f;
			}
			if ((Margin.Top + Margin.Bottom) * Texels.Y >= Box.Y)
			{
				Margin.Top = 0.0f;
				Margin.Bottom = 0.0f;
			}
			Brush.Margin = Margin;
		}
		return Brush;
	}

	FSlateBrush MakeNoDrawBrush(const FVector2D& Size)
	{
		FSlateBrush Brush;
		Brush.DrawAs = ESlateBrushDrawType::NoDrawType;
		Brush.ImageSize = Size;
		return Brush;
	}
}
