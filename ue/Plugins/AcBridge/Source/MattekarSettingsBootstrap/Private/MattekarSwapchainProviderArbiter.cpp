#include "MattekarSwapchainProviderArbiter.h"

#include "Features/IModularFeatures.h"
#include "HAL/IConsoleManager.h"
#include "MattekarIntelXe.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "RHI.h"
#if PLATFORM_WINDOWS
#include "Windows/IDXGISwapchainProvider.h"
#endif

DEFINE_LOG_CATEGORY_STATIC(LogMattekarSwapchainArbiter, Log, All);

static const TCHAR* const FsrSwapchainProviderName = TEXT("FSRSwapchainProvider");
static const TCHAR* const StreamlineSwapchainProviderName = TEXT("FStreamlineD3D12DXGISwapchainProvider");
static const TCHAR* const XeFGSwapchainProviderName = TEXT("FXeFGDXGISwapChainProvider");
// FSR's read-only start-up switch for its D3D12 proxy swapchain; DefaultEngine.ini pins it 0.
static const TCHAR* const CVarFsrOverrideSwapChain = TEXT("r.FidelityFX.FI.OverrideSwapChainDX12");

static FDelegateHandle GRegisteredHandle;
static IModularFeature* GFsrProvider = nullptr;
static IModularFeature* GStreamlineProvider = nullptr;
static IModularFeature* GXeFGProvider = nullptr;
static EMattekarSwapchainProviderOwner GOwner = EMattekarSwapchainProviderOwner::Undecided;
static bool GbFsrRetired = false;
static bool GbStreamlineRetired = false;
static bool GbXeFGRetired = false;
static bool GbStreamlineRetiredByOverride = false;
static TOptional<FMattekarSwapchainChoiceInputs> GInputs;

static bool FsrSwapchainOverrideRequested()
{
	const IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(CVarFsrOverrideSwapChain);
	return (Var && Var->GetInt() != 0) || FParse::Param(FCommandLine::Get(), TEXT("fsrswapchain"));
}

static const TCHAR* OwnerName(EMattekarSwapchainProviderOwner Owner)
{
	switch (Owner)
	{
	case EMattekarSwapchainProviderOwner::Streamline: return StreamlineSwapchainProviderName;
	case EMattekarSwapchainProviderOwner::Fsr: return FsrSwapchainProviderName;
	case EMattekarSwapchainProviderOwner::XeFG: return XeFGSwapchainProviderName;
	case EMattekarSwapchainProviderOwner::None: return TEXT("none");
	default: return TEXT("undecided");
	}
}

/** Read once, at the first registration: by then (PostSplashScreen) the RHI has chosen its adapter. */
static const FMattekarSwapchainChoiceInputs& Inputs()
{
	if (!GInputs.IsSet())
	{
		FMattekarSwapchainChoiceInputs Read;
		Read.SavedUpscaler = MattekarIntelXe::ReadSavedUpscaler();
		Read.bFsrSwapchainOverrideRequested = FsrSwapchainOverrideRequested();
		Read.bIntelAdapter = !GUsingNullRHI && GRHIVendorId == MattekarIntelXe::IntelVendorId;
		Read.bXessTestFeatures = MattekarIntelXe::AreTestFeaturesEnabled();
		GInputs = Read;
	}
	return GInputs.GetValue();
}

#if PLATFORM_WINDOWS
static void Retire(IModularFeature* Provider, bool& bOutRetired)
{
	if (!Provider || bOutRetired)
	{
		return;
	}
	// Unregistering here is safe: RegisterModularFeature broadcasts after its map insert. The loser's own
	// destructor unregisters again at shutdown; that second RemoveSingle finds nothing and only re-broadcasts
	// the removal, which nothing here listens for.
	IModularFeatures::Get().UnregisterModularFeature(IDXGISwapchainProvider::GetModularFeatureName(), Provider);
	bOutRetired = true;
}

/** Keep the best-ranked registered provider, retire the rest. Runs on every vendor registration. */
static void Decide()
{
	const FMattekarSwapchainChoiceInputs& Choice = Inputs();
	const EMattekarSwapchainProviderOwner Previous = GOwner;
	GOwner = FMattekarSwapchainProviderArbiter::ChooseOwner(Choice,
		GStreamlineProvider && !GbStreamlineRetired, GFsrProvider && !GbFsrRetired, GXeFGProvider && !GbXeFGRetired);
	if (GOwner != EMattekarSwapchainProviderOwner::Streamline && GStreamlineProvider && !GbStreamlineRetired)
	{
		Retire(GStreamlineProvider, GbStreamlineRetired);
		GbStreamlineRetiredByOverride = Choice.bFsrSwapchainOverrideRequested;
	}
	if (GOwner != EMattekarSwapchainProviderOwner::Fsr)
	{
		Retire(GFsrProvider, GbFsrRetired);
	}
	if (GOwner != EMattekarSwapchainProviderOwner::XeFG)
	{
		Retire(GXeFGProvider, GbXeFGRetired);
	}
	if (GOwner != Previous)
	{
		UE_LOG(LogMattekarSwapchainArbiter, Log,
			TEXT("Swapchain provider choice: saved Upscaler=%s%s, adapter %s, XeSS test features %s -> %s keeps the RHI slot (retired: %s%s%s)"),
			*Choice.SavedUpscaler, Choice.bFsrSwapchainOverrideRequested ? TEXT(" (FSR swapchain override requested)") : TEXT(""),
			Choice.bIntelAdapter ? TEXT("Intel") : TEXT("not Intel"), Choice.bXessTestFeatures ? TEXT("on") : TEXT("off"),
			OwnerName(GOwner),
			GbStreamlineRetired ? TEXT("Streamline ") : TEXT(""), GbFsrRetired ? TEXT("FSR ") : TEXT(""),
			GbXeFGRetired ? TEXT("XeFG") : TEXT(""));
	}
}

