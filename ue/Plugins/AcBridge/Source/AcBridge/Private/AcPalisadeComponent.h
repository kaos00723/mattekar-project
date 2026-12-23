#pragma once

#include "Components/ActorComponent.h"
#include "Util/AcPresentationAssetLoad.h"
#include "AcPalisadeComponent.generated.h"

class UMeshComponent;

/** Draws the log palisade kit, its painted hides and the gate's carving in place of a camp's palisade wall. */
UCLASS()
class UAcPalisadeComponent final : public UActorComponent
{
	GENERATED_BODY()
public:
	UAcPalisadeComponent();
	static void Attach(UMeshComponent& Source, uint32 ModelId);
	static bool IsPalisade(uint32 ModelId);

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void OnComponentDestroyed(bool bDestroyingHierarchy) override;

private:
	friend class FAcPalisadeTest;
	/** False, with the wall untouched, when any part is missing. */
	bool Raise();
	FAcPresentationAssetLoad Load;
	// The timber first, then what hangs on it.
	TArray<FSoftObjectPath> PartPaths;
	UPROPERTY(Transient)
	TObjectPtr<UMeshComponent> Wall = nullptr;
};
