#include "AcWorldHibernateRenderer.h"

#include "AcBridgeLog.h"
#include "AcVideoMemory.h"
#include "MattekarSettingsSubsystem.h"

#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "RHI.h"
#include "RenderTargetPool.h"
#include "RenderingThread.h"
#include "UObject/GarbageCollection.h"

namespace
{
	struct FGeneralRendererReduction
	{
		const TCHAR* Name;
		int32 Value;
	};
}

// General renderer CVars owned by Scalability / Ini / defaults / RemasterProfile (ECVF_SetByCode).
// Written at ECVF_SetByCode on enter so they override RemasterProfile (e.g. r.Shadow.Virtual.Enable).
// On exit, entries that were already ECVF_SetByCode restore their saved value; lower-priority entries
// Unset(ECVF_SetByCode) so ownership returns cleanly to Scalability/Ini without shadowing settings edits.
static const FGeneralRendererReduction GeneralRendererReductions[] = {
	{TEXT("r.AntiAliasingMethod"), 0},
	{TEXT("r.Shadow.Virtual.Enable"), 0},
	// Avoid a transient CSM shadow-map allocation spike on the flush frames before
	// bDisableWorldRendering takes over.
	{TEXT("r.Shadow.MaxResolution"), 32},
	{TEXT("r.DynamicGlobalIlluminationMethod"), 0},
	{TEXT("r.ReflectionMethod"), 0},
	{TEXT("r.Lumen.DiffuseIndirect.Allow"), 0},
	{TEXT("r.Lumen.Reflections.Allow"), 0},
	{TEXT("r.LumenScene.SurfaceCache.AtlasSize"), 256},
	{TEXT("r.VolumetricFog"), 0},
	{TEXT("r.VolumetricCloud"), 0},
	{TEXT("r.DistanceFieldAO"), 0},
	{TEXT("r.Streaming.PoolSize"), 1},
	{TEXT("r.Streaming.DropMips"), 2},
	{TEXT("r.RenderTargetPoolMin"), 0},
};

// Frame generators disable BEFORE upscalers (matching AcUpscalerPolicy::Apply).
static const TCHAR* const FrameGenCVars[] = {
	TEXT("r.Streamline.DLSSG.Enable"),
	TEXT("r.FidelityFX.FI.Enabled"),
	TEXT("r.XeFG.Enabled"),
};

// Vendor upscalers (owned by AcUpscalerPolicy at ECVF_SetByGameOverride).
static const TCHAR* const UpscalerCVars[] = {
	TEXT("r.NGX.DLSS.Enable"),
	TEXT("r.FidelityFX.FSR.Enabled"),
	TEXT("r.XeSS.Enabled"),
};

// Hardware ray tracing (owned by AcMegaLightsPolicy at ECVF_SetByGameOverride).
static const TCHAR* const RayTracingCVars[] = {
	TEXT("r.RayTracing.Enable"),
};

static constexpr EConsoleVariableFlags HibernateCVarPriority = ECVF_SetByCode;

FAcWorldHibernateRenderer::~FAcWorldHibernateRenderer()
{
	EndHibernate(nullptr);
}

void FAcWorldHibernateRenderer::ApplyPolicyOverrideOff(
	const TCHAR* Name, TArray<FSavedCVar>& OutSaved)
{
	IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(Name);
	if (!Var)
	{
		return;
	}
	const EConsoleVariableFlags PrevSetBy = static_cast<EConsoleVariableFlags>(Var->GetFlags() & ECVF_SetByMask);
	if (PrevSetBy > HibernateCVarPriority)
	{
		return;
	}
	// Never write 0 over an already-0 CVar: FSR's change sink treats any Set of
	// r.FidelityFX.FSR.Enabled as a disable edge and overwrites r.ScreenPercentage (AcUpscalerPolicy.cpp).
	const int32 Current = Var->GetInt();
	if (Current != 0)
	{
		OutSaved.Add({Name, Current, PrevSetBy == HibernateCVarPriority});
		Var->Set(0, HibernateCVarPriority);
	}
}

void FAcWorldHibernateRenderer::ApplyGeneralOverrideInt(const TCHAR* Name, int32 TargetValue)
{
	IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(Name);
	if (!Var)
	{
		return;
	}
	const EConsoleVariableFlags PrevSetBy = static_cast<EConsoleVariableFlags>(Var->GetFlags() & ECVF_SetByMask);
	if (PrevSetBy > HibernateCVarPriority)
	{
		return;
	}
	const int32 Current = Var->GetInt();
	if (Current != TargetValue)
	{
		SavedGeneralCVars.Add({Name, Current, PrevSetBy == HibernateCVarPriority});
		Var->Set(TargetValue, HibernateCVarPriority);
	}
}

void FAcWorldHibernateRenderer::RestorePolicyOverrides(
	const TArray<FSavedCVar>& Saved, bool bRestorePreviousValue)
{
	for (const FSavedCVar& Entry : Saved)
	{
		if (IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(Entry.Name))
		{
			if (Entry.bWasSetByCode)
			{
				Var->Set(Entry.PreviousValue, HibernateCVarPriority);
			}
			else
			{
				Var->Unset(HibernateCVarPriority);
				if (bRestorePreviousValue)
				{
					Var->Set(Entry.PreviousValue, ECVF_SetByGameOverride);
				}
			}
		}
	}
}

