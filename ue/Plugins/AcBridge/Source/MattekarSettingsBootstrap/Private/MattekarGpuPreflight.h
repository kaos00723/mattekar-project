#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "HAL/Platform.h"

/**
 * #8128: the game's graphics check, run at EarliestPossible, before the engine picks its RHI. That
 * choice is not left until RHIInit: a PostConfigInit module asking GetSelectedDynamicRHIModuleName
 * (XeSSVulkanRHISetup, WindowsDeviceProfileSelector) makes it then, so PreRHIInit is too late. The project ships
 * PCD3D_SM6 only, so an adapter the engine would not run at SM6 sends it to D3D11, which has no
 * shader formats here and ends in a fatal "not configured" assert. This check says instead, in plain
 * words, what the card or driver lacks, and exits cleanly.
 *
 * The SM6 floor is the engine's FindMaxRHIFeatureLevel (D3D12RHI WindowsD3D12Device.cpp). PCD3D_SM6
 * runs bindless for ray tracing only (BaseWindowsEngine.ini), so binding tier 2 is enough.
 */
namespace MattekarGpuRequirements
{
	// Mirrored in wizard/SystemCheck.cs (GpuRequirements); tools/harness/test_gpu_requirements_mirror.py
	// compares the two, so Setup and the game cannot drift.
	inline constexpr uint32 MinFeatureLevel = 0xC000;		// D3D_FEATURE_LEVEL_12_0
	inline constexpr uint32 MinShaderModel = 0x66;			// D3D_SHADER_MODEL_6_6
	inline constexpr uint32 MinResourceBindingTier = 2;		// D3D12_RESOURCE_BINDING_TIER_2
}

/** What one adapter reports. Zero or false where the query failed. */
struct FMattekarGpuAdapterCaps
{
	FString Description;
	uint32 VendorId = 0;
	/** The user-mode driver version (IDXGIAdapter::CheckInterfaceSupport), four 16-bit parts. */
	uint64 DriverVersion = 0;
	bool bDeviceCreated = false;
	uint32 FeatureLevel = 0;
	uint32 ShaderModel = 0;
	/** The highest shader model the D3D12 runtime would let us ask about; it caps ShaderModel. */
	uint32 ShaderModelQueryCeiling = 0;
	bool bWaveOps = false;
	bool bTypedAtomic64 = false;
	/** OPTIONS9 answered at all: a runtime older than Windows build 20348 cannot. */
	bool bTypedAtomic64Queried = false;
	uint32 ResourceBindingTier = 0;
};

struct FMattekarGpuShortfall
{
	FString Requirement;
	FString Found;
	FString Needed;
	/** A newer driver may fix it; otherwise the card itself cannot. */
	bool bDriverMayFix = false;
};

enum class EMattekarGpuVerdict : uint8
{
	Meets,
	/** Nothing failed, but something could not be confirmed here; the engine decides. */
	Unconfirmed,
	Fails,
};

struct FMattekarGpuEvaluation
{
	EMattekarGpuVerdict Verdict = EMattekarGpuVerdict::Fails;
	TArray<FMattekarGpuShortfall> Shortfalls;
	TArray<FString> Unconfirmed;
};

namespace MattekarGpuPreflight
{
	FMattekarGpuEvaluation Evaluate(const FMattekarGpuAdapterCaps& Caps);

	/** The adapter to report: the first that meets, else the first unconfirmed, else the closest. */
	int32 ChooseAdapter(const TArray<FMattekarGpuAdapterCaps>& Adapters, const TArray<FMattekarGpuEvaluation>& Evaluations);

	FString DescribeDriver(uint32 VendorId, uint64 DriverVersion);

	/** The plain-words message for an adapter that fails; Adapter may be null when none was found. */
	FString BuildMessage(const FMattekarGpuAdapterCaps* Adapter, const FMattekarGpuEvaluation& Evaluation);

	/** Drops the RHI switches we do not ship and, when no adapter can run SM6, says why and exits. */
	void RunAtStartup();

	/** CommandLine without the switches that force an RHI this project does not ship. */
	FString StripUnsupportedRhiSwitches(const FString& CommandLine, TArray<FString>& OutRemoved);
}
