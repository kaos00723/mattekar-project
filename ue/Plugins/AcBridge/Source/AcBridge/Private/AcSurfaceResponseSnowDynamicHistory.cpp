// Dynamic-object (mirrored actor) snow history: per-object accumulation integrated against the
// terrain clock and published through the character presentation domain. UAcSurfaceResponseDomain
// is declared once in the public header and implemented across several translation units. Pure
// code motion split out of AcSurfaceResponseSnow.cpp -- behavior is unchanged.

#include "AcSurfaceResponseDomain.h"

#include "AcAssetLibrary.h"
#include "AcBridgeLog.h"
#include "AcBridgeSubsystem.h"
#include "AcFrameContext.h"
#include "AcObjectMirror.h"
#include "AcCharacterPresentationDomain.h"
#include "AcWeatherDomain.h"
#include "AcWeaponElementDomain.h"
#include "AcWorldStreamer.h"
#include "MattekarRenditionSubsystem.h"
#include "Util/AcFrameMath.h"
#include "Util/AcSurfaceMath.h"
#include "Util/AcWeaponMelt.h"

#include "Animation/SkeletalMeshActor.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "DrawDebugHelpers.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "ProfilingDebugging/CsvProfiler.h"

#include "AcSurfaceResponseInternal.h"

namespace
{
	constexpr int32 MaxDynamicRecords = 4096;
	constexpr float DynamicHistoryUpdateSeconds = 0.25f;
}

static TAutoConsoleVariable<float> CVarWeaponMeltCarried(TEXT("ac.Seasons.WeaponMelt.CarriedPerSecond"), 0.015f,
	TEXT("Snow on the player and their gear melts this fast per held fire weapon, m/s (#8687; full cover is 0.22 m)."));

void UAcSurfaceResponseDomain::RebaseDynamicSnowHistoryIntegrals()
{
	for (TPair<uint64, FAcDynamicSnowHistory>& Pair : DynamicSnowHistory)
	{
		Pair.Value.TotalIntegral = TerrainSnowTotalIntegral;
		Pair.Value.FallIntegral = TerrainSnowFallIntegral;
		Pair.Value.DryIntegral = TerrainSnowDryIntegral;
	}
}

