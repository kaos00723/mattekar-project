#include "AcCreatureBindings.h"
#include "Math/RotationMatrix.h"
#include "Math/UnrealMathUtility.h"

// Further than this between frames is a teleport or origin rebase, not limb motion.
static constexpr double TeleportThresholdCm = 200.0;
// A gap stretched beyond max(Rest * StretchRatio, Rest + StretchMarginCm * Scale) has collapsed (death rubble),
// while allowing long extending boulder punches to stay actively bound in combat.
static constexpr double MaxStretchRatio = 4.6;
static constexpr double StretchMarginCm = 145.0;
static constexpr double MinLinkGapCm = 1.0;
static constexpr double PebbleFallLifeSeconds = 0.95;
static constexpr double PebbleGravityCm = -960.0;
static constexpr double SlipGravityCm = -520.0;
// Velocity-gated dust shedding: crisp 3D granite crumbs + airy mineral powder trickle off undersides, ramping on motion.
static constexpr double BaseIdleDustRate = 1.65;
static constexpr double MotionSpeedFloorCmPerSec = 26.0;
static constexpr double MotionSpeedSpanCmPerSec = 100.0;
static constexpr double MotionDustBoost = 22.0;
static constexpr double JoltAccelFloorCmPerSecSq = 260.0;
static constexpr double JoltAccelSpanCmPerSecSq = 850.0;
static constexpr double JoltDustBoost = 10.0;

static void BuildOrthonormalBasis(const FVector& Axis, FVector& OutRight, FVector& OutForward)
{
	const FVector Ref = (FMath::Abs(Axis.Z) < 0.9) ? FVector::UpVector : FVector::ForwardVector;
	OutRight = FVector::CrossProduct(Axis,Ref).GetSafeNormal();
	OutForward = FVector::CrossProduct(OutRight,Axis).GetSafeNormal();
}

static FVector ComputeChunkTarget(const FVector& PointA, const FVector& PointB, double RestLengthCm, double Scale,
	double TargetAxialT, double AzimuthRad, double PreferredRadiusCm, bool bAnchorToEnd, double ElapsedSeconds,
	double EddyPhase)
{
	const FVector Delta = PointB - PointA;
	const double Gap = FMath::Max(Delta.Size(),MinLinkGapCm * Scale);
	const FVector Axis = Delta / Gap;
	FVector Right, Forward;
	BuildOrthonormalBasis(Axis,Right,Forward);

	FVector AxialPos;
	if (bAnchorToEnd && Gap > RestLengthCm * 1.18)
	{
		// Hero socket slabs stay clustered against their parent boulder during long extending punches.
		const double EndOffset = (TargetAxialT < 0.5)
			? (RestLengthCm * TargetAxialT)
			: (Gap - RestLengthCm * (1.0 - TargetAxialT));
		AxialPos = PointA + Axis * EndOffset;
	}
	else
	{
		AxialPos = FMath::Lerp(PointA,PointB,TargetAxialT);
	}
	const double BreathRad = PreferredRadiusCm * Scale * (0.94 + 0.08 * FMath::Sin(ElapsedSeconds * 1.35 + EddyPhase));
	const double BobAxial = 0.75 * Scale * FMath::Sin(ElapsedSeconds * 1.65 + EddyPhase * 1.7);
	const double Angle = AzimuthRad + 0.08 * FMath::Sin(ElapsedSeconds * 0.9 + EddyPhase);
	return AxialPos + (Right * FMath::Cos(Angle) + Forward * FMath::Sin(Angle)) * BreathRad + Axis * BobAxial;
}

void FAcCreatureBindingsSim::RespawnRibbon(FVortexRibbon& Ribbon, int32 LinkIndex, double Scale, bool bPreWarm)
{
	(void)Scale;
	(void)bPreWarm;
	Ribbon.LinkIndex = LinkIndex;
	const int32 Slot = Ribbon.SlotInLink % 3;
	if (Slot == 0)
	{
		Ribbon.AnchorShare = 0.50;
		Ribbon.RadiusScale = 0.88;
		Ribbon.CoreHeat = 1.0f;
	}
	else if (Slot == 1)
	{
		Ribbon.AnchorShare = 0.24;
		Ribbon.RadiusScale = 1.12;
		Ribbon.CoreHeat = 0.36f;
	}
	else
	{
		Ribbon.AnchorShare = 0.76;
		Ribbon.RadiusScale = 1.12;
		Ribbon.CoreHeat = 0.36f;
	}
	Ribbon.Seed = Random.FRand();
	Ribbon.PulsePhase = Random.FRandRange(0.0f,6.283185f);
	Ribbon.bActive = LinkStates.IsValidIndex(LinkIndex) && LinkStates[LinkIndex].bIntact;
}

void FAcCreatureBindingsSim::RespawnMote(FVortexMote& Mote, int32 LinkIndex, double Scale, bool bPreWarm)
{
	Mote.LinkIndex = LinkIndex;
	const double SafeScale = FMath::Max(Scale,0.05);
	Mote.BaseAngle = Random.FRandRange(0.0,2.0 * UE_DOUBLE_PI);
	Mote.PeakRadiusCm = Random.FRandRange(4.0,14.5) * SafeScale;
	Mote.Lifetime = Random.FRandRange(0.85,1.75);
	Mote.Age = bPreWarm ? Random.FRandRange(0.0,Mote.Lifetime) : 0.0;
	Mote.Seed = Random.FRand();
	Mote.SizeCm = Random.FRandRange(0.95f,1.85f);
	Mote.bActive = LinkStates.IsValidIndex(LinkIndex) && LinkStates[LinkIndex].bIntact;
}

