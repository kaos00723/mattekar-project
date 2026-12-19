#include "AcCompassNavigation.h"
#include "AcMapCoordinates.h"

#include "Math/UnrealMathUtility.h"
#include "Misc/Char.h"

namespace AcCompassNavigation
{
	static constexpr double GEncodeScale = 10000.0;

	static float NormalizeDegrees(double Degrees)
	{
		double Result = FMath::Fmod(Degrees, 360.0);
		if (Result < 0.0)
		{
			Result += 360.0;
		}
		return Result >= 360.0 ? 0.0f : static_cast<float>(Result);
	}

	/** One part of a coordinate pair at Text[Index]: spaces, 1-3 digits, up to 6 decimals, spaces, a hemisphere letter. */
	static bool ParseHalf(const FString& Text, int32& Index, TCHAR Positive, TCHAR Negative, double& OutValue)
	{
		const int32 Length = Text.Len();
		while (Index < Length && Text[Index] == TEXT(' '))
		{
			++Index;
		}
		const int32 Start = Index;
		int32 Digits = 0;
		while (Index < Length && FChar::IsDigit(Text[Index]))
		{
			++Index;
			++Digits;
		}
		if (Digits < 1 || Digits > 3)
		{
			return false;
		}
		if (Index < Length && Text[Index] == TEXT('.'))
		{
			++Index;
			int32 Decimals = 0;
			while (Index < Length && FChar::IsDigit(Text[Index]))
			{
				++Index;
				++Decimals;
			}
			if (Decimals < 1 || Decimals > 6)
			{
				return false;
			}
		}
		const double Magnitude = FCString::Atod(*Text.Mid(Start, Index - Start));
		while (Index < Length && Text[Index] == TEXT(' '))
		{
			++Index;
		}
		if (Index >= Length)
		{
			return false;
		}
		const TCHAR Letter = FChar::ToUpper(Text[Index]);
		if (Letter != Positive && Letter != Negative)
		{
			return false;
		}
		++Index;
		if (Magnitude > MaxCoordinate)
		{
			return false;
		}
		OutValue = Letter == Positive ? Magnitude : -Magnitude;
		return true;
	}

	bool FDestination::operator==(const FDestination& Other) const
	{
		if (Kind != Other.Kind)
		{
			return false;
		}
		switch (Kind)
		{
		case EDestinationKind::Outdoor:
			return EastWest == Other.EastWest && NorthSouth == Other.NorthSouth;
		case EDestinationKind::Dungeon:
			return Landblock == Other.Landblock && LocalMeters == Other.LocalMeters;
		default:
			return true;
		}
	}

	FDestination MakeOutdoor(double NorthSouth, double EastWest)
	{
		FDestination Destination;
		Destination.Kind = EDestinationKind::Outdoor;
		Destination.NorthSouth = NorthSouth;
		Destination.EastWest = EastWest;
		return Destination;
	}

	FDestination MakeDungeon(uint32 Landblock, const FVector2D& LocalMeters)
	{
		FDestination Destination;
		Destination.Kind = EDestinationKind::Dungeon;
		Destination.Landblock = Landblock & 0xFFFFu;
		Destination.LocalMeters = LocalMeters;
		return Destination;
	}

	bool ParseCoordinates(const FString& Text, double& OutNorthSouth, double& OutEastWest)
	{
		const FString Trimmed = Text.TrimStartAndEnd();
		int32 Index = 0;
		double NorthSouth = 0.0;
		double EastWest = 0.0;
		if (!ParseHalf(Trimmed, Index, TEXT('N'), TEXT('S'), NorthSouth))
		{
			return false;
		}
		// The separator: a comma or a semicolon (spaces around it), or spaces alone.
		const int32 SeparatorStart = Index;
		while (Index < Trimmed.Len() && Trimmed[Index] == TEXT(' '))
		{
			++Index;
		}
		if (Index < Trimmed.Len() && (Trimmed[Index] == TEXT(',') || Trimmed[Index] == TEXT(';')))
		{
			++Index;
		}
		else if (Index == SeparatorStart)
		{
			return false;
		}
		if (!ParseHalf(Trimmed, Index, TEXT('E'), TEXT('W'), EastWest) || Index != Trimmed.Len())
		{
			return false;
		}
		OutNorthSouth = NorthSouth;
		OutEastWest = EastWest;
		return true;
	}

