#include "MattekarGpuPreflight.h"

#include "CoreGlobals.h"
#include "GenericPlatform/GenericPlatformMisc.h"
#include "HAL/PlatformMisc.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/OutputDeviceRedirector.h"
#include "Misc/Parse.h"

#if PLATFORM_WINDOWS
#include "Templates/RefCounting.h"
#include "Windows/AllowWindowsPlatformTypes.h"
#include <d3d12.h>
#include <dxgi1_4.h>
#include "Windows/HideWindowsPlatformTypes.h"
#endif

DEFINE_LOG_CATEGORY_STATIC(LogMattekarGpuPreflight, Log, All);

static constexpr uint32 NvidiaVendorId = 0x10DE;
static constexpr uint32 AmdVendorId = 0x1002;
static constexpr uint32 IntelVendorId = 0x8086;

static FString DescribeFeatureLevel(const uint32 FeatureLevel)
{
	return FString::Printf(TEXT("%u_%u"), (FeatureLevel >> 12) & 0xF, (FeatureLevel >> 8) & 0xF);
}

static FString DescribeShaderModel(const uint32 ShaderModel)
{
	return FString::Printf(TEXT("%u.%u"), ShaderModel >> 4, ShaderModel & 0xF);
}

FMattekarGpuEvaluation MattekarGpuPreflight::Evaluate(const FMattekarGpuAdapterCaps& Caps)
{
	FMattekarGpuEvaluation Evaluation;
	if (!Caps.bDeviceCreated)
	{
		Evaluation.Shortfalls.Add({TEXT("DirectX 12"), TEXT("the driver could not start DirectX 12"),
			FString::Printf(TEXT("DirectX 12 feature level %s"), *DescribeFeatureLevel(MattekarGpuRequirements::MinFeatureLevel)),
			true});
		Evaluation.Verdict = EMattekarGpuVerdict::Fails;
		return Evaluation;
	}
	if (Caps.FeatureLevel < MattekarGpuRequirements::MinFeatureLevel)
	{
		Evaluation.Shortfalls.Add({TEXT("DirectX 12 feature level"), DescribeFeatureLevel(Caps.FeatureLevel),
			DescribeFeatureLevel(MattekarGpuRequirements::MinFeatureLevel) + TEXT(" or newer"), false});
	}
	if (Caps.ShaderModel < MattekarGpuRequirements::MinShaderModel)
	{
		if (Caps.ShaderModelQueryCeiling < MattekarGpuRequirements::MinShaderModel)
		{
			// The runtime cannot be asked about 6.6 at all (an older Windows without the game's own
			// D3D12 runtime), so a lower answer says nothing about the driver.
			Evaluation.Unconfirmed.Add(FString::Printf(TEXT("Shader Model %s (this DirectX 12 runtime reports up to %s)"),
				*DescribeShaderModel(MattekarGpuRequirements::MinShaderModel), *DescribeShaderModel(Caps.ShaderModelQueryCeiling)));
		}
		else
		{
			Evaluation.Shortfalls.Add({TEXT("Shader Model"), DescribeShaderModel(Caps.ShaderModel),
				DescribeShaderModel(MattekarGpuRequirements::MinShaderModel) + TEXT(" or newer"), true});
		}
	}
	if (!Caps.bWaveOps)
	{
		Evaluation.Shortfalls.Add({TEXT("Wave operations"), TEXT("not supported"), TEXT("supported"), true});
	}
	if (!Caps.bTypedAtomic64)
	{
		if (Caps.VendorId == IntelVendorId)
		{
			// The engine also accepts Intel's emulated typed atomics, which only its Intel extension can see.
			Evaluation.Unconfirmed.Add(TEXT("64-bit atomics (Intel emulation is checked by the engine)"));
		}
		else if (!Caps.bTypedAtomic64Queried)
		{
			Evaluation.Unconfirmed.Add(TEXT("64-bit atomics (this DirectX 12 runtime cannot be asked)"));
		}
		else
		{
			Evaluation.Shortfalls.Add({TEXT("64-bit atomics on typed resources"), TEXT("not supported"), TEXT("supported"), true});
		}
	}
	if (Caps.ResourceBindingTier < MattekarGpuRequirements::MinResourceBindingTier)
	{
		Evaluation.Shortfalls.Add({TEXT("Resource binding tier"), FString::Printf(TEXT("%u"), Caps.ResourceBindingTier),
			FString::Printf(TEXT("%u or higher"), MattekarGpuRequirements::MinResourceBindingTier), false});
	}
	Evaluation.Verdict = !Evaluation.Shortfalls.IsEmpty() ? EMattekarGpuVerdict::Fails
		: !Evaluation.Unconfirmed.IsEmpty() ? EMattekarGpuVerdict::Unconfirmed
		: EMattekarGpuVerdict::Meets;
	return Evaluation;
}