void FAcCreatureBindingsSim::PlacePebbleOnLink(FPebble& Chip, const FLinkState& Link, double Scale)
{
	Chip.WorldPos = ComputeChunkTarget(Link.PointA,Link.PointB,Link.RestLengthCm,Scale,
		Chip.TargetAxialT,Chip.AzimuthRad,Chip.PreferredRadiusCm,Chip.Tier == EShardTier::SocketSlab,
		ElapsedSeconds,Chip.EddyPhase);
	Chip.Velocity = FVector::ZeroVector;
	Chip.MotionState = EShardMotionState::Held;
	Chip.StateTimer = Random.FRandRange(1.6,4.8);
}

void FAcCreatureBindingsSim::Reset(TConstArrayView<FLinkPose> Links, TConstArrayView<FDustSource> DustSources,
	int32 PebblesPerLink, int32 Strands, double Scale, int32 Seed, bool bAlive)
{
	Random.Initialize(Seed);
	ElapsedSeconds = Random.FRandRange(0.0,60.0);
	ConfiguredPebblesPerLink = FMath::Max(0,PebblesPerLink);
	ConfiguredStrands = FMath::Clamp(Strands,1,4);
	LinkStates.SetNum(Links.Num());
	VortexRibbons.Reset();
	VortexMotes.Reset();
	Pebbles.Reset();
	DustPuffs.Reset();
	const double SafeScale = FMath::Max(Scale,0.05);

	// Measure vertical range across all links so upper/core joints (chest, shoulders, elbows) carry stronger glow
	// than lower leg joints (hips, knees) without hardcoding bone indices.
	double MinZ = TNumericLimits<double>::Max();
	double MaxZ = TNumericLimits<double>::Lowest();
	for (const FLinkPose& Pose : Links)
	{
		const double MidZ = 0.5 * (Pose.PointA.Z + Pose.PointB.Z);
		MinZ = FMath::Min(MinZ,MidZ);
		MaxZ = FMath::Max(MaxZ,MidZ);
	}
	const double SpanZ = FMath::Max(MaxZ - MinZ,1.0);

	for (int32 Index = 0; Index < Links.Num(); ++Index)
	{
		FLinkState& State = LinkStates[Index];
		State.PointA = Links[Index].PointA;
		State.PointB = Links[Index].PointB;
		State.PrevMid = 0.5 * (State.PointA + State.PointB);
		State.RestLengthCm = FMath::Max(Links[Index].RestLengthCm,MinLinkGapCm);
		State.Seed = Random.FRand();
		const double HeightNorm = (Links.Num() > 1) ? FMath::Clamp((State.PrevMid.Z - MinZ) / SpanZ,0.0,1.0) : 0.85;
		State.HierarchyGain = static_cast<float>(FMath::Lerp(0.56,1.22,FMath::Pow(HeightNorm,0.85)));
		const double Gap = FVector::Dist(State.PointA,State.PointB);
		const double MaxGap = FMath::Max(State.RestLengthCm * MaxStretchRatio,State.RestLengthCm + StretchMarginCm * SafeScale);
		State.bIntact = bAlive && Gap >= MinLinkGapCm * SafeScale && Gap <= MaxGap;
		State.Health = State.bIntact ? 1.0f : 0.0f;
		State.Strain = 0.0f;

		// Graduated fractured-stone joint cluster snugly hugging the anatomical joint contour.
		// Proportional tier split so even low counts (4-7/joint) include socket slabs, bridge chunks, and a loose shard.
		const double BreadthCm = FMath::Clamp(State.RestLengthCm * 0.24,4.8,8.8);
		const double SizeScale = FMath::Clamp(State.RestLengthCm / 26.0,0.74,1.10);
		const int32 LooseCount = (ConfiguredPebblesPerLink >= 4)
			? FMath::Clamp(ConfiguredPebblesPerLink / 4, 1, 4) : 0;
		const int32 Structural = ConfiguredPebblesPerLink - LooseCount;
		const int32 SocketCount = FMath::Min(4, FMath::Max(1, (Structural + 1) / 2));
		const int32 BridgeCount = FMath::Max(0, Structural - SocketCount);

		for (int32 PebbleIndex = 0; PebbleIndex < ConfiguredPebblesPerLink; ++PebbleIndex)
		{
			FPebble& Chip = Pebbles.AddDefaulted_GetRef();
			Chip.LinkIndex = Index;
			// Golden-angle azimuth spread ensures an interlocking 3D shattered stone contour with zero clumping.
			Chip.AzimuthRad = static_cast<double>(PebbleIndex) * 2.39996323 + Random.FRandRange(-0.34,0.34) + Index * 1.1;
			Chip.EddyPhase = Random.FRandRange(0.0,2.0 * UE_DOUBLE_PI);
			Chip.BaseOrientation = FRotator(Random.FRandRange(-180.0,180.0), Random.FRandRange(-180.0,180.0),
				Random.FRandRange(-180.0,180.0)).Quaternion();
			Chip.SpinAxis = FVector(Random.FRandRange(-1.0,1.0),Random.FRandRange(-1.0,1.0),
				Random.FRandRange(-1.0,1.0)).GetSafeNormal(UE_SMALL_NUMBER,FVector::UpVector);
			Chip.SpinAngle = 0.0;
			Chip.Seed = Random.FRand();
			Chip.bDetached = false;
			Chip.bActive = State.bIntact;
			Chip.FallAge = 0.0;

			if (PebbleIndex < SocketCount)
			{
				// Tier 0: Hero fractured slabs nested tightly beneath Rock A and above Rock B (10-15 cm across).
				Chip.Tier = EShardTier::SocketSlab;
				Chip.TargetAxialT = (PebbleIndex % 2 == 0) ? Random.FRandRange(0.18,0.32) : Random.FRandRange(0.68,0.82);
				Chip.PreferredRadiusCm = BreadthCm * Random.FRandRange(0.24,0.68);
				const double BaseLen = Random.FRandRange(10.5,15.2) * SizeScale;
				Chip.AspectCm = FVector(BaseLen, BaseLen * Random.FRandRange(0.64,0.84), BaseLen * Random.FRandRange(0.46,0.68));
				Chip.PullStiffness = Random.FRandRange(110.0,135.0);
				Chip.DampingRate = 17.5;
				Chip.SpinSpeed = Random.FRandRange(0.04,0.12);
			}
			else if (PebbleIndex < SocketCount + BridgeCount)
			{
				// Tier 1: Medium angular bridge chunks interlocking across the fractured joint interior (7-11 cm).
				Chip.Tier = EShardTier::BridgeChunk;
				const int32 BridgeIdx = PebbleIndex - SocketCount;
				const double SlotFrac = (BridgeCount > 1)
					? (static_cast<double>(BridgeIdx) / static_cast<double>(BridgeCount - 1)) : 0.5;
				Chip.TargetAxialT = FMath::Clamp(FMath::Lerp(0.26,0.74,SlotFrac) + Random.FRandRange(-0.07,0.07),0.20,0.80);
				Chip.PreferredRadiusCm = BreadthCm * Random.FRandRange(0.18,0.78);
				const double BaseLen = Random.FRandRange(7.2,11.2) * SizeScale;
				Chip.AspectCm = FVector(BaseLen, BaseLen * Random.FRandRange(0.62,0.86), BaseLen * Random.FRandRange(0.44,0.68));
				Chip.PullStiffness = Random.FRandRange(64.0,82.0);
				Chip.DampingRate = 11.5;
				Chip.SpinSpeed = Random.FRandRange(0.08,0.22);
			}
			else
			{
				// Tier 2: Loose outer splinters exhibiting slip-arrest-recall ("Impossible Weight", 3.5-6.2 cm).
				Chip.Tier = EShardTier::LooseShard;
				Chip.TargetAxialT = Random.FRandRange(0.22,0.78);
				Chip.PreferredRadiusCm = BreadthCm * Random.FRandRange(0.76,1.18);
				const double BaseLen = Random.FRandRange(3.6,6.2) * SizeScale;
				Chip.AspectCm = FVector(BaseLen, BaseLen * Random.FRandRange(0.60,0.84), BaseLen * Random.FRandRange(0.40,0.64));
				Chip.PullStiffness = Random.FRandRange(70.0,90.0);
				Chip.DampingRate = 12.0;
				Chip.SpinSpeed = Random.FRandRange(0.22,0.52);
			}
			PlacePebbleOnLink(Chip,State,SafeScale);
		}
	}

	// Recessed volumetric amber core puffs tucked inside each fractured stone joint (3 per link).
	const int32 PuffsPerLink = FMath::Clamp(ConfiguredStrands,1,3);
	const int32 TotalPuffs = FMath::Min(Links.Num() * PuffsPerLink, MaxVortexRibbons);
	VortexRibbons.SetNum(TotalPuffs);
	for (int32 Index = 0; Index < TotalPuffs; ++Index)
	{
		const int32 LinkIndex = Links.IsEmpty() ? 0 : (Index / PuffsPerLink);
		VortexRibbons[Index].SlotInLink = Index % PuffsPerLink;
		RespawnRibbon(VortexRibbons[Index],LinkIndex,SafeScale,true);
	}

	// Sparse warm glowing mineral sparks rising lazily inside the fractured cracks (2-3 per link).
	const int32 MotesPerLink = FMath::Clamp(ConfiguredStrands,1,3);
	const int32 TotalMotes = FMath::Min(Links.Num() * MotesPerLink, MaxVortexMotes);
	VortexMotes.SetNum(TotalMotes);
	for (int32 Index = 0; Index < TotalMotes; ++Index)
	{
		const int32 LinkIndex = Links.IsEmpty() ? 0 : (Index % Links.Num());
		RespawnMote(VortexMotes[Index],LinkIndex,SafeScale,true);
	}

	DustEmitters.SetNum(DustSources.Num());
	for (int32 Index = 0; Index < DustSources.Num(); ++Index)
	{
		DustEmitters[Index].PrevPosition = DustSources[Index].Position;
		DustEmitters[Index].PrevVelocity = FVector::ZeroVector;
		DustEmitters[Index].Accumulator = Random.FRandRange(0.0,0.3);
		DustEmitters[Index].bHasPrev = true;
	}
}

