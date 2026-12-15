#pragma once

#include "AcSeasonCover.ush"
#include "Containers/Array.h"
#include "HAL/UnrealMemory.h"
#include "Math/UnrealMathUtility.h"

class UTexture2D;

// Copy the center, an edge, or a corner of a control plane into its padded texture.
// Missing neighbours repeat the center's nearest edge, including every texel of a wide gutter.
static void CopyTerrainControlSection(TArray<uint8>& Destination, const TArray<uint8>& Source,
	int32 Resolution, int32 BytesPerTexel, int32 Padding, int32 NeighborX, int32 NeighborY,
	bool bHaveNeighbor)
{
	const int32 Size = Resolution + 2 * Padding;
	const int32 BeginX = NeighborX < 0 ? 0 : (NeighborX > 0 ? Padding + Resolution : Padding);
	const int32 BeginY = NeighborY < 0 ? 0 : (NeighborY > 0 ? Padding + Resolution : Padding);
	const int32 Width = NeighborX == 0 ? Resolution : Padding;
	const int32 Height = NeighborY == 0 ? Resolution : Padding;
	for (int32 Y = BeginY; Y < BeginY + Height; ++Y)
	{
		for (int32 X = BeginX; X < BeginX + Width; ++X)
		{
			const int32 SourceX = FMath::Clamp(X - Padding -
				(bHaveNeighbor ? NeighborX * Resolution : 0), 0, Resolution - 1);
			const int32 SourceY = FMath::Clamp(Y - Padding -
				(bHaveNeighbor ? NeighborY * Resolution : 0), 0, Resolution - 1);
			FMemory::Memcpy(Destination.GetData() + (static_cast<int64>(Y) * Size + X) * BytesPerTexel,
				Source.GetData() + (static_cast<int64>(SourceY) * Resolution + SourceX) * BytesPerTexel,
				BytesPerTexel);
		}
	}
}

