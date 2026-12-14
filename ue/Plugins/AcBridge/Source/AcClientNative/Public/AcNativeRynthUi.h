#pragma once

#include "Containers/Array.h"
#include "HAL/UnrealMemory.h"
#include "HAL/Platform.h"
#include "Templates/SharedPointer.h"

#include "AcCore/AcRynthLink.h"

using FAcRynthUiFrameRef = TSharedPtr<const AcCore::RynthLink::FUiFrame, ESPMode::ThreadSafe>;
// Rynth's shapes in the world (RynthLink's "draw3d"): the last DRAW3D, shared with the game thread.
using FAcRynthShapesRef = TSharedPtr<const AcCore::RynthLink::FDraw3D, ESPMode::ThreadSafe>;

/** Rynth's panels (RynthLink's "ui"; re/wire/native-rynthlink.md "Panels") as the game thread takes them. */
struct FAcNativeRynthUi
{
	// Changes when the connection to Rynth does: every texture taken before belongs to the last connection.
	uint32 Generation = 0;
	// Texture sets and deletes since the last take, in the order Rynth sent them.
	TArray<AcCore::RynthLink::FUiTexture> Textures;
	// The latest frame; null before the first one of this connection.
	FAcRynthUiFrameRef Frame;
};

/** CAMERA: the view-projection Rynth projects its labels with (re/wire/native-rynthlink.md "Shapes in the world"). */
struct FAcNativeRynthCamera
{
	// 0xXXYY0000, the landblock whose frame the matrix takes points in.
	uint32 Landblock = 0;
	// Row vectors, row by row: clip = [x y z 1] x M, clip depth 0 to w.
	float ViewProjection[16] = {};
	float Width = 0.0f;
	float Height = 0.0f;

	bool operator==(const FAcNativeRynthCamera& Other) const
	{
		return Landblock == Other.Landblock && Width == Other.Width && Height == Other.Height
			&& FMemory::Memcmp(ViewProjection, Other.ViewProjection, sizeof(ViewProjection)) == 0;
	}
};

/** UI_VIEW: the area Rynth's windows cover, in pixels, the DPI scale (1 = 96 dpi) and whether they show. */
struct FAcNativeRynthUiView
{
	float Width = 0.0f;
	float Height = 0.0f;
	float Scale = 1.0f;
	bool bVisible = false;

	bool operator==(const FAcNativeRynthUiView& Other) const
	{
		return Width == Other.Width && Height == Other.Height && Scale == Other.Scale && bVisible == Other.bVisible;
	}
};
