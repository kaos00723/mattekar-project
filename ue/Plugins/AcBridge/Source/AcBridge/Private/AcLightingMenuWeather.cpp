#include "AcLightingMenuWeather.h"

#include "AcBridgeSubsystem.h"
#include "AcLobbyDomain.h"
#include "AcWeatherDomain.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"

static IConsoleVariable* FindNativeDayGroupPin()
{
	// Defined by the native session (AcNativeSessionPublication.cpp) outside shipping builds.
	return IConsoleManager::Get().FindConsoleVariable(TEXT("ac.Native.CaptureDayGroup"));
}

bool AcLightingMenuWeather::IsNativeActive()
{
	// The play session the developer is looking at decides: a PIE world before any other Game world (each subsystem
	// picked its backend when its world initialised, so two contexts can differ), then the next PIE's backend.
	if (GEngine)
	{
		for (const EWorldType::Type WorldType : { EWorldType::PIE, EWorldType::Game })
		{
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				const UWorld* World = Context.World();
				if (!World || Context.WorldType != WorldType)
				{
					continue;
				}
				if (UAcBridgeSubsystem* Bridge = World->GetSubsystem<UAcBridgeSubsystem>())
				{
					const UAcLobbyDomain* Lobby = Bridge->GetDomain<UAcLobbyDomain>();
					return Lobby && Lobby->IsNativeBackend();
				}
			}
		}
	}
	return UAcLobbyDomain::IsNativeBackendRequested();
}

bool AcLightingMenuWeather::PinNative(int32 DayGroup)
{
	IConsoleVariable* Pin = FindNativeDayGroupPin();
	if (!Pin)
	{
		return false;
	}
	// Console priority, as typing the command would: the menu speaks for the developer at the console.
	Pin->Set(DayGroup == INDEX_NONE ? -1 : DayGroup, ECVF_SetByConsole);
	return true;
}

int32 AcLightingMenuWeather::GetNativePin()
{
	const IConsoleVariable* Pin = FindNativeDayGroupPin();
	const int32 DayGroup = Pin ? Pin->GetInt() : -1;
	return DayGroup < 0 ? INDEX_NONE : DayGroup;
}

bool AcLightingMenuWeather::RequestNative(int32 DayGroup, FString& OutStatus)
{
	if (!IsNativeActive())
	{
		return false;
	}
	if (!PinNative(DayGroup))
	{
		OutStatus = TEXT("this build has no native weather pin");
	}
	else
	{
		OutStatus = DayGroup == INDEX_NONE ? TEXT("native weather follows the server calendar")
			: FString::Printf(TEXT("native session pinned to day group %d"), DayGroup);
	}
	return true;
}

// The overrides that freeze the rendered weather whatever the day group says (AcWeatherDomain's test presets set
// them). ac.weather.ResetOverrides clears these and the fog and sky tuning too; the menu leaves the tuning alone.
static const TCHAR* const GWeatherStateOverrides[] = {
	TEXT("ac.weather.ForceState"),
	TEXT("ac.weather.ForcePrecipitation"),
	TEXT("ac.weather.ForceIntensity"),
	TEXT("ac.weather.ForceLightning"),
	TEXT("ac.weather.ForceSkyCharacter"),
	TEXT("ac.weather.ForceSkyDrift"),
	TEXT("ac.weather.surface.ForceWetness"),
	TEXT("ac.weather.surface.ForceSnow"),
	TEXT("ac.weather.surface.ForceSnowClimate"),
};

static bool IsSetByConsole(const IConsoleVariable& Variable)
{
	return (Variable.GetFlags() & ECVF_SetByMask) == ECVF_SetByConsole;
}

FString AcLightingMenuWeather::DescribeConsoleOverrides()
{
	FString Description;
	for (const TCHAR* Name : GWeatherStateOverrides)
	{
		const IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(Name);
		if (Variable && IsSetByConsole(*Variable))
		{
			Description += FString::Printf(TEXT("%s%s=%s"), Description.IsEmpty() ? TEXT("") : TEXT(", "),
				Name + FCString::Strlen(TEXT("ac.weather.")), *Variable->GetString());
		}
	}
	return Description;
}

int32 AcLightingMenuWeather::ClearConsoleOverrides()
{
	int32 Cleared = 0;
	for (const TCHAR* Name : GWeatherStateOverrides)
	{
		IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(Name);
		if (Variable && IsSetByConsole(*Variable))
		{
			Variable->Unset(ECVF_SetByConsole);
			++Cleared;
		}
	}
	return Cleared;
}

static void SetConsoleInt(const TCHAR* Name, int32 Value)
{
	if (IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(Name))
	{
		Variable->Set(Value, ECVF_SetByConsole);
	}
}

static void SetConsoleFloat(const TCHAR* Name, float Value)
{
	if (IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(Name))
	{
		Variable->Set(Value, ECVF_SetByConsole);
	}
}

