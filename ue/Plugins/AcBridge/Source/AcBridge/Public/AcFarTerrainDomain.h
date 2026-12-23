#pragma once

#include "AcDomain.h"
#include "Math/IntPoint.h"
#include "AcFarTerrainDomain.generated.h"

class AActor;
class UAcRegionalScenerySubsystem;
class UAcSeasonDomain;
class UAcWeatherDomain;
class UAcWorldStreamer;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UProceduralMeshComponent;
class UTexture2D;

/**
 * The far terrain (#4719, #8816): ground past the streamed window, so distant land stands on the horizon instead
 * of the horizon ring. It draws full 24 m terrain meshes (respecting AC authored cell split diagonals) paired with
 * per-tile runtime-baked 24 m surface maps (normals, woodland canopy, valley cavity, albedo/roads, water/sea)
 * out to the Landscape tier's far radius (AcGroundWindow::GetFarRadius), in tiles of 8x8 landblocks rebuilt
 * only where the player's block, residency, window or far radius changed what they draw. Ground only: no
 * objects, collision, shadows or Lumen. The weather fog reaches it (the cutoff stands past it) and the horizon
 * ring stands behind it. Hidden indoors, in portal space and out of world.
 * Registered after the world streamer, whose terrain record it reads, the season domain, whose settled cover
 * colours the tiles, and the biome dressing domain, whose deferred regional ground reveals it consumes.
 */
UCLASS()
class ACBRIDGE_API UAcFarTerrainDomain final : public UAcDomain
{
	GENERATED_BODY()

public:
	virtual void Initialize(UAcBridgeSubsystem& Owner) override;
	virtual void Deinitialize() override;
	virtual void TickDomain(const FAcFrameContextV2& Ctx, float Dt) override;
	virtual void OnBridgeLost() override;
	bool IsWorldPresentationDomain() const override { return true; }

	/** Tiles holding drawn ground now. */
	int32 GetTileCount() const { return TileMeshes.Num(); }

private:
	struct FTileRenderResources
	{
		TObjectPtr<UMaterialInstanceDynamic> Material = nullptr;
		TObjectPtr<UTexture2D> NormalCanopyTex = nullptr;
		TObjectPtr<UTexture2D> AlbedoFeatureTex = nullptr;
	};

	bool EnsureRig(UWorld& World);
	/** Queue the tiles the player's block, residency, window or far radius now draw differently; drop those past the far edge. */
	void Rebuild(int32 PlayerX, int32 PlayerY, int32 WindowRadius, int32 FarRadius, const UAcRegionalScenerySubsystem* Regional);
	/** Build queued tiles, nearest first, for up to TileBuildBudgetSeconds (at least one). */
	void BuildPendingTiles(UWorld& World);
	void SetVisible(bool bVisible);
	/** Push the tone (ac.FarTerrain.*) and the fade distances (the window's and the far edge) to the tiles'
	 *  materials when they change. */
	struct FTone;
	void ApplyTone(int32 WindowRadius, int32 FarRadius);
	void ApplyToneToMaterial(UMaterialInstanceDynamic& Mid, const FTone& Tone) const;
	void ApplyForestCardVisibility(bool bShowCards);
	void DestroyTile(const FIntPoint& Key);
	void DestroyAll();

	UPROPERTY(Transient)
	TObjectPtr<UAcWorldStreamer> Streamer = nullptr;
	/** The season, whose terrain cover colours the tiles (ADR 0062); registered before this domain. */
	UPROPERTY(Transient)
	TObjectPtr<UAcSeasonDomain> Season = nullptr;
	/** Weather fog state, so far terrain avoids double-hazing with active ExponentialHeightFog. */
	UPROPERTY(Transient)
	TObjectPtr<UAcWeatherDomain> Weather = nullptr;
	/** Shared parent material asset: M_AcFarTerrain. Each tile owns a lightweight MID binding its 24 m maps. */
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> ParentMaterial = nullptr;
	/** Shared parent & dynamic material for per-tile distant forest ridge silhouette cross-cards (#8998). */
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> ForestCardsParentMaterial = nullptr;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> ForestCardsMaterial = nullptr;
	UPROPERTY(Transient)
	TObjectPtr<AActor> Rig = nullptr;
	/** One component a tile, at the tile's AC origin. Section 0 = ground, section 1 = forest cards. */
	UPROPERTY(Transient)
	TMap<FIntPoint, TObjectPtr<UProceduralMeshComponent>> TileMeshes;
	/** Tiles that currently carry a non-empty section 1 forest silhouette mesh. */
	TSet<FIntPoint> TilesWithForestCards;
	/** Per-tile MID + 65x65 24 m baked textures; kept alive via GC-visible arrays below. */
	TMap<FIntPoint, FTileRenderResources> TileResources;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UObject>> OwnedRenderObjects;
	/** What each tile was built for (its drawn blocks and the window edge beside it); equal means current. */
	TMap<FIntPoint, uint64> TileSignatures;
	/** What a tile beside the window is built from, whichever of its blocks are drawn (#9385): such a tile redraws,
	 *  in the same frame, for every block that streams in or out. Dropped when the window moves away. */
	struct FTileSources;
	TMap<FIntPoint, TSharedPtr<FTileSources>> TileSources;
	/** The streamer's terrain sources TileSources was read from. */
	uint64 TileSourcesRevision = 0;
	/** The 64-bit drawn-block mask currently present in each built tile mesh (for urgent seam-change detection). */
	TMap<FIntPoint, uint64> TileDrawnMasks;
	/** Whether each tile's static 24 m maps have already been baked (maps depend only on TileX, TileY). */
	TSet<FIntPoint> TilesWithMaps;
	/** A tile the last rebuild queued: its drawn blocks and the signature it is built for. */
	struct FPendingTile
	{
		FIntPoint Key{0, 0};
		uint64 Drawn = 0;
		uint64 Signature = 0;
		bool bUrgentSeamUpdate = false;
		bool bWindowNear = false;
	};
	/** Tiles still to build, farthest first (built from the back); urgent window-seam tiles build first. */
	TArray<FPendingTile> PendingTiles;
	static constexpr double TileBuildBudgetSeconds = 0.003;
	/** The inputs of the last rebuild; -1 = none. */
	int32 BuiltPlayerX = -1;
	int32 BuiltPlayerY = -1;
	int32 BuiltWindowRadius = -1;
	int32 BuiltFarRadius = -1;
	uint64 BuiltResidencyRevision = 0;
	uint64 BuiltGroundVisibilityRevision = 0;
	/** The material parameters last set; -1 = none. */
	struct FTone
	{
		float Albedo = -1.0f;
		float Saturation = -1.0f;
		float Haze = -1.0f;
		float HazeDesaturation = -1.0f;
		float WeatherFogStrength = -1.0f;
		float FadeStartCm = -1.0f;
		float FadeEndCm = -1.0f;
		/** The season's winter weight (ADR 0062): how far the tiles' winter cover whitens them. */
		float SeasonWinter = -1.0f;
		float SeasonSpring = -1.0f;
		float SeasonAutumn = -1.0f;
		float WaterHorizonTintScale = -1.0f;
		float ForestCardHeightScale = -1.0f;
		bool operator==(const FTone& Other) const = default;
	};
	FTone AppliedTone;
	bool bVisible = false;
	bool bForestCardsVisible = true;
	bool bRigFailed = false;
};
