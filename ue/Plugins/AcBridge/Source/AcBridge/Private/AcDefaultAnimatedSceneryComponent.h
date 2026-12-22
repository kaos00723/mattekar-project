#pragma once

#include "Components/SkeletalMeshComponent.h"

#include "AcDefaultAnimatedSceneryComponent.generated.h"

class UAcBridgeSubsystem;
class UAcCharacterPresentationDomain;
class UAcSeasonDomain;
class UStaticMesh;
class UStaticMeshComponent;

/**
 * A placed setup's retail Setup.DefaultAnimation loop (windmill rotors, banners, orbiters) on its
 * runtime rig, plus retail's static-object SetOmega world-frame rotation. Every static placement
 * route uses it: instanced scenery, outdoor landblock objects and room statics.
 */
UCLASS()
class UAcDefaultAnimatedSceneryComponent final : public USkeletalMeshComponent
{
	GENERATED_BODY()

public:
	UAcDefaultAnimatedSceneryComponent();

	/** Only a resolved mesh with its own motion can take over from the retail rig. */
	static bool AllowsDefaultAnimation(UStaticMesh* ResolvedMesh);

	/**
	 * Resolves ModelId's default animation on the runtime rig route. False when the setup has
	 * none, the route declines it (the caller keeps the static mesh) or it is still building
	 * (bOutPending; retry next tick).
	 */
	static bool ResolveDefaultAnimation(UAcCharacterPresentationDomain& Presentation, uint32 ModelId,
		FVector3f& OutAngularVelocity, bool& bOutPending);

	/** A new, unregistered component under Owner bound to ModelId's default loop; nullptr if binding fails. */
	static UAcDefaultAnimatedSceneryComponent* CreateBound(UAcCharacterPresentationDomain& Presentation,
		AActor& Owner, uint32 ModelId, const FVector3f& AngularVelocity);

	/**
	 * Presents this component in place of a placed static prop. The static mesh stays the source of
	 * camera/weather collision and placement but stops drawing; this attaches at its origin.
	 */
	void PresentOver(UStaticMeshComponent& Static);

	/** Resolve and bind a placed object's default loop before its camera proxy registers. */
	static UAcDefaultAnimatedSceneryComponent* CreateForPlacement(
		UAcCharacterPresentationDomain* Presentation, UStaticMeshComponent& Static, uint32 ModelId);

	/** Put an authored floating stone on the live rig. Register the returned visual after this component. */
	UStaticMeshComponent* AttachFloatingStone(UStaticMesh& Asset, uint32 ModelId);

	/**
	 * Procedural scenery only (an ambient orbiter, not a placed windmill): stop drawing, and so
	 * ticking, beyond the distance where it reads. Call once registered, when Bounds is valid.
	 */
	void LimitAmbientDrawDistance();

	/**
	 * Procedural scenery only, before registering: skin in the vertex shader and stay out of ray
	 * tracing, so no GPU skin cache entry is made (#4807). Thousands stream in, and each entry's
	 * buffers round up to 64 KB placed resources: about 192 KB of video memory for a two-quad bird.
	 */
	void OptOutOfSkinCache();

	/** Drawn (itself, or an authored child standing in for it) within the last second: the rig's
	 *  tick is wanted. An offscreen rig turns its own tick off; its owner wakes it on this. */
	bool WasDrawnRecently() const;

	/** True when this component is an airborne ambient orbiter (nonzero SetOmega spin whose
	 *  mesh rests above ground level), distinct from ground crawlers and grounded animated props. */
	bool IsAirborneOrbiter() const;

	/** Effective Winter weight for airborne ambient scenery (0 in Original View, Classic and Restored). */
	static float ResolveWinterWeight(const UAcSeasonDomain* Season);

	/** Deterministic per-instance Winter hide gate in [0.05, 0.95] so airborne orbiters thin
	 *  out across the Winter ease and return as it fades (ADR 0062 section 8). */
	static float ComputeWinterHideThreshold(uint32 Seed);

	/** Opt this component into Winter hiding at Threshold and apply InitialWinterWeight now. */
	void ConfigureWinterHide(float Threshold, float InitialWinterWeight);

	/** Derive a deterministic placement threshold and apply InitialWinterWeight now. A placement with retail
	 *  collision (bCollides) never opts in: it stays drawn in every season (AcSeasonCollisionGuard). */
	void ConfigureWinterHideForPlacement(uint32 LandblockWord, uint32 ModelId, uint32 PlacementId,
		const FVector& AcPos, float InitialWinterWeight, bool bCollides);

	/** ConfigureWinterHideForPlacement with the session's presented Winter weight and the model's retail collision. */
	void ConfigureWinterHideForPlacement(const UAcBridgeSubsystem* Subsystem, uint32 LandblockWord, uint32 ModelId,
		uint32 PlacementId, const FVector& AcPos);

	/** Update visibility and tick state for the presented Winter weight (0..1). */
	void ApplyWinterWeight(float WinterWeight);

	bool IsWinterHidden() const { return bWinterHidden; }
	bool IsWinterHideEnabled() const { return bHidesInWinter; }

#if WITH_DEV_AUTOMATION_TESTS
	void SetStaticAngularVelocityForTesting(const FVector& Omega) { StaticAngularVelocity = Omega; }
#endif

	/** A light on a bone can be visible even while this mesh is offscreen. */
	void SetPoseNeededByLights(bool bNeeded);

	void OnRegister() override;
	void RegisterComponentTickFunctions(bool bRegister) override;
	void TickComponent(float DeltaTime, ELevelTick TickType,
		FActorComponentTickFunction* ThisTickFunction) override;

private:
	bool WasAttachedChildRecentlyRendered(float Seconds) const;

	FVector StaticAngularVelocity = FVector::ZeroVector;
	float WinterHideThreshold = 1.0f;
	bool bPoseNeededByLights = false;
	bool bHidesInWinter = false;
	bool bWinterHidden = false;
};