	FPlayerPlace MakePlayerPlace(const FPlaceSignals& Signals)
	{
		FPlayerPlace Place;
		// The local origin is only the player's with a valid pose; the landblock alone could pair with a stale one.
		Place.bKnown = Signals.bHavePlayerLandblock && Signals.bHavePlayerPose;
		Place.Landblock = Signals.PlayerLandblock & 0xFFFFu;
		Place.LocalMeters = Signals.LocalMeters;
		// A dungeon has no landscape around it; a building's rooms stand on the landscape, so its coordinates hold.
		Place.bInDungeon = Signals.bInEnvCell && Signals.bEnclosedInteriorKnown;
		const bool bUnclassifiedCell =
			Signals.bInEnvCell && Signals.bSuppressOverworld && !Signals.bEnclosedInteriorKnown;
		FVector2D Normalized = FVector2D::ZeroVector;
		Place.bCoordinatesKnown = Place.bKnown && !Place.bInDungeon && !bUnclassifiedCell &&
			AcMapCoordinates::FromLandblockLocal(Place.Landblock, Place.LocalMeters.X, Place.LocalMeters.Y, Normalized,
				Place.EastWest, Place.NorthSouth);
		return Place;
	}

	FString FormatCoordinates(double EastWest, double NorthSouth)
	{
		return FString::Printf(TEXT("%.1f%s, %.1f%s"),
			FMath::Abs(NorthSouth), NorthSouth >= 0.0 ? TEXT("N") : TEXT("S"),
			FMath::Abs(EastWest), EastWest >= 0.0 ? TEXT("E") : TEXT("W"));
	}

	/** Up to 6 decimals, no trailing zeros, at least one decimal ("42.1", "33.625"). */
	static FString FormatEntryValue(double Value)
	{
		FString Text = FString::Printf(TEXT("%.6f"), FMath::Abs(Value));
		while (Text.EndsWith(TEXT("0")) && !Text.EndsWith(TEXT(".0")))
		{
			Text.LeftChopInline(1);
		}
		return Text;
	}

	FString FormatEntryCoordinates(double EastWest, double NorthSouth)
	{
		return FString::Printf(TEXT("%s%s, %s%s"),
			*FormatEntryValue(NorthSouth), NorthSouth >= 0.0 ? TEXT("N") : TEXT("S"),
			*FormatEntryValue(EastWest), EastWest >= 0.0 ? TEXT("E") : TEXT("W"));
	}

	FString FormatDistance(double Meters)
	{
		const int64 Whole = FMath::Max<int64>(0, static_cast<int64>(FMath::FloorToDouble(FMath::Max(Meters, 0.0))));
		FString Digits = FString::Printf(TEXT("%lld"), Whole);
		for (int32 Insert = Digits.Len() - 3; Insert > 0; Insert -= 3)
		{
			Digits.InsertAt(Insert, TEXT(','));
		}
		return Digits + TEXT(" m");
	}