void FAcCreatureBindingsSim::SpawnDustPuff(const FDustSource& Source, const FVector& InheritedVelocity, double Scale)
{
	if (DustPuffs.Num() >= MaxDustPuffs)
	{
		DustPuffs.RemoveAtSwap(0);
	}
	FDustPuff& Puff = DustPuffs.AddDefaulted_GetRef();
	const double Angle = Random.FRandRange(0.0,2.0 * UE_DOUBLE_PI);
	const double Radial = FMath::Sqrt(Random.FRand()) * Source.RadiusCm * Scale;
	Puff.Position = Source.Position + FVector(FMath::Cos(Angle) * Radial, FMath::Sin(Angle) * Radial,
		Random.FRandRange(-2.5,2.5) * Scale);
	const bool bGrit = Random.FRand() < 0.78f;
	Puff.GritFactor = bGrit ? 1.0f : 0.0f;
	const double DriftXY = bGrit ? 16.0 : 12.0;
	Puff.Velocity = InheritedVelocity * (bGrit ? 0.30 : 0.14) +
		FVector(Random.FRandRange(-DriftXY,DriftXY), Random.FRandRange(-DriftXY,DriftXY),
			Random.FRandRange(-28.0,-8.0)) * Scale;
	if (bGrit)
	{
		Puff.StartRadiusCm = Random.FRandRange(0.85,2.35) * Scale;
		Puff.EndRadiusCm = Puff.StartRadiusCm * 0.92;
		Puff.GravityCm = -420.0 * Scale;
		Puff.Drag = 0.06;
		Puff.Lifetime = Random.FRandRange(0.85,1.40);
		Puff.PeakOpacity = 1.0f;
	}
	else
	{
		Puff.StartRadiusCm = Random.FRandRange(4.2,6.8) * Scale;
		Puff.EndRadiusCm = Random.FRandRange(10.0,15.5) * Scale;
		Puff.GravityCm = -90.0 * Scale;
		Puff.Drag = 0.50;
		Puff.Lifetime = Random.FRandRange(0.85,1.35);
		Puff.PeakOpacity = Random.FRandRange(0.46,0.62);
	}
	Puff.Age = 0.0;
	Puff.RollRadians = Random.FRandRange(0.0,2.0 * UE_DOUBLE_PI);
	Puff.RollSpeed = bGrit ? Random.FRandRange(-8.5,8.5) : Random.FRandRange(-0.5,0.5);
	Puff.Seed = Random.FRand();
}

