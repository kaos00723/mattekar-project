#pragma once

#include "Components/Widget.h"

#include "AcAttackPowerMeter.generated.h"

class SAcAttackPowerMeter;

/** What the meter draws; the action bar sets it from each combat snapshot. */
struct FAcAttackPowerMeterState
{
	/** The asked-for power, 0..1: the notch under the slider's thumb. */
	float DesiredPower = 0.0f;
	/** The charge built so far, 0..1. */
	float ChargePower = 0.0f;
	bool bShowCharge = false;
	/** The Recklessness band (AcCombatBand::Low..High). */
	bool bShowBand = false;
	/** When the last release flash began (FPlatformTime::Seconds), or a negative number for none. */
	double FlashStartSeconds = -1.0;
	/** How far in from each end a value's 0 and 1 sit, so the notch lines up with the slider's thumb centre. */
	float EndInset = 0.0f;
};

/**
 * #8553: the Modern attack bar's power meter, painted under the power slider: a dark trough, the Recklessness band
 * hatched across 10%..90% while the character has it, the charge filling toward a notch at the asked-for power, a
 * short flash when the attack goes out, and quarter ticks. Colours are the theme's roles, read every paint, so a
 * contrast change needs nothing. It never takes the pointer (the slider over it does).
 */
UCLASS()
class UAcAttackPowerMeter final : public UWidget
{
	GENERATED_BODY()

public:
	/** How long the release flash lasts. */
	static constexpr double FlashSeconds = 0.35;

	void SetMeterState(const FAcAttackPowerMeterState& InState);
	const FAcAttackPowerMeterState& GetMeterState() const { return MeterState; }

	/** The release flash's strength now, 1 at its start fading to 0 (pure, for tests). */
	static float FlashAlpha(double FlashStartSeconds, double NowSeconds);

	//~ UVisual
	void ReleaseSlateResources(bool bReleaseChildren) override;

protected:
	TSharedRef<SWidget> RebuildWidget() override;

private:
	FAcAttackPowerMeterState MeterState;
	TSharedPtr<SAcAttackPowerMeter> MyMeter;
};
