#include "AcSpellGroundDomain.h"

#include "AcBridgeLog.h"

#include "Components/DecalComponent.h"
#include "MaterialShared.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"

// The Winter rig's decal pools: melt rings and frost blooms stamped where strikes land, and their materials' readiness.

double UAcSpellGroundDomain::DecalAge(const FRing& Mark, double Now, double LifeSeconds)
{
	if (Mark.StartSeconds < 0.0 || LifeSeconds <= 0.0)
	{
		return 1.0;
	}
	if (Mark.FadeStartSeconds >= 0.0)
	{
		// Retired early: run the rest of its life (its refreeze or sublimation) over the fade.
		const double Fade = FMath::Clamp((Now - Mark.FadeStartSeconds) / AcSpellGround::RetireFadeSeconds, 0.0, 1.0);
		return Mark.FadeFromAge + (1.0 - Mark.FadeFromAge) * Fade;
	}
	return (Now - Mark.StartSeconds) / LifeSeconds;
}

void UAcSpellGroundDomain::StampDecal(TArrayView<FRing> Pool, const FVector& Ground, float Cover,
	float BaseRadiusCm, double Now, double LifeSeconds)
{
	if (Pool.IsEmpty())
	{
		return;
	}
	auto IsFree = [Now, LifeSeconds](const FRing& Mark)
	{
		const double Age = DecalAge(Mark, Now, LifeSeconds);
		return Age < 0.0 || Age >= 1.0;
	};
	// A strike on a live mark strikes it afresh rather than stacking a second mark there.
	for (FRing& Mark : Pool)
	{
		if (!IsFree(Mark) && Mark.FadeStartSeconds < 0.0 &&
			FVector::DistSquared2D(Mark.AbsoluteCm, Ground) <= FMath::Square(0.5 * Mark.RadiusCm) &&
			FMath::Abs(Mark.AbsoluteCm.Z - Ground.Z) <= 95.0)
		{
			Mark.StartSeconds = Now;
			Mark.Cover = FMath::Max(Mark.Cover, Cover);
			return;
		}
	}
	// A free slot, else the most advanced mark (one already fading, then the oldest).
	int32 Chosen = INDEX_NONE;
	double MostAdvanced = -1.0;
	for (int32 Index = 0; Index < Pool.Num(); ++Index)
	{
		if (IsFree(Pool[Index]))
		{
			Chosen = Index;
			break;
		}
		const double Age = DecalAge(Pool[Index], Now, LifeSeconds) + (Pool[Index].FadeStartSeconds >= 0.0 ? 1.0 : 0.0);
		if (Age > MostAdvanced)
		{
			MostAdvanced = Age;
			Chosen = Index;
		}
	}
	// A little larger or smaller by where it falls, so a volley does not stamp identical marks.
	const float Variation = FMath::Frac(static_cast<float>(FMath::Abs(Ground.X * 0.0137 + Ground.Y * 0.0291)));
	Pool[Chosen] = FRing{Ground, Now, Cover, BaseRadiusCm * (0.85f + 0.3f * Variation)};

	// Keep a quarter of the pool free or fading: the oldest mark fades out now rather than vanish when a later
	// strike needs its slot.
	const int32 Headroom = FMath::Max(1, Pool.Num() / 4);
	int32 FreeOrFading = 0;
	for (int32 Index = 0; Index < Pool.Num(); ++Index)
	{
		if (Index != Chosen && (IsFree(Pool[Index]) || Pool[Index].FadeStartSeconds >= 0.0))
		{
			++FreeOrFading;
		}
	}
	for (int32 Deficit = Headroom - FreeOrFading; Deficit > 0; --Deficit)
	{
		int32 Oldest = INDEX_NONE;
		for (int32 Index = 0; Index < Pool.Num(); ++Index)
		{
			if (Index != Chosen && !IsFree(Pool[Index]) && Pool[Index].FadeStartSeconds < 0.0 &&
				(Oldest == INDEX_NONE || Pool[Index].StartSeconds < Pool[Oldest].StartSeconds))
			{
				Oldest = Index;
			}
		}
		if (Oldest == INDEX_NONE)
		{
			break;
		}
		FRing& Mark = Pool[Oldest];
		Mark.FadeFromAge = static_cast<float>(FMath::Clamp(DecalAge(Mark, Now, LifeSeconds), 0.0, 1.0));
		Mark.FadeStartSeconds = Now;
	}
}