static void OnFeatureRegistered(const FName& Type, IModularFeature* Feature)
{
	if (Type != IDXGISwapchainProvider::GetModularFeatureName() || !Feature)
	{
		return;
	}
	// IDXGISwapchainProvider derives from IModularFeature alone, so this is the registered object.
	const FString Name = static_cast<IDXGISwapchainProvider*>(Feature)->GetProviderName();
	if (Name == FsrSwapchainProviderName)
	{
		GFsrProvider = Feature;
	}
	else if (Name == StreamlineSwapchainProviderName)
	{
		GStreamlineProvider = Feature;
	}
	else if (Name == XeFGSwapchainProviderName)
	{
		GXeFGProvider = Feature;
	}
	else
	{
		UE_LOG(LogMattekarSwapchainArbiter, Log, TEXT("Swapchain provider '%s' registered (not arbitrated)"), *Name);
		return;
	}
	UE_LOG(LogMattekarSwapchainArbiter, Log, TEXT("Swapchain provider '%s' registered"), *Name);
	Decide();
}
#endif

TArray<EMattekarSwapchainProviderOwner> FMattekarSwapchainProviderArbiter::RankOwners(
	const FMattekarSwapchainChoiceInputs& Choice)
{
	using EOwner = EMattekarSwapchainProviderOwner;
	// XeFG is eligible only where the player chose XeSS, or Auto resolves to it (an Intel adapter with the
	// test switch on). On any other GPU or choice it is never kept, even alone.
	const bool bXeFGEligible = Choice.SavedUpscaler.Equals(TEXT("XeSS"), ESearchCase::IgnoreCase) ||
		(Choice.bIntelAdapter && Choice.bXessTestFeatures && Choice.SavedUpscaler.Equals(TEXT("Auto"), ESearchCase::IgnoreCase));
	// A developer asking for FSR's proxy swapchain gets FSR whatever the player saved; the player's FSR too.
	if (Choice.bFsrSwapchainOverrideRequested || Choice.SavedUpscaler.Equals(TEXT("FSR"), ESearchCase::IgnoreCase))
	{
		return bXeFGEligible ? TArray<EOwner>{EOwner::Fsr, EOwner::Streamline, EOwner::XeFG}
			: TArray<EOwner>{EOwner::Fsr, EOwner::Streamline};
	}
	if (bXeFGEligible)
	{
		return {EOwner::XeFG, EOwner::Streamline, EOwner::Fsr};
	}
	// DLSS, TSR and Auto keep Streamline's (it registers only on an NVIDIA GPU with DLSS-FG, where Auto
	// resolves to DLSS, and TSR leaves DLSS-FG one menu change away rather than one restart away).
	return {EOwner::Streamline, EOwner::Fsr};
}

EMattekarSwapchainProviderOwner FMattekarSwapchainProviderArbiter::ChooseOwner(const FMattekarSwapchainChoiceInputs& Choice,
	bool bStreamlineRegistered, bool bFsrRegistered, bool bXeFGRegistered)
{
	using EOwner = EMattekarSwapchainProviderOwner;
	for (const EOwner Owner : RankOwners(Choice))
	{
		if ((Owner == EOwner::Streamline && bStreamlineRegistered) || (Owner == EOwner::Fsr && bFsrRegistered) ||
			(Owner == EOwner::XeFG && bXeFGRegistered))
		{
			return Owner;
		}
	}
	return EOwner::None;
}

EMattekarSwapchainProviderOwner FMattekarSwapchainProviderArbiter::GetSessionOwner()
{
	return GOwner;
}

bool FMattekarSwapchainProviderArbiter::IsFsrProviderRetired()
{
	return GbFsrRetired;
}

bool FMattekarSwapchainProviderArbiter::IsStreamlineProviderRetired()
{
	return GbStreamlineRetired;
}

bool FMattekarSwapchainProviderArbiter::IsXeFGProviderRetired()
{
	return GbXeFGRetired;
}

bool FMattekarSwapchainProviderArbiter::IsStreamlineRetiredByFsrOverride()
{
	return GbStreamlineRetiredByOverride;
}

const TCHAR* FMattekarSwapchainProviderArbiter::FsrProviderName()
{
	return FsrSwapchainProviderName;
}

const TCHAR* FMattekarSwapchainProviderArbiter::StreamlineProviderName()
{
	return StreamlineSwapchainProviderName;
}

const TCHAR* FMattekarSwapchainProviderArbiter::XeFGProviderName()
{
	return XeFGSwapchainProviderName;
}

void FMattekarSwapchainProviderArbiter::Install()
{
#if PLATFORM_WINDOWS
	if (GRegisteredHandle.IsValid())
	{
		return;
	}
	IModularFeatures& Features = IModularFeatures::Get();
	// Anything registered before this module loaded (not expected: EarliestPossible precedes the
	// vendor RHI modules) is taken into account the same way.
	const FName Type = IDXGISwapchainProvider::GetModularFeatureName();
	TArray<IDXGISwapchainProvider*> Existing =
		Features.GetModularFeatureImplementations<IDXGISwapchainProvider>(Type);
	for (IDXGISwapchainProvider* Provider : Existing)
	{
		OnFeatureRegistered(Type, Provider);
	}
	GRegisteredHandle = Features.OnModularFeatureRegistered().AddStatic(&OnFeatureRegistered);
#endif
}

void FMattekarSwapchainProviderArbiter::Shutdown()
{
	if (GRegisteredHandle.IsValid())
	{
		IModularFeatures::Get().OnModularFeatureRegistered().Remove(GRegisteredHandle);
		GRegisteredHandle.Reset();
	}
}