void UAcSurfaceResponseDomain::UpdateDynamicSnowHistory(const FAcFrameContextV2& Ctx)
{
	if (!Mirror || !CharacterPresentation || !Streamer || !Assets) { return; }
	if (Ctx.BridgeEpoch == 0 || !Ctx.Frame)
	{
		if (DynamicBridgeEpoch != 0)
		{
			DynamicSnowHistory.Reset();
			ActiveDynamicSnowKeys.Reset();
			DynamicInactiveQueue.Reset();
			DynamicInactiveHead = 0;
			DynamicBridgeEpoch = 0;
			CharacterPresentation->ClearDynamicSurfaceSnowHistory();
		}
		return;
	}
	if (DynamicBridgeEpoch != Ctx.BridgeEpoch)
	{
		DynamicSnowHistory.Reset();
		ActiveDynamicSnowKeys.Reset();
		DynamicInactiveQueue.Reset();
		DynamicInactiveHead = 0;
		DynamicBridgeEpoch = Ctx.BridgeEpoch;
		DynamicUpdateRemainder = 0.0f;
		CharacterPresentation->ClearDynamicSurfaceSnowHistory();
	}
	DynamicUpdateRemainder += FMath::Max(Ctx.DeltaTime, 0.0f);
	if (DynamicUpdateRemainder < DynamicHistoryUpdateSeconds) { return; }
	DynamicUpdateRemainder = FMath::Fmod(DynamicUpdateRemainder, DynamicHistoryUpdateSeconds);

	const float PlayerFireHeat = WeaponElements ? WeaponElements->GetHeldFireHeat(Ctx.PlayerGuid) : 0.0f;
	TMap<uint32, const AcObject*> MirroredObjects;
	const uint32 Count = FMath::Min<uint32>(Ctx.Frame->header.object_count, AC_BRIDGE_MAX_OBJECTS);
	MirroredObjects.Reserve(FMath::Min<int32>(static_cast<int32>(Count),
		Mirror->GetMirroredActors().Num()));
	for (uint32 Index = 0; Index < Count; ++Index)
	{
		const AcObject& Obj = Ctx.Frame->objects[Index];
		if (Obj.object_id != 0 && Obj.cell_id != 0 && Mirror->FindMirroredActor(Obj.object_id))
		{
			MirroredObjects.Add(Obj.object_id, &Obj);
		}
	}
	TSet<uint64> CurrentKeys;
	CurrentKeys.Reserve(MirroredObjects.Num());
	for (const TPair<uint32, const AcObject*>& Pair : MirroredObjects)
	{
		CurrentKeys.Add(AcSurfaceMath::DynamicHistoryKey(Ctx.BridgeEpoch, Pair.Key));
	}
	for (const uint64 Key : ActiveDynamicSnowKeys)
	{
		if (CurrentKeys.Contains(Key)) { continue; }
		if (FAcDynamicSnowHistory* Record = DynamicSnowHistory.Find(Key))
		{
			Record->bActive = false;
			Record->LastSeenIntegral = TerrainSnowTotalIntegral;
			DynamicInactiveQueue.Add(Key);
		}
	}

	for (const TPair<uint32, const AcObject*>& Pair : MirroredObjects)
	{
		const AcObject& Obj = *Pair.Value;
		AActor* Actor = Mirror->FindMirroredActor(Obj.object_id);
		if (!Actor) { continue; }
		const uint32 LandblockWord = Obj.cell_id >> 16;
		const FVector LocalOrigin(Obj.origin.x, Obj.origin.y, Obj.origin.z);
		const bool bSuppressOverworld = Ctx.WorldPresentation().bSuppressOverworld;
		float SkyExposure = 0.0f;
		if (!bSuppressOverworld && !AcSurfaceMath::IsInteriorEnvCell(Obj.cell_id))
		{
			// Height-aware ACCV roof test; fails closed (sheltered) if coverage is unreadable.
			if (!Streamer->TrySampleActorSkyExposure(LandblockWord, LocalOrigin, SkyExposure))
			{
				SkyExposure = 0.0f;
			}
		}
		const bool bSheltered = AcSurfaceMath::IsDynamicActorSheltered(
			bSuppressOverworld, Obj.cell_id, SkyExposure);
		const float RawGate = bSheltered ? 0.0f : SampleSnowGate(LandblockWord, LocalOrigin);
		const float SettlementGate = AcSurfaceMath::DynamicActorSnowGate(
			bSuppressOverworld, Obj.cell_id, SkyExposure, RawGate);
		const bool bHasCoverageHeight = Streamer->HasSurfaceCoverageHeight(LandblockWord);

		const uint64 Key = AcSurfaceMath::DynamicHistoryKey(Ctx.BridgeEpoch, Obj.object_id);
		FAcDynamicSnowHistory* Record = DynamicSnowHistory.Find(Key);
		if (!Record)
		{
			while (DynamicSnowHistory.Num() >= MaxDynamicRecords &&
				DynamicInactiveHead < DynamicInactiveQueue.Num())
			{
				const uint64 Candidate = DynamicInactiveQueue[DynamicInactiveHead++];
				const FAcDynamicSnowHistory* Existing = DynamicSnowHistory.Find(Candidate);
				if (Existing && !Existing->bActive) { DynamicSnowHistory.Remove(Candidate); }
			}
			if (DynamicSnowHistory.Num() >= MaxDynamicRecords) { continue; }
			FAcDynamicSnowHistory NewRecord;
			NewRecord.DepthM = AcSurfaceMath::InitialDynamicSnowDepth(
				bSuppressOverworld, Obj.cell_id, SkyExposure, RawGate,
				SampleDrawnTerrainSnowDepth(LandblockWord, LocalOrigin));
			NewRecord.TotalIntegral = TerrainSnowTotalIntegral;
			NewRecord.FallIntegral = TerrainSnowFallIntegral;
			NewRecord.DryIntegral = TerrainSnowDryIntegral;
			NewRecord.LastSeenIntegral = TerrainSnowTotalIntegral;
			NewRecord.bActive = true;
			Record = &DynamicSnowHistory.Add(Key, NewRecord);
		}

		if (bSuppressOverworld)
		{
			// Preserve snow carried into the dungeon, but rebase the integrals so exterior
			// snowfall/melt cannot accrue while this listener-local actor is enclosed. Mode 0
			// hides the retained depth until the actor returns outdoors.
			Record->TotalIntegral = TerrainSnowTotalIntegral;
			Record->FallIntegral = TerrainSnowFallIntegral;
			Record->DryIntegral = TerrainSnowDryIntegral;
			Record->LastSeenIntegral = TerrainSnowTotalIntegral;
			Record->bActive = true;
			const float Normalized = AcSurfaceMath::Clamp01(Record->DepthM / AcSurfaceMath::DynamicSnowFullDepthM);
			constexpr uint8 IndoorCanonicalMode = 2;
			if (Record->PublishedActor.Get() != Actor ||
				Record->PublishedMode != IndoorCanonicalMode ||
				Record->bPublishedSheltered != true ||
				Record->bPublishedCoverageHeight != bHasCoverageHeight ||
				!FMath::IsNearlyEqual(Record->Published, Normalized, 1.0f / 255.0f))
			{
				if (CharacterPresentation->SetDynamicSurfaceSnowHistory(
					Obj.object_id, Normalized, IndoorCanonicalMode, true, bHasCoverageHeight))
				{
					Record->Published = Normalized;
					Record->PublishedMode = IndoorCanonicalMode;
					Record->bPublishedSheltered = true;
					Record->bPublishedCoverageHeight = bHasCoverageHeight;
					Record->PublishedActor = Actor;
				}
			}
			Record->bEstablished = true;
			continue;
		}

		const double TotalDelta = FMath::Max(0.0, TerrainSnowTotalIntegral - Record->TotalIntegral);
		const double FallDelta = FMath::Max(0.0, TerrainSnowFallIntegral - Record->FallIntegral);
		const double DryDelta = FMath::Max(0.0, TerrainSnowDryIntegral - Record->DryIntegral);
		const bool bMoving = AcSurfaceMath::IsMovingMotionState(Obj.anim_state, Obj.aux_cmds);
		const float CarriedDepthM = Record->DepthM;
		Record->DepthM = AcSurfaceMath::AdvanceDynamicSnowDepth(
			Record->DepthM, SettlementGate, bSheltered, bMoving,
			static_cast<float>(TotalDelta), static_cast<float>(FallDelta),
			static_cast<float>(DryDelta));
		// A fire weapon keeps its wielder and their gear clear of snow (#8687): what they carry melts, none builds.
		const bool bPlayersOwn = Obj.object_id == Ctx.PlayerGuid || Mirror->GetHolder(Obj.object_id) == Ctx.PlayerGuid;
		if (bPlayersOwn && PlayerFireHeat > 0.0f)
		{
			Record->DepthM = AcWeaponMelt::MeltCarriedSnow(FMath::Min(CarriedDepthM, Record->DepthM), PlayerFireHeat,
				static_cast<float>(TotalDelta), CVarWeaponMeltCarried.GetValueOnGameThread());
		}
		Record->TotalIntegral = TerrainSnowTotalIntegral;
		Record->FallIntegral = TerrainSnowFallIntegral;
		Record->DryIntegral = TerrainSnowDryIntegral;
		Record->LastSeenIntegral = TerrainSnowTotalIntegral;
		Record->bActive = true;
		const float Normalized = AcSurfaceMath::Clamp01(Record->DepthM / AcSurfaceMath::DynamicSnowFullDepthM);
		// Always publish Mode 2 once tracked so sheltered or respawned actors never fall back to
		// the global SnowCover MPC (#8432).
		constexpr uint8 Mode = 2;
		if (Record->PublishedActor.Get() != Actor ||
			Record->PublishedMode != Mode ||
			Record->bPublishedSheltered != bSheltered ||
			Record->bPublishedCoverageHeight != bHasCoverageHeight ||
			!FMath::IsNearlyEqual(Record->Published, Normalized, 1.0f / 255.0f))
		{
			if (CharacterPresentation->SetDynamicSurfaceSnowHistory(
				Obj.object_id, Normalized, Mode, bSheltered, bHasCoverageHeight))
			{
				Record->Published = Normalized;
				Record->PublishedMode = Mode;
				Record->bPublishedSheltered = bSheltered;
				Record->bPublishedCoverageHeight = bHasCoverageHeight;
				Record->PublishedActor = Actor;
			}
		}
		Record->bEstablished = true;
	}
	ActiveDynamicSnowKeys = MoveTemp(CurrentKeys);
	MaintainDynamicSnowHistory();
}

void UAcSurfaceResponseDomain::MaintainDynamicSnowHistory()
{
	int32 Checked = 0;
	while (DynamicInactiveHead < DynamicInactiveQueue.Num() &&
		Checked++ < AcSurfaceResponsePrivate::MaxHistoryExpirationsPerTick)
	{
		const uint64 Key = DynamicInactiveQueue[DynamicInactiveHead];
		const FAcDynamicSnowHistory* Record = DynamicSnowHistory.Find(Key);
		if (!Record || Record->bActive)
		{
			++DynamicInactiveHead;
			continue;
		}
		if (TerrainSnowTotalIntegral - Record->LastSeenIntegral <
			AcSurfaceResponsePrivate::InactiveHistoryHorizonSeconds)
		{
			break;
		}
		DynamicSnowHistory.Remove(Key);
		++DynamicInactiveHead;
	}
	if (DynamicInactiveHead > 1024 && DynamicInactiveHead * 2 > DynamicInactiveQueue.Num())
	{
		DynamicInactiveQueue.RemoveAt(0, DynamicInactiveHead, EAllowShrinking::No);
		DynamicInactiveHead = 0;
	}
}
