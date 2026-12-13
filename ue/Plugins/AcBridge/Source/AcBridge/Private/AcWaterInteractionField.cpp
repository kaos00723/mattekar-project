#include "AcWaterInteractionField.h"
#include "AcWaterWadingWake.h"

static void AdvanceWake(FAcWaterFieldStampV1& Stamp, const FAcWaterWakeInputV1& Wake, float Dt)
{
	using FField = FAcWaterInteractionFieldV1;
	const float Elapsed = Stamp.RemainingSeconds > 0.0f ? FMath::Max(Dt, FField::StampLifetimeSeconds - Stamp.RemainingSeconds) : Dt;
	const FVector Start = Stamp.RemainingSeconds > 0.0f ? Stamp.CenterAbsoluteCm : Wake.StartAbsoluteCm;
	const FVector Step = (Wake.EndAbsoluteCm - Start) * FVector(1, 1, 0);
	const float Distance = static_cast<float>(Step.Size());
	if (Distance < 0.25f || Elapsed <= 0.0f)
	{
		return;
	}
	// A network pose can repeat between ticks. Measure over the time since
	// the last displacement, and reject discontinuous jumps.
	const float Speed = FMath::Min(Distance / Elapsed, 1200.0f);
	if (Speed <= FAcWaterWadingWakeV1::StandingSpeedCmPerSecond || Distance > 600.0f)
	{
		return;
	}
	const float Response = Stamp.RemainingSeconds > 0.0f ? 1.0f - FMath::Exp(-Elapsed / 0.10f) : 1.0f;
	Stamp.SpeedCmPerSecond = FMath::Lerp(Stamp.SpeedCmPerSecond, Speed, Response);
	// Keep the magnitude until upload. Renormalizing after each small step
	// traps a reversing mover on its old heading indefinitely.
	Stamp.Direction = FMath::Lerp(Stamp.Direction, Step / Distance, Response);
	Stamp.RadiusCm = FMath::Clamp(Wake.RadiusCm, FField::MinWakeRadiusCm, FField::MaxWakeRadiusCm);
	Stamp.DistanceCm = Wake.DistanceCm;
	const float Pace = FMath::Sqrt(FMath::Min(Stamp.SpeedCmPerSecond / 430.0f, 1.0f));
	const float Depth = FMath::Sqrt(FMath::Clamp(Wake.Depth01, 0.0f, 1.0f));
	const float Strength = Pace * Depth * (1.0f - FMath::SmoothStep(2500.0f, 6000.0f, Wake.DistanceCm));
	if (Strength <= 0.0f)
	{
		return;
	}
	Stamp.CenterAbsoluteCm = Wake.EndAbsoluteCm;
	Stamp.Strength01 = Strength;
	Stamp.RemainingSeconds = FField::StampLifetimeSeconds;
	if (Stamp.Trail[0].Strength == 0.0f || Stamp.Trail[0].Age >= 0.26f)
	{
		for (int32 Index = Stamp.TrailCount - 1; Index > 0; --Index)
		{
			Stamp.Trail[Index] = Stamp.Trail[Index - 1];
		}
		Stamp.Trail[0] = {FVector2D(Wake.EndAbsoluteCm), 0.0f, Strength};
	}
}

void FAcWaterInteractionFieldV1::AdvanceEpoch()
{
	checkf(FieldEpoch != MAX_uint64, TEXT("water interaction field epoch exhausted"));
	++FieldEpoch;
	Stamps.Reset();
}

void FAcWaterInteractionFieldV1::Reset()
{
	ActiveSourceEpoch = {};
	ActiveWorldEpoch = 0;
	bReduced = false;
	bWasCoherent = false;
	AdvanceEpoch();
}

