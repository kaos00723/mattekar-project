#pragma once

#include "AcPreWorldCreationField.h"
#include "Blueprint/UserWidget.h"
#include "Templates/SharedPointer.h"
#include "AcRetailCreationScreen.generated.h"

class IAcOriginalViewRetailWindow;
class UAcPreWorldDomain;
class UAcPreWorldArtSubsystem;
class UAcRetailWindowSurface;
class UCanvasPanel;
class UImage;
class UMaterialInterface;
class UOverlay;
class USizeBox;

/** Installed creator pages over the same draft and operations as the native creator. */
UCLASS(NotBlueprintable)
class UAcRetailCreationScreen final : public UUserWidget
{
	GENERATED_BODY()

public:
	bool Prepare(UAcPreWorldDomain& InDomain);
	void PresentCreation();
	void SetPreviewFigure(UMaterialInterface* Material);

protected:
	TSharedRef<SWidget> RebuildWidget() override;
	FReply NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	void NativeTick(const FGeometry& Geometry, float DeltaSeconds) override;
	void NativeDestruct() override;

private:
	friend class FAcRetailCreationHostTest;
	friend class FAcRetailCreationSliderDragTest;
	friend class FAcRetailCreationSkillThumbTest;
	friend class FAcRetailCreationSkillResortScrollTest;
	friend class FAcRetailCreationSkillsHelpTest;
	friend class FAcRetailCreationSummaryHowToTest;
	friend class FAcRetailCreationScrollbarsTest;
	enum class EQuestion : uint8 { None, Exit, Randomize, UnusedAttributes, Message };
	void SetPage(int32 Page);
	void Activate(uint32 ElementId);
	void PresentHeritage();
	void PresentProfession();
	void PresentSkills();
	/** The shown page's help box: its layout text, wrapped as retail's (#8351). */
	void PresentPageHelp(int32 ShownPage);
	void PresentAppearance();
	void PresentTown();
	void PresentSummary();
	bool Press(const FIntPoint& Pixel);
	bool BeginHold(const FIntPoint& Pixel);
	/** A held slider moved: remembered, and applied once a frame by ApplyHeldMove (#8259). */
	void MoveHeld(const FIntPoint& Pixel);
	/** Drag the held slider to the last pointer position MoveHeld remembered, if one is waiting. */
	void ApplyHeldMove();
	void ClickRow(uint32 ListId, int32 Index, const FIntPoint& Pixel);
	bool TypeName(TCHAR Character);
	bool EditNameKey(const FKeyEvent& Event);
	void Finish();
	void ShowQuestion(EQuestion Kind, const FString& Text);
	void AnswerQuestion(uint32 ElementId);
	void CloseQuestion();
	void UpdateFigure();
	bool CanEdit() const;
	FString Name() const;
	UFUNCTION() void HandleModelChanged();

	UPROPERTY(Transient) TObjectPtr<UAcPreWorldDomain> Domain = nullptr;
	UPROPERTY(Transient) TObjectPtr<UAcPreWorldArtSubsystem> Art = nullptr;
	UPROPERTY(Transient) TObjectPtr<UOverlay> Content = nullptr;
	UPROPERTY(Transient) TObjectPtr<USizeBox> LayoutBounds = nullptr;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanel> FigureCanvas = nullptr;
	UPROPERTY(Transient) TObjectPtr<UImage> Figure = nullptr;
	UPROPERTY(Transient) TObjectPtr<UAcRetailWindowSurface> Surface = nullptr;
	UPROPERTY(Transient) TObjectPtr<UAcRetailWindowSurface> DialogSurface = nullptr;
	TSharedPtr<IAcOriginalViewRetailWindow> Window;
	TSharedPtr<IAcOriginalViewRetailWindow> DialogWindow;
	TArray<int32> SkillRows;
	EQuestion Question = EQuestion::None;
	EAcPreWorldCreationField AppearanceField = EAcPreWorldCreationField::HairStyle;
	int32 SelectedSkill = INDEX_NONE;
	int32 DraggedAttribute = INDEX_NONE;
	/** A held slider's latest pointer position, not yet applied (a mouse sends many moves a frame). */
	FIntPoint PendingHeldPixel{0, 0};
	bool bHeldMovePending = false;
	bool bClothes = false;
	bool bEditingName = false;
	bool bSelectNameAll = false;
	FString LastNotice;
	FIntPoint LastPress{0, 0};
	TArray<uint32> Swatches;
	EAcPreWorldCreationField ColorField = EAcPreWorldCreationField::HairColor;
	EAcPreWorldCreationField ShadeField = EAcPreWorldCreationField::HairShade;
	bool bHasColor = false;
	bool bHasShade = false;
	int32 RotationDirection = 0;
	bool bPresentationDirty = true;
	uint64 PresentedArtGeneration = 0;
	float PresentedViewportScale = 0.0f;
};
