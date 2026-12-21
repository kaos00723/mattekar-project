#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Math/Quat.h"
#include "Math/RandomStream.h"
#include "Math/Vector.h"

/**
 * Floating-construct Shattered Stone Anatomy simulation (fx-7 bindings) in world space:
 * - Graduated articulated clusters of fractured granite chunks forming each anatomical joint
 *   (heavy socket slabs, interlocking bridge chunks with punch inertia, and outer loose shards that
 *   periodically slip under gravity, arrest mid-air, and snap sharply back into the stone).
 * - Recessed volumetric amber core glow sitting inside the fractured seams so warm light shines
 *   through the irregular dark cracks between stones (strongest in chest/elbows, quietest in knees).
 * - Sparse inner-crack mineral sparks and velocity-gated dry stone dust shedding off undersides.
 */
class FAcCreatureBindingsSim final
{
public:
	static constexpr int32 MaxVortexRibbons = 48;
	static constexpr int32 MaxVortexMotes = 36;
	static constexpr int32 MaxDustPuffs = 96;
	static constexpr int32 MaxMagmaGlobs = 64;

	/** World-space endpoints of one live binding link this frame, plus its bind-pose rest length (scaled cm). */
	struct FLinkPose
	{
		FVector PointA = FVector::ZeroVector;
		FVector PointB = FVector::ZeroVector;
		double RestLengthCm = 20.0;
	};

	/** World-space underside dust shedding point this frame. */
	struct FDustSource
	{
		FVector Position = FVector::ZeroVector;
		double RadiusCm = 12.0;
	};

	/** One recessed volumetric amber core glow puff shining through the cracks of a fractured stone joint (world cm). */
	struct FVortexRibbonInstance
	{
		FVector Center = FVector::ZeroVector;
		double RadiusCm = 14.0;
		float Alpha = 1.0f;
		float Seed = 0.0f;
		float CoreHeat = 0.5f;
		float PulsePhase = 0.0f;
	};

	/** One sparse inner-crack glowing mineral spark (world cm). */
	struct FVortexMoteInstance
	{
		FVector Center = FVector::ZeroVector;
		double RadiusCm = 1.1;
		float Alpha = 1.0f;
		float Seed = 0.0f;
	};

	/** One articulated fractured granite chunk with chunk-local vector toward the glowing joint core (magnitude = glow). */
	struct FPebbleInstance
	{
		FVector Center = FVector::ZeroVector;
		FQuat Rotation = FQuat::Identity;
		FVector ScaleCm = FVector(6.0, 4.5, 3.2);
		float Seed = 0.0f;
		FVector CoreGlowLocal = FVector::ZeroVector;
	};

	/** One viscous flowing molten-magma strand bridging a floating joint (world cm, flow oriented Start -> End). */
	struct FMagmaStrand
	{
		FVector Start = FVector::ZeroVector;
		FVector ControlMid = FVector::ZeroVector;
		FVector End = FVector::ZeroVector;
		FVector BaseRight = FVector::RightVector;
		double SocketRadiusCm = 5.0;
		double NeckRadiusCm = 2.0;
		double FlowLengthCm = 24.0;
		float Stretch = 1.0f;
		float Seed = 0.0f;
		float ThicknessClass = 1.0f;
		float Health = 1.0f;
		double ElapsedSeconds = 0.0;
	};

	/** One volumetric falling dust puff or grit grain (world cm). */
	struct FDustInstance
	{
		FVector Center = FVector::ZeroVector;
		double RadiusCm = 6.0;
		float RollRadians = 0.0f;
		float NormalizedAge = 0.0f;
		float Seed = 0.0f;
		float Opacity = 0.0f;
		float GritFactor = 0.0f;
	};

	/** One flung molten magma glob or cooling ground splatter puddle (world cm). */
	struct FMagmaGlobInstance
	{
		FVector Center = FVector::ZeroVector;
		FQuat Rotation = FQuat::Identity;
		FVector ScaleCm = FVector(4.0, 4.0, 4.0);
		float Heat = 1.0f;
		float Seed = 0.0f;
		float Grounded = 0.0f;
		float NormalizedAge = 0.0f;
	};

	void Reset(TConstArrayView<FLinkPose> Links, TConstArrayView<FDustSource> DustSources, int32 PebblesPerLink,
		int32 Strands, double Scale, int32 Seed, bool bAlive);
	void Step(TConstArrayView<FLinkPose> Links, TConstArrayView<FDustSource> DustSources, const FVector& WindAccelCm,
		float DustRate, int32 PebblesPerLink, int32 Strands, double Scale, double DeltaSeconds, bool bAlive,
		bool bMagmaStyle = false, double GroundZCm = -1.0e9);
	void GetVortexRibbons(float WidthCm, double Scale, TArray<FVortexRibbonInstance>& OutRibbons) const;
	void GetVortexMotes(double Scale, TArray<FVortexMoteInstance>& OutMotes) const;
	void GetPebbles(double Scale, TArray<FPebbleInstance>& OutPebbles) const;
	void GetMagmaStrands(float WidthCm, double Scale, TArray<FMagmaStrand>& OutStrands) const;
	void GetMagmaGlobs(TArray<FMagmaGlobInstance>& OutGlobs) const;
	void GetDust(TArray<FDustInstance>& OutDust) const;

