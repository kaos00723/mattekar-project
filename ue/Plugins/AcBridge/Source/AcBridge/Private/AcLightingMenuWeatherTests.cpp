#if WITH_DEV_AUTOMATION_TESTS

#include "AcLightingMenuWeather.h"
#include "AcRetailBackendTestScope.h"
#include "HAL/IConsoleManager.h"
#include "Misc/AutomationTest.h"

#include "ac_bridge_protocol.h"

// Saves a console variable and puts it back as it was: the console layer only if the console had set it.
struct FAcLightingWeatherCvarScope
{
	explicit FAcLightingWeatherCvarScope(const TCHAR* Name)
		: Variable(IConsoleManager::Get().FindConsoleVariable(Name))
	{
		if (Variable)
		{
			SavedValue = Variable->GetString();
			SavedFlags = Variable->GetFlags();
		}
	}

	~FAcLightingWeatherCvarScope()
	{
		if (!Variable)
		{
			return;
		}
		if ((SavedFlags & ECVF_SetByMask) == ECVF_SetByConsole)
		{
			Variable->Set(*SavedValue, ECVF_SetByConsole);
		}
		else
		{
			Variable->Unset(ECVF_SetByConsole);
		}
	}

	FAcLightingWeatherCvarScope(const FAcLightingWeatherCvarScope&) = delete;
	FAcLightingWeatherCvarScope& operator=(const FAcLightingWeatherCvarScope&) = delete;

