#include "AcSeasonSchedule.h"

#include "AcCore/AcDatRegionCalendar.h"
#include "AcDarkDestinyScenery.h"

#include "Math/UnrealMathUtility.h"

// The order the timed paces cycle in, and EAcCalendarSeason's.
static constexpr int32 SeasonCount = 4;
// The Dereth calendar's twelve months, in three-month lore quarters from Morningthaw (Spring).
static constexpr int32 DerethMonthCount = 12;
static constexpr int32 MonthsPerQuarter = 3;

static EAcCalendarSeason CycleSeason(int64 Steps)
{
	// Floor modulo, so a moment before the epoch still cycles.
	const int64 Index = ((Steps % SeasonCount) + SeasonCount) % SeasonCount;
	return static_cast<EAcCalendarSeason>(Index);
}

static EAcCalendarSeason NextSeasonOf(EAcCalendarSeason Season)
{
	return CycleSeason(static_cast<int64>(Season) + 1);
}

static int64 FloorDivide(int64 Value, int64 Divisor)
{
	const int64 Quotient = Value / Divisor;
	return (Value % Divisor != 0 && (Value < 0) != (Divisor < 0)) ? Quotient - 1 : Quotient;
}

static int64 MonthIndex(const FDateTime& Utc)
{
	return static_cast<int64>(Utc.GetYear()) * 12 + (Utc.GetMonth() - 1);
}

static FDateTime FirstOfMonth(int64 Index)
{
	const int64 Year = FloorDivide(Index, 12);
	return FDateTime(static_cast<int32>(Year), static_cast<int32>(Index - Year * 12) + 1, 1);
}

FDateTime AcSeasonSchedule::Epoch()
{
	return FDateTime(2025, 12, 1);
}

bool AcSeasonSchedule::IsBuilt(EAcCalendarSeason Season)
{
	return Season == EAcCalendarSeason::Winter || Season == EAcCalendarSeason::Spring ||
		Season == EAcCalendarSeason::Autumn;
}

bool AcSeasonSchedule::UsesDefaultLook(EAcCalendarSeason Season)
{
	return Season == EAcCalendarSeason::Summer;
}

bool AcSeasonSchedule::IsChoosable(EAcCalendarSeason Season)
{
	return IsBuilt(Season) || UsesDefaultLook(Season);
}

EAcSeason AcSeasonSchedule::Present(EAcCalendarSeason Season)
{
	if (!IsBuilt(Season))
	{
		return EAcSeason::Default;
	}
	switch (Season)
	{
	case EAcCalendarSeason::Winter: return EAcSeason::Winter;
	case EAcCalendarSeason::Spring: return EAcSeason::Spring;
	case EAcCalendarSeason::Autumn: return EAcSeason::Autumn;
	default: return EAcSeason::Default;
	}
}

EAcCalendarSeason AcSeasonSchedule::RealSeason(const FDateTime& Utc)
{
	// December starts Winter: shift a month so each season is three whole months from Winter's.
	return CycleSeason(FloorDivide(MonthIndex(Utc) + 1, 3));
}

TOptional<AcSeasonSchedule::FDerethClock> AcSeasonSchedule::ReadDerethClock(const AcCore::FRegionCalendar& Calendar,
	double GameTime)
{
	if (Calendar.Seasons.size() != DerethMonthCount || Calendar.DaysPerYear <= 0 || !(Calendar.DayLength > 0.0f))
	{
		return {};
	}
	const std::optional<AcCore::FCalendarDate> Date = AcCore::FindCalendarDate(Calendar, GameTime);
	if (!Date || Date->Season >= static_cast<uint32>(DerethMonthCount))
	{
		return {};
	}
	FDerethClock Clock;
	Clock.Month = static_cast<int32>(Date->Season);
	// Where the year stands, as GameTime::CalcDayBegin computes it (re/wire/game-time.md).
	const double YearLength = static_cast<double>(Calendar.DayLength) * Calendar.DaysPerYear;
	const double Absolute = GameTime + Calendar.ZeroTime;
	const double IntoYear = Absolute - FMath::FloorToDouble(Absolute / YearLength) * YearLength;
	const int32 NextQuarterMonth = (Clock.Month / MonthsPerQuarter + 1) * MonthsPerQuarter % DerethMonthCount;
	double Seconds = Calendar.Seasons[NextQuarterMonth].Begin * static_cast<double>(Calendar.DayLength) - IntoYear;
	if (Seconds <= 0.0)
	{
		Seconds += YearLength;
	}
	Clock.SecondsToNextQuarter = Seconds;
	return Clock;
}

TOptional<EAcCalendarSeason> AcSeasonSchedule::FindWorldPin(const FString& SourceIdentity)
{
	// Dark Destiny's scenery is Turbine's early foliage in spring palettes (#7745).
	if (AcDarkDestinyScenery::IsDarkDestinySource(SourceIdentity))
	{
		return EAcCalendarSeason::Spring;
	}
	return {};
}

