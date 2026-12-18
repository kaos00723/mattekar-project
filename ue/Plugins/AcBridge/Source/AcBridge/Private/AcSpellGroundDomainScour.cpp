#include "AcSpellGroundDomain.h"

#include "AcAssetLibrary.h"
#include "AcBridgeLog.h"
#include "AcEnvironmentSpatialService.h"
#include "AcSpellWakeDomain.h"
#include "AcSpringPetalDomain.h"
#include "AcWorldStreamer.h"
#include "Engine/World.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"

// Max straight segment length before starting a new scour capsule, cm: short enough that a flying bolt's
// wake unzips as a rolling ease-out shockwave behind it while fitting inside the 16-slot High / 8-slot Low cap.
static constexpr double AcSpellGroundMaxTrackSegmentCm = 420.0;
// Ease-out blast expansion durations (seconds) for cast rings, track segments, impact craters and area blasts.
static constexpr double AcSpellGroundCastExpandSeconds = 0.36;
static constexpr double AcSpellGroundTrackExpandSeconds = 0.20;
static constexpr double AcSpellGroundCraterExpandSeconds = 0.24;
static constexpr double AcSpellGroundAreaBlastExpandSeconds = 0.34;
// Launch cluster window for detecting simultaneous Ring, Blast, Volley and Wall launches.
static constexpr double AcSpellGroundLaunchClusterWindowSeconds = 0.35;
static constexpr double AcSpellGroundLaunchClusterReachCm = 480.0;

AcSpellGround::FScourMetrics AcSpellGround::ComputeWarCastRingMetrics(float WakeStrength, float WakeReachCm)
{
	const float SafeStrength = FMath::Max(WakeStrength, 0.8f);
	const float SafeReach = FMath::Max(WakeReachCm, 140.0f);
	FScourMetrics Metrics;
	Metrics.RadiusCm = FMath::Clamp(215.0f + 38.0f * SafeStrength + 0.12f * SafeReach, 235.0f, 360.0f);
	Metrics.Strength = FMath::Clamp(0.84f + 0.08f * SafeStrength, 0.84f, 1.0f);
	Metrics.ParticleScale = FMath::Clamp(0.95f + 0.20f * SafeStrength, 0.95f, 1.45f);
	return Metrics;
}

AcSpellGround::FScourMetrics AcSpellGround::ComputeAuraScourMetrics(float Level, bool bHarmful)
{
	const float ClampedLevel = FMath::Clamp(Level, 0.0f, 1.0f);
	FScourMetrics Metrics;
	Metrics.RadiusCm = bHarmful ? FMath::Lerp(135.0f, 195.0f, ClampedLevel) : FMath::Lerp(110.0f, 165.0f, ClampedLevel);
	Metrics.Strength = bHarmful ? FMath::Lerp(0.52f, 0.72f, ClampedLevel) : FMath::Lerp(0.38f, 0.58f, ClampedLevel);
	Metrics.ParticleScale = bHarmful ? FMath::Lerp(0.70f, 0.95f, ClampedLevel) : FMath::Lerp(0.55f, 0.78f, ClampedLevel);
	return Metrics;
}

AcSpellGround::FLaunchClusterResult AcSpellGround::ClassifyLaunchCluster(TConstArrayView<FLaunchClusterSample> Samples)
{
	FLaunchClusterResult Result;
	Result.Count = Samples.Num();
	if (Samples.Num() < 3)
	{
		return Result;
	}
	FVector Centroid = FVector::ZeroVector;
	FVector2D SumDir = FVector2D::ZeroVector;
	for (const FLaunchClusterSample& Sample : Samples)
	{
		Centroid += Sample.StartAbsoluteCm;
		SumDir += Sample.Direction2D.GetSafeNormal();
	}
	Centroid /= static_cast<double>(Samples.Num());
	Result.CenterAbsoluteCm = Centroid;

	float MinDot = 1.0f;
	for (int32 I = 0; I < Samples.Num(); ++I)
	{
		const FVector2D DirI = Samples[I].Direction2D.GetSafeNormal();
		if (DirI.IsNearlyZero())
		{
			continue;
		}
		for (int32 J = I + 1; J < Samples.Num(); ++J)
		{
			const FVector2D DirJ = Samples[J].Direction2D.GetSafeNormal();
			if (!DirJ.IsNearlyZero())
			{
				MinDot = FMath::Min(MinDot, static_cast<float>(FVector2D::DotProduct(DirI, DirJ)));
			}
		}
	}
	if (MinDot < -0.35f)
	{
		// Opposing outward directions around a common center: 360-degree Ring spell.
		Result.Shape = ELaunchClusterShape::Ring;
		Result.SpanStartAbsoluteCm = Centroid;
		Result.SpanEndAbsoluteCm = Centroid;
		return Result;
	}
	// Multiple bolts flying forward in a Blast fan, Volley or Wall line: compute the lateral span across the front.
	Result.Shape = ELaunchClusterShape::BlastOrWall;
	const FVector2D Forward = SumDir.IsNearlyZero() ? FVector2D::UnitX() : SumDir.GetSafeNormal();
	const FVector2D Right(-Forward.Y, Forward.X);
	double MinLat = 0.0;
	double MaxLat = 0.0;
	for (const FLaunchClusterSample& Sample : Samples)
	{
		const FVector2D Delta(Sample.StartAbsoluteCm.X - Centroid.X, Sample.StartAbsoluteCm.Y - Centroid.Y);
		const double Lat = FVector2D::DotProduct(Delta, Right);
		MinLat = FMath::Min(MinLat, Lat);
		MaxLat = FMath::Max(MaxLat, Lat);
	}
	// Clamp lateral swath to one capsule segment and nudge slightly ahead of the caster into the blast path.
	MinLat = FMath::Clamp(MinLat, -210.0, 0.0);
	MaxLat = FMath::Clamp(MaxLat, 0.0, 210.0);
	const FVector AheadOffset(Forward.X * 130.0, Forward.Y * 130.0, 0.0);
	Result.SpanStartAbsoluteCm = Centroid + AheadOffset + FVector(Right.X * MinLat, Right.Y * MinLat, 0.0);
	Result.SpanEndAbsoluteCm = Centroid + AheadOffset + FVector(Right.X * MaxLat, Right.Y * MaxLat, 0.0);
	return Result;
}
void AcSpellGround::SelectNearestEvents(TConstArrayView<FVector> Positions, const FVector& Eye, double ReachCm,
	int32 Cap, TArray<int32>& OutIndices)
{
	OutIndices.Reset();
	const double ReachSq = FMath::Square(ReachCm);
	for (int32 Index = 0; Index < Positions.Num(); ++Index)
	{
		if (FVector::DistSquared(Positions[Index], Eye) <= ReachSq)
		{
			OutIndices.Add(Index);
		}
	}
	if (OutIndices.Num() > Cap)
	{
		OutIndices.Sort([&Positions, &Eye](int32 Left, int32 Right)
		{
			return FVector::DistSquared(Positions[Left], Eye) < FVector::DistSquared(Positions[Right], Eye);
		});
		OutIndices.SetNum(FMath::Max(Cap, 0));
		// Back in arrival order, so a bolt's steps in one frame still extend its track from start to end.
		OutIndices.Sort();
	}
}