void UAcSpellGroundDomain::DrawDecalPool(const FVector& Origin, double Now, bool bMaterialReady, TArrayView<FRing> Pool,
	const TArray<TObjectPtr<UDecalComponent>>& Decals,
	const TArray<TObjectPtr<UMaterialInstanceDynamic>>& Materials,
	double LifeSeconds, float DepthCm, FName CenterParam, FName AgeParam, FName CoverParam)
{
	for (int32 Index = 0; Index < Pool.Num() && Index < Decals.Num() && Index < Materials.Num(); ++Index)
	{
		FRing& Mark = Pool[Index];
		UDecalComponent* Decal = Decals[Index];
		UMaterialInstanceDynamic* Material = Materials[Index];
		const double Age = DecalAge(Mark, Now, LifeSeconds);
		if (!Decal || !Material || Mark.StartSeconds < 0.0 || Age >= 1.0 || Age < 0.0)
		{
			Mark = FRing{};
			if (Decal && Decal->IsVisible())
			{
				Decal->SetVisibility(false);
			}
			continue;
		}
		if (!bMaterialReady)
		{
			if (Decal->IsVisible())
			{
				Decal->SetVisibility(false);
			}
			continue;
		}
		Decal->SetWorldLocation(Mark.AbsoluteCm - Origin);
		Decal->DecalSize = FVector(DepthCm, Mark.RadiusCm * 1.35, Mark.RadiusCm * 1.35);
		Material->SetVectorParameterValue(CenterParam,
			FLinearColor(Mark.AbsoluteCm.X, Mark.AbsoluteCm.Y, Mark.AbsoluteCm.Z, Mark.RadiusCm));
		Material->SetScalarParameterValue(AgeParam, static_cast<float>(Age));
		Material->SetScalarParameterValue(CoverParam, Mark.Cover);
		if (!Decal->IsVisible())
		{
			Decal->SetVisibility(true);
		}
	}
}

void UAcSpellGroundDomain::RequestDecalShaders(TArrayView<UMaterialInterface* const> Materials)
{
#if WITH_EDITOR
	// The editor compiles a material's shaders on its first draw and draws a fallback square until they are ready, so
	// the first fire strike of a session flashed one (#8532). Start them at Winter's first frame instead.
	TArray<UMaterialInterface*, TInlineAllocator<4>> Incomplete;
	for (UMaterialInterface* Material : Materials)
	{
		for (UMaterialInterface* Current = Material; Current;)
		{
			if (!Current->IsComplete())
			{
				Incomplete.AddUnique(Current);
			}
			const UMaterialInstance* Instance = Cast<UMaterialInstance>(Current);
			Current = Instance ? Instance->Parent.Get() : nullptr;
		}
	}
	if (Incomplete.IsEmpty())
	{
		return;
	}
	UE_LOG(LogAcBridge, Display, TEXT("SpellGround: compiling %d Winter decal material(s); their marks wait until ready"),
		Incomplete.Num());
	// CacheShaders remakes the materials' uniform buffers: the update context refreshes their users around it.
	FMaterialUpdateContext UpdateContext(FMaterialUpdateContext::EOptions::SyncWithRenderingThread);
	for (UMaterialInterface* Material : Incomplete)
	{
		UpdateContext.AddMaterialInterface(Material);
		Material->CacheShaders(EMaterialShaderPrecompileMode::Background);
	}
#endif
}

bool UAcSpellGroundDomain::IsDecalMaterialReady(const UMaterialInterface* Material)
{
	if (!Material)
	{
		return false;
	}
#if WITH_EDITOR
	// A dynamic instance draws with its parents' shaders.
	for (const UMaterialInterface* Current = Material; Current;)
	{
		if (!Current->IsComplete())
		{
			return false;
		}
		const UMaterialInstance* Instance = Cast<UMaterialInstance>(Current);
		Current = Instance ? Instance->Parent.Get() : nullptr;
	}
#endif
	// A cooked build has nothing left to compile: waiting on an incomplete map would only hide the mark for good.
	return true;
}
