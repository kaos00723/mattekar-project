#pragma once

#include "AcFindTargetNearby.h"
#include "AcHudPanel.h"
#include "Kit/AcUiKitTypes.h"
#include "Types/SlateEnums.h"
#include "AcFindTargetWidget.generated.h"

class UAcFindTargetDomain;
class UAcUiButton;
class UAcUiCheckBox;
class UAcUiDropdown;
class UAcUiListRow;
class UAcUiSlider;
class UAcUiStateBlock;
class UAcUiTextField;
class UAcUiWindowFrame;
class UHorizontalBox;
class UScrollBox;
class UTextBlock;
class UWidgetSwitcher;

/**
 * #8743: the Find Target window on the kit (ADR 0046; find_target.md, standards/windows/find_target.md), in the window
 * cascade on every Interface theme. Four tabs, opening on Nearby each time:
 * - Nearby: the named objects around the character (AcFindTargetNearby.h), under a name filter, the order and the
 *   Expand All, Players, Monsters and Other boxes; each row its icon, name and distance. A group row's arrow (or a
 *   double click) opens it; any other click selects the object (a group's nearest) and makes its place the
 *   destination.
 * - Detected: a name filter over the detected targets, nearest first, each its name and distance; a click selects
 *   it and makes its place the destination.
 * - Watch List: a Name field with Exact name beside it, the watched names in the order added (a row's check box turns
 *   one off; a click selects it), and Add name (or Enter), Add selected target and Remove under the list.
 * - Options: Watch for Targets, Mark Targets in the World, Detection Range (5 to 240 m), Chat Alert, Sound Alert with
 *   the sound's name, Choose Sound..., Use Default and Test, and Alert Volume (0 to 100%), acting at once; a refused
 *   sound file says why in the footer.
 * It holds no state of its own but the filter, the Name field, Exact name and the selected row; UAcFindTargetDomain
 * owns the list, the options and the targets.
 */
UCLASS()
class ACBRIDGE_API UAcFindTargetWidget final : public UAcHudPanel
{
	GENERATED_BODY()

public:
	enum ETab : int32
	{
		NearbyTab = 0,
		DetectedTab = 1,
		WatchListTab = 2,
		OptionsTab = 3,
	};
	static constexpr int32 TabCount = 4;

	UAcFindTargetWidget(const FObjectInitializer& ObjectInitializer);

	void SetDomain(UAcFindTargetDomain* InDomain) { Domain = InDomain; }
	/** Open (on Nearby, the Name field and Exact name cleared) or closed. */
	void SetWindowOpen(bool bOpen);
	bool IsWindowOpen() const { return bWindowOpen; }
	void ShowTab(int32 Tab);
	int32 GetActiveTab() const { return ActiveTab; }
	/** Bring every page in line with the domain now. */
	void Refresh();

