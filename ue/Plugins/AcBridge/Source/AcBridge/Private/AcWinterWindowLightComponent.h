#pragma once

#include "Components/PointLightComponent.h"
#include "AcWinterWindowLightComponent.generated.h"

class AActor;
class UWorld;
class UStaticMeshComponent;
class UMaterialInterface;
struct FAcEnvCell;

/**
 * The hearth behind an outdoor opening (ADR 0062 section 7). The room shell borrows channel 2 while
 * lit so the light cannot wash over channel-0 snow. Only low, vertical windows get a glass overlay.
 */
UCLASS()
class UAcWinterWindowLightComponent final : public UPointLightComponent
{
	GENERATED_BODY()

public:
	UAcWinterWindowLightComponent();

	static void AttachCell(uint32 FullCellId, const FAcEnvCell& Cell, AActor& Shell);
	/** Lights every window lamp in World at Weight (0..1); 0 hides them all. Returns how many are lit. */
	static int32 ApplyWeight(const UWorld& World, float Weight, UMaterialInterface* Glass);
	/** The window lamps registered in World. */
	static int32 CountInWorld(const UWorld& World);

	//~ UActorComponent
	void OnRegister() override;
	void OnUnregister() override;

private:
	void ApplyWeight(float Weight, UMaterialInterface* Glass);
	void SetLit(bool bLit, UMaterialInterface* Glass);
	TArray<TWeakObjectPtr<UPrimitiveComponent>> Receivers;
	TArray<TWeakObjectPtr<UStaticMeshComponent>> Windows;
	TArray<FTransform> Openings;

	/** This room's share of the lamp (AcWinterWindows::RoomShare). */
	float RoomShare = 0.0f;
};