// Speed at which a track capsule's leading tip sweeps smoothly to its latest observed position (1/s).
static constexpr float AcSpellGroundTipSweepSpeed = 28.0f;
// Speed at which an active cast ring eases smoothly outward toward its latest windup target radius (1/s).
static constexpr float AcSpellGroundCastRingInterpSpeed = 8.5f;

// A quarter of the pool kept free or fading, so a ring's burst of strikes rarely has to cut a clearing off (#8622).
static int32 AcSpellGroundScourHeadroom(int32 Limit)
{
	return FMath::Max(1, Limit / 4);
}

// Distance from the camera that counts as one second of extra age when choosing which clearing retires first: one
// 20 m away gives way before one struck twenty seconds earlier at the player's feet.
static constexpr double AcSpellGroundRetireCmPerSecond = 100.0;

// How far a clearing may widen to take in a strike merged into it.
static constexpr float AcSpellGroundAbsorbGrowth = 1.25f;
// Strikes on another level (a bridge, a terrace) never merge into a clearing below.
static constexpr double AcSpellGroundAbsorbMaxDz = 95.0;

bool UAcSpellGroundDomain::IsScourFree(const FScourRecord& Record, double Now)
{
	const double Age = Now - Record.StartSeconds;
	return Record.Kind == EScourKind::None || Record.StartSeconds < 0.0 || Age < 0.0 || Age >= Record.LifeSeconds;
}

bool UAcSpellGroundDomain::IsScourFading(const FScourRecord& Record, double Now)
{
	return !IsScourFree(Record, Now) &&
		Record.StartSeconds + Record.LifeSeconds - Now <= AcSpellGround::RetireFadeSeconds + 1e-3;
}

bool UAcSpellGroundDomain::IsScourPoolTight(double Now, int32 Limit) const
{
	const int32 Clamped = FMath::Clamp(Limit, 1, ScourCount);
	int32 Free = 0;
	for (int32 Index = 0; Index < Clamped; ++Index)
	{
		Free += IsScourFree(Scours[Index], Now) ? 1 : 0;
	}
	return Free < AcSpellGroundScourHeadroom(Clamped);
}

double UAcSpellGroundDomain::ScourRetireScore(const FScourRecord& Record, double Now) const
{
	const double Age = Now - Record.StartSeconds;
	if (!bHaveScourFocus)
	{
		return Age;
	}
	const FVector Mid = 0.5 * (Record.StartAbsoluteCm + Record.TargetEndAbsoluteCm);
	return Age + FVector::Dist2D(Mid, ScourFocusAbsCm) / AcSpellGroundRetireCmPerSecond;
}

int32 UAcSpellGroundDomain::AllocateScourSlot(double Now, int32 ActiveCap)
{
	const int32 Limit = FMath::Clamp(ActiveCap, 1, ScourCount);
	// Only a slot whose clearing has fully refilled: overwriting one still showing, even faintly, pops the snow back
	// in a frame (#8622).
	int32 Chosen = INDEX_NONE;
	for (int32 Index = 0; Index < Limit; ++Index)
	{
		if (IsScourFree(Scours[Index], Now))
		{
			Chosen = Index;
			break;
		}
	}
	if (Chosen != INDEX_NONE)
	{
		Scours[Chosen] = FScourRecord{};
	}

	// Keep headroom: fade the first to retire out now, so the next strikes take their slots once they have refilled
	// instead of cutting a young clearing off.
	int32 FreeOrFading = 0;
	for (int32 Index = 0; Index < Limit; ++Index)
	{
		if (Index != Chosen && (IsScourFree(Scours[Index], Now) || IsScourFading(Scours[Index], Now)))
		{
			++FreeOrFading;
		}
	}
	for (int32 Deficit = AcSpellGroundScourHeadroom(Limit) - FreeOrFading; Deficit > 0; --Deficit)
	{
		int32 Retiring = INDEX_NONE;
		double RetiringScore = 0.0;
		for (int32 Index = 0; Index < Limit; ++Index)
		{
			const FScourRecord& Record = Scours[Index];
			if (Index == Chosen || IsScourFree(Record, Now) || IsScourFading(Record, Now))
			{
				continue;
			}
			const double Score = ScourRetireScore(Record, Now);
			if (Retiring == INDEX_NONE || Score > RetiringScore)
			{
				Retiring = Index;
				RetiringScore = Score;
			}
		}
		if (Retiring == INDEX_NONE)
		{
			break;
		}
		// Compress the rest of its refill into the fade, continuing from where it is: a clearing still in its hold
		// starts healing now, one already healing heals faster.
		FScourRecord& Record = Scours[Retiring];
		const double Progress = FMath::Clamp((Now - Record.StartSeconds) / Record.LifeSeconds, 0.25, 0.99);
		Record.LifeSeconds = AcSpellGround::RetireFadeSeconds / (1.0 - Progress);
		Record.StartSeconds = Now - Progress * Record.LifeSeconds;
	}
	return Chosen;
}