	/** Tests: the rows shown on Nearby, Detected and Watch List, and the controls by name. */
	int32 GetShownNearbyRows() const;
	UAcUiListRow* GetNearbyRow(int32 Index) const;
	UAcUiButton* GetNearbyToggle(int32 Index) const;
	UAcUiDropdown* GetNearbyOrder() const { return NearbyOrder; }
	UAcUiCheckBox* GetExpandAllCheck() const { return ExpandAllCheck; }
	UAcUiCheckBox* GetShowPlayersCheck() const { return ShowPlayersCheck; }
	UAcUiCheckBox* GetShowMonstersCheck() const { return ShowMonstersCheck; }
	UAcUiCheckBox* GetShowOtherCheck() const { return ShowOtherCheck; }
	UAcUiTextField* GetNearbyFilterField() const { return NearbyFilterField; }
	int32 GetShownDetectedRows() const;
	int32 GetShownWatchRows() const;
	UAcUiListRow* GetDetectedRow(int32 Index) const;
	UAcUiListRow* GetWatchRow(int32 Index) const;
	UAcUiCheckBox* GetWatchRowCheck(int32 Index) const;
	UAcUiTextField* GetFilterField() const { return FilterField; }
	UAcUiTextField* GetNameField() const { return NameField; }
	UAcUiCheckBox* GetExactCheck() const { return ExactCheck; }
	UAcUiButton* GetAddNameButton() const { return AddNameButton; }
	UAcUiButton* GetAddSelectedButton() const { return AddSelectedButton; }
	UAcUiButton* GetRemoveButton() const { return RemoveButton; }
	UAcUiCheckBox* GetWatchCheck() const { return WatchCheck; }
	UAcUiCheckBox* GetChatAlertCheck() const { return ChatAlertCheck; }
	/** #8790: Chat Alert's chat tab: Main Chat, then the player's other chat tabs by name. */
	UAcUiDropdown* GetChatTabDropdown() const { return ChatTabDropdown; }
	UAcUiSlider* GetRangeSlider() const { return RangeSlider; }
	UAcUiCheckBox* GetMarkCheck() const { return MarkCheck; }
	UAcUiCheckBox* GetSoundAlertCheck() const { return SoundAlertCheck; }
	UTextBlock* GetSoundNameText() const { return SoundNameText; }
	UAcUiButton* GetChooseSoundButton() const { return ChooseSoundButton; }
	UAcUiButton* GetUseDefaultButton() const { return UseDefaultButton; }
	UAcUiButton* GetTestSoundButton() const { return TestSoundButton; }
	UAcUiSlider* GetVolumeSlider() const { return VolumeSlider; }
	UAcUiWindowFrame* GetWindowChrome() const { return WindowChrome; }
	int32 GetSelectedWatchIndex() const { return SelectedWatchIndex; }

protected:
	TSharedRef<SWidget> RebuildWidget() override;
	void NativeConstruct() override;
	void NativeDestruct() override;
	void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	UWidget* BuildNearbyPage();
	int32 AcquireNearbyRow(int32 Index);
	void RefreshNearby();
	UFUNCTION() void HandleNearbyFilterChanged(const FText& Text);
	void HandleNearbyOrderChanged(UAcUiDropdown& Dropdown, FName Key);
	void HandleNearbyBoxChecked(UAcUiCheckBox& CheckBox, bool bChecked, const FAcUiPayload& Payload);
	void HandleNearbyRowClicked(UAcUiListRow& Row, const FAcUiPayload& Payload);
	void HandleNearbyRowDoubleClicked(UAcUiListRow& Row, const FAcUiPayload& Payload);
	void HandleNearbyToggleClicked(UAcUiButton& Button, const FAcUiPayload& Payload);
	void ToggleNearbyRow(int64 RowIndex);
	/** Tell the domain whether Nearby is in front of an open window. */
	void SyncNearbyInFront();

	UWidget* BuildDetectedPage();
	UWidget* BuildWatchListPage();
	UWidget* BuildOptionsPage();
	UAcUiListRow* AcquireDetectedRow(int32 Index);
	int32 AcquireWatchRow(int32 Index);
	void RefreshDetected();
	void RefreshWatchList();
	void RefreshWatchButtons();
	void RefreshOptions();
	void AddFromNameField();

	UFUNCTION() void HandleTabSelected(int32 Index);
	UFUNCTION() void HandleFilterChanged(const FText& Text);
	UFUNCTION() void HandleNameChanged(const FText& Text);
	UFUNCTION() void HandleNameCommitted(const FText& Text, ETextCommit::Type CommitMethod);
	UFUNCTION() void HandleRangeChanged(float Value);
	UFUNCTION() void HandleVolumeChanged(float Value);
	void HandleSoundButtonClicked(UAcUiButton& Button, const FAcUiPayload& Payload);
	void HandleDetectedRowClicked(UAcUiListRow& Row, const FAcUiPayload& Payload);
	void HandleWatchRowClicked(UAcUiListRow& Row, const FAcUiPayload& Payload);
	void HandleWatchRowChecked(UAcUiCheckBox& CheckBox, bool bChecked, const FAcUiPayload& Payload);
	void HandleExactChanged(UAcUiCheckBox& CheckBox, bool bChecked, const FAcUiPayload& Payload);
	void HandleOptionChecked(UAcUiCheckBox& CheckBox, bool bChecked, const FAcUiPayload& Payload);
	void HandleChatTabChanged(UAcUiDropdown& Dropdown, FName Key);
	/** The chat tab choices as the dropdown offers them, the saved one shown (Main Chat when it is not offered). */
	void RefreshChatTabChoices();
	void HandleAddNameClicked(UAcUiButton& Button, const FAcUiPayload& Payload);
	void HandleAddSelectedClicked(UAcUiButton& Button, const FAcUiPayload& Payload);
	void HandleRemoveClicked(UAcUiButton& Button, const FAcUiPayload& Payload);