void FAcCreatureBindingsSim::Step(TConstArrayView<FLinkPose> Links, TConstArrayView<FDustSource> DustSources,
	const FVector& WindAccelCm, float DustRate, int32 PebblesPerLink, int32 Strands, double Scale,
	double DeltaSeconds, bool bAlive)
{
	if (Links.Num() != LinkStates.Num() || DustSources.Num() != DustEmitters.Num() ||
		FMath::Max(0,PebblesPerLink) != ConfiguredPebblesPerLink ||
		FMath::Clamp(Strands,1,4) != ConfiguredStrands)
	{
		Reset(Links,DustSources,PebblesPerLink,Strands,Scale,Random.GetCurrentSeed(),bAlive);
	}
	const double SafeScale = FMath::Max(Scale,0.05);
	const double ClampedDt = FMath::Clamp(DeltaSeconds,0.0,0.05);
	bool bTeleported = false;
	for (int32 Index = 0; Index < LinkStates.Num(); ++Index)
	{
		if (FVector::Dist(LinkStates[Index].PointA,Links[Index].PointA) > TeleportThresholdCm)
		{
			bTeleported = true;
			break;
		}
	}
	if (bTeleported)
	{
		DustPuffs.Reset();
		for (int32 Index = 0; Index < DustEmitters.Num(); ++Index)
		{
			DustEmitters[Index].PrevPosition = DustSources[Index].Position;
			DustEmitters[Index].PrevVelocity = FVector::ZeroVector;
			DustEmitters[Index].bHasPrev = true;
		}
	}
	ElapsedSeconds += ClampedDt;

	// Refresh vertical hierarchy + link integrity & motion strain.
	double MinZ = TNumericLimits<double>::Max();
	double MaxZ = TNumericLimits<double>::Lowest();
	for (const FLinkPose& Pose : Links)
	{
		const double MidZ = 0.5 * (Pose.PointA.Z + Pose.PointB.Z);
		MinZ = FMath::Min(MinZ,MidZ);
		MaxZ = FMath::Max(MaxZ,MidZ);
	}
	const double SpanZ = FMath::Max(MaxZ - MinZ,1.0);

	for (int32 Index = 0; Index < LinkStates.Num(); ++Index)
	{
		FLinkState& State = LinkStates[Index];
		State.PointA = Links[Index].PointA;
		State.PointB = Links[Index].PointB;
		const FVector Mid = 0.5 * (State.PointA + State.PointB);
		const double JointSpeed = (ClampedDt > 0.0 && !bTeleported)
			? (FVector::Dist(Mid,State.PrevMid) / (ClampedDt * SafeScale)) : 0.0;
		State.PrevMid = Mid;
		State.RestLengthCm = FMath::Max(Links[Index].RestLengthCm,MinLinkGapCm);
		const double HeightNorm = (Links.Num() > 1) ? FMath::Clamp((Mid.Z - MinZ) / SpanZ,0.0,1.0) : 0.85;
		State.HierarchyGain = static_cast<float>(FMath::Lerp(0.56,1.22,FMath::Pow(HeightNorm,0.85)));
		const double Gap = FVector::Dist(State.PointA,State.PointB);
		const double MaxGap = FMath::Max(State.RestLengthCm * MaxStretchRatio,State.RestLengthCm + StretchMarginCm * SafeScale);
		const bool bIntactNow = bAlive && Gap >= MinLinkGapCm * SafeScale && Gap <= MaxGap;
		State.bIntact = bIntactNow;
		if (!bIntactNow)
		{
			State.Health = 0.0f;
			State.Strain = 0.0f;
		}
		else
		{
			State.Health = FMath::Min(1.0f,State.Health + static_cast<float>(ClampedDt * 4.5));
			const float StretchStrain = static_cast<float>(FMath::Clamp((Gap / State.RestLengthCm - 1.08) / 0.9,0.0,1.0));
			const float SpeedStrain = static_cast<float>(FMath::Clamp((JointSpeed - 35.0) / 160.0,0.0,1.0));
			const float TargetStrain = FMath::Clamp(StretchStrain + SpeedStrain * 0.7f,0.0f,1.2f);
			State.Strain = FMath::Lerp(State.Strain,TargetStrain,static_cast<float>(FMath::Clamp(ClampedDt * 6.0,0.0,1.0)));
		}
	}

	// Keep recessed volumetric amber core puffs bound to intact joints.
	for (FVortexRibbon& Puff : VortexRibbons)
	{
		if (!LinkStates.IsValidIndex(Puff.LinkIndex)) { Puff.bActive = false; continue; }
		Puff.bActive = LinkStates[Puff.LinkIndex].bIntact;
	}

	// Advance sparse warm glowing ember sparks drifting gently inside the fractured stone seams.
	for (FVortexMote& Mote : VortexMotes)
	{
		if (!LinkStates.IsValidIndex(Mote.LinkIndex)) { Mote.bActive = false; continue; }
		const FLinkState& Link = LinkStates[Mote.LinkIndex];
		if (!Link.bIntact) { Mote.bActive = false; continue; }
		if (!Mote.bActive) { RespawnMote(Mote,Mote.LinkIndex,SafeScale,false); }
		Mote.Age += ClampedDt * (1.0 + 0.35 * Link.Strain);
		if (Mote.Age >= Mote.Lifetime) { RespawnMote(Mote,Mote.LinkIndex,SafeScale,false); }
		const double T = FMath::Clamp(Mote.Age / FMath::Max(Mote.Lifetime,0.05),0.0,1.0);
		const FVector Delta = Link.PointB - Link.PointA;
		const double Gap = FMath::Max(Delta.Size(),MinLinkGapCm * SafeScale);
		const FVector Axis = Delta / Gap;
		FVector Right, Forward;
		BuildOrthonormalBasis(Axis,Right,Forward);
		const FVector Mid = 0.5 * (Link.PointA + Link.PointB);
		const double Angle = Mote.BaseAngle + T * 1.1;
		const double R = Mote.PeakRadiusCm * (0.55 + 0.45 * FMath::Sin(T * UE_DOUBLE_PI));
		const double Axial = (T - 0.5) * FMath::Min(Gap * 0.72, 26.0 * SafeScale);
		Mote.WorldPos = Mid + (Right * FMath::Cos(Angle) + Forward * FMath::Sin(Angle)) * R + Axis * Axial;
	}

	// Step articulated fractured-stone joint chunks (Tier 0 socket slabs, Tier 1 bridge chunks, Tier 2 slip-arrest-recall).
	for (FPebble& Chip : Pebbles)
	{
		if (!LinkStates.IsValidIndex(Chip.LinkIndex)) { Chip.bActive = false; continue; }
		const FLinkState& Link = LinkStates[Chip.LinkIndex];
		if (Link.bIntact)
		{
			if (!Chip.bActive || Chip.bDetached || bTeleported)
			{
				Chip.bActive = true;
				Chip.bDetached = false;
				Chip.FallAge = 0.0;
				PlacePebbleOnLink(Chip,Link,SafeScale);
			}
			const FVector HomePos = ComputeChunkTarget(Link.PointA,Link.PointB,Link.RestLengthCm,SafeScale,
				Chip.TargetAxialT,Chip.AzimuthRad,Chip.PreferredRadiusCm,Chip.Tier == EShardTier::SocketSlab,
				ElapsedSeconds,Chip.EddyPhase);

			if (Chip.Tier == EShardTier::LooseShard)
			{
				Chip.StateTimer -= ClampedDt;
				if (Chip.MotionState == EShardMotionState::Held)
				{
					const FVector ToHome = HomePos - Chip.WorldPos;
					const double Damping = FMath::Exp(-Chip.DampingRate * ClampedDt);
					Chip.Velocity = Chip.Velocity * Damping + ToHome * (Chip.PullStiffness * ClampedDt);
					if (Chip.StateTimer <= 0.0)
					{
						Chip.MotionState = EShardMotionState::Slipping;
						Chip.StateTimer = Random.FRandRange(0.24,0.38);
						Chip.Velocity.Z -= 38.0 * SafeScale;
					}
				}
				else if (Chip.MotionState == EShardMotionState::Slipping)
				{
					// Gravity briefly wins: loose shard breaks free and starts falling downward.
					Chip.Velocity.Z += SlipGravityCm * SafeScale * ClampedDt;
					if (Chip.StateTimer <= 0.0)
					{
						Chip.MotionState = EShardMotionState::Arrested;
						Chip.StateTimer = Random.FRandRange(0.10,0.16);
					}
				}
				else if (Chip.MotionState == EShardMotionState::Arrested)
				{
					// Supernatural mid-air suspension brake: hangs impossibly before snapping upward.
					Chip.Velocity *= FMath::Exp(-18.0 * ClampedDt);
					if (Chip.StateTimer <= 0.0)
					{
						Chip.MotionState = EShardMotionState::Recalled;
						Chip.StateTimer = 0.45;
					}
				}
				else
				{
					// Sharp, authoritative upward magnetic recall back into the fractured stone joint.
					const FVector ToHome = HomePos - Chip.WorldPos;
					const double Damping = FMath::Exp(-7.5 * ClampedDt);
					Chip.Velocity = Chip.Velocity * Damping + ToHome * (62.0 * ClampedDt);
					if (ToHome.SizeSquared() <= (3.5 * SafeScale) * (3.5 * SafeScale) || Chip.StateTimer <= 0.0)
					{
						Chip.MotionState = EShardMotionState::Held;
						Chip.StateTimer = Random.FRandRange(2.0,5.4);
					}
				}
			}
			else
			{
				// Tier 0 (heavy socket slabs) & Tier 1 (interlocking bridge chunks): damped spring with real punch inertia.
				const FVector ToHome = HomePos - Chip.WorldPos;
				const double Stiffness = Chip.PullStiffness * (1.0 + 0.55 * Link.Strain);
				const double Damping = FMath::Exp(-Chip.DampingRate * ClampedDt);
				Chip.Velocity = Chip.Velocity * Damping + ToHome * (Stiffness * ClampedDt);
			}

			const double MaxSpeed = 480.0 * SafeScale;
			if (Chip.Velocity.SizeSquared() > MaxSpeed * MaxSpeed)
			{
				Chip.Velocity = Chip.Velocity.GetSafeNormal() * MaxSpeed;
			}
			Chip.WorldPos += Chip.Velocity * ClampedDt;
			// Bound tracking lag on structural chunks so idle/walk arm sway never separates chunks from the elbow core.
			if (Chip.Tier != EShardTier::LooseShard)
			{
				const double MaxLag = ((Chip.Tier == EShardTier::SocketSlab) ? 4.5 : 11.0) * SafeScale;
				const FVector Drift = Chip.WorldPos - HomePos;
				if (Drift.SizeSquared() > MaxLag * MaxLag)
				{
					Chip.WorldPos = HomePos + Drift.GetSafeNormal() * MaxLag;
				}
			}
			const double SpinMul = (Chip.MotionState == EShardMotionState::Slipping ||
				Chip.MotionState == EShardMotionState::Recalled) ? 3.5 : (1.0 + 0.6 * Link.Strain);
			Chip.SpinAngle += Chip.SpinSpeed * SpinMul * ClampedDt;
			Chip.CoreGlow = Link.HierarchyGain * Link.Health * (1.0f + 0.45f * Link.Strain);
		}
		else if (Chip.bActive)
		{
			if (!Chip.bDetached)
			{
				Chip.bDetached = true;
				Chip.FallAge = 0.0;
				Chip.CoreGlow = 0.0f;
				Chip.Velocity = Chip.Velocity * 0.45 + FVector(Random.FRandRange(-40.0,40.0),
					Random.FRandRange(-40.0,40.0), Random.FRandRange(-15.0,25.0)) * SafeScale;
			}
			Chip.FallAge += ClampedDt;
			Chip.SpinAngle += FMath::Max(Chip.SpinSpeed * 5.0, 2.2) * ClampedDt;
			Chip.Velocity.Z += PebbleGravityCm * SafeScale * ClampedDt;
			Chip.WorldPos += Chip.Velocity * ClampedDt;
			Chip.CoreGlow = 0.0f;
			if (Chip.FallAge >= PebbleFallLifeSeconds)
			{
				Chip.bActive = false;
			}
		}
	}

	// Velocity-gated dust shedding from underside points (only while alive).
	if (ClampedDt > 0.0)
	{
		for (int32 Index = 0; Index < DustEmitters.Num(); ++Index)
		{
			FDustEmitterState& Emitter = DustEmitters[Index];
			const FDustSource& Source = DustSources[Index];
			FVector BoneVelocity = FVector::ZeroVector;
			double NormalizedAccel = 0.0;
			if (Emitter.bHasPrev && !bTeleported)
			{
				BoneVelocity = (Source.Position - Emitter.PrevPosition) / ClampedDt;
				NormalizedAccel = (BoneVelocity - Emitter.PrevVelocity).Size() / (ClampedDt * SafeScale);
			}
			Emitter.PrevPosition = Source.Position;
			Emitter.PrevVelocity = BoneVelocity;
			Emitter.bHasPrev = true;
			if (!bAlive || DustRate <= 0.0f) { continue; }
			const double NormalizedSpeed = BoneVelocity.Size() / SafeScale;
			const double SpeedNorm = FMath::Clamp(
				(NormalizedSpeed - MotionSpeedFloorCmPerSec) / MotionSpeedSpanCmPerSec,0.0,2.5);
			const double MotionRate = MotionDustBoost * FMath::Pow(SpeedNorm,1.3);
			const double JoltNorm = FMath::Clamp(
				(NormalizedAccel - JoltAccelFloorCmPerSecSq) / JoltAccelSpanCmPerSecSq,0.0,1.5);
			const double Rate = static_cast<double>(DustRate) *
				(BaseIdleDustRate + MotionRate + JoltDustBoost * JoltNorm);
			Emitter.Accumulator += Rate * ClampedDt;
			int32 SpawnedThisStep = 0;
			while (Emitter.Accumulator >= 1.0 && SpawnedThisStep < 4)
			{
				Emitter.Accumulator -= 1.0;
				SpawnDustPuff(Source,BoneVelocity,SafeScale);
				++SpawnedThisStep;
			}
			Emitter.Accumulator = FMath::Min(Emitter.Accumulator,1.5);
		}
	}

	// Integrate existing world-space dust puffs under gravity, drag and wind.
	for (int32 Index = DustPuffs.Num() - 1; Index >= 0; --Index)
	{
		FDustPuff& Puff = DustPuffs[Index];
		Puff.Age += ClampedDt;
		if (Puff.Age >= Puff.Lifetime)
		{
			DustPuffs.RemoveAtSwap(Index);
			continue;
		}
		const FVector Accel(WindAccelCm.X,WindAccelCm.Y,WindAccelCm.Z + Puff.GravityCm);
		const double Keep = FMath::Pow(FMath::Clamp(1.0 - Puff.Drag,0.05,1.0),ClampedDt);
		Puff.Velocity = Puff.Velocity * Keep + Accel * ClampedDt;
		Puff.Position += Puff.Velocity * ClampedDt;
		Puff.RollRadians += Puff.RollSpeed * ClampedDt;
	}
}

