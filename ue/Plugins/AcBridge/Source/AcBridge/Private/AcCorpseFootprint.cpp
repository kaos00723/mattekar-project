#include "AcCorpseFootprint.h"

FAcCorpseBoneBoxV1::FAcCorpseBoneBoxV1(double InReachCm, double InPadCm)
	: ReachCm(FMath::Max(InReachCm, 0.0))
	, PadCm(FMath::Max(InPadCm, 0.0))
{
}

void FAcCorpseBoneBoxV1::AddBone(const FVector& OffsetCm, const FVector& AxisX, const FVector& AxisY)
{
	if (OffsetCm.ContainsNaN() || OffsetCm.SizeSquared2D() > FMath::Square(ReachCm * StrayReachScale))
	{
		return;
	}
	const FVector2D Along(FVector::DotProduct(OffsetCm, AxisX), FVector::DotProduct(OffsetCm, AxisY));
	Min = FVector2D::Min(Min, Along - FVector2D(PadCm));
	Max = FVector2D::Max(Max, Along + FVector2D(PadCm));
	bAny = true;
}

void FAcCorpseFootprintHoldsV1::Hold(uint32 ObjectId, FVector& InOutOriginAbsoluteCm, float& InOutYawRadians,
	FVector2D& InOutMin, FVector2D& InOutMax)
{
	const FVector OriginAbsoluteCm = InOutOriginAbsoluteCm;
	const float YawRadians = InOutYawRadians;
	FHeld* Existing = Held.Find(ObjectId);
	const bool bSamePlace = Existing &&
		FVector::DistSquared(Existing->OriginAbsoluteCm, OriginAbsoluteCm) <= FMath::Square(MovedCm) &&
		FMath::Abs(FMath::FindDeltaAngleRadians(Existing->YawRadians, YawRadians)) <= TurnedRadians;
	if (!bSamePlace)
	{
		FHeld& Fresh = Held.Add(ObjectId);
		Fresh.OriginAbsoluteCm = OriginAbsoluteCm;
		Fresh.YawRadians = YawRadians;
		Fresh.Min = InOutMin;
		Fresh.Max = InOutMax;
		Fresh.bSeen = true;
		return;
	}
	// Held about where the corpse first lay, so a corpse settling a few centimetres or turning a little
	// does not drift it: this frame's box, measured on its own axes about its own origin, is carried
	// corner by corner onto the held axes and origin. It replaces the held box only when it covers more
	// ground: a frame that reads the rig unposed gives a smaller box, often displaced, and a union with
	// it would stretch the patch past the body.
	const FVector Moved = OriginAbsoluteCm - Existing->OriginAbsoluteCm;
	const FVector HeldX(FMath::Cos(Existing->YawRadians), FMath::Sin(Existing->YawRadians), 0.0);
	const FVector HeldY(-HeldX.Y, HeldX.X, 0.0);
	const FVector ThisX(FMath::Cos(YawRadians), FMath::Sin(YawRadians), 0.0);
	const FVector ThisY(-ThisX.Y, ThisX.X, 0.0);
	FVector2D CandidateMin(TNumericLimits<double>::Max()), CandidateMax(TNumericLimits<double>::Lowest());
	for (int32 Corner = 0; Corner < 4; ++Corner)
	{
		const FVector Offset = Moved + ThisX * ((Corner & 1) ? InOutMax.X : InOutMin.X) +
			ThisY * ((Corner & 2) ? InOutMax.Y : InOutMin.Y);
		const FVector2D OnHeld(FVector::DotProduct(Offset, HeldX), FVector::DotProduct(Offset, HeldY));
		CandidateMin = FVector2D::Min(CandidateMin, OnHeld);
		CandidateMax = FVector2D::Max(CandidateMax, OnHeld);
	}
	const FVector2D CandidateSize = CandidateMax - CandidateMin;
	const FVector2D HeldSize = Existing->Max - Existing->Min;
	if (CandidateSize.X * CandidateSize.Y > HeldSize.X * HeldSize.Y)
	{
		Existing->Min = CandidateMin;
		Existing->Max = CandidateMax;
	}
	Existing->bSeen = true;
	InOutMin = Existing->Min;
	InOutMax = Existing->Max;
	InOutOriginAbsoluteCm = Existing->OriginAbsoluteCm;
	InOutYawRadians = Existing->YawRadians;
}

bool FAcCorpseFootprintHoldsV1::Keep(uint32 ObjectId, FVector& OutOriginAbsoluteCm, float& OutYawRadians,
	FVector2D& OutMin, FVector2D& OutMax)
{
	FHeld* Existing = Held.Find(ObjectId);
	if (!Existing)
	{
		return false;
	}
	Existing->bSeen = true;
	OutOriginAbsoluteCm = Existing->OriginAbsoluteCm;
	OutYawRadians = Existing->YawRadians;
	OutMin = Existing->Min;
	OutMax = Existing->Max;
	return true;
}

void FAcCorpseFootprintHoldsV1::BeginFrame()
{
	for (auto It = Held.CreateIterator(); It; ++It)
	{
		if (!It.Value().bSeen)
		{
			It.RemoveCurrent();
		}
		else
		{
			It.Value().bSeen = false;
		}
	}
}