UAcSpellGroundDomain::FScourRecord& UAcSpellGroundDomain::ClaimScourRecord(double Now, int32 ActiveCap)
{
	// Stamps already waiting go first: a new one never takes a slot ahead of them.
	AdmitPendingScours(Now, ActiveCap);
	if (PendingScours.IsEmpty())
	{
		const int32 Slot = AllocateScourSlot(Now, ActiveCap);
		if (Slot != INDEX_NONE)
		{
			return Scours[Slot];
		}
	}
	// Every clearing is still visible: this one waits for the first to finish fading. The oldest waiting gives way
	// past a full pool's worth; it has not shown yet, so nothing pops.
	if (PendingScours.Num() >= ScourCount)
	{
		PendingScours.RemoveAt(0);
	}
	return PendingScours.AddDefaulted_GetRef();
}

void UAcSpellGroundDomain::AdmitPendingScours(double Now, int32 Limit)
{
	// A stamp that waited out its whole life never shows.
	PendingScours.RemoveAll([Now](const FScourRecord& Record) { return IsScourFree(Record, Now); });
	while (!PendingScours.IsEmpty())
	{
		const int32 Slot = AllocateScourSlot(Now, Limit);
		if (Slot == INDEX_NONE)
		{
			return;
		}
		// Its refill keeps the schedule it was struck with; only its opening sweep starts now, as it first shows.
		Scours[Slot] = PendingScours[0];
		Scours[Slot].BirthSeconds = Now;
		PendingScours.RemoveAt(0);
	}
}

bool UAcSpellGroundDomain::AbsorbScour(const FVector& StartGroundAbsCm, const FVector& EndGroundAbsCm, float RadiusCm,
	float Strength, double LifeSeconds, double Now, int32 Limit)
{
	const int32 Clamped = FMath::Clamp(Limit, 1, ScourCount);
	const FVector Start2D(StartGroundAbsCm.X, StartGroundAbsCm.Y, 0.0);
	const FVector End2D(EndGroundAbsCm.X, EndGroundAbsCm.Y, 0.0);
	const double GroundZ = 0.5 * (StartGroundAbsCm.Z + EndGroundAbsCm.Z);
	int32 Host = INDEX_NONE;
	double HostReach = 0.0;
	double HostFit = TNumericLimits<double>::Max();
	for (int32 Index = 0; Index < Clamped; ++Index)
	{
		const FScourRecord& Record = Scours[Index];
		// A cast ring keeps a lighter eye under the caster, so a strike inside it would lose its clearing.
		if (IsScourFree(Record, Now) || IsScourFading(Record, Now) || Record.Kind == EScourKind::CastRing ||
			!(Record.TargetRadiusCm > 1.0f) || FMath::Abs(Record.GroundZ - GroundZ) > AcSpellGroundAbsorbMaxDz)
		{
			continue;
		}
		const FVector A(Record.StartAbsoluteCm.X, Record.StartAbsoluteCm.Y, 0.0);
		const FVector B(Record.TargetEndAbsoluteCm.X, Record.TargetEndAbsoluteCm.Y, 0.0);
		const double Reach = FMath::Max(FMath::PointDistToSegment(Start2D, A, B), FMath::PointDistToSegment(End2D, A, B));
		const double Fit = Reach / Record.TargetRadiusCm;
		if (Fit <= 1.0 && Fit < HostFit)
		{
			Host = Index;
			HostReach = Reach;
			HostFit = Fit;
		}
	}
	if (Host == INDEX_NONE)
	{
		return false;
	}
	FScourRecord& Record = Scours[Host];
	Record.TargetRadiusCm = FMath::Max(Record.TargetRadiusCm,
		FMath::Min(static_cast<float>(HostReach) + 0.6f * RadiusCm, Record.TargetRadiusCm * AcSpellGroundAbsorbGrowth));
	Record.InitialStrength = FMath::Max(Record.InitialStrength, FMath::Clamp(Strength, 0.0f, 1.0f));
	// Struck again: the clearing restarts its full refill (its own kind's, or the merged strike's if longer).
	const double HostLifeSeconds = Record.Kind == EScourKind::FlightTrack ? AcSpellGround::TrackLifeSeconds
		: AcSpellGround::CraterLifeSeconds;
	Record.StartSeconds = Now;
	Record.LifeSeconds = FMath::Max(LifeSeconds, HostLifeSeconds);
	return true;
}

float UAcSpellGroundDomain::FindCastRingCurrentRadius(uint64 CasterKey) const
{
	if (CasterKey == 0)
	{
		return 0.0f;
	}
	for (const FScourRecord& Record : Scours)
	{
		if (Record.Kind == EScourKind::CastRing && Record.MergeKey == CasterKey)
		{
			return Record.CurrentRadiusCm;
		}
	}
	return 0.0f;
}

