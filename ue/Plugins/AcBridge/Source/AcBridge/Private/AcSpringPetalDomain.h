#pragma once

#include "AcDomain.h"
#include "AcSpringPetals.h"
#include "Containers/Map.h"
#include "Math/IntVector.h"
#include "UObject/ObjectKey.h"
#include "UObject/ObjectPtr.h"
#include "AcSpringPetalDomain.generated.h"

class AActor;
class UAcSeasonDomain;
class UAcWorldStreamer;
class UInstancedStaticMeshComponent;
class UMaterialParameterCollection;
class UStaticMesh;
class UStaticMeshComponent;

/**
 * Spring's petal falls (#8031): while Spring stands, the blooming crowns nearest the camera out of doors shed a few
 * petals from their own shoots now and then, and the ones that land on verified ground rest there briefly as a sparse
 * trace. AcSpringPetals::FSimulation holds the petals and their budgets; this domain finds the crowns, verifies the
 * ground and draws the petals as one instanced mesh. Nothing sheds, and nothing is left, indoors, in Original View,
 * with reduced environmental motion, at zero Spring weight, or once a crown unloads or hides.
 *
 * A crown is a fitted orchard mesh whose bloom, AcSeasonSpringBloom for the apple at the
 * tree's own growth stage times the Spring weight, is above zero. Its shoots are the mesh's Shoot_NN sockets (#8030
 * crowns carry them, the socket tag "phase=<0..1>"); a mesh without them sheds from points in its upper bounds.
 * Registered after the season (the weight), the streamer (the host trees and the terrain) and the weather (the wind).
 */
UCLASS()
class UAcSpringPetalDomain final : public UAcDomain
{
	GENERATED_BODY()

public:
	//~ UAcDomain
	void Initialize(UAcBridgeSubsystem& Owner) override;
	void Deinitialize() override;
	void TickDomain(const FAcFrameContextV2& Ctx, float Dt) override;
	void OnBridgeLost() override;

	/** The ac.Seasons.Petals.Status line: whether petals shed, the crowns shedding and the petals held. */
	FString DescribeStatus() const;

private:
	friend class FAcSpringPetalShootsTest;

	/** Whether petals may shed at all this tick: Spring stands, out of doors, motion allowed. */
	bool IsEnabled(const FAcFrameContextV2& Ctx) const;
	/** The crowns allowed to shed this tick, nearest first, at most AcSpringPetals::MaxCrowns. */
	void GatherCrowns(UWorld& World, const FVector& Camera, const FVector& Forward,
		TArray<AcSpringPetals::FCrown>& OutCrowns);
	/** The shoots of Mesh in its own space, read once per mesh. */
	const TArray<AcSpringPetals::FShoot>& FindLocalShoots(const UStaticMesh& Mesh);
	/** Mesh's shoots: its Shoot_NN sockets, else points spread through the upper part of its bounds. */
	static TArray<AcSpringPetals::FShoot> ReadLocalShoots(const UStaticMesh& Mesh);
	/** The verified ground under From: a trace down that meets the streamed terrain itself. */
	bool FindGround(const UWorld& World, const FVector& From, float& OutGroundZ) const;
	FVector ReadWind(UWorld& World) const;
	void FollowOrigin(const UWorld& World);
	bool EnsureRig(UWorld& World);
	void Draw();
	void Clear();
	void DestroyRig();
	void UpdateBlossom(const FAcFrameContextV2& Ctx);
	void FitBlossom(UStaticMeshComponent* Host, uint32 Word, const FVector& Origin);
	void ClearBlossom();

	TMap<TObjectKey<UStaticMeshComponent>, TWeakObjectPtr<UStaticMeshComponent>> Blossoms;
	bool bTriedBlossom = false;
	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> BlossomMesh = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UAcSeasonDomain> Season = nullptr;
	UPROPERTY(Transient)
	TObjectPtr<UAcWorldStreamer> Streamer = nullptr;
	UPROPERTY(Transient)
	TObjectPtr<AActor> Rig = nullptr;
	UPROPERTY(Transient)
	TObjectPtr<UInstancedStaticMeshComponent> Instances = nullptr;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialParameterCollection> Weather = nullptr;

	AcSpringPetals::FSimulation Simulation;
	TMap<TObjectKey<UStaticMesh>, TArray<AcSpringPetals::FShoot>> LocalShoots;
	FIntVector CachedOrigin = FIntVector::ZeroValue;
	bool bRigFailed = false;
	bool bEnabled = false;
	int32 CrownCount = 0;
	float PeakBloom = 0.0f;
};
