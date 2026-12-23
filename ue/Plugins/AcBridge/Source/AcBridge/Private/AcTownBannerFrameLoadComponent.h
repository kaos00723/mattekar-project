#pragma once

#include "Components/ActorComponent.h"
#include "Util/AcPresentationAssetLoad.h"
#include "AcTownBannerFrameLoadComponent.generated.h"

class UMeshComponent;

/** Wait for an Aluvian banner's frame, cloth, painting and native-slot mask as a unit. */
UCLASS()
class UAcTownBannerFrameLoadComponent final : public UActorComponent
{
	GENERATED_BODY()
public:
	UAcTownBannerFrameLoadComponent();
	/** True when this frame owns the banner, painting included. */
	static bool Attach(UMeshComponent& Source, uint32 SetupId);
	void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
private:
	FAcPresentationAssetLoad Load;
	UPROPERTY(Transient) TObjectPtr<UMeshComponent> Source = nullptr;
	uint32 SetupId = 0;
	float WaitedSeconds = 0.0f;
};
