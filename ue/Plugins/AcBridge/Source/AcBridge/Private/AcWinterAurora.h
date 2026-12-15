#pragma once

#include "HAL/Platform.h"

class UAcBridgeSubsystem;
struct FAcFrameContextV2;

// Strength drives height and colour independently of weather and the star fade.
struct FAcWinterAurora
{
	float Brightness = 0.0f;
	float Strength = 0.0f;

	static FAcWinterAurora Resolve(const FAcFrameContextV2& Context, const UAcBridgeSubsystem& Subsystem);
};
