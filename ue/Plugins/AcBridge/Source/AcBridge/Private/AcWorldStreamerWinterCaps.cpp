// ============================================================================
// Winter resting snow caps (ADR 0062, #7914): each outdoor static placement's
// zero-default winter affinity, sampled once at stream-in from its terrain and
// its sky exposure at its own top, and written to its custom primitive data.
// ============================================================================

#include "AcWorldStreamer.h"
#include "AcBakedTerrainReader.h"
#include "AcBridgeSubsystem.h"
#include "AcSeasonDomain.h"
#include "AcSetupLightService.h"
#include "GameFramework/Actor.h"
#include "AcWinterRoofSnow.h"
#include "AcWinterDrifts.h"
#include "AcWorldStreamerHelpers.h"
#include "Util/AcFrameMath.h"
#include "Util/AcWinterCap.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"

// Writes the affinity of the landblock point under Mesh's centre, with its sky exposure tested at Mesh's top,
// into custom primitive data slot AcWinterCap::AffinityDataIndex. Placements call it before they register (the
// presentation owners then copy it onto their authored pieces); a shop sign, a mirrored object, calls it once
// its parts are drawn. It writes nothing -- the zero default every reader sees -- when the coverage world is
// invalid, the terrain control is missing, an expected coverage record cannot be read or the affinity is zero.
float UAcWorldStreamer::BindWinterCapAffinity(UStaticMeshComponent& Mesh, float ShoreLoad)
{
	const UStaticMesh* Asset = Mesh.GetStaticMesh();
	if (!Asset) { return 0.0f; }
	// Placements are posed before they register, so their component bounds are not built yet: take the asset's.
	FBox Box = Asset->GetBounds().GetBox().TransformBy(Mesh.GetComponentTransform());
	if (const UWorld* World = Subsystem ? Subsystem->GetWorld() : nullptr)
	{
		Box = Box.ShiftBy(FVector(World->OriginLocation));
	}
	const FVector CenterCm = Box.GetCenter();
	const double AcX = CenterCm.X / AcUtil::AcToUe;
	const double AcY = -CenterCm.Y / AcUtil::AcToUe;
	const int32 BlockX = FMath::FloorToInt32(AcX / AcUtil::AcLandblockMeters);
	const int32 BlockY = FMath::FloorToInt32(AcY / AcUtil::AcLandblockMeters);
	const int32 ControlResolution = BakedTerrain->GetControlResolution();
	if (BlockX < 0 || BlockX > 0xff || BlockY < 0 || BlockY > 0xff ||
		!BakedTerrain->IsCoverageWorldValid() || ControlResolution <= 0)
	{
		return 0.0f;
	}
	const uint32 LandblockWord = (static_cast<uint32>(BlockX) << 8) | static_cast<uint32>(BlockY);
	const FAcEnvironmentSurfaceSemanticTile* Tile = ResolveEnvironmentSurfaceSemanticTile(LandblockWord);
	if (!Tile || !Tile->bValid) { return 0.0f; }
	const float U = FMath::Clamp(static_cast<float>(AcX / AcUtil::AcLandblockMeters - BlockX), 0.0f, 1.0f - KINDA_SMALL_NUMBER);
	const float V = FMath::Clamp(static_cast<float>(AcY / AcUtil::AcLandblockMeters - BlockY), 0.0f, 1.0f - KINDA_SMALL_NUMBER);
	const int32 X = FMath::Clamp(FMath::FloorToInt(U * ControlResolution), 0, ControlResolution - 1);
	const int32 Y = FMath::Clamp(FMath::FloorToInt(V * ControlResolution), 0, ControlResolution - 1);
	const int64 Source = (static_cast<int64>(Y) * ControlResolution + X) * BakedTerrain->GetControlBytesPerTexel();
	if (!Tile->IndexPlane.IsValidIndex(Source + 1)) { return 0.0f; }
	// Copy what the tile holds before the blurred weight below, which can rehash the tile cache.
	const uint8 BaseType = Tile->IndexPlane[Source];
	const uint8 OverlayType = Tile->IndexPlane[Source + 1];
	const bool bCoverageRecord = Tile->bCoverageRecordPresent;
	uint8 Texel[4] = {0, 0, 0, 0};
	if (bCoverageRecord)
	{
		const int32 CoverageResolution = BakedTerrain->GetCoverageResolution();
		const int32 Cx = FMath::Clamp(FMath::FloorToInt(U * CoverageResolution), 0, CoverageResolution - 1);
		const int32 Cy = FMath::Clamp(FMath::FloorToInt(V * CoverageResolution), 0, CoverageResolution - 1);
		const int64 Index = (static_cast<int64>(Cy) * CoverageResolution + Cx) * 4;
		if (CoverageResolution <= 0 || !Tile->CoveragePlane.IsValidIndex(Index + 3)) { return 0.0f; }
		for (int32 Channel = 0; Channel < 4; ++Channel) { Texel[Channel] = Tile->CoveragePlane[Index + Channel]; }
	}
	// The overlay weight only: roads are a ground decision, and a roof beside a lane is still a winter roof.
	const float OverlayWeight = SampleBlurredSnowControlWeight(LandblockWord,
		U * ControlResolution - 0.5f, V * ControlResolution - 0.5f, 0);
	float Exposure = 1.0f;
	if (bCoverageRecord)
	{
		const FAcBakedTerrainReader::FAcCoverageEntry* Entry = BakedTerrain->FindCoverage(LandblockWord);
		if (!Entry) { return 0.0f; }
		Exposure = AcWinterCap::CoverageExposure(Texel, Entry->RoofBaseM, Entry->RoofRangeM, Entry->bHasHeight,
			static_cast<float>(Box.Max.Z / AcUtil::AcToUe));
	}
	const float SiteLoad = WinterPlacementLoad(AcWinterCap::TerrainAffinity(BaseType, OverlayType, OverlayWeight),
		AcX, AcY);
	// A dock continues its bank's winter out over water, but each section
	// still respects its own sky exposure and the coverage validity checks.
	const float Affinity = FMath::Min(FMath::Max(SiteLoad, ShoreLoad), 1.0f) * Exposure;
	// Zero is the default every reader already sees: only a snowy placement grows its primitive data.
	if (Affinity > 0.0f)
	{
		Mesh.SetCustomPrimitiveDataFloat(AcWinterCap::AffinityDataIndex, Affinity);
	}
	return Affinity;
}

