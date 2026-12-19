#pragma once

#include "AcDomain.h"
#include "AcRemoteArrowDomain.generated.h"

class UAcBridgeSubsystem;
class UAcRadarDomain;
class UAcRemoteArrowWidget;

/**
 * #8743: owns the Remote Arrow HUD element. It reads the radar domain's guidance (read-only) each frame, so it ticks
 * after UAcRadarDomain, and shows the element in world while the Radar's Remote Arrow option is on, whether the
 * Compass shows or not.
 */
UCLASS()
class ACBRIDGE_API UAcRemoteArrowDomain final : public UAcDomain
{
	GENERATED_BODY()

public:
	virtual void Initialize(UAcBridgeSubsystem& Owner) override;
	virtual void Deinitialize() override;
	virtual void TickDomain(const FAcFrameContextV2& Ctx, float Dt) override;
	virtual void OnBridgeLost() override;

	UAcRemoteArrowWidget* GetWidget() const { return Widget; }

	/** Show or hide Widget for this frame (in world, the option on) and hand it Radar's guidance. */
	static void Present(UAcRemoteArrowWidget& Widget, const UAcRadarDomain* Radar, bool bInWorld);

private:
	void EnsureWidget();
	void TeardownWidget();

	UPROPERTY(Transient)
	TObjectPtr<UAcBridgeSubsystem> Subsystem = nullptr;
	UPROPERTY(Transient)
	TObjectPtr<UAcRemoteArrowWidget> Widget = nullptr;
};
