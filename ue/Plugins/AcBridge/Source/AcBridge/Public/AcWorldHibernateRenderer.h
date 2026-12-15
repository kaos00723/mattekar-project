#pragma once

#include "AcCoveredWorldRendering.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "HAL/Platform.h"

class UWorld;

/**
 * Multi-frame renderer flush state for Status-only world hibernation (#8437).
 *
 * Ordering matters: disabling world rendering BEFORE changing renderer CVars prevents
 * FDeferredShadingSceneRenderer from running a frame to release VSM, Lumen, VolumetricFog,
 * DistanceFields, RT BLAS, GPUScene, and transient heaps (leaving ~500+ MB stranded in RHI pools).
 * BeginHibernate applies the CVar reductions on frame N, waits FlushFrameCount frames while the
 * now-empty scene renders, then acquires FAcCoveredWorldRendering (bDisableWorldRendering), runs
 * GC + FlushRenderingCommands, and enters DrainingPools for DrainFrameCount lightweight Slate-only
 * frames before Hibernated (when the low unfocused FPS cap engages). Those fast post-disable frames
 * let D3D12 pool defragmentation and FrameLag=20 / transient-heap garbage collection finish in
 * ~1-2 seconds instead of being starved by the 5 FPS cap.
 */
enum class EAcWorldHibernateRendererPhase : uint8
{
	Active,
	FlushingRenderer,
	DrainingPools,
	Hibernated,
};

class ACBRIDGE_API FAcWorldHibernateRenderer final
{
public:
	static constexpr int32 DefaultFlushFrameCount = 6;
	static constexpr int32 DefaultDrainFrameCount = 90;

	FAcWorldHibernateRenderer() = default;
	~FAcWorldHibernateRenderer();
	FAcWorldHibernateRenderer(const FAcWorldHibernateRenderer&) = delete;
	FAcWorldHibernateRenderer& operator=(const FAcWorldHibernateRenderer&) = delete;

	/** Frame N: apply renderer CVar reductions and enter FlushingRenderer. Idempotent while active. */
	void BeginHibernate(UWorld* World, int32 FlushFrames = DefaultFlushFrameCount,
		int32 DrainFrames = DefaultDrainFrameCount);
	/** Advance FlushingRenderer -> DrainingPools -> Hibernated. */
	void Tick(UWorld* World);
	/** Lift bDisableWorldRendering, unset overridden renderer CVars, and reapply graphics policies. */
	void EndHibernate(UWorld* World);

	EAcWorldHibernateRendererPhase GetPhase() const { return Phase; }
	int32 GetFlushFramesRemaining() const { return FlushFramesRemaining; }
	int32 GetDrainFramesRemaining() const { return DrainFramesRemaining; }
	bool IsHibernatingOrFlushing() const { return Phase != EAcWorldHibernateRendererPhase::Active; }

#if WITH_DEV_AUTOMATION_TESTS
	void SetAllowGarbageCollectForTesting(bool bAllow) { bAllowGarbageCollect = bAllow; }
#endif

private:
	struct FSavedCVar
	{
		const TCHAR* Name = nullptr;
		int32 PreviousValue = 0;
		bool bWasSetByCode = false;
	};

	void ApplyPolicyOverrideOff(const TCHAR* Name, TArray<FSavedCVar>& OutSaved);
	void ApplyGeneralOverrideInt(const TCHAR* Name, int32 TargetValue);
	void ApplyPostDisableOverrideInt(const TCHAR* Name, int32 TargetValue);
	static void RestoreGeneralOverrides(const TArray<FSavedCVar>& Saved);
	static void RestorePolicyOverrides(const TArray<FSavedCVar>& Saved, bool bRestorePreviousValue);
	void FinishHibernation();

	EAcWorldHibernateRendererPhase Phase = EAcWorldHibernateRendererPhase::Active;
	int32 FlushFramesRemaining = 0;
	int32 DrainFramesRemaining = 0;
	FAcCoveredWorldRendering CoveredWorldRendering;
	TArray<FSavedCVar> SavedGeneralCVars;
	TArray<FSavedCVar> SavedPostDisableCVars;
	TArray<FSavedCVar> SavedUpscalerCVars;
	TArray<FSavedCVar> SavedFrameGenCVars;
	TArray<FSavedCVar> SavedRayTracingCVars;
	bool bAllowGarbageCollect = true;
};
