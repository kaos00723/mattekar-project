#pragma once

#include "Containers/Array.h"
#include "UObject/SoftObjectPath.h"

/**
 * Fixed seasonal assets. Winter preloads its set before Winter stands (#8076). Each consumer loads its own
 * from these paths; UAcSeasonDomain preloads them all asynchronously while seasons can be shown, so the first
 * Winter-on finds them resident instead of flushing five synchronous loads in one frame.
 */
namespace AcSeasonAssets
{
	inline const TCHAR* const AppleBlossomMesh =
		TEXT("/Game/Mattekar/Rendition/Biome/P2/Spring/SM_AppleBlossom.SM_AppleBlossom");
	inline const TCHAR* const WinterBreathMaterial =
		TEXT("/Game/Mattekar/RuntimeContent/Effects/Winter/M_AcWinterBreath.M_AcWinterBreath");
	inline const TCHAR* const WinterBreathPuffMesh = TEXT("/Engine/BasicShapes/Sphere.Sphere");
	inline const TCHAR* const WeatherCollection = TEXT("/Game/Mattekar/RuntimeContent/MPC_AcWeather.MPC_AcWeather");
	inline const TCHAR* const WinterDriftMaterial =
		TEXT("/Game/Mattekar/RuntimeContent/Seasons/M_WinterDrift.M_WinterDrift");
	inline const TCHAR* const WinterRoofSnowMaterial =
		TEXT("/Game/Mattekar/RuntimeContent/Seasons/M_WinterRoofSnow.M_WinterRoofSnow");
	inline const TCHAR* const WinterWindowGlowMaterial =
		TEXT("/Game/Mattekar/RuntimeContent/M_WinterWindowGlow.M_WinterWindowGlow");
	inline const TCHAR* const WinterScreenGlowMaterial =
		TEXT("/Game/Mattekar/RuntimeContent/M_WinterScreenGlow.M_WinterScreenGlow");
	inline const TCHAR* const WinterGradeMaterial = TEXT("/Game/Mattekar/Rendition/Sky/M_AcWinterGrade.M_AcWinterGrade");

	inline TArray<FSoftObjectPath> WinterPreloadPaths()
	{
		return {
			FSoftObjectPath(WinterBreathMaterial), FSoftObjectPath(WinterBreathPuffMesh),
			FSoftObjectPath(WeatherCollection), FSoftObjectPath(WinterDriftMaterial),
			FSoftObjectPath(WinterRoofSnowMaterial), FSoftObjectPath(WinterWindowGlowMaterial),
			FSoftObjectPath(WinterScreenGlowMaterial), FSoftObjectPath(WinterGradeMaterial),
		};
	}
}