void UAcSpellGroundDomain::StampCastRingScour(uint64 CasterKey, const FVector& GroundAbsCm, float RadiusCm,
	float Strength, double Now, int32 ActiveCap, const FVector2D& Direction)
{
	if (!(RadiusCm > 1.0f) || !(Strength > 0.0f))
	{
		return;
	}
	const int32 Limit = FMath::Clamp(ActiveCap, 1, ScourCount);
	if (CasterKey != 0)
	{
		for (int32 Index = 0; Index < Limit; ++Index)
		{
			FScourRecord& Record = Scours[Index];
			if (Record.Kind == EScourKind::CastRing && Record.MergeKey == CasterKey &&
				Now - Record.StartSeconds >= 0.0 && Now - Record.StartSeconds < 4.5 &&
				FVector::DistSquared2D(Record.StartAbsoluteCm, GroundAbsCm) <= FMath::Square(320.0))
			{
				Record.StartAbsoluteCm = GroundAbsCm;
				Record.CurrentEndAbsoluteCm = GroundAbsCm;
				Record.TargetEndAbsoluteCm = GroundAbsCm;
				Record.GroundZ = GroundAbsCm.Z;
				Record.TargetRadiusCm = FMath::Max(Record.TargetRadiusCm, RadiusCm);
				Record.InitialStrength = FMath::Max(Record.InitialStrength, FMath::Clamp(Strength, 0.0f, 1.0f));
				Record.StartSeconds = Now;
				Record.LifeSeconds = AcSpellGround::CastRingLifeSeconds;
				return;
			}
		}
	}
	FScourRecord& Slot = ClaimScourRecord(Now, Limit);
	Slot = FScourRecord{};
	Slot.StartAbsoluteCm = GroundAbsCm;
	Slot.CurrentEndAbsoluteCm = GroundAbsCm;
	Slot.TargetEndAbsoluteCm = GroundAbsCm;
	Slot.GroundZ = GroundAbsCm.Z;
	Slot.BirthSeconds = Now;
	Slot.StartSeconds = Now;
	Slot.LifeSeconds = AcSpellGround::CastRingLifeSeconds;
	Slot.ExpandSeconds = AcSpellGroundCastExpandSeconds;
	Slot.StartRadiusCm = FMath::Min(RadiusCm * 0.30f, 45.0f);
	Slot.CurrentRadiusCm = Slot.StartRadiusCm;
	Slot.TargetRadiusCm = RadiusCm;
	Slot.InitialStrength = FMath::Clamp(Strength, 0.0f, 1.0f);
	Slot.RingInnerRatio = 0.30f;
	Slot.BlastDirection = Direction;
	Slot.MergeKey = CasterKey;
	Slot.Kind = EScourKind::CastRing;
}

void UAcSpellGroundDomain::StampTrackScour(uint32 ObjectId, const FVector& StartGroundAbsCm,
	const FVector& EndGroundAbsCm, float RadiusCm, float Strength, double Now, int32 ActiveCap, bool bLaunch)
{
	if (!(RadiusCm > 1.0f) || !(Strength > 0.0f))
	{
		return;
	}
	const int32 Limit = FMath::Clamp(ActiveCap, 1, ScourCount);
	const uint64 Key = static_cast<uint64>(ObjectId);
	// In a tight pool a bolt keeps extending its one capsule rather than opening a slot per segment.
	const bool bTight = IsScourPoolTight(Now, Limit);
	if (Key != 0)
	{
		for (int32 Index = 0; Index < Limit; ++Index)
		{
			FScourRecord& Record = Scours[Index];
			if (Record.Kind != EScourKind::FlightTrack || Record.MergeKey != Key)
			{
				continue;
			}
			const double Age = Now - Record.StartSeconds;
			if (Age < 0.0 || Age > 2.0)
			{
				continue;
			}
			if (FVector::DistSquared2D(Record.TargetEndAbsoluteCm, StartGroundAbsCm) > FMath::Square(140.0) ||
				FMath::Abs(Record.GroundZ - EndGroundAbsCm.Z) > 95.0)
			{
				continue;
			}
			const FVector2D Existing(Record.TargetEndAbsoluteCm.X - Record.StartAbsoluteCm.X,
				Record.TargetEndAbsoluteCm.Y - Record.StartAbsoluteCm.Y);
			const FVector2D NewTotal(EndGroundAbsCm.X - Record.StartAbsoluteCm.X,
				EndGroundAbsCm.Y - Record.StartAbsoluteCm.Y);
			const double ExistingLen = Existing.Size();
			const double NewLen = NewTotal.Size();
			if (NewLen > AcSpellGroundMaxTrackSegmentCm && !bTight)
			{
				continue;
			}
			const FVector2D Step(EndGroundAbsCm.X - Record.TargetEndAbsoluteCm.X,
				EndGroundAbsCm.Y - Record.TargetEndAbsoluteCm.Y);
			const double StepLen = Step.Size();
			const bool bAligned = ExistingLen < 40.0 || StepLen < 1.0 ||
				FVector2D::DotProduct(Existing / ExistingLen, Step / StepLen) >= 0.97;
			if (!bAligned)
			{
				continue;
			}
			Record.TargetEndAbsoluteCm = EndGroundAbsCm;
			Record.GroundZ = 0.5 * (Record.GroundZ + EndGroundAbsCm.Z);
			Record.TargetRadiusCm = FMath::Max(Record.TargetRadiusCm, RadiusCm);
			Record.InitialStrength = FMath::Clamp(Strength, 0.0f, 1.0f);
			Record.StartSeconds = Now;
			Record.LifeSeconds = AcSpellGround::TrackLifeSeconds;
			return;
		}
	}
	if (bTight && AbsorbScour(StartGroundAbsCm, EndGroundAbsCm, RadiusCm, Strength, AcSpellGround::TrackLifeSeconds, Now,
		Limit))
	{
		return;
	}
	FScourRecord& Slot = ClaimScourRecord(Now, Limit);
	Slot = FScourRecord{};
	Slot.StartAbsoluteCm = StartGroundAbsCm;
	// Start the leading tip partway into the step so the very first frame reads responsive while still sweeping smoothly.
	Slot.CurrentEndAbsoluteCm = FMath::Lerp(StartGroundAbsCm, EndGroundAbsCm, 0.35);
	Slot.TargetEndAbsoluteCm = EndGroundAbsCm;
	Slot.GroundZ = 0.5 * (StartGroundAbsCm.Z + EndGroundAbsCm.Z);
	Slot.BirthSeconds = Now;
	Slot.StartSeconds = Now;
	Slot.LifeSeconds = AcSpellGround::TrackLifeSeconds;
	Slot.ExpandSeconds = AcSpellGroundTrackExpandSeconds;
	Slot.StartRadiusCm = FMath::Max(24.0f, RadiusCm * 0.24f);
	Slot.CurrentRadiusCm = Slot.StartRadiusCm;
	Slot.TargetRadiusCm = RadiusCm;
	Slot.InitialStrength = FMath::Clamp(Strength, 0.0f, 1.0f);
	Slot.RingInnerRatio = 0.0f;
	// Keep the first sample when the tip climbs or descends. Only the launch segment flares.
	Slot.TrackStartStrength = Slot.InitialStrength * (bLaunch ? 1.38f : 1.0f);
	Slot.MergeKey = Key;
	Slot.Kind = EScourKind::FlightTrack;
}