void FAcCreatureBindingsSim::GetVortexRibbons(float WidthCm, double Scale, TArray<FVortexRibbonInstance>& OutRibbons) const
{
	OutRibbons.Reset();
	if (WidthCm <= 0.0f) { return; }
	const double SafeScale = FMath::Max(Scale,0.05);
	for (const FVortexRibbon& Puff : VortexRibbons)
	{
		if (!Puff.bActive || !LinkStates.IsValidIndex(Puff.LinkIndex)) { continue; }
		const FLinkState& Link = LinkStates[Puff.LinkIndex];
		if (Link.Health <= 0.01f) { continue; }

		const FVector Delta = Link.PointB - Link.PointA;
		const double Gap = FMath::Max(Delta.Size(),MinLinkGapCm * SafeScale);
		const FVector Axis = Delta / Gap;
		FVector Center;
		if (Puff.SlotInLink == 1 && Gap > Link.RestLengthCm * 1.25)
		{
			// Socket core stays seated right against Rock A during extended punches.
			Center = Link.PointA + Axis * (Link.RestLengthCm * 0.24);
		}
		else if (Puff.SlotInLink == 2 && Gap > Link.RestLengthCm * 1.25)
		{
			// Socket core stays seated right against Rock B during extended punches.
			Center = Link.PointB - Axis * (Link.RestLengthCm * 0.24);
		}
		else
		{
			Center = FMath::Lerp(Link.PointA,Link.PointB,Puff.AnchorShare);
		}
		// Recessed compact core glow tucked INSIDE the fractured stone cluster so it shines through cracks, not as yellow balls.
		const double Pulse = 0.88 + 0.14 * FMath::Sin(ElapsedSeconds * 2.1 + Puff.PulsePhase);
		const double BaseRad = FMath::Clamp(static_cast<double>(WidthCm) * 0.48 + Link.RestLengthCm * 0.16, 6.0, 11.8);
		const double StretchDim = (Puff.SlotInLink == 0 && Gap > Link.RestLengthCm * 1.35)
			? FMath::Clamp(1.35 * Link.RestLengthCm / Gap, 0.20, 1.0) : 1.0;

		FVortexRibbonInstance& Out = OutRibbons.AddDefaulted_GetRef();
		Out.Center = Center;
		Out.RadiusCm = BaseRad * Puff.RadiusScale * SafeScale * (0.95 + 0.06 * Pulse);
		Out.Alpha = static_cast<float>(Link.Health * Link.HierarchyGain * StretchDim * Pulse *
			(Puff.CoreHeat > 0.6f ? 0.52 : 0.34) * (1.0 + 0.40 * Link.Strain));
		Out.Seed = Puff.Seed;
		Out.CoreHeat = Puff.CoreHeat;
		Out.PulsePhase = Puff.PulsePhase;
	}
}

