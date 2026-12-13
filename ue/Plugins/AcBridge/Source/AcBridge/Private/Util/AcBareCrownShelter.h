#pragma once
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "HAL/Platform.h"
#include "Math/UnrealMathUtility.h"
#include "Util/AcSeasonVegetation.h"

// ADR 0062 / #7962: snow under bare winter trees. The baked sky coverage (ACCV v3, datpipe Coverage.cs) records a
// placed tree's canopy as overhead shelter with no model identity, so settled snow stopped in the summer-crown
// shape under broadleaf trees whose crowns are bare in Winter. In Winter the streamer rewrites that canopy in the
// decoded plane to light shelter, found from the landblock's placed bare-crown trees: each layer's covered texels
// on a surface continuous in height from a trunk, when every texel of that surface lies inside some bare crown's
// reach and below its top. A surface that runs on past them is a joined roof and is left alone, so a roof keeps
// its shelter unless it is small, joined to a crown at crown height and wholly inside the crowns' reach. Default
// never calls this.
namespace AcBareCrownShelter
{
	/** One placed bare-crown tree, in the coverage block's AC landblock-local metres (Z absolute). */
	struct FCrown
	{
		float X = 0.0f;
		float Y = 0.0f;
		float BaseZ = 0.0f;
		float Scale = 1.0f;
	};

	/** The winter-responsive models that keep their cover in Winter: the conifers' needles and the flowering
	 *  bushes, which only lose their blooms. */
	inline bool KeepsWinterCover(uint32 ModelId)
	{
		switch (ModelId)
		{
		case 0x02000256: case 0x02000257: case 0x02000258: case 0x020002D3: case 0x02000F06:
		case 0x020002D8: case 0x020002D9: case 0x020002DA: case 0x020002DB: case 0x020003A1:
		case 0x020003EA: case 0x020003EB:
		case 0x020007A2: case 0x020007A3: case 0x020007A4:
			return true;
		default:
			return false;
		}
	}

	/** Whether ModelId's Remastered crown goes bare in Winter: every other winter-responsive model. */
	inline bool HasBareWinterCrown(uint32 ModelId)
	{
		return AcSeasonVegetation::IsWinterResponsiveScenery(ModelId) && !KeepsWinterCover(ModelId) &&
			!AcSeasonVegetation::IsGroundFlower(ModelId);
	}

	/** The SDF byte a released canopy texel keeps: smoothstep(0.35, 0.65, 114 / 255) is 0.25 shelter, a light
	 *  dusting under the branches rather than bare ground or full cover. */
	inline constexpr uint8 ReleasedSdf = 114;
	/** The tallest unscaled crown top above the trunk base, and the widest unscaled crown reach from the trunk. */
	inline constexpr float MaxHeightM = 20.0f;
	inline constexpr float MaxReachM = 9.0f;
	/** Neighbouring canopy texels differ in height by less than this; a larger step is another surface. */
	inline constexpr float ContinuityM = 2.5f;
	/** The soft SDF edge outside a released crown is clamped within this many texels, so no ring of shelter
	 *  stays where the crown used to end (the producer's SDF band is 1.5 texels). */
	inline constexpr int32 EdgeTexels = 2;