int32 MattekarGpuPreflight::ChooseAdapter(const TArray<FMattekarGpuAdapterCaps>& Adapters, const TArray<FMattekarGpuEvaluation>& Evaluations)
{
	check(Adapters.Num() == Evaluations.Num());
	for (const EMattekarGpuVerdict Wanted : {EMattekarGpuVerdict::Meets, EMattekarGpuVerdict::Unconfirmed})
	{
		for (int32 Index = 0; Index < Evaluations.Num(); ++Index)
		{
			if (Evaluations[Index].Verdict == Wanted)
			{
				return Index;
			}
		}
	}
	int32 Closest = INDEX_NONE;
	for (int32 Index = 0; Index < Evaluations.Num(); ++Index)
	{
		if (Closest == INDEX_NONE || Evaluations[Index].Shortfalls.Num() < Evaluations[Closest].Shortfalls.Num())
		{
			Closest = Index;
		}
	}
	return Closest;
}

FString MattekarGpuPreflight::DescribeDriver(const uint32 VendorId, const uint64 DriverVersion)
{
	if (DriverVersion == 0)
	{
		return TEXT("unknown");
	}
	const uint32 Part1 = static_cast<uint32>(DriverVersion >> 48) & 0xFFFF;
	const uint32 Part2 = static_cast<uint32>(DriverVersion >> 32) & 0xFFFF;
	const uint32 Part3 = static_cast<uint32>(DriverVersion >> 16) & 0xFFFF;
	const uint32 Part4 = static_cast<uint32>(DriverVersion) & 0xFFFF;
	FString Text = FString::Printf(TEXT("%u.%u.%u.%u"), Part1, Part2, Part3, Part4);
	if (VendorId == NvidiaVendorId)
	{
		// NVIDIA's own number is the last five digits: 32.0.15.9186 is 591.86.
		const uint32 Unified = (Part3 % 10) * 10000 + Part4;
		Text += FString::Printf(TEXT(" (NVIDIA %u.%02u)"), Unified / 100, Unified % 100);
	}
	return Text;
}

static const TCHAR* DriverSite(const uint32 VendorId)
{
	switch (VendorId)
	{
	case NvidiaVendorId: return TEXT("nvidia.com/drivers");
	case AmdVendorId: return TEXT("amd.com/support");
	case IntelVendorId: return TEXT("intel.com/support");
	default: return TEXT("your graphics card maker's website");
	}
}

