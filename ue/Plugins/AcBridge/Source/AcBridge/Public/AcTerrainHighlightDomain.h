#pragma once

#include "AcDomain.h"
#include "Containers/ArrayView.h"
#include "Math/Color.h"
#include "Math/IntVector.h"
#include "Math/Vector.h"
#include "Templates/Function.h"

#include "AcTerrainHighlightDomain.generated.h"

class UAcBridgeSubsystem;
class UAcTeleportGate;
class UAcWorldStreamer;
class UProceduralMeshComponent;
class UWorld;

/**
 * #8413: Settings > Accessibility's "Highlight unclimbable slopes" and "Highlight impassable water" in Remastered: the
 * terrain around the player tinted where it is too steep to climb or water too deep to cross (AcTerrainHighlights), drawn
 * unlit and see-through over the ground (M_TerrainHighlight) and built only while one is on. The view.terrain_highlights key
 * hides and shows them for the session. Original View draws the same triangles in its own pass (VisitTriangles).
 * Display only.
 */
UCLASS()
class ACBRIDGE_API UAcTerrainHighlightDomain final : public UAcDomain
{
	GENERATED_BODY()

public:
	void Initialize(UAcBridgeSubsystem& Owner) override;
	void Deinitialize() override;
	void OnBridgeLost() override;
	void TickDomain(const FAcFrameContextV2& Context, float DeltaSeconds) override;
	bool IsWorldPresentationDomain() const override { return true; }

	/** Whether each highlight draws now: the player's setting, unless the key has hidden them this session. */
	bool ShowsSlopes() const;
	bool ShowsWater() const;

	/** Blocks drawn around the player's: a 7x7 window, past which the tint is too small to read. */
	static constexpr int32 BlockRadius = 3;

	/**
	 * Calls Visitor once per block and highlight kind drawn now, for the blocks at most MaxBlockDistance from the
	 * player's (in either axis), with the triangles' corners in UE world space (three per triangle, the world origin as
	 * of this frame's tick) and the kind's colour. Nothing while the highlights are off.
	 */
	void VisitTriangles(int32 MaxBlockDistance,
		TFunctionRef<void(TConstArrayView<FVector> Corners, const FColor& Color)> Visitor) const;

private:
	void HandleToggleKey();
	void Rebuild(UWorld& World, uint32 PlayerLandblock, bool bSlopes, bool bWater);
	void Clear();

	UPROPERTY(Transient)
	TObjectPtr<UAcBridgeSubsystem> Subsystem = nullptr;
	UPROPERTY(Transient)
	TObjectPtr<UAcWorldStreamer> Streamer = nullptr;
	UPROPERTY(Transient)
	TObjectPtr<UAcTeleportGate> TeleportGate = nullptr;
	UPROPERTY(Transient)
	TObjectPtr<UProceduralMeshComponent> Mesh = nullptr;

	bool bHiddenByKey = false;
	/** What the drawn mesh was built for; a change in any rebuilds it. */
	bool bDrawn = false;
	bool bDrawnSlopes = false;
	bool bDrawnWater = false;
	uint32 DrawnLandblock = 0;
	uint64 DrawnResidency = 0;
	FIntVector DrawnOrigin = FIntVector::ZeroValue;
	/** One block's drawn triangles per kind, in UE world space, for Original View. */
	struct FDrawnBlock
	{
		int32 Distance = 0;
		TArray<FVector> SlopeCorners;
		TArray<FVector> WaterCorners;
	};
	TArray<FDrawnBlock> DrawnBlocks;
};
