#include "Util/AcSeasonVegetation.h"

#include "AcSeasonDomain.h"
#include "AcWorldStreamer.h"
#include "Components/StaticMeshComponent.h"

// #8578: a watered deciduous tree keeps the seasons of its oasis, not of the dry country around it, which the Winter
// shelter treats as protected. The landblocks that keep their own climate outright (the tropical islands, the
// desert basin, the volcanic study) still keep these trees in leaf, except the Sho apple orchards, which have
// always followed their oasis.
bool AcSeasonVegetation::IsOasisDeciduous(const UAcWorldStreamer& Streamer, uint32 Word, uint32 Model,
	const FVector& Root)
{
	if (!IsWinterBroadleaf(Model))
	{
		return false;
	}
	if (Model != ShoAppleTree && UAcSeasonDomain::IsClimateProtectedLandblock(Word))
	{
		return false;
	}
	return Streamer.IsOasisRoot(Word, Root);
}

// An oasis tree sheds its crown even where the watered grass carries only a trace of snow: the apple orchards,
// and every other bare-crown broadleaf on an oasis, such as the twin broadleaf in Uziz. Leave sand and paving at
// their sampled cover.
float AcSeasonVegetation::OasisWinterCover(const UAcWorldStreamer& Streamer, uint32 Word, uint32 Model,
	const FVector& Root, float Cover)
{
	if (Cover >= BareTreeRootCoverThreshold || !IsOasisDeciduous(Streamer, Word, Model, Root))
	{
		return Cover;
	}
	return BareTreeRootCoverThreshold;
}

// Each scenery component belongs to one landblock. Use its climate veto, not the
// snow load under a tree (which can vanish on a towpath or an orchard's paving).
// An oasis tree in a sheltered block turns as it sheds.
void AcSeasonVegetation::BindAutumnCrown(UStaticMeshComponent& Mesh, const UAcWorldStreamer& Streamer,
	uint32 LandblockWord, uint32 ModelId, bool bOasisRoot)
{
	// Select the wetland finish even in protected climates. The fork still follows normal crown admission.
	if (ModelId == OliveWeepingTree)
	{
		Mesh.SetCustomPrimitiveDataFloat(SpringPaletteIndex, 1.0f);
	}
	// Mounds and giant flowers change colour but never feed the canopy leaf-drift emitter.
	if (IsFloweringMound(ModelId) || IsGiantFlower(ModelId))
	{
		Mesh.SetCustomPrimitiveDataFloat(SpringPaletteIndex, Streamer.IsWinterClimateProtected(LandblockWord) ? 0.0f : 1.0f);
		return;
	}
	const bool bCrown = IsWinterBroadleaf(ModelId);
	if (!bCrown && !IsWaterLily(ModelId))
	{
		return;
	}
	if ((bCrown && bOasisRoot) || !Streamer.IsWinterClimateProtected(LandblockWord))
	{
		Mesh.SetCustomPrimitiveDataFloat(bCrown ? AutumnCrownIndex : WaterLilyAutumnIndex, 1.0f);
	}
}
