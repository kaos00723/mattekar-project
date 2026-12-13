#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "CoreTypes.h"
#include "UObject/Object.h"
#include "UObject/ObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "AcWinterSpindrift.h"
#include "AcWinterRoofSnow.generated.h"

class AActor;
class UMaterialInterface;
class UStaticMesh;
class UStaticMeshComponent;
struct FAcWinterRoofSnowResult;

/**
 * Winter's lying snow on streamed outdoor placements as geometry (ADR 0062, #7940), owned by the world streamer.
 * A placement whose top takes winter cover registers at stream-in. While Winter is in effect, once its dressing has
 * settled (the generated building detail and the authored kit attach over later ticks), its visible opaque triangles
 * are copied in its own space and a worker builds the slab (AcWinterRoofSnowMesh); the slab attaches under the
 * placement. Default never builds one and hides any built, so Winter Off draws exactly what it did.
 */
UCLASS()
class UAcWinterRoofSnow final : public UObject
{
	GENERATED_BODY()

public:
	/** Game thread: a streamed outdoor placement whose top takes Affinity of winter cover. */
	void Register(AActor& Placement, float Affinity, uint32 Seed, float DockDistanceM = -1.0f, bool bBridge = false);
	/** Game thread, every streamer tick. */
	void Tick(float WinterWeight, double NowSeconds, const FVector& Viewer);
	/**
	 * The slab's share of the season ease (#8097). It follows the ground's patch reveal, which starts about a
	 * third of the way in, instead of switching on with the first frame of Winter.
	 */
	static float SeasonCover(float WinterWeight) { return FMath::SmoothStep(0.3f, 0.9f, WinterWeight); }

	static constexpr const TCHAR* SlabTag = TEXT("MattekarWinterRoofSnow");

private:
	friend class UAcWinterSpindrift;
	// Only resident slabs have powder sites, keyed like Placements (at most 90).
	TMap<uint32, AcSpindrift::FRoofRun> PowderSites;
	enum class EState : uint8
	{
		Settling,
		Building,
		Built,
		Bare, // nothing on it holds snow, or it could not be read
	};
	struct FPlacement
	{
		struct FCoveredPart
		{
			TWeakObjectPtr<UStaticMeshComponent> Component;
			float Affinity = 0.0f;
		};
		void SetCoverWeight(float Weight);
		void SuppressCaps(bool bSuppress);
		void SetRoofLighting(bool bWinter);
		bool bWinterLighting = false;
		TArray<TWeakObjectPtr<UStaticMeshComponent>> SnowLitRoofs;
		float CoverWeight = 0.0f;
		TArray<FCoveredPart> CoveredParts;
		TWeakObjectPtr<AActor> Actor;
		TWeakObjectPtr<UStaticMeshComponent> Slab;
		float Affinity = 0.0f;
		uint32 Seed = 0;
		int32 Triangles = 0;
		float RangeCm = 0.0f;
		float DockDistanceM = -1.0f;
		bool bBridge = false;
		double ReadyAt = 0.0;
		EState State = EState::Settling;
	};

	void Start(uint32 Key, FPlacement& Placement);
	void Finish(uint32 Key, FAcWinterRoofSnowResult& Result);
	UMaterialInterface* ResolveMaterial();

	TMap<uint32, FPlacement> Placements;
	uint32 NextKey = 1;
	int32 InFlight = 0;
	int32 ResidentTriangles = 0;
	int32 ResidentSlabs = 0;
	bool bMaterialResolved = false;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> Material = nullptr;
};
