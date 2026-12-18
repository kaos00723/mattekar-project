#pragma once

#include "Components/Border.h"
#include "UObject/NameTypes.h"

#include "AcUiSkinBorder.generated.h"

/**
 * #8689: a border that stands on an interface skin's piece (SetSkinFamily: ACUI's tooltip, menu_frame) or ACUI's HUD
 * thin border (SetThinBorder: Vitals, Chat) while the skin in effect has it. Without the skin art (Mattekar's theme,
 * Classic's) it draws as the border it is.
 */
UCLASS(meta = (DisplayName = "Skin Border (Mattekar)"))
class UAcUiSkinBorder final : public UBorder
{
	GENERATED_BODY()

public:
	/** The piece's family (a piece without states); None draws the border's own brush unless SetThinBorder is on. */
	void SetSkinFamily(FName InFamily);
	FName GetSkinFamily() const { return SkinFamily; }

	/**
	 * #8689: draw a button skin family (e.g. button_grey_low / button_red_low) whose state tracks the enclosing
	 * SButton's enabled/pressed/hovered state. Falls back to SBorder when the skin lacks the family.
	 */
	void SetButtonSkinFamily(FName InFamily);
	FName GetButtonSkinFamily() const { return ButtonSkinFamily; }

	/** Draw the border's plain fill inside ACUI's thin border (1-unit fieldEdge line + 1-unit dark outer edge). */
	void SetThinBorder(bool bInThinBorder);
	bool HasThinBorder() const { return bThinBorder; }

	/** The skin in effect has this border's piece or thin border, so it draws that instead of its stock brush. */
	bool IsSkinDrawn() const;

#if WITH_EDITOR
	virtual const FText GetPaletteCategory() override;
#endif

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	FName SkinFamily;
	FName ButtonSkinFamily;
	bool bThinBorder = false;
};
