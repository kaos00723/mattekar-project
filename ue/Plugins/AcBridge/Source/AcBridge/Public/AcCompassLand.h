#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Math/Vector.h"
#include "Math/Vector2D.h"
#include "Templates/Function.h"

/**
 * #8743: the ACUI Compass's land map (gvbz's compass.md "Map"): which of the world map's tiles it draws, and the two
 * terrain layers over them, Compass Impassable Terrain and Compass Contour Lines. Everything here is read at run time
 * from the player's own DATs (the world streamer's terrain, the ACMP pack's tiles); nothing is committed art.
 */
namespace AcCompassLand
{
	/** A landblock's width, and the world's, in AC meters. */
	inline constexpr double LandblockMeters = 192.0;
	inline constexpr int32 WorldLandblocks = 256;
	/**
	 * The map pack's tile texture: 128 texels on a side at every level but the closest (level 0, drawn twice as fine,
	 * #8839). Choosing a level only weighs the coarser levels, so the closest one's extra detail does not enter it.
	 */
	inline constexpr int32 TileTexels = 128;
	/** compass.md: the view cone, 24 degrees each side of the facing, out to 93% of the map's radius. */
	inline constexpr float ViewConeHalfDegrees = 24.0f;
	inline constexpr float ViewConeReach = 0.93f;
	/** compass.md: every fifth contour is heavier. */
	inline constexpr int32 IndexContourEvery = 5;

	/** compass.md: 5 m between height lines up to 200 m across, 10 m up to 500 m, 25 m beyond. */
	double ContourSpacingMeters(double AcrossMeters);

	/**
	 * The coarsest map tile level (0, a landblock a tile, to 8, the world) whose texels are still at least as fine
	 * as the screen at PixelsPerMeter (physical pixels per meter); 0 when nothing is fine enough.
	 */
	int32 TileLevelFor(double PixelsPerMeter);

	/** One height line's piece, block-local meters (x east, y north). */
	struct FContourSegment
	{
		FVector2f A{FVector2f::ZeroVector};
		FVector2f B{FVector2f::ZeroVector};
		bool bIndex = false;
	};

	/**
	 * The pieces of height lines at every multiple of Spacing through the triangle (corners x, y in meters, z the
	 * height in meters), appended to Out. A corner on a line counts as above it, so neighbouring triangles meet.
	 */
	void ContourTriangle(const FVector3f& A, const FVector3f& B, const FVector3f& C, double Spacing,
		TArray<FContourSegment>& Out);

	/** One landblock's layers, block-local meters (x east, y north). */
	struct FBlock
	{
		/** Every corner is water (types 16 to 20): open sea, impassable as a whole. */
		bool bWholeWater = false;
		/** The faces too steep to climb, three corners each. */
		TArray<FVector2f> SteepTriangles;
		TArray<FContourSegment> Contours;
	};

	/** A terrain vertex (0..8 east, 0..8 north) of a landblock: its height in UE centimeters and its type. */
	using FVertexSource = TFunctionRef<bool(uint32 Landblock, int32 X, int32 Y, float& OutHeightCm, uint8& OutType)>;

	/** Build one landblock's layers from its 81 vertices; false when any is unavailable. */
	bool BuildBlock(uint32 Landblock, double ContourSpacing, FVertexSource Source, FBlock& Out);

	/** Which terrain a landblock reads from (UAcWorldStreamer::GetTerrainSourceStamp): a change rebuilds the block. */
	using FStampSource = TFunctionRef<uint64(uint32 Landblock)>;

	/**
	 * The landblocks round the character the Compass draws, kept while the character moves, a block rebuilt when the
	 * terrain it reads from changes (a world DAT overlay's record installed over it), all of them when the contour
	 * spacing does. Game thread.
	 */
	class FTerrainCache
	{
	public:
		/**
		 * Bring the blocks within ReachMeters of the character (WorldMeters: absolute AC meters east and north) up to
		 * date for ContourSpacing. A built block is kept until it falls out of reach or Stamp names other terrain for it;
		 * one whose terrain is not known yet is asked again next time.
		 */
		void Update(const FVector2D& WorldMeters, double ReachMeters, double ContourSpacing,
			FVertexSource Source, FStampSource Stamp);
		void Reset();
		/** The block for a landblock word (0xXXYY), or null when its terrain is not known. */
		const FBlock* FindBlock(uint32 Landblock) const
		{
			const FEntry* Entry = Blocks.Find(Landblock);
			return Entry ? &Entry->Block : nullptr;
		}
		int32 GetBlockCount() const { return Blocks.Num(); }

	private:
		struct FEntry
		{
			FBlock Block;
			uint64 Stamp = 0;
		};
		TMap<uint32, FEntry> Blocks;
		double Spacing = -1.0;
	};

	/** What the Compass's map draws this frame (UAcRadarDomain::GetCompassLand). */
	struct FLandView
	{
		/** The land shows: a land-map theme's Compass, with the character on (or in a building on) the landscape. */
		bool bShow = false;
		/** The character, absolute AC meters east and north of the world's south-west corner. */
		FVector2D WorldMeters{FVector2D::ZeroVector};
		bool bImpassable = false;
		bool bContours = false;
		/** The terrain layers' blocks (null: none). */
		const FTerrainCache* Terrain = nullptr;
	};
}
