#pragma once

#include "AcDriftGround.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Math/Vector2D.h"

struct FProcMeshSection;

// A patch is one 24 m terrain cell, in AC east/north centimetres. The worker
// needs only this snapshot, never a live placement or a terrain cache pointer.
namespace AcWinterDriftMesh
{
	inline constexpr int32 Side = 60;
	inline constexpr int32 ControlSide = FAcDriftGround::ControlSide;
	inline constexpr float CellCm = FAcDriftGround::CellCm;

	struct FBank
	{
		FVector2f Start{ForceInit};
		FVector2f End{ForceInit};
		float Radius = 0.0f;
		float Depth = 0.0f;
		bool bRail = false;
		float ProtectedCrest = 0.0f;
	};

	// Ground-level or sunken building room footprint in patch-local AC east/north centimetres (#8228).
	struct FInteriorBox
	{
		FVector2f Center{ForceInit};
		FVector2f AxisX{1.0f, 0.0f};
		FVector2f AxisY{0.0f, 1.0f};
		FVector2f HalfExtent{ForceInit};
		FVector2f Min{ForceInit};
		FVector2f Max{ForceInit};
	};

	struct FPatch : FAcDriftGround
	{
		bool bRelief = false;
		// Terrain affinity times site scale and local masks. Can exceed one.
		float Load[ControlSide + 1][ControlSide + 1]{};
		// Texel-centred like the terrain's winter coverage texture, with a one-texel border.
		float RoofSdf[ControlSide + 2][ControlSide + 2]{};
		uint8 GroundType[ControlSide + 1][ControlSide + 1]{};
		TArray<FBank> Banks;
		TArray<FInteriorBox> InteriorBoxes;
		TArray<bool> Cuts;
		TArray<float> TownWear;

		void SetShelter(TConstArrayView<uint8> Coverage, int32 Resolution, int32 CellX, int32 CellY);
	};

	// #8264: control-grid border (in 1.5 m control steps) sampled around each cell so the opaque 3D
	// drift shell tapers below the ground well inside full-cover snow, never protruding across a
	// terrain-type seam (sand/grass, rock/grass, olthoi/grass, water/grass) or partial-cover marsh.
	inline constexpr int32 SeamMargin = 4;

	/**
	 * Taper factor (0..1) for sample (I, J) inside a (ControlSide + 1 + 2 * SeamMargin)^2 full-cover
	 * grid (indexed (I + SeamMargin) + (J + SeamMargin) * GridStride). Returns 1 far from any seam,
	 * ramps smoothly down over ~2.25..5.6 m from any non-full-cover sample, and is 0 within ~2.25 m.
	 */
	float SeamMarginFactor(TConstArrayView<uint8> FullCoverGrid, int32 GridStride, int32 I, int32 J);

	void Build(const FPatch& Patch, FProcMeshSection& OutMesh);
}
