#pragma once

#include "AcInputActionCatalog.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Delegates/Delegate.h"
#include "Delegates/IDelegateInstance.h"
#include "Internationalization/Text.h"
#include "Math/Color.h"
#include "Styling/SlateBrush.h"
#include "Styling/SlateTypes.h"
#include "Widgets/SCompoundWidget.h"

class SBorder;
class SButton;
class SGridPanel;
class SProgressBar;
class STextBlock;

/** One recent chat or activity line shown in the Status-only panel (#8437). */
struct ACBRIDGE_API FAcStatusOnlyChatEntry
{
	FString Text;
	FLinearColor Color = FLinearColor::White;
};

/** Pure view-model snapshot displayed by SAcStatusOnlyPanel while 3D presentation is hibernated (#8437). */
struct ACBRIDGE_API FAcStatusOnlyPanelSnapshot
{
	static constexpr int32 MaxRecentChatLines = 6;

	FString CharacterName;
	bool bVitalsValid = false;
	int32 HealthCurrent = 0;
	int32 HealthMax = 0;
	int32 StaminaCurrent = 0;
	int32 StaminaMax = 0;
	int32 ManaCurrent = 0;
	int32 ManaMax = 0;

	EAcInputCombatModes CombatMode = EAcInputCombatModes::Peace;

	bool bHasTarget = false;
	FString TargetName;
	bool bTargetHealthValid = false;
	float TargetHealthFraction = 0.0f;

	bool bHasCoordinates = false;
	bool bInPortalSpace = false;
	double EastWest = 0.0;
	double NorthSouth = 0.0;

	bool bLinkValid = false;
	bool bLinkConnected = false;
	bool bLatencyValid = false;
	int32 LatencyMs = 0;

	bool bVramValid = false;
	float VramUsedMb = 0.0f;
	float VramBudgetMb = 0.0f;
	bool bRendererHibernated = false;
	bool bManualMode = false;

	TArray<FAcStatusOnlyChatEntry> RecentChat;

	static float ComputeVitalFraction(int32 Current, int32 Max);
	static FText FormatVitalValue(bool bValid, int32 Current, int32 Max);
	static FText FormatStance(EAcInputCombatModes Mode);

	FText FormatCharacterName() const;
	FText FormatTarget() const;
	FText FormatLocation() const;
	FText FormatLink() const;
	FText FormatVram() const;
	FText FormatRendererPhase() const;
	FText FormatHint() const;
};

/**
 * Compact dark ADR 0046 Slate panel shown over the disabled 3D viewport while Status-only hibernation
 * is active (#8437). Displays live vitals, target, combat stance, coordinates, link status, VRAM usage,
 * and recent chat/VTank lines with zero per-tick widget allocation.
 */
class ACBRIDGE_API SAcStatusOnlyPanel final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAcStatusOnlyPanel) {}
		SLATE_EVENT(FSimpleDelegate, OnRestore)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	~SAcStatusOnlyPanel() override;

	void UpdateSnapshot(const FAcStatusOnlyPanelSnapshot& InSnapshot);
	void RefreshTheme();

	FText GetCharacterNameText() const;
	FText GetTargetText() const;
	FText GetLocationText() const;
	FText GetLinkText() const;
	FText GetVramText() const;
	FText GetHintText() const;

private:
	void AddVitalRow(SGridPanel& Grid, int32 Row, const FText& Label, TSharedPtr<STextBlock>& OutLabel,
		TSharedPtr<SProgressBar>& OutBar, FProgressBarStyle& InOutStyle, TSharedPtr<STextBlock>& OutValue);
	void AddDetailRow(SGridPanel& Grid, int32 Row, const FText& Label, TSharedPtr<STextBlock>& OutLabel,
		TSharedPtr<STextBlock>& OutValue);

	FAcStatusOnlyPanelSnapshot LastSnapshot;
	FDelegateHandle PresentationRefreshHandle;

	FSlateBrush SolidWhiteBrush;
	FButtonStyle RestoreButtonStyle;
	FProgressBarStyle HealthBarStyle;
	FProgressBarStyle StaminaBarStyle;
	FProgressBarStyle ManaBarStyle;

	TSharedPtr<SBorder> BackdropBorder;
	TSharedPtr<SBorder> CardOutlineBorder;
	TSharedPtr<SBorder> CardFillBorder;
	TSharedPtr<SBorder> HeaderRuleBorder;
	TSharedPtr<SBorder> DetailsBoxBorder;
	TSharedPtr<SBorder> ActivityBoxBorder;

	TSharedPtr<STextBlock> CharacterNameText;
	TSharedPtr<STextBlock> ModeBadgeText;
	TSharedPtr<STextBlock> PhaseText;

	TSharedPtr<STextBlock> HealthLabelText;
	TSharedPtr<STextBlock> StaminaLabelText;
	TSharedPtr<STextBlock> ManaLabelText;
	TSharedPtr<SProgressBar> HealthBar;
	TSharedPtr<SProgressBar> StaminaBar;
	TSharedPtr<SProgressBar> ManaBar;
	TSharedPtr<STextBlock> HealthValueText;
	TSharedPtr<STextBlock> StaminaValueText;
	TSharedPtr<STextBlock> ManaValueText;

	TSharedPtr<STextBlock> TargetLabelText;
	TSharedPtr<STextBlock> TargetValueText;
	TSharedPtr<STextBlock> StanceLabelText;
	TSharedPtr<STextBlock> StanceValueText;
	TSharedPtr<STextBlock> LocationLabelText;
	TSharedPtr<STextBlock> LocationValueText;
	TSharedPtr<STextBlock> LinkLabelText;
	TSharedPtr<STextBlock> LinkValueText;
	TSharedPtr<STextBlock> VramLabelText;
	TSharedPtr<STextBlock> VramValueText;

	TSharedPtr<STextBlock> ActivityHeadingText;
	TSharedPtr<STextBlock> ActivityEmptyText;
	TArray<TSharedPtr<STextBlock>> ActivityLineTexts;
	TSharedPtr<STextBlock> HintText;
	TSharedPtr<SButton> RestoreButton;
	TSharedPtr<STextBlock> RestoreButtonLabel;
};
