#pragma once

#include "Components/ActorComponent.h"
#include "Util/AcPresentationAssetLoad.h"
#include "AcStretchedHideComponent.generated.h"

class UMeshComponent;
class UPrimitiveComponent;

/** Holds the fitted hide and the slot mask until both are ready for the placement owner. */
UCLASS()
class UAcStretchedHideComponent final : public UActorComponent
{
	GENERATED_BODY()
public:
	UAcStretchedHideComponent();
	static void Attach(UMeshComponent& Source, uint32 ModelId);
	static bool IsHideSection(const UPrimitiveComponent& Source, int32 SectionIndex);

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void OnComponentDestroyed(bool bDestroyingHierarchy) override;

private:
	FAcPresentationAssetLoad Load;
	FSoftObjectPath HidePath;
	UPROPERTY(Transient)
	TObjectPtr<UMeshComponent> Assembly = nullptr;
};