void UAcSpellGroundDomain::StampCraterScour(const FVector& GroundAbsCm, float RadiusCm, float Strength, double Now,
	int32 ActiveCap, const FVector& Direction)
{
	if (!(RadiusCm > 1.0f) || !(Strength > 0.0f))
	{
		return;
	}
	// A ring's strikes land inside its own blast and bolt tracks: in a tight pool they deepen those.
	if (IsScourPoolTight(Now, ActiveCap) &&
		AbsorbScour(GroundAbsCm, GroundAbsCm, RadiusCm, Strength, AcSpellGround::CraterLifeSeconds, Now, ActiveCap))
	{
		return;
	}
	FScourRecord& Slot = ClaimScourRecord(Now, ActiveCap);
	Slot = FScourRecord{};
	Slot.StartAbsoluteCm = GroundAbsCm;
	Slot.CurrentEndAbsoluteCm = GroundAbsCm;
	Slot.TargetEndAbsoluteCm = GroundAbsCm;
	Slot.GroundZ = GroundAbsCm.Z;
	Slot.BirthSeconds = Now;
	Slot.StartSeconds = Now;
	Slot.LifeSeconds = AcSpellGround::CraterLifeSeconds;
	Slot.ExpandSeconds = AcSpellGroundCraterExpandSeconds;
	Slot.StartRadiusCm = FMath::Max(40.0f, RadiusCm * 0.30f);
	Slot.CurrentRadiusCm = Slot.StartRadiusCm;
	Slot.TargetRadiusCm = RadiusCm;
	Slot.InitialStrength = FMath::Clamp(Strength, 0.0f, 1.0f);
	Slot.RingInnerRatio = 0.0f;
	Slot.MergeKey = 0;
	Slot.BlastDirection = FVector2D(Direction).GetSafeNormal();
	Slot.Kind = EScourKind::ImpactCrater;
}

bool UAcSpellGroundDomain::StampAreaBlastScour(const FVector& StartGroundAbsCm, const FVector& EndGroundAbsCm,
	float RadiusCm, float Strength, double Now, int32 ActiveCap)
{
	if (!(RadiusCm > 1.0f) || !(Strength > 0.0f))
	{
		return false;
	}
	const int32 Limit = FMath::Clamp(ActiveCap, 1, ScourCount);
	const FVector Mid = 0.5 * (StartGroundAbsCm + EndGroundAbsCm);
	for (int32 Index = 0; Index < Limit; ++Index)
	{
		FScourRecord& Record = Scours[Index];
		const FVector RecordMid = 0.5 * (Record.StartAbsoluteCm + Record.TargetEndAbsoluteCm);
		if (Record.Kind == EScourKind::AreaBlast &&
			Now - Record.StartSeconds >= 0.0 && Now - Record.StartSeconds <= 0.65 &&
			FVector::DistSquared2D(RecordMid, Mid) <= FMath::Square(340.0))
		{
			Record.StartAbsoluteCm = StartGroundAbsCm;
			Record.CurrentEndAbsoluteCm = EndGroundAbsCm;
			Record.TargetEndAbsoluteCm = EndGroundAbsCm;
			Record.GroundZ = Mid.Z;
			Record.TargetRadiusCm = FMath::Max(Record.TargetRadiusCm, RadiusCm);
			Record.InitialStrength = FMath::Max(Record.InitialStrength, FMath::Clamp(Strength, 0.0f, 1.0f));
			Record.StartSeconds = Now;
			Record.LifeSeconds = AcSpellGround::CraterLifeSeconds;
			return false;
		}
	}
	// A ring cast again where the last one cleared refreshes that clearing.
	if (IsScourPoolTight(Now, Limit) &&
		AbsorbScour(Mid, Mid, RadiusCm, Strength, AcSpellGround::CraterLifeSeconds, Now, Limit))
	{
		return false;
	}
	FScourRecord& Slot = ClaimScourRecord(Now, Limit);
	Slot = FScourRecord{};
	Slot.StartAbsoluteCm = StartGroundAbsCm;
	Slot.CurrentEndAbsoluteCm = EndGroundAbsCm;
	Slot.TargetEndAbsoluteCm = EndGroundAbsCm;
	Slot.GroundZ = Mid.Z;
	Slot.BirthSeconds = Now;
	Slot.StartSeconds = Now;
	Slot.LifeSeconds = AcSpellGround::CraterLifeSeconds;
	Slot.ExpandSeconds = AcSpellGroundAreaBlastExpandSeconds;
	Slot.StartRadiusCm = FMath::Max(45.0f, RadiusCm * 0.22f);
	Slot.CurrentRadiusCm = Slot.StartRadiusCm;
	Slot.TargetRadiusCm = RadiusCm;
	Slot.InitialStrength = FMath::Clamp(Strength, 0.0f, 1.0f);
	Slot.RingInnerRatio = 0.0f;
	Slot.MergeKey = 0;
	Slot.Kind = EScourKind::AreaBlast;
	return true;
}

