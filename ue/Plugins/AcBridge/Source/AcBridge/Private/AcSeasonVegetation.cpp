#include "Util/AcSeasonVegetation.h"

#include "AcWorldStreamer.h"
#include "Components/StaticMeshComponent.h"

// A watered apple tree sheds its crown even where the grass carries
// only a trace of snow. Leave sand and paving at their sampled cover.
float AcSeasonVegetation::OrchardWinterCover(const UAcWorldStreamer& Streamer, uint32 Word, uint32 Model,
	const FVector& Root, float Cover)
{
	if (Model == 0x02000322 && Streamer.IsOasisRoot(Word, Root))
	{
		return FMath::Max(Cover, BareTreeRootCoverThreshold);
	}
	return Cover;
}

// Each scenery component belongs to one landblock. Use its climate veto, not the
// snow load under a tree (which can vanish on a towpath or an orchard's paving).
void AcSeasonVegetation::BindAutumnCrown(UStaticMeshComponent& Mesh, const UAcWorldStreamer& Streamer,
	uint32 LandblockWord, uint32 ModelId)
{
	if ((AcSeasonVegetation::IsWinterBroadleaf(ModelId) || AcSeasonVegetation::IsDustedWetlandTree(ModelId)) &&
		!Streamer.IsWinterClimateProtected(LandblockWord))
	{
		Mesh.SetCustomPrimitiveDataFloat(AcSeasonVegetation::AutumnCrownIndex, 1.0f);
	}
}