void FAcCreatureBindingsSim::GetVortexMotes(double Scale, TArray<FVortexMoteInstance>& OutMotes) const
{
	OutMotes.Reset();
	const double SafeScale = FMath::Max(Scale,0.05);
	for (const FVortexMote& Mote : VortexMotes)
	{
		if (!Mote.bActive || !LinkStates.IsValidIndex(Mote.LinkIndex)) { continue; }
		const FLinkState& Link = LinkStates[Mote.LinkIndex];
		if (Link.Health <= 0.01f) { continue; }
		const double T = FMath::Clamp(Mote.Age / FMath::Max(Mote.Lifetime,0.05),0.0,1.0);
		const double FadeIn = FMath::Clamp(T / 0.20,0.0,1.0);
		const double FadeOut = FMath::Pow(FMath::Clamp(1.0 - T,0.0,1.0),1.3);
		const double Twinkle = 0.40 + 0.60 * FMath::Pow(0.5 + 0.5 * FMath::Sin(ElapsedSeconds * 7.5 + Mote.Seed * 41.0),2.0);
		const double Alpha = FadeIn * FadeOut * Twinkle * Link.Health * Link.HierarchyGain * (0.75 + 0.5 * Link.Strain);
		if (Alpha <= 0.02) { continue; }

		FVortexMoteInstance& Out = OutMotes.AddDefaulted_GetRef();
		Out.Center = Mote.WorldPos;
		Out.RadiusCm = static_cast<double>(Mote.SizeCm) * SafeScale * FMath::Lerp(1.0,0.60,T);
		Out.Alpha = static_cast<float>(Alpha);
		Out.Seed = Mote.Seed;
	}
}

