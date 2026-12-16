#include "AcProgressRateTracker.h"

#include "Math/UnrealMathUtility.h"

void FAcProgressRateTracker::StartSession(double Now, uint32 InPlayerIid, int64 TotalXp, int64 AvailableLuminance)
{
	bHasBaseline = true;
	bRunning = true;
	PlayerIid = InPlayerIid;
	LastTotalXp = TotalXp;
	LastLuminance = AvailableLuminance;
	ActiveSeconds = 0.0;
	ResumedAt = Now;
	SessionXp = 0;
	SessionLuminance = 0;
	Recent.Reset();
}

double FAcProgressRateTracker::ActiveSecondsAt(double Now) const
{
	return ActiveSeconds + (bRunning ? FMath::Max(0.0, Now - ResumedAt) : 0.0);
}

void FAcProgressRateTracker::Observe(double Now, uint32 InPlayerIid, int64 TotalXp, int64 AvailableLuminance)
{
	// Another character, or a total that went down (an Enlightenment): a new session from these values.
	if (!bHasBaseline || InPlayerIid != PlayerIid || TotalXp < LastTotalXp)
	{
		StartSession(Now, InPlayerIid, TotalXp, AvailableLuminance);
		return;
	}
	if (!bRunning)
	{
		bRunning = true;
		ResumedAt = Now;
	}
	const int64 XpGain = TotalXp - LastTotalXp;
	// Luminance spent at a Seer lowers the bank: no gain, and the next gain counts from the lower bank.
	const int64 LuminanceGain = FMath::Max<int64>(0, AvailableLuminance - LastLuminance);
	LastTotalXp = TotalXp;
	LastLuminance = AvailableLuminance;
	if (XpGain <= 0 && LuminanceGain <= 0)
	{
		return;
	}
	SessionXp += XpGain;
	SessionLuminance += LuminanceGain;
	const double Active = ActiveSecondsAt(Now);
	Recent.Add({Active, XpGain, LuminanceGain});
	int32 Expired = 0;
	while (Expired < Recent.Num() && Recent[Expired].Time <= Active - WindowSeconds)
	{
		++Expired;
	}
	Recent.RemoveAt(0, Expired, EAllowShrinking::No);
}

void FAcProgressRateTracker::Pause(double Now)
{
	if (bRunning)
	{
		ActiveSeconds = ActiveSecondsAt(Now);
		bRunning = false;
	}
}

void FAcProgressRateTracker::Reset(double Now)
{
	if (bHasBaseline)
	{
		const bool bWasRunning = bRunning;
		StartSession(Now, PlayerIid, LastTotalXp, LastLuminance);
		bRunning = bWasRunning;
	}
}

FAcProgressRates FAcProgressRateTracker::GetRates(double Now) const
{
	FAcProgressRates Rates;
	if (!bHasBaseline)
	{
		return Rates;
	}
	const double Active = ActiveSecondsAt(Now);
	Rates.SessionSeconds = Active;
	Rates.SessionXp = SessionXp;
	Rates.SessionLuminance = SessionLuminance;
	if (Active < MinimumSeconds)
	{
		return Rates;
	}
	int64 RecentXp = 0;
	int64 RecentLuminance = 0;
	for (const FGain& Gain : Recent)
	{
		if (Gain.Time > Active - WindowSeconds)
		{
			RecentXp += Gain.Xp;
			RecentLuminance += Gain.Luminance;
		}
	}
	const double PerHour = 3600.0;
	const double Window = FMath::Min(Active, WindowSeconds);
	Rates.RecentXpPerHour = static_cast<double>(RecentXp) / Window * PerHour;
	Rates.RecentLuminancePerHour = static_cast<double>(RecentLuminance) / Window * PerHour;
	Rates.SessionXpPerHour = static_cast<double>(SessionXp) / Active * PerHour;
	Rates.SessionLuminancePerHour = static_cast<double>(SessionLuminance) / Active * PerHour;
	return Rates;
}
