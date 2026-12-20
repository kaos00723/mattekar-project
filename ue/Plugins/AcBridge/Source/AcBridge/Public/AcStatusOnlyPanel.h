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

/** How a spell component count reads in the Status-only panel (#8700): plenty, under the warning threshold, or none. */
enum class EAcStatusOnlyComponentLevel : uint8
{
	Plenty,
	Low,
	Empty,
};

/** One spell component count in the Status-only panel's Components block (#8700). */
struct ACBRIDGE_API FAcStatusOnlyComponentCount
{
	FText Label;
	int64 Count = 0;
	EAcStatusOnlyComponentLevel Level = EAcStatusOnlyComponentLevel::Plenty;
};

/** The Components block's counts (#8700); empty while the inventory is not whole or the character carries none. */
struct ACBRIDGE_API FAcStatusOnlyComponentCounts
{
	static constexpr int32 MaxTapers = 2;
	static constexpr int32 MaxScarabs = 10;

	/** Colored tapers summed, then Prismatic tapers. */
	TArray<FAcStatusOnlyComponentCount> Tapers;
	/** One per scarab tier carried, Lead first, as the spell levels climb. */
	TArray<FAcStatusOnlyComponentCount> Scarabs;

	bool IsEmpty() const { return Tapers.IsEmpty() && Scarabs.IsEmpty(); }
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

	/** Burden (#8884): the Inventory model's carried weight and capacity; capacity 0 while unknown. */
	bool bBurdenValid = false;
	int32 BurdenCurrent = 0;
	int32 BurdenCapacity = 0;

	bool bVramValid = false;
	float VramUsedMb = 0.0f;
	float VramBudgetMb = 0.0f;
	bool bRendererHibernated = false;

	FAcStatusOnlyComponentCounts Components;

	TArray<FAcStatusOnlyChatEntry> RecentChat;

	static float ComputeVitalFraction(int32 Current, int32 Max);
	static FText FormatVitalValue(bool bValid, int32 Current, int32 Max);
	static FText FormatStance(EAcInputCombatModes Mode);

	FText FormatCharacterName() const;
	FText FormatTarget() const;
	FText FormatLocation() const;
	FText FormatLink() const;
	FText FormatVram() const;
	/** "6,120 / 6,000 (102%)", or "Unavailable"; the percent is the Inventory burden meter's. */
	FText FormatBurden() const;
	/** Text below a full load, Warning past it (slowed), Negative at twice it; muted while unknown. */
	FLinearColor GetBurdenColor() const;
	FText FormatRendererPhase() const;
};

/**
 * Compact dark ADR 0046 Slate panel shown over the disabled 3D viewport while Status-only hibernation
 * is active (#8437). Displays live vitals, target, combat stance, coordinates, link status, VRAM usage,
 * and recent chat/VTank lines with zero per-tick widget allocation.
 */
class ACBRIDGE_API SAcStatusOnlyPanel final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAcStatusOnlyPanel)
		: _Compact(false)
	{}
		SLATE_ARGUMENT(bool, Compact)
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
	FText GetBurdenText() const;
	FLinearColor GetBurdenTextColor() const;
	bool IsComponentsBlockShown() const;
	/** The shown chip's "label count" text (empty when that chip is not shown), and its count's colour. */
	FText GetComponentChipText(bool bScarab, int32 Index) const;
	FLinearColor GetComponentChipCountColor(bool bScarab, int32 Index) const;

private:
	struct FComponentChip
	{
		TSharedPtr<SWidget> Root;
		TSharedPtr<STextBlock> Label;
		TSharedPtr<STextBlock> Count;
	};

	TSharedRef<SWidget> BuildComponentsBlock();
	static void BindComponentChips(TArray<FComponentChip>& Chips, const TArray<FAcStatusOnlyComponentCount>& Counts);
	static FLinearColor ComponentLevelColor(EAcStatusOnlyComponentLevel Level);
	void ApplyComponentChipStyle(const FSlateFontInfo& LabelFont, const FSlateFontInfo& CountFont);

	void AddVitalRow(SGridPanel& Grid, int32 Row, const FText& Label, TSharedPtr<STextBlock>& OutLabel,
		TSharedPtr<SProgressBar>& OutBar, FProgressBarStyle& InOutStyle, TSharedPtr<STextBlock>& OutValue);
	void AddDetailRow(SGridPanel& Grid, int32 Row, const FText& Label, TSharedPtr<STextBlock>& OutLabel,
		TSharedPtr<STextBlock>& OutValue);

	FAcStatusOnlyPanelSnapshot LastSnapshot;
	FDelegateHandle PresentationRefreshHandle;
	bool bCompact = false;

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
	TSharedPtr<STextBlock> BurdenLabelText;
	TSharedPtr<STextBlock> BurdenValueText;
	TSharedPtr<STextBlock> LocationLabelText;
	TSharedPtr<STextBlock> LocationValueText;
	TSharedPtr<STextBlock> LinkLabelText;
	TSharedPtr<STextBlock> LinkValueText;
	TSharedPtr<STextBlock> VramLabelText;
	TSharedPtr<STextBlock> VramValueText;

	TSharedPtr<SBorder> ComponentsBoxBorder;
	TSharedPtr<STextBlock> ComponentsHeadingText;
	TSharedPtr<STextBlock> TapersLabelText;
	TSharedPtr<STextBlock> ScarabsLabelText;
	TSharedPtr<SWidget> TapersChipRow;
	TSharedPtr<SWidget> ScarabsChipRow;
	TArray<FComponentChip> TaperChips;
	TArray<FComponentChip> ScarabChips;

	TSharedPtr<STextBlock> ActivityHeadingText;
	TSharedPtr<STextBlock> ActivityEmptyText;
	TArray<TSharedPtr<STextBlock>> ActivityLineTexts;
	TSharedPtr<SButton> RestoreButton;
	TSharedPtr<STextBlock> RestoreButtonLabel;
};
