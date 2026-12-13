#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"

/**
 * Intel XeSS start-up (ADR 0042 section 6, #7892): the test-channel switch for XeLL, XeFG and Auto
 * choosing XeSS on Intel, the start-up gate that keeps XeLL and XeFG from initialising where they
 * cannot be used, and the diagnostic lines a feedback report carries.
 *
 * The switch is the console variable ac.XeSS.TestFeatures (default 0). An install on the test channel
 * defaults it to 1; a player's own Engine.ini or command line wins. It is read once at start-up, before
 * the XeSS plugin's PostSplashScreen modules load.
 */
namespace MattekarIntelXe
{
	/** PCI vendor id of Intel graphics adapters. */
	inline constexpr uint32 IntelVendorId = 0x8086;

	/** Why XeLL and XeFG were or were not allowed to initialise this session. */
	enum class EModuleGate : uint8
	{
		/** The test switch is off: Intel's low-latency and frame-generation modules stay unloaded. */
		DisabledBySwitch,
		/** A non-Intel adapter and the player did not pick XeSS: no Intel SDK call is made for them. */
		DisabledNotIntel,
		/** No real GPU (null RHI, or the vendor is unknown). */
		DisabledNoAdapter,
		/** Intel adapter, switch on. */
		EnabledIntel,
		/** Not Intel, but the player picked XeSS explicitly, so the SDK is asked and its answer logged. */
		EnabledPickedByPlayer,
	};

	/** The rule, pure for tests: may XeLL and XeFG initialise, from the switch, adapter and saved Upscaler. */
	MATTEKARSETTINGSBOOTSTRAP_API EModuleGate DecideModuleGate(bool bTestFeatures, uint32 VendorId, const FString& SavedUpscaler);

	MATTEKARSETTINGSBOOTSTRAP_API bool IsModuleGateEnabled(EModuleGate Gate);

	/**
	 * Narrower than the module gate, for XeFG alone: the gate is enabled and XeSS is what will run, because
	 * the player saved XeSS or saved Auto on an Intel adapter. XeLL serves every upscaler where Reflex is
	 * absent, but XeFG runs only under XeSS, so it must not load, create its context or register its
	 * swapchain provider for any other saved choice.
	 */
	MATTEKARSETTINGSBOOTSTRAP_API bool IsFrameGenerationAllowed(EModuleGate Gate, uint32 VendorId, const FString& SavedUpscaler);

	/**
	 * Pure for tests: XeFG was kept unloaded this session only because XeSS was not the saved upscaler at
	 * start-up, so restarting with XeSS saved would load it. False when the switch is off or there is no
	 * adapter (a restart changes nothing), and when XeFG was allowed (its support answer is the SDK's).
	 */
	MATTEKARSETTINGSBOOTSTRAP_API bool DoesRestartEnableFrameGeneration(EModuleGate Gate, bool bFrameGenerationAllowed);

	/** DoesRestartEnableFrameGeneration for this session's start-up decision (false until it has run). */
	MATTEKARSETTINGSBOOTSTRAP_API bool IsFrameGenerationDeferredToRestart();

	/** ac.XeSS.TestFeatures as it stands now. */
	MATTEKARSETTINGSBOOTSTRAP_API bool AreTestFeaturesEnabled();

	/** The gate decided at start-up (DisabledNoAdapter until the decision has run). */
	MATTEKARSETTINGSBOOTSTRAP_API EModuleGate GetModuleGate();

	/** The player's saved Upscaler ("Auto" / "DLSS" / "FSR" / "TSR" / "XeSS"), read from MattekarUser.ini. */
	MATTEKARSETTINGSBOOTSTRAP_API FString ReadSavedUpscaler();

	/**
	 * The lines a feedback report attaches (xess-diagnostics.txt): the adapter and gate decision, the
	 * swapchain arbitration, every line Intel's XeSS, XeLL and XeFG modules logged (with the SDK's result
	 * codes), and the latest upscaler policy applies. Bounded; oldest start-up lines are kept first.
	 */
	MATTEKARSETTINGSBOOTSTRAP_API TArray<FString> GetDiagnosticLines();

	/** Add a line to the diagnostics (the upscaler policy's apply summary). */
	MATTEKARSETTINGSBOOTSTRAP_API void RecordPolicyLine(const FString& Line);

	/** Module start-up: the test-channel default, the diagnostics recorder. */
	void Install();
	void Shutdown();
}