void UAcSpellGroundDomain::SurgeCastRingForLaunch(const FVector& GroundAbsCm, float WakeStrength, float WakeReachCm,
	float Cover, double Now, int32 ActiveCap, bool bWinter, bool bMotion, const FVector& Direction)
{
	const AcSpellGround::FScourMetrics War = AcSpellGround::ComputeWarCastRingMetrics(WakeStrength, WakeReachCm);
	const float EffectiveStrength = War.Strength * FMath::Clamp(Cover, 0.0f, 1.0f);
	if (!(EffectiveStrength > 0.0f))
	{
		return;
	}
	const int32 Limit = FMath::Clamp(ActiveCap, 1, ScourCount);
	for (int32 Index = 0; Index < Limit; ++Index)
	{
		FScourRecord& Record = Scours[Index];
		if (Record.Kind == EScourKind::CastRing &&
			Now - Record.StartSeconds >= 0.0 && Now - Record.StartSeconds <= 2.5 &&
			FVector::DistSquared2D(Record.StartAbsoluteCm, GroundAbsCm) <= FMath::Square(420.0))
		{
			Record.BlastDirection = FVector2D(Direction).GetSafeNormal();
			Record.TargetRadiusCm = FMath::Max(Record.TargetRadiusCm, War.RadiusCm);
			Record.InitialStrength = FMath::Max(Record.InitialStrength, EffectiveStrength);
			Record.StartSeconds = Now;
			Record.LifeSeconds = AcSpellGround::CastRingLifeSeconds;
			if (bWinter && bMotion && Record.MergeKey != 0)
			{
				FCastWaveState& Wave = CastWaveStates.FindOrAdd(Record.MergeKey);
				Wave.GroundAbsoluteCm = Record.StartAbsoluteCm;
				Wave.LastSurgeSeconds = Now;
				Wave.Cover = FMath::Max(Wave.Cover, Cover);
				Wave.ParticleScale = FMath::Max(Wave.ParticleScale, War.ParticleScale);
			}
			return;
		}
	}
	// A projectile spell without an earlier windup ring (e.g. a monster cast): stamp its cast ring at launch.
	const uint64 SyntheticKey = (0xE0000000ull << 32) | static_cast<uint64>(FMath::FloorToInt(GroundAbsCm.X * 0.01) & 0xFFFFu) |
		(static_cast<uint64>(FMath::FloorToInt(GroundAbsCm.Y * 0.01) & 0xFFFFu) << 16);
	StampCastRingScour(SyntheticKey, GroundAbsCm, War.RadiusCm, EffectiveStrength, Now, Limit, FVector2D(Direction).GetSafeNormal());
	if (bWinter && bMotion)
	{
		FCastWaveState& Wave = CastWaveStates.FindOrAdd(SyntheticKey);
		Wave.GroundAbsoluteCm = GroundAbsCm;
		Wave.LastSurgeSeconds = Now;
		Wave.Cover = Cover;
		Wave.ParticleScale = War.ParticleScale;
	}
}

bool UAcSpellGroundDomain::HasRecentCastRingNear(const FVector& GroundAbsCm, double Now, double RadiusCm) const
{
	const double RadiusSq = FMath::Square(RadiusCm);
	for (const FScourRecord& Record : Scours)
	{
		if (Record.Kind == EScourKind::CastRing &&
			Now - Record.StartSeconds >= 0.0 && Now - Record.StartSeconds <= 2.5 &&
			FVector::DistSquared2D(Record.StartAbsoluteCm, GroundAbsCm) <= RadiusSq)
		{
			return true;
		}
	}
	return false;
}

AcSpellGround::FLaunchClusterResult UAcSpellGroundDomain::RecordAndClassifyLaunch(uint32 ObjectId,
	const FVector& GroundAbsCm, const FVector& Direction, FName Element, double Now)
{
	RecentLaunches.RemoveAll([Now](const FRecentLaunch& Entry)
	{
		return (Now - Entry.TimeSeconds) > AcSpellGroundLaunchClusterWindowSeconds || Entry.TimeSeconds > Now + 0.1;
	});
	const FVector2D Dir2D = FVector2D(Direction.X, Direction.Y).GetSafeNormal();
	if (RecentLaunches.Num() >= 24)
	{
		RecentLaunches.RemoveAt(0);
	}
	RecentLaunches.Add({ObjectId, GroundAbsCm, Dir2D, Element, Now});

	TArray<AcSpellGround::FLaunchClusterSample, TInlineAllocator<16>> Cluster;
	const double ReachSq = FMath::Square(AcSpellGroundLaunchClusterReachCm);
	for (const FRecentLaunch& Entry : RecentLaunches)
	{
		if (Entry.Element == Element && FVector::DistSquared2D(Entry.StartGroundAbsoluteCm, GroundAbsCm) <= ReachSq)
		{
			Cluster.Add({Entry.StartGroundAbsoluteCm, Entry.Direction2D});
		}
	}
	return AcSpellGround::ClassifyLaunchCluster(Cluster);
}

