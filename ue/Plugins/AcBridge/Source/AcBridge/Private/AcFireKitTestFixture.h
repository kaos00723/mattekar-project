#pragma once

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/Array.h"
#include "HAL/Platform.h"
#include "Math/Rotator.h"
#include "Math/Vector.h"

class UAcAuthoredPropComponent;
class UAcFireComponent;
class UAcFireplaceFireComponent;
class USceneComponent;
class UWorld;

// The kits and fires the fire tests place, shared by more than one of them (AcFireKitTestFixture.cpp defines
// them; the fireplace, loose, game and coal brazier fire tests use them).
struct FAcFireKitTestFixture
{
	static UAcAuthoredPropComponent* SpawnKit(UWorld& World, uint32 Identity, const FVector& Where, const FRotator& Turn);
	static UAcFireplaceFireComponent* SpawnGameFire(UWorld& World, const FVector& Where, uint32 Setup = 0x02000485);
	static TArray<UAcFireComponent*> FiresOn(const USceneComponent& StandIn);
};

#endif
