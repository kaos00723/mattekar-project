#pragma once

#include "HAL/Platform.h"

class UAcBridgeSubsystem;
struct FAcFrameContextV2;

// The star envelope is applied separately by UAcSkyStars. Height follows the night's
// strength, never the season or cloud fade.
struct FAcWinterAurora
{
	float Brightness = 0.0f;
	float Height = 1.0f;

	static FAcWinterAurora Resolve(const FAcFrameContextV2& Context, const UAcBridgeSubsystem& Subsystem);
};