bool AcLightingMenuWeather::ApplyPhasePreset(EPhasePreset Preset, FString& OutStatus)
{
	ClearConsoleOverrides();

	switch (Preset)
	{
	case EPhasePreset::Cumulus:
		SetConsoleInt(TEXT("ac.weather.ForceState"), 0);
		SetConsoleFloat(TEXT("ac.weather.ForceSkyCharacter"), 0.10f);
		SetConsoleFloat(TEXT("ac.weather.ForceSkyDrift"), 0.25f);
		OutStatus = TEXT("preset: Sunny fair-weather cumulus");
		return true;
	case EPhasePreset::Cirrus:
		SetConsoleInt(TEXT("ac.weather.ForceState"), 0);
		SetConsoleFloat(TEXT("ac.weather.ForceSkyCharacter"), 0.95f);
		SetConsoleFloat(TEXT("ac.weather.ForceSkyDrift"), -0.35f);
		OutStatus = TEXT("preset: Sunny sweeping cirrus veil");
		return true;
	case EPhasePreset::Cloudy:
		SetConsoleInt(TEXT("ac.weather.ForceState"), 1);
		SetConsoleFloat(TEXT("ac.weather.ForceSkyCharacter"), 0.50f);
		SetConsoleFloat(TEXT("ac.weather.ForceSkyDrift"), 0.20f);
		OutStatus = TEXT("preset: Cloudy stratocumulus");
		return true;
	case EPhasePreset::Rain:
		SetConsoleInt(TEXT("ac.weather.ForceState"), 2);
		SetConsoleInt(TEXT("ac.weather.ForcePrecipitation"), 1);
		SetConsoleFloat(TEXT("ac.weather.ForceIntensity"), 0.70f);
		OutStatus = TEXT("preset: Ordinary rain (nimbostratus)");
		return true;
	case EPhasePreset::Storm:
		SetConsoleInt(TEXT("ac.weather.ForceState"), 3);
		SetConsoleInt(TEXT("ac.weather.ForcePrecipitation"), 1);
		SetConsoleFloat(TEXT("ac.weather.ForceIntensity"), 1.00f);
		SetConsoleInt(TEXT("ac.weather.ForceLightning"), 1);
		OutStatus = TEXT("preset: Thunderstorm + sheet lightning");
		return true;
	case EPhasePreset::Snow:
		SetConsoleInt(TEXT("ac.weather.ForceState"), 2);
		SetConsoleInt(TEXT("ac.weather.ForcePrecipitation"), 2);
		SetConsoleFloat(TEXT("ac.weather.ForceIntensity"), 0.35f);
		OutStatus = TEXT("preset: Light snow");
		return true;
	case EPhasePreset::Blizzard:
		SetConsoleInt(TEXT("ac.weather.ForceState"), 2);
		SetConsoleInt(TEXT("ac.weather.ForcePrecipitation"), 2);
		SetConsoleFloat(TEXT("ac.weather.ForceIntensity"), 1.00f);
		OutStatus = TEXT("preset: Blizzard whiteout");
		return true;
	case EPhasePreset::Dust:
		SetConsoleInt(TEXT("ac.weather.ForceState"), 0);
		SetConsoleInt(TEXT("ac.weather.ForcePrecipitation"), 3);
		SetConsoleFloat(TEXT("ac.weather.ForceIntensity"), 0.90f);
		OutStatus = TEXT("preset: Desert dust clouds");
		return true;
	case EPhasePreset::Ash:
		SetConsoleInt(TEXT("ac.weather.ForceState"), 1);
		SetConsoleInt(TEXT("ac.weather.ForcePrecipitation"), 4);
		SetConsoleFloat(TEXT("ac.weather.ForceIntensity"), 0.90f);
		OutStatus = TEXT("preset: Volcanic ash plumes");
		return true;
	}
	return false;
}

bool AcLightingMenuWeather::TriggerLightning(FString& OutStatus, int32 ForcedType)
{
	if (GEngine)
	{
		for (const EWorldType::Type WorldType : { EWorldType::PIE, EWorldType::Game })
		{
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				const UWorld* World = Context.World();
				if (!World || Context.WorldType != WorldType)
				{
					continue;
				}
				if (UAcBridgeSubsystem* Bridge = World->GetSubsystem<UAcBridgeSubsystem>())
				{
					if (UAcWeatherDomain* Weather = Bridge->GetDomain<UAcWeatherDomain>())
					{
						if (Weather->RequestManualLightningStrike(ForcedType))
						{
							OutStatus = ForcedType == 0
								? TEXT("triggered cloud-to-ground fork in front of camera")
								: (ForcedType == 1
									? TEXT("triggered intracloud spider sheet in front of camera")
									: TEXT("triggered lightning strike in front of camera"));
							return true;
						}
						OutStatus = TEXT("lightning disabled (weather off or snow climate)");
						return false;
					}
				}
			}
		}
	}
	OutStatus = TEXT("no active play world for lightning");
	return false;
}

static IConsoleVariable* FindNativeDayPhaseHold()
{
	// Defined beside the day-group pin, outside shipping builds.
	return IConsoleManager::Get().FindConsoleVariable(TEXT("ac.Native.CaptureDayPhase"));
}

bool AcLightingMenuWeather::HoldNativePhase(float Phase)
{
	IConsoleVariable* Hold = FindNativeDayPhaseHold();
	if (!Hold)
	{
		return false;
	}
	Hold->Set(Phase < 0.0f ? -1.0f : FMath::Clamp(Phase, 0.0f, 0.9999f), ECVF_SetByConsole);
	return true;
}

float AcLightingMenuWeather::GetNativePhase()
{
	const IConsoleVariable* Hold = FindNativeDayPhaseHold();
	return Hold ? Hold->GetFloat() : -1.0f;
}

bool AcLightingMenuWeather::RequestNativeClock(float Phase, bool bRestore, FString& OutStatus)
{
	if (!IsNativeActive())
	{
		return false;
	}
	if (!HoldNativePhase(bRestore ? -1.0f : Phase))
	{
		OutStatus = TEXT("this build has no native day-phase hold");
	}
	else
	{
		OutStatus = bRestore ? TEXT("native session follows the server clock")
			: FString::Printf(TEXT("native session held at phase %.4f"), GetNativePhase());
	}
	return true;
}