void UAcSpellGroundDomain::PublishScour(UWorld* World, const FVector& Origin, double Now, float Dt, float SeasonWeight,
	int32 ActiveCap)
{
	const float SafeDt = FMath::Clamp(Dt, 0.0f, 0.1f);
	const int32 Limit = FMath::Clamp(ActiveCap, 1, ScourCount);
	PublishedScour.Slots.Reset();
	if (SeasonWeight > 0.0f)
	{
		// Expire slots above Limit smoothly if the player lowered quality mid-session.
		for (int32 Index = Limit; Index < ScourCount; ++Index)
		{
			if (Scours[Index].Kind != EScourKind::None)
			{
				Scours[Index] = FScourRecord{};
			}
		}
		AdmitPendingScours(Now, Limit);
		for (int32 Index = 0; Index < Limit; ++Index)
		{
			FScourRecord& Record = Scours[Index];
			if (Record.Kind == EScourKind::None || Record.StartSeconds < 0.0)
			{
				continue;
			}
			const double RefillAge = Now - Record.StartSeconds;
			if (RefillAge < 0.0 || RefillAge >= Record.LifeSeconds)
			{
				Record = FScourRecord{};
				continue;
			}
			const float Refill = AcSpellScour::RefillEnvelope(RefillAge, Record.LifeSeconds);
			const double BlastAge = FMath::Max(0.0, Now - Record.BirthSeconds);
			float BlastAlpha = 1.0f;
			float RimStrength = 0.35f;

			if (Record.Kind == EScourKind::CastRing)
			{
				if (SafeDt > 0.0f)
				{
					Record.CurrentRadiusCm = FMath::FInterpTo(Record.CurrentRadiusCm, Record.TargetRadiusCm,
						SafeDt, AcSpellGroundCastRingInterpSpeed);
				}
				else
				{
					const float Expand = AcSpellScour::BlastEaseOut(BlastAge, Record.ExpandSeconds);
					Record.CurrentRadiusCm = FMath::Lerp(Record.StartRadiusCm, Record.TargetRadiusCm, Expand);
				}
				const float Span = FMath::Max(1.0f, Record.TargetRadiusCm - Record.StartRadiusCm);
				const float Progress = FMath::Clamp((Record.CurrentRadiusCm - Record.StartRadiusCm) / Span, 0.0f, 1.0f);
				BlastAlpha = FMath::Lerp(0.32f, 1.0f, Progress);
				const bool bPushing = (Record.TargetRadiusCm - Record.CurrentRadiusCm) > 6.0f || RefillAge < 0.25;
				RimStrength = bPushing ? 1.0f
					: FMath::Lerp(1.0f, 0.76f, FMath::SmoothStep(0.25f, 1.15f, static_cast<float>(RefillAge)));
			}
			else
			{
				if (Record.Kind == EScourKind::FlightTrack)
				{
					if (SafeDt > 0.0f &&
						FVector::DistSquared2D(Record.CurrentEndAbsoluteCm, Record.TargetEndAbsoluteCm) > 16.0)
					{
						Record.CurrentEndAbsoluteCm = FMath::VInterpTo(Record.CurrentEndAbsoluteCm,
							Record.TargetEndAbsoluteCm, SafeDt, AcSpellGroundTipSweepSpeed);
					}
					else
					{
						Record.CurrentEndAbsoluteCm = Record.TargetEndAbsoluteCm;
					}
				}
				const float Expand = AcSpellScour::BlastEaseOut(BlastAge, Record.ExpandSeconds);
				Record.CurrentRadiusCm = FMath::Lerp(Record.StartRadiusCm, Record.TargetRadiusCm, Expand);
				const float MinAlpha = (Record.Kind == EScourKind::ImpactCrater || Record.Kind == EScourKind::AreaBlast)
					? 0.50f : 0.35f;
				BlastAlpha = FMath::Lerp(MinAlpha, 1.0f, Expand);
				RimStrength = FMath::Lerp(1.0f, 0.84f, FMath::SmoothStep(0.14f, 0.95f, static_cast<float>(BlastAge)));
			}

			const float ClampedSeason = FMath::Clamp(SeasonWeight, 0.0f, 1.0f);
			const float Envelope = BlastAlpha * Refill * ClampedSeason;
			const float Strength = Record.InitialStrength * Envelope;
			const float TrackStartStrength = Record.TrackStartStrength * Envelope;
			const float PeakStrength = FMath::Max(Strength, TrackStartStrength);
			if (PeakStrength <= 0.002f)
			{
				continue;
			}
			AcSpellScour::FSlot& Slot = PublishedScour.Slots.AddDefaulted_GetRef();
			Slot.Start = FVector2D(Record.StartAbsoluteCm.X - Origin.X, Record.StartAbsoluteCm.Y - Origin.Y);
			Slot.End = FVector2D(Record.CurrentEndAbsoluteCm.X - Origin.X, Record.CurrentEndAbsoluteCm.Y - Origin.Y);
			Slot.GroundZ = static_cast<float>(Record.GroundZ - Origin.Z);
			// A climbing tip must not shrink the already swept low end of the capsule.
			Slot.RadiusCm = AcSpellScourEffectiveRadius(Record.CurrentRadiusCm, PeakStrength);
			Slot.Strength = Strength;
			Slot.TrackStartStrength = TrackStartStrength;
			Slot.BlastDirection = Record.BlastDirection;
			Slot.RingInnerRatio = Record.RingInnerRatio;
			Slot.RimStrength = FMath::Clamp(RimStrength * Refill * ClampedSeason, 0.0f, 1.0f);
		}
		AppendWeaponMeltSlots(Origin, Now, SeasonWeight, Limit);
	}
	AcSpellScour::UpdateBounds(PublishedScour);
	const bool bHasLive = !PublishedScour.Slots.IsEmpty() && PublishedScour.BoundsRadius > 0.0f;
	if (!bHasLive && !bScourPublished)
	{
		return;
	}
	if (World && Assets && Assets->WorldOriginMPC)
	{
		if (UMaterialParameterCollectionInstance* WorldMpc = World->GetParameterCollectionInstance(Assets->WorldOriginMPC))
		{
			AcSpellScour::Write(*WorldMpc, PublishedScour);
			bScourPublished = bHasLive;
		}
	}
}

