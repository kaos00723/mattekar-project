#pragma once

#include "CoreMinimal.h"

/** Which vendor's D3D12 swapchain provider this session runs on (ADR 0042 stage 4). */
enum class EMattekarSwapchainProviderOwner : uint8
{
	/** No vendor provider has registered yet (or none will). */
	Undecided,
	/** No vendor provider kept; the engine's plain DXGI swapchain. */
	None,
	/** Streamline's proxy: DLSS-FG can present generated frames. */
	Streamline,
	/** FSR's DXGI factory wrapper: FSR frame interpolation can present. */
	Fsr,
	/** Intel's XeFG swapchain: XeSS frame generation can present (#7892). */
	XeFG
};

/** What the start-up choice is made from. */
struct FMattekarSwapchainChoiceInputs
{
	/** The player's saved Upscaler setting ("Auto" / "DLSS" / "FSR" / "TSR" / "XeSS"). */
	FString SavedUpscaler = TEXT("Auto");
	/** A developer asked for FSR's proxy swapchain (r.FidelityFX.FI.OverrideSwapChainDX12 / -fsrswapchain). */
	bool bFsrSwapchainOverrideRequested = false;
	/** The RHI's adapter is Intel. */
	bool bIntelAdapter = false;
	/** ac.XeSS.TestFeatures. */
	bool bXessTestFeatures = false;
};

/**
 * Leaves the D3D12 RHI at most one vendor swapchain provider, chosen for the player (ADR 0042 stage 4).
 *
 * The vendor plugins register an IDXGISwapchainProvider when their RHI modules load (PostSplashScreen):
 * the FSR plugin's DXGI factory wrapper unconditionally, Streamline's when a loaded feature (DLSS-FG)
 * needs the swapchain proxy, Intel's XeFG when its swapchain context initialised. FD3D12Viewport::Init
 * takes the FIRST D3D12-capable provider it finds, so which one presents would be plugin load order --
 * and the editor binary creates the game window, and with it that swapchain, during engine pre-init,
 * before any Default-phase module could intervene. Each vendor's frame generator needs ITS provider in
 * that slot, so exactly one generator can be armed per session, and the choice belongs to the player.
 *
 * This module -- EarliestPossible, loaded before the plugins -- listens for provider registrations and
 * keeps only the highest-ranked one registered so far (RankOwners), unregistering the others before the
 * window's swapchain is created. A retired provider's generator is reported by AcUpscalerPolicy as
 * needing a restart rather than as unsupported. Streamline and FSR are always eligible (with only one of
 * them present nothing is retired); XeFG only when the player saved XeSS, or on an Intel adapter with the
 * test switch on and Auto saved -- otherwise it is retired even when it is the only provider.
 */
class MATTEKARSETTINGSBOOTSTRAP_API FMattekarSwapchainProviderArbiter final
{
public:
	/** Subscribe to modular-feature registration and arbitrate anything already registered. */
	static void Install();
	static void Shutdown();

	/**
	 * The rule, kept pure for tests: the providers in the order this session prefers them. A provider
	 * missing from the list is never kept.
	 */
	static TArray<EMattekarSwapchainProviderOwner> RankOwners(const FMattekarSwapchainChoiceInputs& Inputs);

	/** Of the registered providers, the one RankOwners keeps; None when it keeps none of them. */
	static EMattekarSwapchainProviderOwner ChooseOwner(const FMattekarSwapchainChoiceInputs& Inputs,
		bool bStreamlineRegistered, bool bFsrRegistered, bool bXeFGRegistered);

	/** Who owns the swapchain this session (Undecided until a vendor provider has registered). */
	static EMattekarSwapchainProviderOwner GetSessionOwner();

	/** True when a registered vendor provider was unregistered by the arbiter this session. */
	static bool IsFsrProviderRetired();
	static bool IsStreamlineProviderRetired();
	static bool IsXeFGProviderRetired();
	/**
	 * True when Streamline's provider was retired because a developer requested FSR's proxy swapchain
	 * (the cvar or -fsrswapchain), not because of the saved Upscaler: a restart with the override
	 * still on repeats the choice, so DLSS-FG is blocked rather than one restart away.
	 */
	static bool IsStreamlineRetiredByFsrOverride();

	/** The names the plugins register their providers under. */
	static const TCHAR* FsrProviderName();
	static const TCHAR* StreamlineProviderName();
	static const TCHAR* XeFGProviderName();
};