// Pack a 4-channel ControlWt plane (PF_R8G8B8A8) from the padded ControlIdx and ControlWt planes
// (both v2/v3 2-byte and legacy v1 4-byte formats) so AcSeasonBlurredWinterAffinity can evaluate
// hardware-bilinear Winter terrain affinity without 40 manual Texture2D.Load calls per pixel:
//   R = OverWeight (unchanged)
//   G = RoadCov    (unchanged)
//   B = per-texel Winter terrain affinity AcSeasonTypeAffinity(BaseType, OverType, OverWeight)
//   A = 255 where B varies within +/-3 texels (seam band needing world-space warp + 5-tap ring),
//       0 where B is constant across [x-3..x+3] x [y-3..y+3] (covering +/-1.35 warp + +/-1.42 ring).
static void BuildControlWeightRgbaPlane(const TArray<uint8>& PaddedIdx, const TArray<uint8>& PaddedWt,
	int32 Size, int32 BytesPerTexel, TArray<uint8>& OutRgba)
{
	if (Size <= 0 || (BytesPerTexel != 2 && BytesPerTexel != 4))
	{
		OutRgba.Reset();
		return;
	}
	const int64 TexelCount = static_cast<int64>(Size) * Size;
	OutRgba.SetNumZeroed(TexelCount * 4);
	if (PaddedIdx.Num() < TexelCount * BytesPerTexel || PaddedWt.Num() < TexelCount * BytesPerTexel)
	{
		return;
	}

	TArray<uint8> RawAffinity;
	RawAffinity.SetNumUninitialized(TexelCount);
	uint8 RawMin = 255;
	uint8 RawMax = 0;
	for (int64 Index = 0; Index < TexelCount; ++Index)
	{
		const int64 SrcOffset = Index * BytesPerTexel;
		const uint8 BaseType = PaddedIdx[SrcOffset];
		const uint8 OverType = PaddedIdx[SrcOffset + 1];
		const uint8 OverWeight = PaddedWt[SrcOffset];
		const uint8 RoadCov = PaddedWt[SrcOffset + 1];
		OutRgba[Index * 4] = OverWeight;
		OutRgba[Index * 4 + 1] = RoadCov;
		const float Affinity = AcSeasonTypeAffinity(
			static_cast<float>(BaseType), static_cast<float>(OverType),
			static_cast<float>(OverWeight) * (1.0f / 255.0f));
		const uint8 Quantized = static_cast<uint8>(
			FMath::Clamp(FMath::RoundToInt(FMath::Clamp(Affinity, 0.0f, 1.0f) * 255.0f), 0, 255));
		RawAffinity[Index] = Quantized;
		OutRgba[Index * 4 + 2] = Quantized;
		RawMin = FMath::Min(RawMin, Quantized);
		RawMax = FMath::Max(RawMax, Quantized);
	}

	if (RawMin == RawMax)
	{
		for (int64 Index = 0; Index < TexelCount; ++Index)
		{
			OutRgba[Index * 4 + 3] = 0;
		}
		return;
	}

	// Separable +/-3-texel min/max filter: when all four corners of a pixel's unwarped bilinear cell
	// have A == 0, B is strictly constant across [x-3..x+4] x [y-3..y+4], which contains the entire
	// +/-1.35-texel seam warp plus +/-1.42-texel 5-tap ring footprint (max reach 2.77 texels).
	constexpr int32 SeamRadius = 3;
	const int32 MaxCoord = Size - 1;
	TArray<uint8> RowMin;
	TArray<uint8> RowMax;
	RowMin.SetNumUninitialized(TexelCount);
	RowMax.SetNumUninitialized(TexelCount);
	for (int32 Y = 0; Y < Size; ++Y)
	{
		const int64 RowOffset = static_cast<int64>(Y) * Size;
		for (int32 X = 0; X < Size; ++X)
		{
			uint8 MinVal = 255;
			uint8 MaxVal = 0;
			for (int32 Dx = -SeamRadius; Dx <= SeamRadius; ++Dx)
			{
				const uint8 Val = RawAffinity[RowOffset + FMath::Clamp(X + Dx, 0, MaxCoord)];
				MinVal = FMath::Min(MinVal, Val);
				MaxVal = FMath::Max(MaxVal, Val);
			}
			RowMin[RowOffset + X] = MinVal;
			RowMax[RowOffset + X] = MaxVal;
		}
	}
	for (int32 Y = 0; Y < Size; ++Y)
	{
		const int64 RowOffset = static_cast<int64>(Y) * Size;
		for (int32 X = 0; X < Size; ++X)
		{
			uint8 MinVal = 255;
			uint8 MaxVal = 0;
			for (int32 Dy = -SeamRadius; Dy <= SeamRadius; ++Dy)
			{
				const int64 SampleRow = static_cast<int64>(FMath::Clamp(Y + Dy, 0, MaxCoord)) * Size;
				MinVal = FMath::Min(MinVal, RowMin[SampleRow + X]);
				MaxVal = FMath::Max(MaxVal, RowMax[SampleRow + X]);
			}
			OutRgba[(RowOffset + X) * 4 + 3] = (MinVal == MaxVal) ? 0 : 255;
		}
	}
}

static void PackUniformControlWeightRgba(const uint8 Uniform[4], uint8 OutRgba[4])
{
	const float Affinity = AcSeasonTypeAffinity(
		static_cast<float>(Uniform[0]), static_cast<float>(Uniform[1]),
		static_cast<float>(Uniform[2]) * (1.0f / 255.0f));
	OutRgba[0] = Uniform[2];
	OutRgba[1] = Uniform[3];
	OutRgba[2] = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(Affinity * 255.0f), 0, 255));
	OutRgba[3] = 0;
}

template <typename MakeTextureFn>
static UTexture2D* MakePaddedControlWeightTexture(const TArray<uint8>& PaddedIdx, const TArray<uint8>& PaddedWt,
	int32 Size, int32 BytesPerTexel, MakeTextureFn&& MakeTexture)
{
	if (BytesPerTexel == 2 || BytesPerTexel == 4)
	{
		TArray<uint8> Rgba;
		BuildControlWeightRgbaPlane(PaddedIdx, PaddedWt, Size, BytesPerTexel, Rgba);
		return MakeTexture(Size, Rgba.GetData(), 4, false);
	}
	return MakeTexture(Size, PaddedWt.GetData(), BytesPerTexel, false);
}
