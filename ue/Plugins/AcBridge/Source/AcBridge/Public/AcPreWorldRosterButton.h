#pragma once

#include "CoreMinimal.h"
#include "Components/Button.h"
#include "AcPreWorldRosterButton.generated.h"

class UAcPreWorldScreen;
class UTextBlock;

UCLASS()
class ACBRIDGE_API UAcPreWorldRosterButton : public UButton
{
	GENERATED_BODY()

public:
	void Configure(UAcPreWorldScreen* InOwner, int64 InGid);
	int64 GetCharacterGid() const { return Gid; }
	/** #8689: bind the row's character-name text block so StyleRosterRow can paint selected gold/shadow on theme switches. */
	void SetNameTextBlock(UTextBlock* InNameText);
	/** #8689: paint the row through the active skin's `row` pieces (ready/hover/held/selected) instead of SButton plates. */
	void SetSkinRowState(bool bInSkinRow, bool bInSelected, bool bInUnavailable, bool bInShellFocused);
	bool IsSkinRow() const { return bSkinRow; }

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	UFUNCTION()
	void HandleClicked();

	TWeakObjectPtr<UAcPreWorldScreen> OwnerScreen;
	TWeakObjectPtr<UTextBlock> NameText;
	int64 Gid = 0;
	bool bSkinRow = false;
	bool bSkinSelected = false;
	bool bSkinUnavailable = false;
	bool bSkinShellFocused = false;
};
