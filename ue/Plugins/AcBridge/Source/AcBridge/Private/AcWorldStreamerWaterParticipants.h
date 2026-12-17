#pragma once

#include "CoreMinimal.h"
#include "MattekarRenditionSubsystem.h"

class UAcWorldStreamer;

// Water terrain-ownership rendition participant, registered by UAcWaterOwnershipService.
// Its continuity is the streamer's water ownership revision.
class FAcTerrainWaterRenditionParticipant final : public IMattekarRenditionParticipant
{
public:
	explicit FAcTerrainWaterRenditionParticipant(UAcWorldStreamer& InOwner) : Owner(&InOwner) {}

	virtual FName GetParticipantId() const override { return TEXT("water.terrain_ownership"); }
	virtual uint8 GetFamilyMask() const override;
	virtual void GetResidentKeys(TArray<uint64>& OutKeys) const override;
	virtual bool CaptureContinuity(TArray<uint8>& OutBytes) const override;
	virtual void Prepare(
		const FMattekarRenditionPrepareContext& Context,
		TFunction<void(TSharedPtr<const FMattekarRenditionPreparedHandle>)> Ready,
		TFunction<void(FName)>) override;
	virtual bool RebaseContinuity(
		const FMattekarRenditionPrepareContext& Context,
		const FMattekarRenditionPreparedHandle& Handle) override;
	virtual void Commit(
		const FMattekarRenditionPrepareContext& Context,
		const FMattekarRenditionPreparedHandle&) override;
	virtual void Abort(
		const FMattekarRenditionPrepareContext& Context,
		TSharedPtr<const FMattekarRenditionPreparedHandle>,
		TFunction<void()> Acknowledge) override;

private:
	TWeakObjectPtr<UAcWorldStreamer> Owner;
	TMap<uint64, uint64> Prepared;
};
