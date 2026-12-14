#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "UObject/SoftObjectPath.h"

/**
 * Fixed seasonal assets. Winter preloads its set before Winter stands (#8076). Each consumer loads its own
 * from these paths; UAcSeasonDomain preloads them all asynchronously while seasons can be shown, so the first
 * Winter-on finds them resident instead of flushing five synchronous loads in one frame.
 */
namespace AcSeasonAssets
{
	inline const TCHAR* const AutumnLeaves =
		TEXT("/Game/Mattekar/RuntimeContent/Seasons/M_AutumnLeaves.M_AutumnLeaves");
	inline const TCHAR* const AppleBlossomMesh =
		TEXT("/Game/Mattekar/Rendition/Biome/P2/Spring/SM_AppleBlossom.SM_AppleBlossom");
	inline const TCHAR* const WinterBreathMaterial =
		TEXT("/Game/Mattekar/RuntimeContent/Effects/Winter/M_AcWinterBreath.M_AcWinterBreath");
	inline const TCHAR* const WinterBreathPuffMesh = TEXT("/Engine/BasicShapes/Sphere.Sphere");
	inline const TCHAR* const WeatherCollection = TEXT("/Game/Mattekar/RuntimeContent/MPC_AcWeather.MPC_AcWeather");
	inline const TCHAR* const WinterDriftMaterial =
		TEXT("/Game/Mattekar/RuntimeContent/Seasons/M_WinterDrift.M_WinterDrift");
	inline const TCHAR* const WinterFootprintsMaterial =
		TEXT("/Game/Mattekar/RuntimeContent/Seasons/M_WinterFootprints.M_WinterFootprints");
	// Built by ue/Tools/winter_melt_ring_material.py (#8207).
	inline const TCHAR* const WinterMeltRingMaterial =
		TEXT("/Game/Mattekar/RuntimeContent/Seasons/M_WinterMeltRing.M_WinterMeltRing");
	inline const TCHAR* const WinterRoofSnowMaterial =
		TEXT("/Game/Mattekar/RuntimeContent/Seasons/M_WinterRoofSnow.M_WinterRoofSnow");
	inline const TCHAR* const WinterSpindriftSystem =
		TEXT("/Game/Mattekar/Weather/NS_AcSpindrift.NS_AcSpindrift");
	inline const TCHAR* const WinterWindowGlowMaterial =
		TEXT("/Game/Mattekar/RuntimeContent/M_WinterWindowGlow.M_WinterWindowGlow");
	inline const TCHAR* const WinterScreenGlowMaterial =
		TEXT("/Game/Mattekar/RuntimeContent/M_WinterScreenGlow.M_WinterScreenGlow");
	inline const TCHAR* const WinterGradeMaterial = TEXT("/Game/Mattekar/Rendition/Sky/M_AcWinterGrade.M_AcWinterGrade");

	// Shared wood LODs built by build_winter_trees.py. Only broadleaf families with connected bare wood
	// swap here; the wetland trees keep their snow-dusted canopies instead (#8230). No synchronous loads
	// from streaming or the wind tick, including on a cold Winter login.
	inline const TMap<FName, FSoftObjectPath>& BareTrees()
	{
		static const TMap<FName, FSoftObjectPath> Trees = []
		{
			TMap<FName, FSoftObjectPath> Result;
			const TCHAR* Names[] = {
				TEXT("academy-upright-broadleaf-tree"),
				TEXT("temperate-autumn-birch"),
				TEXT("temperate-columnar-broadleaf-tree"),
				TEXT("temperate-forked-weeping-tree"),
				TEXT("temperate-green-birch"),
				TEXT("temperate-open-broadleaf-tree"),
				TEXT("temperate-round-broadleaf-tree"),
				TEXT("temperate-small-twin-broadleaf"),
				TEXT("temperate-twin-trunk-broadleaf"),
				TEXT("temperate-wide-broadleaf-tree"),
				TEXT("temperate-wind-broadleaf"),
				TEXT("temperate-woodland-broadleaf-tree"),
				TEXT("yaraq-apple-tree"),
			};
			for (const TCHAR* Name : Names)
			{
				Result.Add(FName(Name), FSoftObjectPath(FString::Printf(
					TEXT("/Game/Mattekar/Rendition/WorldArt/WinterTrees/SM_Bare_%s.SM_Bare_%s"), Name, Name)));
			}
			return Result;
		}();
		return Trees;
	}

	inline TArray<FSoftObjectPath> WinterPreloadPaths()
	{
		TArray<FSoftObjectPath> Paths = {
			FSoftObjectPath(WinterBreathMaterial), FSoftObjectPath(WinterBreathPuffMesh),
			FSoftObjectPath(WeatherCollection), FSoftObjectPath(WinterDriftMaterial),
			FSoftObjectPath(WinterFootprintsMaterial), FSoftObjectPath(WinterMeltRingMaterial),
			FSoftObjectPath(WinterRoofSnowMaterial), FSoftObjectPath(WinterWindowGlowMaterial),
			FSoftObjectPath(WinterSpindriftSystem),
			FSoftObjectPath(WinterScreenGlowMaterial), FSoftObjectPath(WinterGradeMaterial),
		};
		for (const TPair<FName, FSoftObjectPath>& Pair : BareTrees())
		{
			Paths.Add(Pair.Value);
		}
		return Paths;
	}
}