void FAcCreatureBindingsSim::GetPebbles(double Scale, TArray<FPebbleInstance>& OutPebbles) const
{
	OutPebbles.Reset();
	for (const FPebble& Chip : Pebbles)
	{
		if (!Chip.bActive) { continue; }
		const FQuat Rot = (FQuat(Chip.SpinAxis,Chip.SpinAngle) * Chip.BaseOrientation).GetNormalized();
		const double Shrink = Chip.bDetached ? FMath::Clamp(1.0 - Chip.FallAge / PebbleFallLifeSeconds,0.0,1.0) : 1.0;

		FVector CoreGlowLocal = FVector::ZeroVector;
		if (!Chip.bDetached && Chip.CoreGlow > 0.01f && LinkStates.IsValidIndex(Chip.LinkIndex))
		{
			const FLinkState& Link = LinkStates[Chip.LinkIndex];
			const FVector CoreCenter = FMath::Lerp(Link.PointA,Link.PointB,
				FMath::Clamp(Chip.TargetAxialT,0.20,0.80));
			const FVector ToCoreWorld = (CoreCenter - Chip.WorldPos).GetSafeNormal(UE_SMALL_NUMBER,FVector::DownVector);
			const double Dist = FVector::Dist(CoreCenter,Chip.WorldPos);
			const double Prox = FMath::Clamp(1.15 - Dist / (26.0 * FMath::Max(Scale,0.05)), 0.35, 1.15);
			CoreGlowLocal = Rot.UnrotateVector(ToCoreWorld) * (Chip.CoreGlow * Prox);
		}

		FPebbleInstance& Out = OutPebbles.AddDefaulted_GetRef();
		Out.Center = Chip.WorldPos;
		Out.Rotation = Rot;
		Out.ScaleCm = Chip.AspectCm * (Scale * Shrink);
		Out.Seed = Chip.Seed;
		Out.CoreGlowLocal = CoreGlowLocal;
	}
}