	UPROPERTY(Transient) TObjectPtr<UAcFindTargetDomain> Domain = nullptr;
	UPROPERTY(Transient) TObjectPtr<UAcUiWindowFrame> WindowChrome = nullptr;
	UPROPERTY(Transient) TObjectPtr<UWidgetSwitcher> Pages = nullptr;
	UPROPERTY(Transient) TObjectPtr<UAcUiTextField> NearbyFilterField = nullptr;
	UPROPERTY(Transient) TObjectPtr<UAcUiDropdown> NearbyOrder = nullptr;
	UPROPERTY(Transient) TObjectPtr<UAcUiCheckBox> ExpandAllCheck = nullptr;
	UPROPERTY(Transient) TObjectPtr<UAcUiCheckBox> ShowPlayersCheck = nullptr;
	UPROPERTY(Transient) TObjectPtr<UAcUiCheckBox> ShowMonstersCheck = nullptr;
	UPROPERTY(Transient) TObjectPtr<UAcUiCheckBox> ShowOtherCheck = nullptr;
	UPROPERTY(Transient) TObjectPtr<UScrollBox> NearbyRows = nullptr;
	UPROPERTY(Transient) TArray<TObjectPtr<UHorizontalBox>> NearbyLinePool;
	UPROPERTY(Transient) TArray<TObjectPtr<UAcUiButton>> NearbyTogglePool;
	UPROPERTY(Transient) TArray<TObjectPtr<UAcUiListRow>> NearbyRowPool;
	UPROPERTY(Transient) TObjectPtr<UAcUiStateBlock> NearbyState = nullptr;
	UPROPERTY(Transient) TObjectPtr<UAcUiTextField> FilterField = nullptr;
	UPROPERTY(Transient) TObjectPtr<UScrollBox> DetectedRows = nullptr;
	UPROPERTY(Transient) TArray<TObjectPtr<UAcUiListRow>> DetectedRowPool;
	UPROPERTY(Transient) TObjectPtr<UAcUiStateBlock> DetectedState = nullptr;
	UPROPERTY(Transient) TObjectPtr<UAcUiTextField> NameField = nullptr;
	UPROPERTY(Transient) TObjectPtr<UAcUiCheckBox> ExactCheck = nullptr;
	UPROPERTY(Transient) TObjectPtr<UScrollBox> WatchRows = nullptr;
	UPROPERTY(Transient) TArray<TObjectPtr<UHorizontalBox>> WatchLinePool;
	UPROPERTY(Transient) TArray<TObjectPtr<UAcUiCheckBox>> WatchCheckPool;
	UPROPERTY(Transient) TArray<TObjectPtr<UAcUiListRow>> WatchRowPool;
	UPROPERTY(Transient) TObjectPtr<UAcUiStateBlock> WatchState = nullptr;
	UPROPERTY(Transient) TObjectPtr<UAcUiButton> AddNameButton = nullptr;
	UPROPERTY(Transient) TObjectPtr<UAcUiButton> AddSelectedButton = nullptr;
	UPROPERTY(Transient) TObjectPtr<UAcUiButton> RemoveButton = nullptr;
	UPROPERTY(Transient) TObjectPtr<UScrollBox> OptionsScroll = nullptr;
	UPROPERTY(Transient) TObjectPtr<UAcUiCheckBox> WatchCheck = nullptr;
	UPROPERTY(Transient) TObjectPtr<UAcUiSlider> RangeSlider = nullptr;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> RangeValue = nullptr;
	UPROPERTY(Transient) TObjectPtr<UAcUiCheckBox> ChatAlertCheck = nullptr;
	UPROPERTY(Transient) TObjectPtr<UAcUiDropdown> ChatTabDropdown = nullptr;
	UPROPERTY(Transient) TObjectPtr<UAcUiCheckBox> MarkCheck = nullptr;
	UPROPERTY(Transient) TObjectPtr<UAcUiCheckBox> SoundAlertCheck = nullptr;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> SoundNameText = nullptr;
	UPROPERTY(Transient) TObjectPtr<UAcUiButton> ChooseSoundButton = nullptr;
	UPROPERTY(Transient) TObjectPtr<UAcUiButton> UseDefaultButton = nullptr;
	UPROPERTY(Transient) TObjectPtr<UAcUiButton> TestSoundButton = nullptr;
	UPROPERTY(Transient) TObjectPtr<UAcUiSlider> VolumeSlider = nullptr;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> VolumeValue = nullptr;

	FString FilterText;
	FString NearbyFilterText;
	/** The Nearby rows shown, by row (a row's payload id is its index here). */
	TArray<AcFindTarget::FNearbyRow> ShownNearby;
	bool bWindowOpen = false;
	bool bRefreshing = false;
	int32 ActiveTab = NearbyTab;
	int32 SelectedWatchIndex = INDEX_NONE;
	/** The domain change and the selected name the pages last showed. */
	int32 ShownSerial = INDEX_NONE;
	FString ShownSelectedName;
};
