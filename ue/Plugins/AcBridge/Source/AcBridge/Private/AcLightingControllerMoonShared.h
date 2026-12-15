#pragma once

#include "CoreMinimal.h"
#include "HAL/IConsoleManager.h"

// Camera-centred sky meshes cannot sort by bounds distance. Draw the sky back
// to front before ordinary world translucency (priority zero).
namespace AcSkySort
{
	constexpr int32 Stars = -5;
	constexpr int32 MoonDisc = -4;
	constexpr int32 MoonGlow = -3;
	constexpr int32 MoonAtmosphere = -2;
	constexpr int32 Aurora = -1;
}

// Moon-rig knobs defined in AcLightingControllerMoons.cpp. AcLightingController.cpp reads them
// for the moon-driven night directionals, and AcLightingControllerSun.cpp uses them for sun-disk
// retirement. Private to the lighting domain.
namespace AcLightingMoon
{
	extern TAutoConsoleVariable<int32> CVarMoonsEnable;              // ac.Moons
	extern TAutoConsoleVariable<float> CVarMoonSkyDistance;          // ac.MoonSkyDistanceCm (also the star layer's, #1832)
	extern TAutoConsoleVariable<float> CVarSunDiscNightScale;        // ac.SunDiscNightScale
	extern TAutoConsoleVariable<int32> CVarMoonLightFromMoons;       // ac.MoonLightFromMoons
	extern TAutoConsoleVariable<float> CVarMoonLightMinElevationDeg; // ac.MoonLightMinElevationDeg
	extern TAutoConsoleVariable<float> CVarMoonSecondaryScale;       // ac.MoonSecondaryScale
	extern const FLinearColor AcMoonlightColor;                      // cool moon tint (s5 tunable)
	constexpr float AcSunBaseDiscAngleDeg = 0.5357f;                 // UE default directional-light sun disk size
}
