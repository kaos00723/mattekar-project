// ============================================================================
// Baked sky-coverage world: load and validate the ACCV v3 manifest/blob, read
// one landblock's RGBA coverage plane, and cache it as a runtime texture.
// ============================================================================

#include "AcWorldStreamer.h"
#include "AcBakedTerrainReader.h"
#include "AcWorldStreamerHelpers.h"
#include "AcBridgeSubsystem.h"
#include "AcSeasonDomain.h"
#include "Util/AcBareCrownShelter.h"

#include "Engine/Texture2D.h"

using AcWorldStreamerPrivate::MakeControlTexture;

// Baked sky coverage (ADR 0016 P6A). A complete, hash-matching manifest and ACCV v3 blob are one
// fail-closed contract. Sparse omission means known-open sky only after that whole contract validates.
void UAcWorldStreamer::LoadCoverageWorld()
{
	BakedTerrain->LoadCoverageWorld();
}

// Read one landblock's coverage RGBA plane: lower SDF/Z then upper SDF/Z.
// Uniform records expand to a constant plane; zlib records inflate the payload. Game-thread only.
bool UAcWorldStreamer::ReadCoveragePlane(uint32 Word, TArray<uint8>& Plane)
{
	return BakedTerrain->ReadCoveragePlane(Word, Plane);
}

UTexture2D* UAcWorldStreamer::ResolveCoverageTexture(uint32 Word)
{
	if (UTexture2D** Cached = CoverageTextureCache.Find(Word))
	{
		return *Cached;
	}
	TArray<uint8> Plane;
	UTexture2D* Texture = nullptr;
	if (BakedTerrain->IsCoverageWorldValid() && BakedTerrain->HasCoverageRecord(Word) &&
		ReadSeasonCoveragePlane(Word, bCoverageWinter, Plane))
	{
		Texture = MakeControlTexture(BakedTerrain->GetCoverageResolution(), Plane.GetData(), 4, /*bNearest=*/ false);
		if (Texture)
		{
			CoverageTextureRoots.Add(Texture);
		}
	}
	CoverageTextureCache.Add(Word, Texture);
	return Texture;
}

bool UAcWorldStreamer::ReadSeasonCoveragePlane(uint32 Word, bool bWinter, TArray<uint8>& Plane)
{
	if (!ReadCoveragePlane(Word, Plane))
	{
		return false;
	}
	if (!bWinter)
	{
		return true;
	}
	const FAcBakedTerrainReader::FAcCoverageEntry* Entry = BakedTerrain->FindCoverage(Word);
	if (!Entry || !Entry->bHasHeight)
	{
		return true;
	}
	// The placed statics the producer baked (LandblockInfo Objects). A bin-mode read goes to a scratch map, so
	// it never adds a block to the scene window's cache.
	const TArray<FAcScenePlacement>* Placements = nullptr;
	TMap<uint32, TArray<FAcScenePlacement>> Scratch;
	if (const FDatOutdoorBlock* Block = DatOutdoorBlocks.Find(Word))
	{
		Placements = &Block->Placements;
	}
	else if (const TArray<FAcScenePlacement>* Cached = LandblockScenePlacements.Find(Word))
	{
		Placements = Cached;
	}
	else
	{
		Placements = ResolvePlacementBlock(Word, SceneObjectsBin, Scratch);
	}
	if (!Placements)
	{
		return true;
	}
	TArray<AcBareCrownShelter::FCrown> Crowns;
	for (const FAcScenePlacement& Placement : *Placements)
	{
		if (AcBareCrownShelter::HasBareWinterCrown(Placement.ModelId))
		{
			Crowns.Add({static_cast<float>(Placement.AcPos.X), static_cast<float>(Placement.AcPos.Y),
				static_cast<float>(Placement.AcPos.Z), Placement.Scale});
		}
	}
	AcBareCrownShelter::Release(Plane, BakedTerrain->GetCoverageResolution(), Entry->RoofBaseM, Entry->RoofRangeM,
		Crowns, AcUtil::AcLandblockMeters);
	return true;
}

void UAcWorldStreamer::SyncCoverageSeason()
{
	const UAcSeasonDomain* Season = Subsystem ? Subsystem->GetDomain<UAcSeasonDomain>() : nullptr;
	const bool bWinter = Season && Season->GetEffectiveSeason() == EAcSeason::Winter;
	if (bWinter == bCoverageWinter)
	{
		return;
	}
	bCoverageWinter = bWinter;
	const int32 Resolution = BakedTerrain->GetCoverageResolution();
	TArray<uint8> Baked;
	TArray<uint8> Plane;
	for (const TPair<uint32, UTexture2D*>& Pair : CoverageTextureCache)
	{
		UTexture2D* Texture = Pair.Value;
		if (!Texture || Resolution <= 0 || !ReadCoveragePlane(Pair.Key, Baked) ||
			!ReadSeasonCoveragePlane(Pair.Key, true, Plane) || Plane == Baked)
		{
			continue; // no bare crown here: the texture already holds both seasons' plane
		}
		const TArray<uint8>& Upload = bWinter ? Plane : Baked;
		uint8* Data = new uint8[Upload.Num()];
		FMemory::Memcpy(Data, Upload.GetData(), Upload.Num());
		FUpdateTextureRegion2D* Region = new FUpdateTextureRegion2D(0, 0, 0, 0, Resolution, Resolution);
		Texture->UpdateTextureRegions(0, 1, Region, static_cast<uint32>(Resolution * 4), 4, Data,
			[](uint8* SourceData, const FUpdateTextureRegion2D* Regions)
			{
				delete[] SourceData;
				delete Regions;
			});
	}
}

bool UAcWorldStreamer::IsCoverageWorldValid() const
{
	return BakedTerrain->IsCoverageWorldValid();
}
