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

	struct FPatch : FAcDriftGround
	{
		bool bRelief = false;
		// Terrain affinity times site scale and local masks. Can exceed one.
		float Load[ControlSide + 1][ControlSide + 1]{};
		// Texel-centred like the terrain's winter coverage texture, with a one-texel border.
		float RoofSdf[ControlSide + 2][ControlSide + 2]{};
		uint8 GroundType[ControlSide + 1][ControlSide + 1]{};
		TArray<FBank> Banks;
		TArray<bool> Cuts;
		TArray<float> TownWear;

		void SetShelter(TConstArrayView<uint8> Coverage, int32 Resolution, int32 CellX, int32 CellY);
	};

	void Build(const FPatch& Patch, FProcMeshSection& OutMesh);
}
