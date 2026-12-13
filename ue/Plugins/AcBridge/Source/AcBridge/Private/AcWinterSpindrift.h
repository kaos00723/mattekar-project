#pragma once

#include "Containers/Array.h"
#include "Math/Vector.h"
#include "Misc/Optional.h"
#include "UObject/Object.h"
#include "UObject/ObjectPtr.h"
#include "AcWinterSpindrift.generated.h"

class AActor;
class UNiagaraComponent;
class UAcWorldStreamer;
class UStaticMeshComponent;
struct FAcFrameContextV2;
struct FProcMeshSection;

namespace AcSpindrift
{
	struct FRoofRun
	{
		FVector3f Start = FVector3f::ZeroVector;
		FVector3f End = FVector3f::ZeroVector;
	};

	/** Highest continuous run in the cap, local cm. Computed on the slab worker. */
	TOptional<FRoofRun> FindRidge(const FProcMeshSection& Section);
}

/** Three reusable bursts shared between capped buildings and snow-bearing trees. */
UCLASS()
class UAcWinterSpindrift final : public UObject
{
	GENERATED_BODY()

public:
	static void TagCrown(UStaticMeshComponent& Component, uint32 ModelId);
	void Tick(UAcWorldStreamer& Streamer, const FAcFrameContextV2& Context);
	void Reset();

private:
	bool EnsurePool(UWorld& World);
	UPROPERTY(Transient)
	TObjectPtr<AActor> Rig = nullptr;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UNiagaraComponent>> Pool;
	static constexpr int32 Capacity = 3;
	uint32 Sources[Capacity] = {};
	double NextSearch = 0.0;
	double GroupStart = 0.0;
	int32 Used = 0;
};