void UAcSpellGroundDomain::TickCastWaveParticles(UWorld& World, double Now, bool bWinter, bool bMotion)
{
	if (!bWinter || !bMotion)
	{
		CastWaveStates.Reset();
		return;
	}
	for (auto It = CastWaveStates.CreateIterator(); It; ++It)
	{
		FCastWaveState& Wave = It.Value();
		const double SinceSurge = Now - Wave.LastSurgeSeconds;
		if (SinceSurge < 0.0 || SinceSurge > 0.42)
		{
			It.RemoveCurrent();
			continue;
		}
		if (Wave.LastEmitSeconds >= 0.0 && (Now - Wave.LastEmitSeconds) < 0.085)
		{
			continue;
		}
		const float LiveRadius = FMath::Max(45.0f, FindCastRingCurrentRadius(It.Key()));
		// Emit two opposed radial jets right on the expanding perimeter so powder visibly blasts outward.
		for (int32 Pair = 0; Pair < 2; ++Pair)
		{
			const float Angle = Wave.AngleOffset + Pair * UE_PI;
			const FVector Outward(FMath::Cos(Angle), FMath::Sin(Angle), 0.0);
			const FVector RimPos = Wave.GroundAbsoluteCm + Outward * (LiveRadius * 0.88);
			Puff(World, RimPos, Outward, Wave.Cover, Wave.ParticleScale, EPuffMode::CastRing, 1.0f);
		}
		Wave.AngleOffset += 1.15f;
		Wave.LastEmitSeconds = Now;
	}
}

void UAcSpellGroundDomain::ProcessAuraBursts(UWorld& World, const FVector& Origin, const FVector& Eye, double Now,
	uint64 EnvironmentGeneration, float SeasonWeight, bool bWinter, bool bSpring, bool bAutumn, bool bMotion,
	bool bReport, TConstArrayView<FAcSpellAuraBurst> AuraBursts)
{
	constexpr double CameraReachSq = 4500.0 * 4500.0;
	constexpr int32 MaxAurasPerFrame = 4;
	constexpr float MinAutumnLitter = 0.05f;
	int32 Looked = 0;
	for (const FAcSpellAuraBurst& Aura : AuraBursts)
	{
		if (Looked >= MaxAurasPerFrame)
		{
			break;
		}
		if (FVector::DistSquared(Aura.AbsoluteCm, Eye) > CameraReachSq)
		{
			continue;
		}
		++Looked;
		FAcEnvironmentSpatialSampleV1 Spatial;
		double SampledZ = 0.0;
		const bool bSampled = QueryTracedSpatial(World, Origin, EnvironmentGeneration, Aura.AbsoluteCm,
			AcSpellGround::MaxStrikeHeightCm, Spatial, SampledZ);
		const bool bProtected = bSampled && Streamer && Streamer->IsWinterClimateProtected(Spatial.LandblockWord);
		const AcSpellGround::FScourMetrics Metrics = AcSpellGround::ComputeAuraScourMetrics(Aura.Level, Aura.bHarmful);
		const bool bAlreadyCovered = HasRecentCastRingNear(Aura.AbsoluteCm, Now, 240.0);
		bool bScoured = false;

		if (!bAlreadyCovered)
		{
			const uint64 Key = (0xD0000000ull << 32) | static_cast<uint64>(Aura.ObjectId);
			if (bWinter)
			{
				AcSpellGround::FMark Mark;
				if (bSampled && !bProtected && AcSpellGround::FindMark(Spatial, Aura.AbsoluteCm.Z, Mark))
				{
					const FVector Ground(Aura.AbsoluteCm.X, Aura.AbsoluteCm.Y, Mark.GroundZ);
					StampCastRingScour(Key, Ground, Metrics.RadiusCm, Metrics.Strength * Mark.Cover, Now, ActiveScourCap);
					bScoured = true;
					if (bMotion)
					{
						Puff(World, Ground + FVector(Metrics.RadiusCm * 0.45, 0.0, 0.0), FVector::ForwardVector,
							Mark.Cover, Metrics.ParticleScale, EPuffMode::CastRing, 1.0f);
					}
				}
			}
			else if (bAutumn)
			{
				float GroundZ = 0.0f;
				if (bSampled && AcSpellGround::FindOpenGround(Spatial, Aura.AbsoluteCm.Z,
					AcSpellGround::MaxStrikeHeightCm, bProtected, GroundZ))
				{
					const FVector Ground(Aura.AbsoluteCm.X, Aura.AbsoluteCm.Y, GroundZ);
					StampCastRingScour(Key, Ground, Metrics.RadiusCm, Metrics.Strength, Now, ActiveScourCap);
					bScoured = true;
					if (bMotion && Streamer && SpringPetals)
					{
						float Turn = 0.5f;
						const float Litter = Streamer->LeafLitterLevel(Ground - Origin, Metrics.RadiusCm, SeasonWeight, Turn);
						if (Litter >= MinAutumnLitter)
						{
							SpringPetals->ScatterAutumnLeaves(World, Ground, FVector::ZeroVector, Litter,
								Aura.bHarmful, Turn, false, Metrics.RadiusCm * 0.7f, 5);
						}
					}
				}
			}
			else if (bSpring)
			{
				float GroundZ = 0.0f;
				if (bSampled && bMotion && SpringPetals &&
					AcSpellGround::FindOpenGround(Spatial, Aura.AbsoluteCm.Z,
						AcSpellGround::MaxStrikeHeightCm, bProtected, GroundZ))
				{
					const FVector Ground(Aura.AbsoluteCm.X, Aura.AbsoluteCm.Y, GroundZ);
					if (IsSpringFlowerMeadow(Ground, Spatial.LandblockWord))
					{
						SpringPetals->ScatterSpringMeadowPetals(World, Ground, FVector::ZeroVector,
							Metrics.RadiusCm * 0.7f, 6, Aura.bHarmful, false);
					}
				}
			}
		}
		if (bReport)
		{
			UE_LOG(LogAcBridge, Display, TEXT("SpellGround: aura obj=0x%08X level=%.2f harmful=%d coalesced=%d "
				"scour=%d(r=%.0f str=%.2f)"), Aura.ObjectId, Aura.Level, Aura.bHarmful ? 1 : 0,
				bAlreadyCovered ? 1 : 0, bScoured ? 1 : 0, Metrics.RadiusCm, Metrics.Strength);
		}
	}
}
