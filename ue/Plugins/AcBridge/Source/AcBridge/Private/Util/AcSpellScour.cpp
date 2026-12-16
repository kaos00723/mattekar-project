#include "Util/AcSpellScour.h"

#include "Materials/MaterialParameterCollectionInstance.h"
#include "Math/Box2D.h"
#include "Math/UnrealMathUtility.h"

static constexpr int32 AcScourVecA = 0;
static constexpr int32 AcScourVecB = 1;

static const FName& AcScourName(int32 Vector, int32 Index)
{
	static const TArray<FName> Names = []
	{
		TArray<FName> Built;
		Built.Reserve(AcSpellScour::MaxSlots * 2);
		for (const TCHAR* Stem : {TEXT("SpellScourA"), TEXT("SpellScourB")})
		{
			for (int32 Slot = 0; Slot < AcSpellScour::MaxSlots; ++Slot)
			{
				Built.Add(FName(*FString::Printf(TEXT("%s%d"), Stem, Slot)));
			}
		}
		return Built;
	}();
	return Names[Vector * AcSpellScour::MaxSlots + Index];
}

float AcSpellScour::BlastEaseOut(double AgeSeconds, double ExpandSeconds)
{
	if (AgeSeconds <= 0.0)
	{
		return 0.0f;
	}
	if (ExpandSeconds <= 0.0 || AgeSeconds >= ExpandSeconds)
	{
		return 1.0f;
	}
	const float OneMinusT = 1.0f - static_cast<float>(AgeSeconds / ExpandSeconds);
	return 1.0f - OneMinusT * OneMinusT * OneMinusT;
}

float AcSpellScour::RefillEnvelope(double AgeSeconds, double LifeSeconds)
{
	if (AgeSeconds < 0.0 || LifeSeconds <= 0.0 || AgeSeconds >= LifeSeconds)
	{
		return 0.0f;
	}
	const float T = static_cast<float>(AgeSeconds / LifeSeconds);
	// Hold strong over the first 25% of life so the scar reads clearly, then drift back / heal smoothly.
	return 1.0f - AcSpellScourSmoothStep(0.25f, 1.0f, T);
}

void AcSpellScour::UpdateBounds(FState& State)
{
	FBox2D Reach(ForceInit);
	for (const FSlot& Slot : State.Slots)
	{
		if (!(Slot.Strength > 0.0f) || !(Slot.RadiusCm > 1.0f))
		{
			continue;
		}
		const double Pad = static_cast<double>(Slot.RadiusCm) * (AC_SPELL_SCOUR_RIM_REACH + 0.03);
		const FVector2D Extent(Pad, Pad);
		Reach += FBox2D(Slot.Start - Extent, Slot.Start + Extent);
		Reach += FBox2D(Slot.End - Extent, Slot.End + Extent);
	}
	State.BoundsCenter = Reach.bIsValid ? Reach.GetCenter() : FVector2D::ZeroVector;
	State.BoundsRadius = Reach.bIsValid ? static_cast<float>(Reach.GetExtent().Size()) : 0.0f;
}

// A disc has no second point, so its spare XY carries the blast axis. Tracks use
// the fractional part of W for the first sample instead of a ring's inner radius.
static FLinearColor AcScourGeometry(const AcSpellScour::FSlot& Slot)
{
	const FVector2D& Tail = Slot.BlastDirection.IsZero() ? Slot.End : Slot.BlastDirection;
	return FLinearColor(static_cast<float>(Slot.Start.X), static_cast<float>(Slot.Start.Y),
		static_cast<float>(Tail.X), static_cast<float>(Tail.Y));
}

static float AcScourProfile(const AcSpellScour::FSlot& Slot)
{
	if (Slot.TrackStartStrength > 0.0f)
	{
		return -1.0f - AcSpellScourPackW(Slot.TrackStartStrength * 0.5f, Slot.RimStrength);
	}
	return (Slot.BlastDirection.IsZero() ? 0.0f : AC_SPELL_SCOUR_DIRECTED)
		+ AcSpellScourPackW(Slot.RingInnerRatio, Slot.RimStrength);
}

