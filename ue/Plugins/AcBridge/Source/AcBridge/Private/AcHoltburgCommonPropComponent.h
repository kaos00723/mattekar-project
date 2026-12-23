#pragma once
#include "Components/ActorComponent.h"
#include "Util/AcPresentationAssetLoad.h"
#include "AcHoltburgCommonPropComponent.generated.h"

/** The saved common well follows its source actor, its transform and rendition lifetime. */
UCLASS()
class UAcHoltburgCommonPropComponent final : public UActorComponent
{
    GENERATED_BODY()
public:
    UAcHoltburgCommonPropComponent();
    static void AttachIfSupported(AActor& Actor, uint32 SetupId);
    void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
    void OnComponentDestroyed(bool bDestroyingHierarchy) override;
private:
	FAcPresentationAssetLoad PresentationLoad;
	bool PrepareAssets();
    UPROPERTY(Transient) TObjectPtr<class UStaticMeshComponent> Source = nullptr;
    UPROPERTY(Transient) TObjectPtr<class UStaticMeshComponent> Well = nullptr;
    bool bLoaded = false;
    bool bApplied = false;
    bool bSourceVisible = true;
    /** The hidden native well blocked the camera before the drawn well took it over. */
    bool bSourceBlockedCamera = false;
    void Restore();
};
