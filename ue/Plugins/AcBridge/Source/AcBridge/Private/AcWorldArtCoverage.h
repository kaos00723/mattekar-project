#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Math/Vector.h"
#include "Math/Vector2D.h"
#include "Templates/Function.h"

// The walk-around world art review (the world-art-review skill): find the scenery nearest the camera that still
// draws its original art, anywhere in the world, and say how to teleport there. The console command lives in the
// .cpp; these pieces are pure so they can be tested without a world.
namespace AcWorldArtCoverage
{
	enum class ESetupArt : uint8
	{
		Remastered,
		Original,
		/** Not part of the review: invisible markers, animated critters, and Setups the reviewer has ruled on. */
		Skip,
	};

	struct FSceneryRecord
	{
		uint32 SetupId = 0;
		/** Landblock-local AC metres. */
		FVector LocalPosition{FVector::ZeroVector};
	};

	struct FNearestHit
	{
		uint32 SetupId = 0;
		uint32 LandblockWord = 0;
		FVector LocalPosition{FVector::ZeroVector};
		double DistanceMeters = 0.0;
	};

	/** The nearest placement of each of the Count nearest Setups that ClassifySetup calls Original, nearest first.
	 *  OriginMeters is an AC world position (metres). Landblocks are read in rings around it, out to the whole
	 *  map, and the search stops once no farther ring can hold anything nearer. ReadBlock fills a landblock's
	 *  records and returns false when it has none. ClassifySetup is called once per Setup. */
	TArray<FNearestHit> FindNearestOriginal(const FVector2D& OriginMeters, int32 Count,
		TFunctionRef<bool(uint32 LandblockWord, TArray<FSceneryRecord>& OutRecords)> ReadBlock,
		TFunctionRef<ESetupArt(uint32 SetupId)> ClassifySetup);

	/** The admin command that puts the character on a placement: "@teleloc 0xLLLLCCCC [x y z] 1 0 0 0", a metre up. */
	FString TeleportCommand(uint32 LandblockWord, const FVector& LocalPosition);

	/** The placement's map coordinates, as the in-game map writes them ("42.4S 77.6E"). */
	FString MapCoordinates(uint32 LandblockWord, const FVector& LocalPosition);
}
