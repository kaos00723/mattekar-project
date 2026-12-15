#pragma once

#include "Components/ActorComponent.h"
#include "Util/AcPresentationAssetLoad.h"
#include "AcHoltburgDoorComponent.generated.h"

class USkeletalMesh;
class USkeletalMeshComponent;
class UStaticMeshComponent;

/** Authored oak leaves and fittings follow the common and arched doors' native sockets. */
UCLASS()
class UAcHoltburgDoorComponent final : public UActorComponent
{
	GENERATED_BODY()
public:
	UAcHoltburgDoorComponent();
	/** Single oak doors (0x020019FF, 0x0200027C, 0x02000311) and the common double door (0x0200024F), wherever they stand. */
	static bool Supports(uint32 SetupId);
	static void AttachIfSupported(AActor& Actor, uint32 SetupId);

private:
	friend class FAcHoltburgDoorTest;

	enum class EVariant : uint8
	{
		SingleThreePart,
		SingleHingedRight,
		SingleHingedLeft,
		Double,
	};

	void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	void OnComponentDestroyed(bool bDestroyingHierarchy) override;
	bool IsSinglePartHinged() const;
	FTransform PieceRelativeTransform(int32 Index) const;
	void RequestPieces();
	void CreatePieces();
	bool HideLeafSections();
	void RestoreSections();

	FAcPresentationAssetLoad PresentationLoad;
	TArray<FSoftObjectPath> MeshPaths;
	UPROPERTY(Transient) TObjectPtr<USkeletalMeshComponent> Source = nullptr;
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> Pieces;
	TWeakObjectPtr<USkeletalMesh> AppliedRig;
	TArray<int32> HiddenSlots;
	EVariant Variant = EVariant::SingleThreePart;
	bool bLoadConsumed = false;
};