	IConsoleVariable* Variable = nullptr;

private:
	FString SavedValue;
	EConsoleVariableFlags SavedFlags = ECVF_Default;
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcLightingMenuWeatherRoutesNativeTest,
	"Mattekar.Lighting.MenuWeatherRoutesNative",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcLightingMenuWeatherRoutesNativeTest::RunTest(const FString& Parameters)
{
	const FAcLightingWeatherCvarScope Pin(TEXT("ac.Native.CaptureDayGroup"));
	if (!TestNotNull(TEXT("the native day-group pin exists in this build"), Pin.Variable))
	{
		return false;
	}
	const int32 Rain = static_cast<int32>(AC_WEATHER_DAY_GROUP_RAIN);
	const int32 Clear = static_cast<int32>(AC_WEATHER_DAY_GROUP_CLEAR);

	{
		// Native: the next PIE's backend when no play world runs (as in this test).
		const FAcLightingWeatherCvarScope Backend(TEXT("ac.NativeBackend"));
		if (!TestNotNull(TEXT("ac.NativeBackend exists"), Backend.Variable))
		{
			return false;
		}
		Backend.Variable->Set(1, ECVF_SetByConsole);
		TestTrue(TEXT("native is active"), AcLightingMenuWeather::IsNativeActive());

		FString Status;
		TestTrue(TEXT("Rain routes to the native pin"), AcLightingMenuWeather::RequestNative(Rain, Status));
		TestEqual(TEXT("the native session is pinned to the rain group"), AcLightingMenuWeather::GetNativePin(), Rain);
		TestTrue(TEXT("the status names the pinned group"), Status.Contains(FString::FromInt(Rain)));

		TestTrue(TEXT("Restore routes to the native pin"), AcLightingMenuWeather::RequestNative(INDEX_NONE, Status));
		TestEqual(TEXT("Restore follows the server calendar again"), AcLightingMenuWeather::GetNativePin(), INDEX_NONE);
		TestEqual(TEXT("the pin is released to -1"), Pin.Variable->GetInt(), -1);
	}

	{
		// Retail: the menu keeps its bridge action and the native pin is left alone.
		const FAcRetailBackendTestScope RetailBackend;
		TestFalse(TEXT("retail is not native"), AcLightingMenuWeather::IsNativeActive());
		Pin.Variable->Set(Clear, ECVF_SetByConsole);
		FString Status = TEXT("unchanged");
		TestFalse(TEXT("Rain on retail goes to the bridge"), AcLightingMenuWeather::RequestNative(Rain, Status));
		TestEqual(TEXT("retail leaves the status to the bridge path"), Status, FString(TEXT("unchanged")));
		TestEqual(TEXT("retail leaves the native pin alone"), AcLightingMenuWeather::GetNativePin(), Clear);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcLightingMenuClockRoutesNativeTest,
	"Mattekar.Lighting.MenuClockRoutesNative",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcLightingMenuClockRoutesNativeTest::RunTest(const FString& Parameters)
{
	const FAcLightingWeatherCvarScope Hold(TEXT("ac.Native.CaptureDayPhase"));
	if (!TestNotNull(TEXT("the native day-phase hold exists in this build"), Hold.Variable))
	{
		return false;
	}
	constexpr float Midday = 0.5625f;

	{
		const FAcLightingWeatherCvarScope Backend(TEXT("ac.NativeBackend"));
		if (!TestNotNull(TEXT("ac.NativeBackend exists"), Backend.Variable))
		{
			return false;
		}
		Backend.Variable->Set(1, ECVF_SetByConsole);
		FString Status;
		TestTrue(TEXT("Midday routes to the native hold"), AcLightingMenuWeather::RequestNativeClock(Midday, false, Status));
		TestEqual(TEXT("the native session holds midday"), AcLightingMenuWeather::GetNativePhase(), Midday);
		TestTrue(TEXT("the status names the held phase"), Status.Contains(TEXT("0.5625")));
		TestTrue(TEXT("Restore routes to the native hold"), AcLightingMenuWeather::RequestNativeClock(Midday, true, Status));
		TestTrue(TEXT("Restore follows the server clock again"), AcLightingMenuWeather::GetNativePhase() < 0.0f);
	}

	{
		const FAcRetailBackendTestScope RetailBackend;
		Hold.Variable->Set(0.27f, ECVF_SetByConsole);
		FString Status = TEXT("unchanged");
		TestFalse(TEXT("Midday on retail goes to the bridge"), AcLightingMenuWeather::RequestNativeClock(Midday, false, Status));
		TestEqual(TEXT("retail leaves the status to the bridge path"), Status, FString(TEXT("unchanged")));
		TestEqual(TEXT("retail leaves the native hold alone"), AcLightingMenuWeather::GetNativePhase(), 0.27f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcLightingMenuWeatherOverridesTest,
	"Mattekar.Lighting.MenuWeatherOverrides",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// #8137: a console ac.weather.ForceState hides the day group the menu pins. The menu shows it and clears it, and
// leaves the fog and sky tuning it edits alone.
bool FAcLightingMenuWeatherOverridesTest::RunTest(const FString& Parameters)
{
	const FAcLightingWeatherCvarScope State(TEXT("ac.weather.ForceState"));
	const FAcLightingWeatherCvarScope Precipitation(TEXT("ac.weather.ForcePrecipitation"));
	const FAcLightingWeatherCvarScope Intensity(TEXT("ac.weather.ForceIntensity"));
	const FAcLightingWeatherCvarScope Lightning(TEXT("ac.weather.ForceLightning"));
	const FAcLightingWeatherCvarScope SkyChar(TEXT("ac.weather.ForceSkyCharacter"));
	const FAcLightingWeatherCvarScope SkyDrift(TEXT("ac.weather.ForceSkyDrift"));
	const FAcLightingWeatherCvarScope Wetness(TEXT("ac.weather.surface.ForceWetness"));
	const FAcLightingWeatherCvarScope Snow(TEXT("ac.weather.surface.ForceSnow"));
	const FAcLightingWeatherCvarScope SnowClimate(TEXT("ac.weather.surface.ForceSnowClimate"));
	const FAcLightingWeatherCvarScope Fog(TEXT("ac.weather.FogDensityScale"));
	if (!TestNotNull(TEXT("ac.weather.ForceState exists"), State.Variable) ||
		!TestNotNull(TEXT("ac.weather.FogDensityScale exists"), Fog.Variable))
	{
		return false;
	}

	AcLightingMenuWeather::ClearConsoleOverrides();
	TestEqual(TEXT("no override shows once cleared"), AcLightingMenuWeather::DescribeConsoleOverrides(), FString());
	// Clearing restores the value under the console layer, which a project or code setting may own.
	const int32 UnforcedState = State.Variable->GetInt();

	State.Variable->Set(0, ECVF_SetByConsole);
	Fog.Variable->Set(1.25f, ECVF_SetByConsole);
	const FString Shown = AcLightingMenuWeather::DescribeConsoleOverrides();
	TestEqual(TEXT("the menu shows the forced state, and not the fog tuning"), Shown, FString(TEXT("ForceState=0")));

	TestEqual(TEXT("one override is cleared"), AcLightingMenuWeather::ClearConsoleOverrides(), 1);
	TestEqual(TEXT("the state follows the weather again"), State.Variable->GetInt(), UnforcedState);
	TestEqual(TEXT("nothing is left to show"), AcLightingMenuWeather::DescribeConsoleOverrides(), FString());
	TestEqual(TEXT("the fog tuning stays at the console's value"), Fog.Variable->GetFloat(), 1.25f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcLightingMenuWeatherPhasePresetsTest,
	"Mattekar.Lighting.MenuWeatherPhasePresets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcLightingMenuWeatherPhasePresetsTest::RunTest(const FString& Parameters)
{
	const FAcLightingWeatherCvarScope State(TEXT("ac.weather.ForceState"));
	const FAcLightingWeatherCvarScope Precipitation(TEXT("ac.weather.ForcePrecipitation"));
	const FAcLightingWeatherCvarScope Intensity(TEXT("ac.weather.ForceIntensity"));
	const FAcLightingWeatherCvarScope Lightning(TEXT("ac.weather.ForceLightning"));
	const FAcLightingWeatherCvarScope SkyChar(TEXT("ac.weather.ForceSkyCharacter"));
	const FAcLightingWeatherCvarScope SkyDrift(TEXT("ac.weather.ForceSkyDrift"));
	if (!TestNotNull(TEXT("ac.weather.ForceState exists"), State.Variable) ||
		!TestNotNull(TEXT("ac.weather.ForceSkyCharacter exists"), SkyChar.Variable))
	{
		return false;
	}

	FString Status;
	TestTrue(TEXT("Storm preset applies"), AcLightingMenuWeather::ApplyPhasePreset(
		AcLightingMenuWeather::EPhasePreset::Storm, Status));
	TestEqual(TEXT("Storm forces state 3"), State.Variable->GetInt(), 3);
	TestEqual(TEXT("Storm forces rain precipitation"), Precipitation.Variable->GetInt(), 1);
	TestEqual(TEXT("Storm enables lightning"), Lightning.Variable->GetInt(), 1);

	TestTrue(TEXT("Cirrus preset replaces Storm cleanly"), AcLightingMenuWeather::ApplyPhasePreset(
		AcLightingMenuWeather::EPhasePreset::Cirrus, Status));
	TestEqual(TEXT("Cirrus forces clear state 0"), State.Variable->GetInt(), 0);
	TestTrue(TEXT("Cirrus clears prior precipitation override"),
		(Precipitation.Variable->GetFlags() & ECVF_SetByMask) != ECVF_SetByConsole);
	TestTrue(TEXT("Cirrus clears prior lightning override"),
		(Lightning.Variable->GetFlags() & ECVF_SetByMask) != ECVF_SetByConsole);
	TestTrue(TEXT("Cirrus pushes sky character toward upper veil"), SkyChar.Variable->GetFloat() > 0.9f);

	TestTrue(TEXT("ClearConsoleOverrides clears the active preset"), AcLightingMenuWeather::ClearConsoleOverrides() >= 3);
	TestTrue(TEXT("ClearConsoleOverrides unsets ForceSkyCharacter"),
		(SkyChar.Variable->GetFlags() & ECVF_SetByMask) != ECVF_SetByConsole);
	TestTrue(TEXT("ClearConsoleOverrides unsets ForceSkyDrift"),
		(SkyDrift.Variable->GetFlags() & ECVF_SetByMask) != ECVF_SetByConsole);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