FString MattekarGpuPreflight::BuildMessage(const FMattekarGpuAdapterCaps* Adapter, const FMattekarGpuEvaluation& Evaluation)
{
	FString Message = TEXT("Mattekar can't start on this computer's graphics card or driver.\n\n");
	if (Adapter)
	{
		Message += FString::Printf(TEXT("Graphics card: %s\nDriver: %s\n\n"),
			Adapter->Description.IsEmpty() ? TEXT("unknown") : *Adapter->Description,
			*DescribeDriver(Adapter->VendorId, Adapter->DriverVersion));
	}
	bool bDriverMayFixAll = true;
	for (const FMattekarGpuShortfall& Shortfall : Evaluation.Shortfalls)
	{
		Message += FString::Printf(TEXT("- %s: found %s, needs %s\n"), *Shortfall.Requirement, *Shortfall.Found, *Shortfall.Needed);
		bDriverMayFixAll &= Shortfall.bDriverMayFix;
	}
	Message += TEXT("\n");
	if (bDriverMayFixAll)
	{
		Message += FString::Printf(TEXT("Update your graphics driver (%s), then start Mattekar again. If this message comes back ")
			TEXT("after updating, this graphics card cannot run Mattekar."), DriverSite(Adapter ? Adapter->VendorId : 0));
	}
	else
	{
		Message += TEXT("This graphics card cannot run Mattekar. It needs a DirectX 12 card with Shader Model 6.6, ")
			TEXT("such as an NVIDIA GeForce GTX 900 series, AMD Radeon RX 400 series, or newer.");
	}
	return Message;
}

static bool IsUnsupportedRhiSwitch(const FString& Token)
{
	if (Token.Len() < 2 || (Token[0] != TEXT('-') && Token[0] != TEXT('/')))
	{
		return false;
	}
	const FString Name = Token.Mid(1);
	for (const TCHAR* Switch : {TEXT("dx11"), TEXT("d3d11"), TEXT("vulkan"), TEXT("opengl")})
	{
		if (Name.Equals(Switch, ESearchCase::IgnoreCase))
		{
			return true;
		}
	}
	return false;
}

FString MattekarGpuPreflight::StripUnsupportedRhiSwitches(const FString& CommandLine, TArray<FString>& OutRemoved)
{
	// Keeps every other byte as it was, quotes included: only whole unquoted tokens are dropped.
	OutRemoved.Reset();
	FString Result;
	Result.Reserve(CommandLine.Len());
	int32 Index = 0;
	while (Index < CommandLine.Len())
	{
		if (FChar::IsWhitespace(CommandLine[Index]))
		{
			Result.AppendChar(CommandLine[Index]);
			++Index;
			continue;
		}
		const int32 Start = Index;
		bool bInQuotes = false;
		while (Index < CommandLine.Len() && (bInQuotes || !FChar::IsWhitespace(CommandLine[Index])))
		{
			if (CommandLine[Index] == TEXT('"'))
			{
				bInQuotes = !bInQuotes;
			}
			++Index;
		}
		const FString Token = CommandLine.Mid(Start, Index - Start);
		if (IsUnsupportedRhiSwitch(Token))
		{
			OutRemoved.Add(Token);
		}
		else
		{
			Result += Token;
		}
	}
	return OutRemoved.IsEmpty() ? CommandLine : Result;
}

#if PLATFORM_WINDOWS

static uint32 QueryShaderModel(ID3D12Device& Device, uint32& OutQueryCeiling)
{
	// As the engine does: an older runtime rejects a shader model it does not know, so ask from the top.
	for (uint32 Candidate = 0x69; Candidate >= 0x60; --Candidate)
	{
		D3D12_FEATURE_DATA_SHADER_MODEL Data{static_cast<D3D_SHADER_MODEL>(Candidate)};
		if (SUCCEEDED(Device.CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &Data, sizeof(Data))))
		{
			OutQueryCeiling = Candidate;
			return static_cast<uint32>(Data.HighestShaderModel);
		}
	}
	OutQueryCeiling = 0x51;
	return 0x51;
}

