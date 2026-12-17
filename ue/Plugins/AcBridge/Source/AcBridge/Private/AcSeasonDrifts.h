#pragma once

#include "AcAutumnLeafMesh.h"
#include "Containers/Map.h"
#include "Math/IntPoint.h"
#include "Math/Vector.h"
#include "UObject/Object.h"
#include "UObject/ObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "Templates/Function.h"
#include "Util/AcPresentationAssetLoad.h"
#include "AcSeasonDrifts.generated.h"

class AActor;
class UAcWorldStreamer;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UStaticMeshComponent;
enum class EAcSeason : uint8;
struct FProcMeshSection;
struct FAcDriftGround;
struct FAcSeasonDriftResult;

UCLASS()
class UAcSeasonDrifts final : public UObject
{
	GENERATED_BODY()

public:
	void Tick(UAcWorldStreamer& Streamer, const FVector& Viewer, EAcSeason Season);
	void RegisterFixture(AActor& Fixture);
	/** Invalidate Winter drift cells overlapping a newly realized EnvCell shell so interior floors stay clear (#8228). */
	void NotifyEnvCellBuilt(AActor& Shell);
	void Reset();
	float LeafScuffLevel(const FVector& Feet, float Visible) const;
	float LeafLitterLevel(const FVector& GroundUe, float RadiusCm, float Visible, float& OutTurn) const;

private:
#if WITH_DEV_AUTOMATION_TESTS
	friend class FAcTerrainTierRefreshTest;
#endif
	struct FCell
	{
		TWeakObjectPtr<AActor> Terrain;
		TWeakObjectPtr<UStaticMeshComponent> Mesh;
		int32 Triangles = 0;
		uint64 Request = 0;
		uint8 LeafSources = 0;
		bool bBudgetDeferred = false;
		/** An Autumn cell in the far tier: only its leaf beds (#8636). Set when its build starts. */
		bool bBedsOnly = false;
		TArray<AcAutumnLeafMesh::FContact> LeafContacts;
	};

	static uint8 LeafSourceMask(const UAcWorldStreamer& Streamer, FIntPoint Key);
	/** Build Key's cell, or rebuild a resident one at the other Autumn tier; its current mesh stays until Finish. */
	void Start(UAcWorldStreamer& Streamer, FIntPoint Key, uint32 Word, AActor& Terrain, bool bBedsOnly = false);
	void StartLeaves(UAcWorldStreamer& Streamer, FIntPoint Key, uint32 Word, const FVector& Origin,
		const FAcDriftGround& Ground);
	using FBuilder = TUniqueFunction<void(FProcMeshSection&, TArray<AcAutumnLeafMesh::FContact>&)>;
	void Dispatch(FIntPoint Key, FBuilder BuildSection);
	void Finish(FIntPoint Key, uint64 Request, FAcSeasonDriftResult& Result);

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> Material = nullptr;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> Leaves = nullptr;
	FAcPresentationAssetLoad LeafLoad;
	bool bAutumn = false;
	TMap<FIntPoint, FCell> Cells;
	TArray<TWeakObjectPtr<AActor>> Fixtures;
	uint64 NextRequest = 1;
	uint64 ResidencyRevision = 0;
	int32 Triangles = 0;
	int32 LastActiveBudget = 0;
	int32 InFlight = 0;
	float WearStrength = 1.0f;
	bool bBudgetFreed = false;
	bool bTriedMaterial = false;
	bool bRelief = false;
};