void FAcCreatureBindingsSim::GetDust(TArray<FDustInstance>& OutDust) const
{
	OutDust.Reset();
	OutDust.Reserve(DustPuffs.Num());
	for (const FDustPuff& Puff : DustPuffs)
	{
		const double T = FMath::Clamp(Puff.Age / FMath::Max(Puff.Lifetime,0.05),0.0,1.0);
		const double FadeIn = FMath::Clamp(T / 0.14,0.0,1.0);
		const double FadeOut = FMath::Pow(FMath::Clamp(1.0 - T,0.0,1.0),1.35);
		const float Opacity = static_cast<float>(Puff.PeakOpacity * FadeIn * FadeOut);
		if (Opacity <= 0.01f) { continue; }
		FDustInstance& Out = OutDust.AddDefaulted_GetRef();
		Out.Center = Puff.Position;
		Out.RadiusCm = FMath::Lerp(Puff.StartRadiusCm,Puff.EndRadiusCm,FMath::Pow(T,0.7));
		Out.RollRadians = Puff.RollRadians;
		Out.NormalizedAge = static_cast<float>(T);
		Out.Seed = Puff.Seed;
		Out.Opacity = Opacity;
		Out.GritFactor = Puff.GritFactor;
	}
}

int32 FAcCreatureBindingsSim::NumIntactLinks() const
{
	int32 Count = 0;
	for (const FLinkState& Link : LinkStates)
	{
		if (Link.bIntact) { ++Count; }
	}
	return Count;
}

int32 FAcCreatureBindingsSim::NumVortexRibbons() const
{
	int32 Count = 0;
	for (const FVortexRibbon& Ribbon : VortexRibbons)
	{
		if (Ribbon.bActive) { ++Count; }
	}
	return Count;
}

int32 FAcCreatureBindingsSim::NumActivePebbles() const
{
	int32 Count = 0;
	for (const FPebble& Chip : Pebbles)
	{
		if (Chip.bActive) { ++Count; }
	}
	return Count;
}
