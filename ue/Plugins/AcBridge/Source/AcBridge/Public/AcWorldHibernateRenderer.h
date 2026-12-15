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
 * now-empty scene renders, and only then acquires FAcCoveredWorldRendering (bDisableWorldRendering)
 * and runs GC + FlushRenderingCommands.
 */
enum class EAcWorldHibernateRendererPhase : uint8
{
	Active,
	FlushingRenderer,
	Hibernated,
};

class ACBRIDGE_API FAcWorldHibernateRenderer final
{
public:
	static constexpr int32 DefaultFlushFrameCount = 6;

	FAcWorldHibernateRenderer() = default;
	~FAcWorldHibernateRenderer();
	FAcWorldHibernateRenderer(const FAcWorldHibernateRenderer&) = delete;
	FAcWorldHibernateRenderer& operator=(const FAcWorldHibernateRenderer&) = delete;

	/** Frame N: apply renderer CVar reductions and enter FlushingRenderer. Idempotent while active. */
	void BeginHibernate(UWorld* World, int32 FlushFrames = DefaultFlushFrameCount);
	/** Advance FlushingRenderer -> Hibernated once the empty scene has rendered FlushFrames frames. */
	void Tick(UWorld* World);
	/** Lift bDisableWorldRendering, unset overridden renderer CVars, and reapply graphics policies. */
	void EndHibernate(UWorld* World);

	EAcWorldHibernateRendererPhase GetPhase() const { return Phase; }
	int32 GetFlushFramesRemaining() const { return FlushFramesRemaining; }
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
	static void RestorePolicyOverrides(const TArray<FSavedCVar>& Saved, bool bRestorePreviousValue);

	EAcWorldHibernateRendererPhase Phase = EAcWorldHibernateRendererPhase::Active;
	int32 FlushFramesRemaining = 0;
	FAcCoveredWorldRendering CoveredWorldRendering;
	TArray<FSavedCVar> SavedGeneralCVars;
	TArray<FSavedCVar> SavedUpscalerCVars;
	TArray<FSavedCVar> SavedFrameGenCVars;
	TArray<FSavedCVar> SavedRayTracingCVars;
	bool bAllowGarbageCollect = true;
};