static void ResolveTimed(EAcSeasonPace Pace, const FDateTime& UtcNow, AcSeasonSchedule::FResult& Result)
{
	const FDateTime Epoch = AcSeasonSchedule::Epoch();
	switch (Pace)
	{
	case EAcSeasonPace::Month:
	{
		const int64 Months = MonthIndex(UtcNow) - MonthIndex(Epoch);
		Result.Calendar = CycleSeason(Months);
		Result.NextChange = FirstOfMonth(MonthIndex(UtcNow) + 1);
		break;
	}
	case EAcSeasonPace::Day:
	case EAcSeasonPace::SixHours:
	{
		const FTimespan Period = Pace == EAcSeasonPace::Day ? FTimespan::FromDays(1.0) : FTimespan::FromHours(6.0);
		const int64 Steps = FloorDivide((UtcNow - Epoch).GetTicks(), Period.GetTicks());
		Result.Calendar = CycleSeason(Steps);
		Result.NextChange = Epoch + FTimespan((Steps + 1) * Period.GetTicks());
		break;
	}
	default:
	{
		Result.Calendar = AcSeasonSchedule::RealSeason(UtcNow);
		// The next season starts on the first of the next of March, June, September and December.
		const int64 Shifted = MonthIndex(UtcNow) + 1;
		Result.NextChange = FirstOfMonth((FloorDivide(Shifted, 3) + 1) * 3 - 1);
		break;
	}
	}
}

AcSeasonSchedule::FResult AcSeasonSchedule::Resolve(const FAcSeasonSetting& Setting, const FDateTime& UtcNow,
	const TOptional<FDerethClock>& Dereth, const TOptional<EAcCalendarSeason>& WorldPin)
{
	FResult Result;
	switch (Setting.Mode)
	{
	case EAcSeasonMode::Off:
		return Result;
	case EAcSeasonMode::Choose:
		Result.Source = ESource::Chosen;
		Result.Calendar = Setting.Chosen;
		break;
	default:
		if (WorldPin.IsSet())
		{
			Result.Source = ESource::World;
			Result.Calendar = *WorldPin;
		}
		else
		{
			Result.Source = ESource::Schedule;
			if (Setting.Pace == EAcSeasonPace::Dereth && Dereth.IsSet())
			{
				// The lore quarters from Morningthaw: Spring, Summer, Autumn, then Winter.
				Result.Calendar = CycleSeason(Dereth->Month / MonthsPerQuarter + 1);
				Result.NextChange = UtcNow + FTimespan::FromSeconds(Dereth->SecondsToNextQuarter);
			}
			else
			{
				// Dereth falls back to the real seasons until the server's clock is known.
				ResolveTimed(Setting.Pace == EAcSeasonPace::Dereth ? EAcSeasonPace::Real : Setting.Pace, UtcNow, Result);
			}
			Result.NextSeason = NextSeasonOf(*Result.Calendar);
		}
		break;
	}
	Result.Presented = Present(*Result.Calendar);
	return Result;
}

FAcSeasonSetting AcSeasonSchedule::StepSettingRow(const FAcSeasonSetting& Current, int32 Delta)
{
	constexpr int32 LastChoice = static_cast<int32>(EAcCalendarSeason::Autumn);
	int32 Index = 0;
	switch (Current.Mode)
	{
	case EAcSeasonMode::Off: Index = 0; break;
	case EAcSeasonMode::Automatic: Index = 1; break;
	default: Index = 2 + FMath::Min(static_cast<int32>(Current.Chosen), LastChoice); break;
	}
	Index = FMath::Clamp(Index + Delta, 0, LastChoice + 2);
	FAcSeasonSetting Next = Current;
	Next.Mode = Index == 0 ? EAcSeasonMode::Off : Index == 1 ? EAcSeasonMode::Automatic : EAcSeasonMode::Choose;
	if (Index >= 2)
	{
		Next.Chosen = static_cast<EAcCalendarSeason>(Index - 2);
	}
	return Next;
}

const TCHAR* AcSeasonSchedule::LexToString(EAcCalendarSeason Season)
{
	switch (Season)
	{
	case EAcCalendarSeason::Winter: return TEXT("Winter");
	case EAcCalendarSeason::Spring: return TEXT("Spring");
	case EAcCalendarSeason::Summer: return TEXT("Summer");
	default: return TEXT("Autumn");
	}
}

const TCHAR* AcSeasonSchedule::LexToString(EAcSeasonMode Mode)
{
	switch (Mode)
	{
	case EAcSeasonMode::Choose: return TEXT("Choose");
	case EAcSeasonMode::Off: return TEXT("Off");
	default: return TEXT("Automatic");
	}
}

const TCHAR* AcSeasonSchedule::LexToString(EAcSeasonPace Pace)
{
	switch (Pace)
	{
	case EAcSeasonPace::Dereth: return TEXT("Dereth");
	case EAcSeasonPace::Month: return TEXT("Month");
	case EAcSeasonPace::Day: return TEXT("Day");
	case EAcSeasonPace::SixHours: return TEXT("SixHours");
	default: return TEXT("Real");
	}
}