static void QueryDevice(ID3D12Device& Device, FMattekarGpuAdapterCaps& Caps)
{
	const D3D_FEATURE_LEVEL Levels[] = {D3D_FEATURE_LEVEL_12_2, D3D_FEATURE_LEVEL_12_1, D3D_FEATURE_LEVEL_12_0,
		D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
	D3D12_FEATURE_DATA_FEATURE_LEVELS FeatureLevels{};
	FeatureLevels.NumFeatureLevels = UE_ARRAY_COUNT(Levels);
	FeatureLevels.pFeatureLevelsRequested = Levels;
	if (SUCCEEDED(Device.CheckFeatureSupport(D3D12_FEATURE_FEATURE_LEVELS, &FeatureLevels, sizeof(FeatureLevels))))
	{
		Caps.FeatureLevel = static_cast<uint32>(FeatureLevels.MaxSupportedFeatureLevel);
	}
	else
	{
		Caps.FeatureLevel = static_cast<uint32>(D3D_FEATURE_LEVEL_11_0);
	}
	Caps.ShaderModel = QueryShaderModel(Device, Caps.ShaderModelQueryCeiling);
	D3D12_FEATURE_DATA_D3D12_OPTIONS Options{};
	if (SUCCEEDED(Device.CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &Options, sizeof(Options))))
	{
		Caps.ResourceBindingTier = static_cast<uint32>(Options.ResourceBindingTier);
	}
	D3D12_FEATURE_DATA_D3D12_OPTIONS1 Options1{};
	if (SUCCEEDED(Device.CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS1, &Options1, sizeof(Options1))))
	{
		Caps.bWaveOps = Options1.WaveOps != 0;
	}
	D3D12_FEATURE_DATA_D3D12_OPTIONS9 Options9{};
	if (SUCCEEDED(Device.CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS9, &Options9, sizeof(Options9))))
	{
		Caps.bTypedAtomic64Queried = true;
		Caps.bTypedAtomic64 = Options9.AtomicInt64OnTypedResourceSupported != 0;
	}
}