void FAcWorldHibernateRenderer::BeginHibernate(UWorld* World, int32 FlushFrames)
{
	if (Phase != EAcWorldHibernateRendererPhase::Active)
	{
		return;
	}
	SavedGeneralCVars.Reset();
	SavedFrameGenCVars.Reset();
	SavedUpscalerCVars.Reset();
	SavedRayTracingCVars.Reset();

	for (const TCHAR* Name : FrameGenCVars)
	{
		ApplyPolicyOverrideOff(Name, SavedFrameGenCVars);
	}
	for (const TCHAR* Name : UpscalerCVars)
	{
		ApplyPolicyOverrideOff(Name, SavedUpscalerCVars);
	}
	for (const TCHAR* Name : RayTracingCVars)
	{
		ApplyPolicyOverrideOff(Name, SavedRayTracingCVars);
	}
	for (const FGeneralRendererReduction& Reduction : GeneralRendererReductions)
	{
		ApplyGeneralOverrideInt(Reduction.Name, Reduction.Value);
	}

	FlushFramesRemaining = FMath::Max(0, FlushFrames);
	Phase = EAcWorldHibernateRendererPhase::FlushingRenderer;

	const FAcVideoMemoryReading Vram = AcVideoMemory::Read();
	UE_LOG(LogAcBridge, Log,
		TEXT("[status-only] renderer hibernate flush started (frames=%d, general=%d, upscaler=%d, fg=%d, rt=%d, vram=%.1f MB)"),
		FlushFramesRemaining, SavedGeneralCVars.Num(), SavedUpscalerCVars.Num(),
		SavedFrameGenCVars.Num(), SavedRayTracingCVars.Num(),
		Vram.IsValid() ? static_cast<double>(Vram.UsageBytes) / (1024.0 * 1024.0) : -1.0);

	if (FlushFramesRemaining == 0)
	{
		Tick(World);
	}
}

void FAcWorldHibernateRenderer::Tick(UWorld* World)
{
	if (Phase != EAcWorldHibernateRendererPhase::FlushingRenderer)
	{
		return;
	}
	if (FlushFramesRemaining > 0 && --FlushFramesRemaining > 0)
	{
		return;
	}

	CoveredWorldRendering.SetViewport(World ? World->GetGameViewport() : nullptr);

	if (GIsRHIInitialized && !GUsingNullRHI)
	{
		if (GEngine && World)
		{
			GEngine->Exec(World, TEXT("r.ResetViewState"));
		}
		ENQUEUE_RENDER_COMMAND(AcWorldHibernateFlushPools)(
			[](FRHICommandListImmediate& RHICmdList)
			{
				GRenderTargetPool.FreeUnusedResources();
				RHICmdList.ImmediateFlush(EImmediateFlushType::FlushRHIThreadFlushResources);
			});
		FlushRenderingCommands();
	}

	if (bAllowGarbageCollect && !IsGarbageCollecting())
	{
		if (GEngine && GIsRHIInitialized && !GUsingNullRHI)
		{
			UEngine::TrimMemory();
		}
		else
		{
			CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS, true);
		}
	}
	if (GIsRHIInitialized && !GUsingNullRHI)
	{
		ENQUEUE_RENDER_COMMAND(AcWorldHibernatePostGcFlush)(
			[](FRHICommandListImmediate& RHICmdList)
			{
				GRenderTargetPool.FreeUnusedResources();
				RHICmdList.ImmediateFlush(EImmediateFlushType::FlushRHIThreadFlushResources);
			});
		FlushRenderingCommands();
	}

	Phase = EAcWorldHibernateRendererPhase::Hibernated;

	const FAcVideoMemoryReading Vram = AcVideoMemory::Read();
	UE_LOG(LogAcBridge, Log,
		TEXT("[status-only] renderer hibernated (world rendering disabled; vram=%.1f / %.1f MB)"),
		Vram.IsValid() ? static_cast<double>(Vram.UsageBytes) / (1024.0 * 1024.0) : -1.0,
		Vram.IsValid() ? static_cast<double>(Vram.BudgetBytes) / (1024.0 * 1024.0) : -1.0);
}

void FAcWorldHibernateRenderer::EndHibernate(UWorld* World)
{
	if (Phase == EAcWorldHibernateRendererPhase::Active)
	{
		return;
	}

	// Lift world-rendering suppression first so the restored renderer CVars take effect immediately.
	CoveredWorldRendering.SetViewport(nullptr);

	for (const FSavedCVar& Entry : SavedGeneralCVars)
	{
		if (IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(Entry.Name))
		{
			if (Entry.bWasSetByCode)
			{
				Var->Set(Entry.PreviousValue, HibernateCVarPriority);
			}
			else
			{
				Var->Unset(HibernateCVarPriority);
			}
		}
	}
	SavedGeneralCVars.Reset();

	UMattekarSettingsSubsystem* Settings = nullptr;
	if (UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr)
	{
		Settings = GameInstance->GetSubsystem<UMattekarSettingsSubsystem>();
	}

	// Unset our ECVF_SetByCode holds on policy CVars before reapplying graphics policies
	// (upscalers before frame generators, then ray tracing).
	const bool bRestoreDirectly = (Settings == nullptr);
	RestorePolicyOverrides(SavedUpscalerCVars, bRestoreDirectly);
	RestorePolicyOverrides(SavedFrameGenCVars, bRestoreDirectly);
	RestorePolicyOverrides(SavedRayTracingCVars, bRestoreDirectly);
	if (Settings)
	{
		Settings->ReapplyGraphicsPolicies();
	}

	SavedUpscalerCVars.Reset();
	SavedFrameGenCVars.Reset();
	SavedRayTracingCVars.Reset();
	FlushFramesRemaining = 0;
	Phase = EAcWorldHibernateRendererPhase::Active;

	UE_LOG(LogAcBridge, Log, TEXT("[status-only] renderer restored"));
}
