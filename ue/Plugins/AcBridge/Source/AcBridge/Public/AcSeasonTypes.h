#pragma once

#include "HAL/Platform.h"

/**
 * The season the world presents (ADR 0062). Default is today's world, which the settings show as Off; later seasons
 * append, never renumber.
 */
enum class EAcSeason : uint8
{
	Default,
	Winter,
	Spring,
};