	FGuidance Evaluate(const FPlayerPlace& Player, float HeadingDegrees, const FDestination& Destination)
	{
		FGuidance Guidance;
		if (!Destination.IsSet())
		{
			return Guidance;
		}
		Guidance.bHasDestination = true;
		Guidance.bPlayerKnown = Player.bKnown;
		if (!Player.bKnown)
		{
			return Guidance;
		}
		if (Destination.Kind == EDestinationKind::Outdoor)
		{
			Guidance.bPointable = !Player.bInDungeon && Player.bCoordinatesKnown;
			Guidance.OffsetMeters = FVector2D(Destination.EastWest - Player.EastWest,
				Destination.NorthSouth - Player.NorthSouth) * MetersPerCoordinate;
		}
		else
		{
			Guidance.bPointable = Player.bInDungeon && (Player.Landblock & 0xFFFFu) == Destination.Landblock;
			Guidance.OffsetMeters = Destination.LocalMeters - Player.LocalMeters;
		}
		if (!Guidance.bPointable)
		{
			Guidance.OffsetMeters = FVector2D::ZeroVector;
			return Guidance;
		}
		Guidance.DistanceMeters = Guidance.OffsetMeters.Size();
		Guidance.bArrived = Guidance.DistanceMeters <= ArrivalMeters;
		Guidance.BearingDegrees = Guidance.DistanceMeters > UE_DOUBLE_SMALL_NUMBER
			? NormalizeDegrees(FMath::RadiansToDegrees(FMath::Atan2(Guidance.OffsetMeters.X, Guidance.OffsetMeters.Y)))
			: 0.0f;
		Guidance.RelativeBearingDegrees = NormalizeDegrees(static_cast<double>(Guidance.BearingDegrees) - HeadingDegrees);
		return Guidance;
	}

	FString Encode(const FDestination& Destination)
	{
		switch (Destination.Kind)
		{
		case EDestinationKind::Outdoor:
			return FString::Printf(TEXT("o_%lld_%lld"),
				static_cast<int64>(FMath::RoundToDouble(Destination.EastWest * GEncodeScale)),
				static_cast<int64>(FMath::RoundToDouble(Destination.NorthSouth * GEncodeScale)));
		case EDestinationKind::Dungeon:
			return FString::Printf(TEXT("d_%04X_%lld_%lld"), Destination.Landblock & 0xFFFFu,
				static_cast<int64>(FMath::RoundToDouble(Destination.LocalMeters.X * 100.0)),
				static_cast<int64>(FMath::RoundToDouble(Destination.LocalMeters.Y * 100.0)));
		default:
			return FString();
		}
	}

	static bool ParseInteger(const FString& Text, int64& OutValue)
	{
		if (Text.IsEmpty() || Text.Len() > 12)
		{
			return false;
		}
		for (int32 Index = 0; Index < Text.Len(); ++Index)
		{
			if (!FChar::IsDigit(Text[Index]) && !(Index == 0 && Text[Index] == TEXT('-') && Text.Len() > 1))
			{
				return false;
			}
		}
		OutValue = FCString::Atoi64(*Text);
		return true;
	}

	bool Decode(const FString& Value, FDestination& OutDestination)
	{
		OutDestination = FDestination();
		TArray<FString> Parts;
		Value.ParseIntoArray(Parts, TEXT("_"), false);
		int64 First = 0;
		int64 Second = 0;
		if (Parts.Num() == 3 && Parts[0] == TEXT("o") && ParseInteger(Parts[1], First) && ParseInteger(Parts[2], Second))
		{
			const double EastWest = static_cast<double>(First) / GEncodeScale;
			const double NorthSouth = static_cast<double>(Second) / GEncodeScale;
			if (FMath::Abs(EastWest) > MaxCoordinate || FMath::Abs(NorthSouth) > MaxCoordinate)
			{
				return false;
			}
			OutDestination = MakeOutdoor(NorthSouth, EastWest);
			return true;
		}
		if (Parts.Num() == 4 && Parts[0] == TEXT("d") && Parts[1].Len() == 4 && ParseInteger(Parts[2], First) &&
			ParseInteger(Parts[3], Second))
		{
			for (const TCHAR Character : Parts[1])
			{
				if (!FChar::IsHexDigit(Character))
				{
					return false;
				}
			}
			const uint32 Landblock = FCString::Strtoui64(*Parts[1], nullptr, 16) & 0xFFFFu;
			OutDestination = MakeDungeon(Landblock,
				FVector2D(static_cast<double>(First) / 100.0, static_cast<double>(Second) / 100.0));
			return true;
		}
		return false;
	}
}
