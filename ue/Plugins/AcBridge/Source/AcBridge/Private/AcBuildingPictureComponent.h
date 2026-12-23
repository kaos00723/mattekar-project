#pragma once

#include "Components/ActorComponent.h"
#include "Util/AcPresentationAssetLoad.h"
#include "AcBuildingPictureComponent.generated.h"

class UMeshComponent;
struct FAcBuildingPicture;

/** Hangs a fitted model over a picture that a building's own wall is painted with, once the model is loaded. */
UCLASS()
class UAcBuildingPictureComponent final : public UActorComponent
{
	GENERATED_BODY()
public:
	UAcBuildingPictureComponent();
	static void Attach(UMeshComponent& Source, uint32 ModelId);

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void OnComponentDestroyed(bool bDestroyingHierarchy) override;

private:
	friend class FAcBuildingPictureTest;
	/** False, with the building untouched, when a slot, the model or the wall's material is missing. */
	bool Hang();
	FAcPresentationAssetLoad Load;
	const FAcBuildingPicture* Picture = nullptr;
	UPROPERTY(Transient)
	TObjectPtr<UMeshComponent> Building = nullptr;
};