	int32 NumIntactLinks() const;
	int32 NumVortexRibbons() const;
	int32 NumDustPuffs() const { return DustPuffs.Num(); }
	int32 NumActivePebbles() const;

private:
	struct FLinkState
	{
		FVector PointA = FVector::ZeroVector;
		FVector PointB = FVector::ZeroVector;
		FVector PrevMid = FVector::ZeroVector;
		FVector MagmaMidOffset = FVector::ZeroVector;
		FVector MagmaMidVelocity = FVector::ZeroVector;
		FVector MagmaPrevAxis = FVector::DownVector;
		FVector MagmaFrameRight = FVector::RightVector;
		double RestLengthCm = 20.0;
		double TearTimer = 2.5;
		float Health = 1.0f;
		float Strain = 0.0f;
		float HierarchyGain = 1.0f;
		float Seed = 0.0f;
		float TearProgress = 1.0f;
		uint8 TearState = 0;
		bool bMagmaFlipFlow = false;
		bool bIntact = true;
	};

	struct FVortexRibbon
	{
		int32 LinkIndex = 0;
		int32 SlotInLink = 0;
		double AnchorShare = 0.5;
		double RadiusScale = 1.0;
		float CoreHeat = 0.5f;
		float Seed = 0.0f;
		float PulsePhase = 0.0f;
		bool bActive = true;
	};

	struct FVortexMote
	{
		int32 LinkIndex = 0;
		double BaseAngle = 0.0;
		double PeakRadiusCm = 12.0;
		double Age = 0.0;
		double Lifetime = 1.1;
		float Seed = 0.0f;
		float SizeCm = 1.1f;
		FVector WorldPos = FVector::ZeroVector;
		bool bActive = true;
	};

	enum class EShardTier : uint8
	{
		SocketSlab = 0,
		BridgeChunk = 1,
		LooseShard = 2,
	};

	enum class EShardMotionState : uint8
	{
		Held = 0,
		Slipping = 1,
		Arrested = 2,
		Recalled = 3,
	};

	struct FPebble
	{
		int32 LinkIndex = 0;
		EShardTier Tier = EShardTier::BridgeChunk;
		EShardMotionState MotionState = EShardMotionState::Held;
		double StateTimer = 2.0;
		double TargetAxialT = 0.5;
		double AzimuthRad = 0.0;
		double PreferredRadiusCm = 8.0;
		double PullStiffness = 20.0;
		double DampingRate = 4.5;
		double EddyPhase = 0.0;
		FQuat BaseOrientation = FQuat::Identity;
		FVector SpinAxis = FVector::UpVector;
		double SpinAngle = 0.0;
		double SpinSpeed = 0.25;
		FVector AspectCm = FVector(6.0, 4.5, 3.2);
		float Seed = 0.0f;
		float CoreGlow = 0.8f;
		bool bDetached = false;
		bool bActive = true;
		FVector WorldPos = FVector::ZeroVector;
		FVector Velocity = FVector::ZeroVector;
		double FallAge = 0.0;
	};

	struct FDustEmitterState
	{
		FVector PrevPosition = FVector::ZeroVector;
		FVector PrevVelocity = FVector::ZeroVector;
		double Accumulator = 0.0;
		bool bHasPrev = false;
	};

	struct FDustPuff
	{
		FVector Position = FVector::ZeroVector;
		FVector Velocity = FVector::ZeroVector;
		double StartRadiusCm = 5.5;
		double EndRadiusCm = 14.0;
		double GravityCm = -145.0;
		double Drag = 0.38;
		double Age = 0.0;
		double Lifetime = 1.3;
		float RollRadians = 0.0f;
		float RollSpeed = 0.3f;
		float Seed = 0.0f;
		float PeakOpacity = 0.52f;
		float GritFactor = 0.0f;
	};

	struct FMagmaGlob
	{
		FVector Position = FVector::ZeroVector;
		FVector Velocity = FVector::ZeroVector;
		FQuat Orientation = FQuat::Identity;
		FVector SpinAxis = FVector::UpVector;
		double SpinSpeed = 1.0;
		double RadiusCm = 3.2;
		double Age = 0.0;
		double Lifetime = 2.0;
		double GroundAge = 0.0;
		double GroundLifetime = 2.1;
		double PuddleSpread = 2.1;
		float Seed = 0.0f;
		bool bGrounded = false;
	};

	void RespawnRibbon(FVortexRibbon& Ribbon, int32 LinkIndex, double Scale, bool bPreWarm);
	void RespawnMote(FVortexMote& Mote, int32 LinkIndex, double Scale, bool bPreWarm);
	void PlacePebbleOnLink(FPebble& Chip, const FLinkState& Link, double Scale);
	void SpawnDustPuff(const FDustSource& Source, const FVector& InheritedVelocity, double Scale);
	void SpawnMagmaGlob(const FVector& Position, const FVector& Velocity, double RadiusCm, double Scale);
	void StepPebbles(double SafeScale, double ClampedDt, bool bTeleported);
	void StepMagmaGlobs(double SafeScale, double ClampedDt, double GroundZCm);

	TArray<FLinkState> LinkStates;
	TArray<FVortexRibbon> VortexRibbons;
	TArray<FVortexMote> VortexMotes;
	TArray<FPebble> Pebbles;
	TArray<FDustEmitterState> DustEmitters;
	TArray<FDustPuff> DustPuffs;
	TArray<FMagmaGlob> MagmaGlobs;
	FRandomStream Random;
	double ElapsedSeconds = 0.0;
	int32 ConfiguredPebblesPerLink = 0;
	int32 ConfiguredStrands = 0;
};