void FAcWaterInteractionFieldV1::Update(
	const FAcWaterFieldGateV1& Gate,
	TConstArrayView<FAcWaterWakeInputV1> Wakes,
	TConstArrayView<FAcWaterRainInputV1> Rains, float Dt)
{
	const bool bEpochEdge = ActiveWorldEpoch != Gate.WorldEpoch ||
		(ActiveSourceEpoch.IsValid() && Gate.SourceEpoch.IsValid() &&
			!(ActiveSourceEpoch == Gate.SourceEpoch));
	if (bEpochEdge || bWasCoherent != Gate.bCoherent || bReduced != Gate.bReducedMotion)
	{
		AdvanceEpoch();
	}
	ActiveWorldEpoch = Gate.WorldEpoch;
	ActiveSourceEpoch = Gate.SourceEpoch;
	bReduced = Gate.bReducedMotion;
	bWasCoherent = Gate.bCoherent;

	for (FAcWaterFieldStampV1& Stamp : Stamps)
	{
		const float Age = FMath::Max(Dt, 0.0f);
		Stamp.RemainingSeconds -= Age;
		if (Stamp.Kind == EAcWaterFieldStampKindV1::Wake)
		{
			if (!Gate.bCreatureWakes && !Stamp.bPlayer)
			{
				Stamp.RemainingSeconds = 0.0f;
			}
			Stamp.Strength01 *= FMath::Exp(-Age * 4.5f);
			for (FAcWaterTrailPoint& Point : Stamp.Trail)
			{
				Point.Age += Age;
			}
		}
		else
		{
			Stamp.Strength01 = FMath::Clamp(Stamp.RemainingSeconds / StampLifetimeSeconds, 0.0f, 1.0f);
		}
	}
	Stamps.RemoveAllSwap([](const FAcWaterFieldStampV1& Stamp)
	{
		return Stamp.RemainingSeconds <= 0.0f;
	});
	if (!Gate.bCoherent)
	{
		return;
	}

	// Prefer the closest movers, breaking distance ties by object id.
	TArray<FAcWaterWakeInputV1> OrderedWakes(Wakes.GetData(), Wakes.Num());
	OrderedWakes.Sort([](const FAcWaterWakeInputV1& A, const FAcWaterWakeInputV1& B)
	{
		if (A.bPlayer != B.bPlayer) { return A.bPlayer; }
		if (A.DistanceCm != B.DistanceCm)
		{
			return A.DistanceCm < B.DistanceCm;
		}
		return A.SourceObjectId < B.SourceObjectId;
	});
	if (!bReduced)
	{
		for (int32 Pass = 0; Pass < 2; ++Pass)
		{
			const bool bPlayerPass = Pass == 0;
			uint32 Count = 0;
			const uint32 Cap = bPlayerPass ? MaxWakePlayerPerFrame : MaxWakeCreaturePerFrame;
			for (const FAcWaterWakeInputV1& Wake : OrderedWakes)
			{
				if (Wake.bPlayer != bPlayerPass || (!bPlayerPass && !Gate.bCreatureWakes))
				{
					continue;
				}
				if (Count >= Cap)
				{
					break;
				}
				FAcWaterFieldStampV1* Existing = Stamps.FindByPredicate([&Wake](const FAcWaterFieldStampV1& Candidate)
				{
					return Candidate.Kind == EAcWaterFieldStampKindV1::Wake &&
						Candidate.SourceObjectId == Wake.SourceObjectId;
				});
				if (Existing && (!(Existing->BodyId == Wake.BodyId) || Existing->ObjectEpoch != Wake.ObjectEpoch ||
					FVector::DistSquared2D(Existing->CenterAbsoluteCm, Wake.EndAbsoluteCm) > FMath::Square(600.0)))
				{
					*Existing = FAcWaterFieldStampV1{};
				}
				FAcWaterFieldStampV1 Fresh;
				FAcWaterFieldStampV1& Stamp = Existing ? *Existing : Fresh;
				Stamp.BodyId = Wake.BodyId;
				Stamp.WakeOwner = Wake.WakeOwner;
				Stamp.SourceObjectId = Wake.SourceObjectId;
				Stamp.ObjectEpoch = Wake.ObjectEpoch;
				Stamp.bPlayer = Wake.bPlayer;
				AdvanceWake(Stamp, Wake, Dt);
				if (Stamp.RemainingSeconds > 0.0f)
				{
					if (!Existing)
					{
						Stamps.Add(Stamp);
					}
					++Count;
				}
			}
		}
	}

	// Rain rings: UAcWaterDomain already applied the exactly-once drain and the frame budget.
	for (const FAcWaterRainInputV1& Rain : Rains)
	{
		const int32 Existing = Stamps.IndexOfByPredicate(
			[&Rain](const FAcWaterFieldStampV1& Candidate)
		{
			return Candidate.Kind == EAcWaterFieldStampKindV1::RainRing &&
				Candidate.ImpactEpoch == Rain.ImpactEpoch &&
				Candidate.ImpactId == Rain.ImpactId;
		});
		if (Existing != INDEX_NONE) { continue; }
		FAcWaterFieldStampV1 Stamp;
		Stamp.Kind = EAcWaterFieldStampKindV1::RainRing;
		Stamp.BodyId = Rain.BodyId;
		Stamp.CenterAbsoluteCm = Rain.CenterAbsoluteCm;
		Stamp.RadiusCm = RainRingRadiusCm;
		Stamp.Strength01 = 1.0f;
		Stamp.RemainingSeconds = StampLifetimeSeconds;
		Stamp.ImpactEpoch = Rain.ImpactEpoch;
		Stamp.ImpactId = Rain.ImpactId;
		Stamps.Add(Stamp);
	}

	Stamps.RemoveAllSwap([](const FAcWaterFieldStampV1& Stamp) { return Stamp.RemainingSeconds <= 0.0f; });
	// Favor nearby moving bodies over fading trails. Reserve room for rain in the shared budget.
	Stamps.Sort([](const FAcWaterFieldStampV1& A, const FAcWaterFieldStampV1& B)
	{
		if (A.bPlayer != B.bPlayer) { return A.bPlayer; }
		if (A.Kind != B.Kind)
		{
			return A.Kind == EAcWaterFieldStampKindV1::Wake;
		}
		if (A.Kind == EAcWaterFieldStampKindV1::Wake)
		{
			const float RankA = A.RemainingSeconds - A.DistanceCm / 6000.0f;
			const float RankB = B.RemainingSeconds - B.DistanceCm / 6000.0f;
			if (RankA != RankB)
			{
				return RankA > RankB;
			}
		}
		if (A.Strength01 != B.Strength01)
		{
			return A.Strength01 > B.Strength01;
		}
		return A.SourceObjectId < B.SourceObjectId;
	});
	if (Stamps.Num() > static_cast<int32>(MaxRetainedStamps))
	{
		Stamps.SetNum(MaxRetainedStamps, EAllowShrinking::No);
	}
}

void FAcWaterInteractionFieldV1::GetShaderStamps(TArray<FAcWaterFieldStampV1>& Out) const
{
	Out.Reset();
	int32 Wakes = 0;
	for (const FAcWaterFieldStampV1& Stamp : Stamps)
	{
		if (Stamp.Kind == EAcWaterFieldStampKindV1::Wake && Wakes++ >= MaxVisibleWakes)
		{
			continue;
		}
		Out.Add(Stamp);
		if (Out.Num() == static_cast<int32>(MaxShaderStamps))
		{
			break;
		}
	}
}