	/**
	 * Release the canopy of Crowns in an interleaved RGBA ACCV v3 plane (R/G lower SDF/height, B/A upper) of
	 * Resolution x Resolution texels over one 192 m landblock, heights decoded by RoofBaseM + byte / 255 *
	 * RoofRangeM. Returns whether any texel changed. A malformed plane is left untouched.
	 */
	inline bool Release(TArray<uint8>& Plane, int32 Resolution, float RoofBaseM, float RoofRangeM,
		TConstArrayView<FCrown> Crowns, float LandblockM = 192.0f)
	{
		if (Resolution <= 0 || Crowns.IsEmpty() || LandblockM <= 0.0f ||
			Plane.Num() != Resolution * Resolution * 4)
		{
			return false;
		}
		const float TexelM = LandblockM / static_cast<float>(Resolution);
		const int32 Texels = Resolution * Resolution;
		bool bChanged = false;
		TArray<uint8> Released;
		// 0 unvisited, else the component (index + 1) a texel was labelled into.
		TArray<int32> Component;
		TArray<int32> Stack;
		TArray<int32> Members;
		for (int32 Layer = 0; Layer < 2; ++Layer)
		{
			const int32 SdfChannel = Layer * 2;
			auto Height = [&Plane, SdfChannel, RoofBaseM, RoofRangeM](int32 Texel)
			{
				return RoofBaseM + static_cast<float>(Plane[Texel * 4 + SdfChannel + 1]) / 255.0f * RoofRangeM;
			};
			auto IsCovered = [&Plane, SdfChannel](int32 Texel) { return Plane[Texel * 4 + SdfChannel] >= 128; };
			auto CrownHigh = [](const FCrown& Crown) { return Crown.BaseZ + MaxHeightM * FMath::Max(Crown.Scale, 0.01f); };
			// A texel a bare crown can own: inside some crown's reach and no higher than that crown's top. The bake
			// keeps only surfaces at least 0.6 m above the terrain, and a texel's lowest one: under a crown that is
			// its lowest branches, so the band has no lower bound.
			auto IsCrownTexel = [&](int32 Texel)
			{
				const float CX = (static_cast<float>(Texel % Resolution) + 0.5f) * TexelM;
				const float CY = (static_cast<float>(Texel / Resolution) + 0.5f) * TexelM;
				const float Z = Height(Texel);
				for (const FCrown& Crown : Crowns)
				{
					const float Reach = MaxReachM * FMath::Max(Crown.Scale, 0.01f);
					const float DX = CX - Crown.X;
					const float DY = CY - Crown.Y;
					if (DX * DX + DY * DY <= Reach * Reach && Z <= CrownHigh(Crown))
					{
						return true;
					}
				}
				return false;
			};
			Released.Init(0, Texels);
			Component.Init(0, Texels);
			int32 Components = 0;
			bool bLayerReleased = false;
			for (const FCrown& Crown : Crowns)
			{
				const float High = CrownHigh(Crown);
				// A crown is seeded at the trunk's texel and its eight neighbours (a crown can leave a gap straight
				// over its trunk). When none is covered the coverage near the trunk is not this tree's: leave it.
				const int32 TrunkX = FMath::FloorToInt32(Crown.X / TexelM);
				const int32 TrunkY = FMath::FloorToInt32(Crown.Y / TexelM);
				for (int32 SeedY = TrunkY - 1; SeedY <= TrunkY + 1; ++SeedY)
				{
					for (int32 SeedX = TrunkX - 1; SeedX <= TrunkX + 1; ++SeedX)
					{
						if (SeedX < 0 || SeedY < 0 || SeedX >= Resolution || SeedY >= Resolution) { continue; }
						const int32 Seed = SeedY * Resolution + SeedX;
						if (Component[Seed] != 0 || !IsCovered(Seed) || Height(Seed) > High) { continue; }
						// Label the whole surface the seed is on: covered texels joined to it by continuous height.
						// It is a bare canopy, and released, only if every texel of it is one a bare crown here can
						// own. Cover that runs on past every crown's reach or above every crown's top is a roof
						// joined to it (eaves over the trunk, a porch at crown height): it keeps its baked shelter.
						const int32 Label = ++Components;
						bool bCanopy = true;
						Members.Reset();
						Stack.Reset();
						Component[Seed] = Label;
						Stack.Add(Seed);
						while (!Stack.IsEmpty())
						{
							const int32 Texel = Stack.Pop(EAllowShrinking::No);
							Members.Add(Texel);
							bCanopy = bCanopy && IsCrownTexel(Texel);
							const int32 TexelX = Texel % Resolution;
							const int32 TexelY = Texel / Resolution;
							const float Z = Height(Texel);
							const int32 Neighbours[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
							for (const int32 (&Step)[2] : Neighbours)
							{
								const int32 NextX = TexelX + Step[0];
								const int32 NextY = TexelY + Step[1];
								if (NextX < 0 || NextY < 0 || NextX >= Resolution || NextY >= Resolution) { continue; }
								const int32 Next = NextY * Resolution + NextX;
								if (Component[Next] != 0 || !IsCovered(Next) || FMath::Abs(Height(Next) - Z) >= ContinuityM)
								{
									continue;
								}
								Component[Next] = Label;
								Stack.Add(Next);
							}
						}
						if (bCanopy)
						{
							for (const int32 Texel : Members)
							{
								Released[Texel] = 1;
							}
							bLayerReleased = true;
						}
					}
				}
			}
			if (!bLayerReleased) { continue; }
			for (int32 TexelY = 0; TexelY < Resolution; ++TexelY)
			{
				for (int32 TexelX = 0; TexelX < Resolution; ++TexelX)
				{
					const int32 Texel = TexelY * Resolution + TexelX;
					uint8& Sdf = Plane[Texel * 4 + SdfChannel];
					if (Sdf <= ReleasedSdf) { continue; }
					bool bClamp = Released[Texel] != 0;
					// An uncovered texel near a released one carries the crown's soft edge: clamp it too.
					for (int32 Y = TexelY - EdgeTexels; !bClamp && Sdf < 128 && Y <= TexelY + EdgeTexels; ++Y)
					{
						for (int32 X = TexelX - EdgeTexels; X <= TexelX + EdgeTexels; ++X)
						{
							if (X >= 0 && Y >= 0 && X < Resolution && Y < Resolution && Released[Y * Resolution + X])
							{
								bClamp = true;
								break;
							}
						}
					}
					if (bClamp)
					{
						Sdf = ReleasedSdf;
						bChanged = true;
					}
				}
			}
		}
		return bChanged;
	}
}
