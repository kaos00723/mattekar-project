#include "AcWinterBreath.h"

#include "AcAssetLibrary.h"
#include "AcCore/AcBarberAppearance.h"
#include "Math/UnrealMathUtility.h"
#include "Util/AcSeasonTerrainCover.h"
#include "Util/AcSpringAridity.h"

bool AcWinterBreath::IsSnowClimateLandblock(TConstArrayView<uint8> TerrainTypes, bool bProtectedLandblock,
	TFunctionRef<EAcTerrainClimate(uint8 TerrainType)> FindAuthoredClimate)
{
	if (bProtectedLandblock || TerrainTypes.IsEmpty())
	{
		return false;
	}
	int32 Land = 0;
	int32 Snow = 0;
	for (const uint8 Type : TerrainTypes)
	{
		if (AcSpringAridity::IsWaterType(Type))
		{
			continue;
		}
		++Land;
		const EAcTerrainClimate Authored = FindAuthoredClimate(Type);
		const float Cover = Authored == EAcTerrainClimate::None ? AcSeasonTerrainCover::Winter(Type) : 0.0f;
		if (AcSeasonTerrainCover::IsSeasonalSnowClimate(Authored == EAcTerrainClimate::Snow, Cover, false))
		{
			++Snow;
		}
	}
	return Land > 0 && Snow * 2 >= Land;
}

bool AcWinterBreath::ShouldEmitBreath(bool bWinter, uint32 CellId, bool bSnowClimateLandblock)
{
	const bool bOutdoorCell = CellId != 0u && (CellId & 0xFFFFu) < 0x0100u;
	return bWinter && bOutdoorCell && bSnowClimateLandblock;
}

bool AcWinterBreath::CanBreathe(int32 CreatureType, uint32 SetupId)
{
	// AC CreatureType ids (Resources/Music/creature_types_v1.json).
	switch (CreatureType)
	{
	case 13: case 14: case 30: case 48: case 77: case 95: case 22:      // Golem, Undead, Skeleton, HollowMinion, Ghost,
	                                                                     // Apparition, Shadow
	case 19: case 20: case 47: case 59: case 99: case 96:               // Virindi, Wisp, Crystal, Simulacrum, GearKnight,
	                                                                     // Aerbax
	case 38: case 42: case 60: case 61: case 62: case 39: case 43:      // the elementals, Snowman, Rockslide
	case 1: case 7: case 9: case 33: case 35: case 85: case 92:         // Olthoi, Mite, PhyntosWasp, Chittick,
	                                                                     // OlthoiLarvae, Swarm, ParadoxOlthoi
	case 16: case 27: case 84:                                          // Reedshark, ShallowsShark, Remoran
	case 49: case 50: case 52: case 53: case 54: case 63: case 64:      // Scarecrow, Idol, Hopeslayer, Doll, Marionette,
	                                                                     // Statue, Wall
	case 66: case 68: case 76: case 91: case 93:                        // Device, DarkSarcophagus, Target, Food, Harvest
		return false;
	default:
		// The visible body is available even for remote players with no heritage or creature type.
		return !AcCore::IsUndeadPlayerSetup(SetupId);
	}
}

int32 AcWinterBreath::FindHeadPart(TConstArrayView<FVector> PartPositions)
{
	if (PartPositions.Num() < 2)
	{
		return INDEX_NONE;
	}
	double Low = TNumericLimits<double>::Max();
	double High = -TNumericLimits<double>::Max();
	FVector Centre = FVector::ZeroVector;
	for (const FVector& Position : PartPositions)
	{
		Low = FMath::Min(Low, Position.Z);
		High = FMath::Max(High, Position.Z);
		Centre += Position;
	}
	Centre /= PartPositions.Num();
	const double Size = FMath::Max(High - Low, 1.0);
	int32 Best = INDEX_NONE;
	double BestScore = -TNumericLimits<double>::Max();
	for (int32 Index = 0; Index < PartPositions.Num(); ++Index)
	{
		const FVector& Position = PartPositions[Index];
		const double Score = (Position.Z - Low) / Size + FVector::DotProduct(Position - Centre, RigForward) / Size;
		if (Score > BestScore)
		{
			BestScore = Score;
			Best = Index;
		}
	}
	return Best;
}

float AcWinterBreath::BreathPeriodSeconds(float SpeedCmPerSecond)
{
	const float Exertion = FMath::Clamp(SpeedCmPerSecond / 400.0f, 0.0f, 1.0f);
	return FMath::Lerp(3.6f, 1.5f, Exertion);
}

float AcWinterBreath::PuffOpacity(float AgeSeconds)
{
	const float Life = FMath::Clamp(AgeSeconds / PuffLifeSeconds, 0.0f, 1.0f);
	const float Swell = FMath::SmoothStep(0.0f, 0.12f, Life);
	return Swell * FMath::Pow(1.0f - Life, 1.6f);
}

float AcWinterBreath::PuffGrowth(float AgeSeconds)
{
	const float Life = FMath::Clamp(AgeSeconds / PuffLifeSeconds, 0.0f, 1.0f);
	return FMath::Lerp(0.3f, 1.0f, 1.0f - FMath::Square(1.0f - Life));
}