/** Every hardware adapter's caps; false when DirectX itself could not be asked. */
static bool ProbeAdapters(TArray<FMattekarGpuAdapterCaps>& OutAdapters)
{
	OutAdapters.Reset();
	// Loaded, not linked: a machine without them gets the plain message, not a loader error.
	const HMODULE Dxgi = ::LoadLibraryW(L"dxgi.dll");
	const HMODULE D3D12 = ::LoadLibraryW(L"d3d12.dll");
	if (!Dxgi)
	{
		return false;
	}
	if (!D3D12)
	{
		// No DirectX 12 runtime at all: no adapter qualifies.
		return true;
	}
	using FCreateFactory = HRESULT(WINAPI*)(REFIID, void**);
	const FCreateFactory CreateFactory = reinterpret_cast<FCreateFactory>(reinterpret_cast<void*>(::GetProcAddress(Dxgi, "CreateDXGIFactory1")));
	const PFN_D3D12_CREATE_DEVICE CreateDevice = reinterpret_cast<PFN_D3D12_CREATE_DEVICE>(reinterpret_cast<void*>(::GetProcAddress(D3D12, "D3D12CreateDevice")));
	TRefCountPtr<IDXGIFactory1> Factory;
	if (!CreateFactory || !CreateDevice || FAILED(CreateFactory(IID_PPV_ARGS(Factory.GetInitReference()))))
	{
		return false;
	}
	TRefCountPtr<IDXGIAdapter1> Adapter;
	for (UINT Index = 0; SUCCEEDED(Factory->EnumAdapters1(Index, Adapter.GetInitReference())); ++Index)
	{
		DXGI_ADAPTER_DESC1 Desc{};
		if (FAILED(Adapter->GetDesc1(&Desc)) || (Desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0)
		{
			continue;
		}
		// The Microsoft Basic Render Driver is not a graphics card.
		if (Desc.VendorId == 0x1414 && Desc.DeviceId == 0x8C)
		{
			continue;
		}
		FMattekarGpuAdapterCaps& Caps = OutAdapters.AddDefaulted_GetRef();
		Caps.Description = Desc.Description;
		Caps.VendorId = Desc.VendorId;
		LARGE_INTEGER UserModeDriver{};
		if (SUCCEEDED(Adapter->CheckInterfaceSupport(__uuidof(IDXGIDevice), &UserModeDriver)))
		{
			Caps.DriverVersion = static_cast<uint64>(UserModeDriver.QuadPart);
		}
		TRefCountPtr<ID3D12Device> Device;
		if (SUCCEEDED(CreateDevice(Adapter.GetReference(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(Device.GetInitReference()))))
		{
			Caps.bDeviceCreated = true;
			QueryDevice(*Device, Caps);
		}
	}
	return true;
}

#endif // PLATFORM_WINDOWS

static FString DescribeCaps(const FMattekarGpuAdapterCaps& Caps)
{
	return FString::Printf(TEXT("adapter='%s' vendor=0x%04X driver=%s device=%d feature_level=%s shader_model=%s (query ceiling %s) ")
		TEXT("wave_ops=%d typed_atomic64=%d binding_tier=%u"),
		*Caps.Description, Caps.VendorId, *MattekarGpuPreflight::DescribeDriver(Caps.VendorId, Caps.DriverVersion),
		Caps.bDeviceCreated ? 1 : 0, *DescribeFeatureLevel(Caps.FeatureLevel), *DescribeShaderModel(Caps.ShaderModel),
		*DescribeShaderModel(Caps.ShaderModelQueryCeiling), Caps.bWaveOps ? 1 : 0, Caps.bTypedAtomic64 ? 1 : 0,
		Caps.ResourceBindingTier);
}

static const TCHAR* SimulateSwitch = TEXT("MattekarSimulateGpuShortfall");

void MattekarGpuPreflight::RunAtStartup()
{
	if (GIsEditor || !FApp::CanEverRender())
	{
		return;
	}

	// -dx11/-d3d11/-vulkan/-opengl pick an RHI this project has no shaders for: the engine would assert.
	TArray<FString> Removed;
	const FString Stripped = MattekarGpuPreflight::StripUnsupportedRhiSwitches(FCommandLine::Get(), Removed);
	if (!Removed.IsEmpty())
	{
		UE_LOG(LogMattekarGpuPreflight, Warning, TEXT("Ignoring %s: Mattekar runs on DirectX 12 only"),
			*FString::Join(Removed, TEXT(" ")));
		FCommandLine::Set(*Stripped);
	}

	TArray<FMattekarGpuAdapterCaps> Adapters;
	bool bProbed = false;
#if PLATFORM_WINDOWS
	bProbed = ProbeAdapters(Adapters);
#endif
#if !UE_BUILD_SHIPPING
	if (FParse::Param(FCommandLine::Get(), SimulateSwitch))
	{
		// A Pascal card on a driver that predates Shader Model 6.6, for checking the message.
		FMattekarGpuAdapterCaps Simulated;
		Simulated.Description = FString::Printf(TEXT("Simulated graphics card (-%s)"), SimulateSwitch);
		Simulated.VendorId = NvidiaVendorId;
		Simulated.DriverVersion = (uint64{31} << 48) | (uint64{0} << 32) | (uint64{14} << 16) | uint64{6314};
		Simulated.bDeviceCreated = true;
		Simulated.FeatureLevel = 0xC100;
		Simulated.ShaderModel = 0x65;
		Simulated.ShaderModelQueryCeiling = 0x69;
		Simulated.bWaveOps = true;
		Simulated.bTypedAtomic64 = true;
		Simulated.bTypedAtomic64Queried = true;
		Simulated.ResourceBindingTier = 3;
		Adapters = {Simulated};
		bProbed = true;
	}
#endif
	if (!bProbed)
	{
		UE_LOG(LogMattekarGpuPreflight, Warning, TEXT("Could not check the graphics card before start-up; the engine decides"));
		return;
	}

	TArray<FMattekarGpuEvaluation> Evaluations;
	for (const FMattekarGpuAdapterCaps& Caps : Adapters)
	{
		Evaluations.Add(MattekarGpuPreflight::Evaluate(Caps));
		UE_LOG(LogMattekarGpuPreflight, Log, TEXT("GPU: %s"), *DescribeCaps(Caps));
	}
	const int32 Chosen = MattekarGpuPreflight::ChooseAdapter(Adapters, Evaluations);
	FMattekarGpuEvaluation Evaluation;
	if (Chosen == INDEX_NONE)
	{
		Evaluation.Shortfalls.Add({TEXT("Graphics card"), TEXT("none that runs DirectX 12"), TEXT("a DirectX 12 graphics card"), true});
	}
	else
	{
		Evaluation = Evaluations[Chosen];
	}
	if (Evaluation.Verdict == EMattekarGpuVerdict::Meets)
	{
		UE_LOG(LogMattekarGpuPreflight, Display, TEXT("GPU check passed: %s"), *Adapters[Chosen].Description);
		return;
	}
	if (Evaluation.Verdict == EMattekarGpuVerdict::Unconfirmed)
	{
		UE_LOG(LogMattekarGpuPreflight, Display, TEXT("GPU check could not confirm %s on %s; the engine decides"),
			*FString::Join(Evaluation.Unconfirmed, TEXT(", ")), *Adapters[Chosen].Description);
		return;
	}

	const FString Message = MattekarGpuPreflight::BuildMessage(Chosen == INDEX_NONE ? nullptr : &Adapters[Chosen], Evaluation);
	UE_LOG(LogMattekarGpuPreflight, Error, TEXT("GPU check failed; exiting.\n%s"), *Message);
	GLog->Flush();
	if (!FApp::IsUnattended())
	{
		FPlatformMisc::MessageBoxExt(EAppMsgType::Ok, *Message, TEXT("Mattekar: graphics card not supported"));
	}
	FPlatformMisc::RequestExitWithStatus(true, 1, TEXT("MattekarGpuPreflight"));
}

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

static FMattekarGpuAdapterCaps MakeCapableCaps()
{
	FMattekarGpuAdapterCaps Caps;
	Caps.Description = TEXT("Fake capable GPU");
	Caps.VendorId = NvidiaVendorId;
	Caps.bDeviceCreated = true;
	Caps.FeatureLevel = 0xC100;
	Caps.ShaderModel = 0x67;
	Caps.ShaderModelQueryCeiling = 0x69;
	Caps.bWaveOps = true;
	Caps.bTypedAtomic64 = true;
	Caps.bTypedAtomic64Queried = true;
	Caps.ResourceBindingTier = 3;
	return Caps;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMattekarGpuPreflightEvaluateTest,
	"Mattekar.Settings.GpuPreflight.Evaluate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMattekarGpuPreflightEvaluateTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("a capable card meets"), MattekarGpuPreflight::Evaluate(MakeCapableCaps()).Verdict == EMattekarGpuVerdict::Meets);

	FMattekarGpuAdapterCaps OldDriver = MakeCapableCaps();
	OldDriver.ShaderModel = 0x65;
	const FMattekarGpuEvaluation OldDriverResult = MattekarGpuPreflight::Evaluate(OldDriver);
	TestTrue(TEXT("SM 6.5 fails"), OldDriverResult.Verdict == EMattekarGpuVerdict::Fails);
	TestTrue(TEXT("SM 6.5 is a driver fix"), OldDriverResult.Shortfalls.Num() == 1 && OldDriverResult.Shortfalls[0].bDriverMayFix);
	TestTrue(TEXT("the message says update the driver"),
		MattekarGpuPreflight::BuildMessage(&OldDriver, OldDriverResult).Contains(TEXT("Update your graphics driver")));
	TestTrue(TEXT("the message names found and needed"),
		MattekarGpuPreflight::BuildMessage(&OldDriver, OldDriverResult).Contains(TEXT("Shader Model: found 6.5, needs 6.6 or newer")));

	FMattekarGpuAdapterCaps OldRuntime = OldDriver;
	OldRuntime.ShaderModelQueryCeiling = 0x65;
	TestTrue(TEXT("a runtime that cannot ask about 6.6 is unconfirmed"),
		MattekarGpuPreflight::Evaluate(OldRuntime).Verdict == EMattekarGpuVerdict::Unconfirmed);

	FMattekarGpuAdapterCaps Kepler = MakeCapableCaps();
	Kepler.FeatureLevel = 0xB000;
	Kepler.ResourceBindingTier = 1;
	const FMattekarGpuEvaluation KeplerResult = MattekarGpuPreflight::Evaluate(Kepler);
	TestEqual(TEXT("feature level and binding tier both fail"), KeplerResult.Shortfalls.Num(), 2);
	TestTrue(TEXT("an 11_0 card is not a driver fix"),
		MattekarGpuPreflight::BuildMessage(&Kepler, KeplerResult).Contains(TEXT("This graphics card cannot run Mattekar")));

	FMattekarGpuAdapterCaps NoAtomics = MakeCapableCaps();
	NoAtomics.bTypedAtomic64 = false;
	TestTrue(TEXT("missing atomics fail on NVIDIA"), MattekarGpuPreflight::Evaluate(NoAtomics).Verdict == EMattekarGpuVerdict::Fails);
	NoAtomics.VendorId = IntelVendorId;
	TestTrue(TEXT("Intel may emulate them"), MattekarGpuPreflight::Evaluate(NoAtomics).Verdict == EMattekarGpuVerdict::Unconfirmed);
	NoAtomics.VendorId = NvidiaVendorId;
	NoAtomics.bTypedAtomic64Queried = false;
	TestTrue(TEXT("a runtime that cannot be asked is unconfirmed"), MattekarGpuPreflight::Evaluate(NoAtomics).Verdict == EMattekarGpuVerdict::Unconfirmed);

	FMattekarGpuAdapterCaps NoWaves = MakeCapableCaps();
	NoWaves.bWaveOps = false;
	TestTrue(TEXT("missing wave ops fail"), MattekarGpuPreflight::Evaluate(NoWaves).Verdict == EMattekarGpuVerdict::Fails);

	FMattekarGpuAdapterCaps NoDevice;
	TestTrue(TEXT("no device fails"), MattekarGpuPreflight::Evaluate(NoDevice).Verdict == EMattekarGpuVerdict::Fails);

	// An integrated card that fails beside a discrete one that meets: the engine picks the one that runs.
	const TArray<FMattekarGpuAdapterCaps> Adapters = {Kepler, MakeCapableCaps()};
	const TArray<FMattekarGpuEvaluation> Evaluations = {MattekarGpuPreflight::Evaluate(Kepler), MattekarGpuPreflight::Evaluate(MakeCapableCaps())};
	TestEqual(TEXT("the adapter that meets is chosen"), MattekarGpuPreflight::ChooseAdapter(Adapters, Evaluations), 1);

	const uint64 Driver = (uint64{32} << 48) | (uint64{0} << 32) | (uint64{15} << 16) | uint64{9186};
	TestEqual(TEXT("NVIDIA's driver number"), MattekarGpuPreflight::DescribeDriver(NvidiaVendorId, Driver), FString(TEXT("32.0.15.9186 (NVIDIA 591.86)")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMattekarGpuPreflightStripSwitchesTest,
	"Mattekar.Settings.GpuPreflight.StripRhiSwitches",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMattekarGpuPreflightStripSwitchesTest::RunTest(const FString& Parameters)
{
	TArray<FString> Removed;
	const FString Stripped = MattekarGpuPreflight::StripUnsupportedRhiSwitches(
		TEXT("Mattekar -DX11 -log -path=\"C:\\a b\\-dx11\" /vulkan -dx11x"), Removed);
	TestEqual(TEXT("the RHI switches go"), Stripped, FString(TEXT("Mattekar  -log -path=\"C:\\a b\\-dx11\"  -dx11x")));
	TestEqual(TEXT("both are reported"), Removed.Num(), 2);

	const FString Untouched = TEXT("Mattekar -log -windowed");
	TestEqual(TEXT("a line without them is unchanged"), MattekarGpuPreflight::StripUnsupportedRhiSwitches(Untouched, Removed), Untouched);
	TestTrue(TEXT("nothing removed"), Removed.IsEmpty());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