void AcSpellScour::Read(const UMaterialParameterCollectionInstance& WorldMpc, FState& OutState)
{
	OutState.Slots.Reset();
	FLinearColor Bounds = FLinearColor::Transparent;
	WorldMpc.GetVectorParameterValue(TEXT("SpellScourBounds"), Bounds);
	const int32 Count = FMath::Clamp(FMath::RoundToInt(Bounds.A), 0, MaxSlots);
	OutState.BoundsCenter = FVector2D(Bounds.R, Bounds.G);
	OutState.BoundsRadius = Count > 0 ? Bounds.B : 0.0f;
	if (OutState.BoundsRadius <= 0.0f || Count <= 0)
	{
		return;
	}
	for (int32 Index = 0; Index < Count; ++Index)
	{
		FLinearColor A = FLinearColor::Transparent;
		FLinearColor B = FLinearColor::Transparent;
		WorldMpc.GetVectorParameterValue(AcScourName(AcScourVecA, Index), A);
		WorldMpc.GetVectorParameterValue(AcScourName(AcScourVecB, Index), B);
		if (!(B.B > 0.0f) || !(B.G > 1.0f))
		{
			continue;
		}
		FSlot& Slot = OutState.Slots.AddDefaulted_GetRef();
		Slot.Start = FVector2D(A.R, A.G);
		const bool bDirected = B.A >= AC_SPELL_SCOUR_DIRECTED;
		const float Profile = B.A < 0.0f ? -1.0f - B.A : (bDirected ? B.A - AC_SPELL_SCOUR_DIRECTED : B.A);
		Slot.End = bDirected ? Slot.Start : FVector2D(A.B, A.A);
		Slot.BlastDirection = bDirected ? FVector2D(A.B, A.A) : FVector2D::ZeroVector;
		Slot.GroundZ = B.R;
		Slot.RadiusCm = B.G;
		Slot.Strength = B.B;
		Slot.RingInnerRatio = B.A < 0.0f ? 0.0f : AcSpellScourUnpackInner(Profile);
		Slot.TrackStartStrength = B.A < 0.0f ? 2.0f * AcSpellScourUnpackInner(Profile) : 0.0f;
		Slot.RimStrength = AcSpellScourUnpackRim(Profile);
	}
	if (OutState.Slots.IsEmpty())
	{
		OutState.BoundsRadius = 0.0f;
	}
}

void AcSpellScour::Write(UMaterialParameterCollectionInstance& WorldMpc, const FState& State)
{
	const int32 Count = FMath::Min(State.Slots.Num(), MaxSlots);
	const bool bLive = State.BoundsRadius > 0.0f && Count > 0;
	if (bLive)
	{
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const FSlot& Slot = State.Slots[Index];
			WorldMpc.SetVectorParameterValue(AcScourName(AcScourVecA, Index), AcScourGeometry(Slot));
			WorldMpc.SetVectorParameterValue(AcScourName(AcScourVecB, Index),
				FLinearColor(Slot.GroundZ, Slot.RadiusCm, Slot.Strength,
					AcScourProfile(Slot)));
		}
		// Zero any unused slots in the active 4-slot shader chunk so stale data is never sampled.
		const int32 PaddedCount = FMath::Min(MaxSlots, ((Count + 3) / 4) * 4);
		for (int32 Index = Count; Index < PaddedCount; ++Index)
		{
			WorldMpc.SetVectorParameterValue(AcScourName(AcScourVecB, Index), FLinearColor::Transparent);
		}
	}
	WorldMpc.SetVectorParameterValue(TEXT("SpellScourBounds"), bLive
		? FLinearColor(static_cast<float>(State.BoundsCenter.X), static_cast<float>(State.BoundsCenter.Y),
			State.BoundsRadius, static_cast<float>(Count))
		: FLinearColor::Transparent);
}

void AcSpellScour::EvaluateWithRim(const FState& State, const FVector& WorldPosCm, const FVector& OriginCm,
	float& OutScour, float& OutRim)
{
	OutScour = 0.0f;
	OutRim = 0.0f;
	if (State.BoundsRadius <= 0.0f || State.Slots.IsEmpty() || WorldPosCm.ContainsNaN())
	{
		return;
	}
	const FVector2D Rel(WorldPosCm.X - State.BoundsCenter.X, WorldPosCm.Y - State.BoundsCenter.Y);
	if (Rel.SizeSquared() >= static_cast<double>(State.BoundsRadius) * State.BoundsRadius)
	{
		return;
	}
	float RawScour = 0.0f;
	float RawRim = 0.0f;
	for (const FSlot& Slot : State.Slots)
	{
		float SampleScour = 0.0f;
		float SampleRim = 0.0f;
		const FLinearColor Geometry = AcScourGeometry(Slot);
		AcSpellScourStampEx(
			static_cast<float>(WorldPosCm.X), static_cast<float>(WorldPosCm.Y), static_cast<float>(WorldPosCm.Z),
			Geometry.R, Geometry.G, Geometry.B, Geometry.A,
			Slot.GroundZ, Slot.RadiusCm, Slot.Strength,
			AcScourProfile(Slot),
			SampleScour, SampleRim);
		if (SampleScour > RawScour)
		{
			RawScour = SampleScour;
		}
		if (SampleRim > RawRim)
		{
			RawRim = SampleRim;
		}
	}
	const float AbsX = static_cast<float>(WorldPosCm.X + OriginCm.X);
	const float AbsY = static_cast<float>(WorldPosCm.Y + OriginCm.Y);
	if (RawScour > 0.001f)
	{
		OutScour = AcSpellScourShape(RawScour, AbsX, AbsY);
	}
	if (RawRim > 0.001f)
	{
		OutRim = AcSpellScourShapeRim(RawRim, OutScour, AbsX, AbsY);
	}
}

float AcSpellScour::Evaluate(const FState& State, const FVector& WorldPosCm, const FVector& OriginCm)
{
	float Scour = 0.0f;
	float Rim = 0.0f;
	EvaluateWithRim(State, WorldPosCm, OriginCm, Scour, Rim);
	return Scour;
}