void UAcWorldStreamer::RegisterWinterFixture(UStaticMeshComponent& Part)
{
	AActor* Owner = Part.GetOwner();
	if (!Owner || Owner->GetClass() == AActor::StaticClass() || !UAcSetupLightService::IsOutdoorPlacement(*Owner)) { return; }
	UAcBridgeSubsystem* Bridge = Owner->GetWorld()->GetSubsystem<UAcBridgeSubsystem>();
	UAcWorldStreamer* Streamer = Bridge ? Bridge->GetDomain<UAcWorldStreamer>() : nullptr;
	if (!Streamer || !Streamer->WinterRoofSnow) { return; }
	const float Affinity = Streamer->BindWinterCapAffinity(Part);
	if (Affinity > 0.0f)
	{
		Streamer->WinterRoofSnow->Register(*Owner, Affinity, GetTypeHash(Part.GetStaticMesh()->GetFName()));
		if (Streamer->WinterDrifts)
		{
			Streamer->WinterDrifts->RegisterFixture(*Owner);
		}
	}
}

void UAcWorldStreamer::FindSceneActors(uint32 LandblockWord, uint32 ModelId, TArray<AActor*>& OutActors) const
{
	OutActors.Reset();
	if (const TArray<TWeakObjectPtr<AActor>>* Actors = SceneActors.Find(LandblockWord))
	{
		for (const TWeakObjectPtr<AActor>& Weak : *Actors)
		{
			AActor* Actor = Weak.Get();
			if (Actor && AcWorldStreamerPrivate::HasSourceModel(*Actor, ModelId))
			{
				OutActors.Add(Actor);
			}
		}
	}
}

void UAcWorldStreamer::TickPlacementDressing(const FVector& PlayerLocation)
{
	TickHoltburgDetail();
	const UAcSeasonDomain* Season = Subsystem ? Subsystem->GetDomain<UAcSeasonDomain>() : nullptr;
	if (WinterDrifts)
	{
		WinterDrifts->Tick(*this, PlayerLocation, Season && Season->GetEffectiveSeason() == EAcSeason::Winter);
	}
	if (WinterRoofSnow)
	{
		WinterRoofSnow->Tick(Season ? Season->GetWinterWeight() : 0.0f, FPlatformTime::Seconds(), PlayerLocation);
	}
}
