#pragma once

#include "Containers/Map.h"
#include "Math/IntPoint.h"
#include "Math/Vector.h"
#include "UObject/Object.h"
#include "UObject/ObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "AcWinterDrifts.generated.h"

class AActor;
class UAcWorldStreamer;
class UMaterialInstanceDynamic;
class UStaticMeshComponent;
struct FAcWinterDriftResult;

UCLASS()
class UAcWinterDrifts final : public UObject
{
	GENERATED_BODY()

public:
	void Tick(UAcWorldStreamer& Streamer, const FVector& Viewer, bool bWinter);
	void RegisterFixture(AActor& Fixture);
	void Reset();

private:
	struct FCell
	{
		TWeakObjectPtr<AActor> Terrain;
		TWeakObjectPtr<UStaticMeshComponent> Mesh;
		int32 Triangles = 0;
		uint64 Request = 0;
	};

	void Start(UAcWorldStreamer& Streamer, FIntPoint Key, uint32 Word, AActor& Terrain);
	void Finish(FIntPoint Key, uint64 Request, FAcWinterDriftResult& Result);

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> Material = nullptr;
	TMap<FIntPoint, FCell> Cells;
	TArray<TWeakObjectPtr<AActor>> Fixtures;
	uint64 NextRequest = 1;
	int32 Triangles = 0;
	int32 InFlight = 0;
	float WearStrength = 1.0f;
	bool bTriedMaterial = false;
	bool bRelief = false;
};
