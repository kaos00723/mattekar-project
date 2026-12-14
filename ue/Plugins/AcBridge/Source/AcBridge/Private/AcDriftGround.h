#pragma once

#include "Math/Vector2D.h"
#include "Util/AcTerrainMath.h"

// One terrain cell in AC east/north centimetres. Sample the actual two
// ground triangles so small detail follows the same diagonal on hills.
struct FAcDriftGround
{
	static constexpr float CellCm = 2400.0f;
	static constexpr int32 ControlSide = 16;
	FVector2f Origin{ForceInit};
	float Heights[4]{};
	bool bSplit = false;

	float Ground(float U, float V) const
	{
		return AcTerrainMath::AcTriangleInterpolate(bSplit, U, V, Heights[0], Heights[1], Heights[2], Heights[3]);
	}
};
