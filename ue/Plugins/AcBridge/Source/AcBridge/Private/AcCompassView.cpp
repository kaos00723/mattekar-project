#include "AcCompassView.h"

#include "Math/UnrealMathUtility.h"

double AcCompassView::StepZoom(double CurrentMeters, int32 Notches)
{
	if (Notches == 0 || !FMath::IsFinite(CurrentMeters) || CurrentMeters <= 0.0)
	{
		return CurrentMeters;
	}
	const double Stepped = FMath::Clamp(CurrentMeters / FMath::Pow(ZoomStep, static_cast<double>(Notches)),
		MinZoomMeters, MaxZoomMeters);
	const bool bWrongWay = Notches > 0 ? Stepped > CurrentMeters : Stepped < CurrentMeters;
	return bWrongWay ? CurrentMeters : Stepped;
}

FString AcCompassView::EncodeZoom(double ZoomMeters)
{
	if (!(ZoomMeters > 0.0))
	{
		return FString();
	}
	return FString::FromInt(FMath::RoundToInt32(FMath::Clamp(ZoomMeters, MinZoomMeters, MaxZoomMeters)));
}

double AcCompassView::DecodeZoom(const FString& Value)
{
	if (Value.IsEmpty() || !Value.IsNumeric())
	{
		return 0.0;
	}
	const double Meters = FCString::Atod(*Value);
	return FMath::IsFinite(Meters) && Meters > 0.0 ? FMath::Clamp(Meters, MinZoomMeters, MaxZoomMeters) : 0.0;
}

bool AcCompassView::IsOnRingBand(float PointerDistance, float InnerRadius, float OuterRadius)
{
	return PointerDistance >= InnerRadius && PointerDistance <= OuterRadius + RingBandSlack;
}

float AcCompassView::FitRing(TFunctionRef<float(float Diameter)> PointerDistance, float GrabOffset, float Current)
{
	// Every whole size, then the one nearest Current among those within a quarter unit of the best fit.
	TArray<float, TInlineAllocator<256>> Errors;
	float BestError = TNumericLimits<float>::Max();
	for (float Diameter = MinRingDiameter; Diameter <= MaxRingDiameter; Diameter += 1.0f)
	{
		Errors.Add(FMath::Abs(PointerDistance(Diameter) - (Diameter * 0.5f + GrabOffset)));
		BestError = FMath::Min(BestError, Errors.Last());
	}
	float Best = MinRingDiameter;
	bool bFound = false;
	for (int32 Index = 0; Index < Errors.Num(); ++Index)
	{
		const float Diameter = MinRingDiameter + static_cast<float>(Index);
		if (Errors[Index] <= BestError + 0.25f && (!bFound || FMath::Abs(Diameter - Current) < FMath::Abs(Best - Current)))
		{
			Best = Diameter;
			bFound = true;
		}
	}
	return Best;
}

FString AcCompassView::EncodeRing(float Diameter)
{
	if (!(Diameter > 0.0f))
	{
		return FString();
	}
	return FString::FromInt(FMath::RoundToInt32(FMath::Clamp(Diameter, MinRingDiameter, MaxRingDiameter)));
}

float AcCompassView::DecodeRing(const FString& Value)
{
	if (Value.IsEmpty() || !Value.IsNumeric())
	{
		return 0.0f;
	}
	const float Diameter = FCString::Atof(*Value);
	return FMath::IsFinite(Diameter) && Diameter > 0.0f ? FMath::Clamp(Diameter, MinRingDiameter, MaxRingDiameter) : 0.0f;
}

void AcCompassView::Make(const FAcUiRadarState& Source, double ZoomMeters, bool bHeadingUp, FView& OutView,
	TConstArrayView<int64> TargetIids)
{
	FAcUiRadarState& Radar = OutView.Radar;
	Radar = Source;
	OutView.TargetMarks.Reset(TargetIids.Num());
	for (const int64 Iid : TargetIids)
	{
		for (const TArray<FAcUiRadarContact>* List : {&Source.Contacts, &Source.CompassContacts})
		{
			if (const FAcUiRadarContact* Contact = List->FindByPredicate(
				[Iid](const FAcUiRadarContact& Candidate) { return Candidate.ObjectIid == Iid; }))
			{
				OutView.TargetMarks.Add(Contact->Relative);
				break;
			}
		}
	}
	OutView.bHeadingUp = bHeadingUp;
	OutView.PlayerArrowDegrees = bHeadingUp ? 0.0f : Source.HeadingDegrees;
	Radar.CompassContacts.Reset();
	if (ZoomMeters > 0.0)
	{
		Radar.Range = static_cast<float>(ZoomMeters * 0.5);
		Radar.Contacts.Reset(Source.Contacts.Num() + Source.CompassContacts.Num());
		const double ReachSquared = FMath::Square(static_cast<double>(Radar.Range));
		for (const TArray<FAcUiRadarContact>* List : {&Source.Contacts, &Source.CompassContacts})
		{
			for (const FAcUiRadarContact& Contact : *List)
			{
				if (Contact.Relative.SizeSquared2D() < ReachSquared)
				{
					Radar.Contacts.Add(Contact);
				}
			}
		}
	}
	if (!bHeadingUp)
	{
		// The character's frame (X right, Y ahead) into the map's (X east, Y north) for a facing clockwise from north.
		const double Heading = FMath::DegreesToRadians(static_cast<double>(Source.HeadingDegrees));
		const double Sin = FMath::Sin(Heading);
		const double Cos = FMath::Cos(Heading);
		for (FAcUiRadarContact& Contact : Radar.Contacts)
		{
			const FVector Local = Contact.Relative;
			Contact.Relative = FVector(Local.X * Cos + Local.Y * Sin, -Local.X * Sin + Local.Y * Cos, Local.Z);
		}
		for (FVector& Mark : OutView.TargetMarks)
		{
			const FVector Local = Mark;
			Mark = FVector(Local.X * Cos + Local.Y * Sin, -Local.X * Sin + Local.Y * Cos, Local.Z);
		}
		Radar.HeadingDegrees = 0.0f;
	}
}

float AcCompassView::DiscTurnDegrees(const FView& View, float BearingDegrees, float RelativeBearingDegrees)
{
	return View.bHeadingUp ? RelativeBearingDegrees : BearingDegrees;
}
