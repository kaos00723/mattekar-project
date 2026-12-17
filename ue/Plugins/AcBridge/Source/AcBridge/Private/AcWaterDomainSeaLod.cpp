// Issue #8567: coarse, wave-free far-sea LOD mesh builder and distance-driven visibility swap.
// UAcWaterDomain is declared once in the public header and implemented across cohesive
// translation units; this file owns the far-sea LOD distance policy, coarse component creation,
// per-frame swap, and MPC_AcWeather WPO taper range publication.

#include "AcWaterDomain.h"
#include "AcWaterDomainInternal.h"

#include "AcAssetLibrary.h"
#include "AcSeaSurfaceMesh.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "ProceduralMeshComponent.h"

static constexpr float FarSeaCoarseRaiseCm = 3.0f;

static TAutoConsoleVariable<float> CVarWaterFarSeaDistanceM(
	TEXT("ac.water.FarSeaDistanceM"), -1.0f,
	TEXT("Horizontal distance (m) beyond which sea tiles swap to the coarse, wave-free far ")
	TEXT("representation (#8567). -1 = per WaterQuality tier (Low 250 / Med 380 / High 520 / ")
	TEXT("Ultra 700 m); 0 = always far."));

float AcWaterDomainInternal::GetFarSeaDistanceOverrideM()
{
	return CVarWaterFarSeaDistanceM.GetValueOnGameThread();
}

void AcWaterDomainInternal::ApplySeaLodVisibility(
	const TArray<TWeakObjectPtr<UProceduralMeshComponent>>& NearComponents,
	const TArray<TWeakObjectPtr<UProceduralMeshComponent>>& FarComponents,
	bool bUseFar)
{
	for (const TWeakObjectPtr<UProceduralMeshComponent>& Weak : NearComponents)
	{
		if (UProceduralMeshComponent* Component = Weak.Get())
		{
			Component->SetVisibility(!bUseFar, false);
		}
	}
	for (const TWeakObjectPtr<UProceduralMeshComponent>& Weak : FarComponents)
	{
		if (UProceduralMeshComponent* Component = Weak.Get())
		{
			Component->SetVisibility(bUseFar, false);
		}
	}
}

UProceduralMeshComponent* AcWaterDomainInternal::BuildCoarseFarSeaComponent(
	AActor& Actor, USceneComponent& Root, UMaterialInterface& FarSurfaceMaterial,
	const TArray<FVector>& CoarsePositions, const TArray<int32>& CoarseTriangles,
	const TArray<FVector>& CoarseNormals, const TArray<FVector2D>& CoarseUVs,
	TFunctionRef<void(UMaterialInstanceDynamic*)> ConfigureSurfaceMid,
	FString& OutError)
{
	TArray<FVector> RaisedPositions;
	RaisedPositions.Reserve(CoarsePositions.Num());
	for (const FVector& Point : CoarsePositions)
	{
		RaisedPositions.Emplace(Point.X, Point.Y, Point.Z + FarSeaCoarseRaiseCm);
	}
	UProceduralMeshComponent* FarMesh = NewObject<UProceduralMeshComponent>(&Actor);
	FarMesh->SetupAttachment(&Root);
	FarMesh->SetMobility(EComponentMobility::Static);
	FarMesh->RegisterComponent();
	const TArray<FLinearColor> Colors;
	const TArray<FProcMeshTangent> Tangents;
	FarMesh->CreateMeshSection_LinearColor(
		0, RaisedPositions, CoarseTriangles, CoarseNormals, CoarseUVs, Colors, Tangents,
		false, false);
	AcSeaSurfaceMesh::PadWaveBounds(*FarMesh);
	FarMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	FarMesh->SetGenerateOverlapEvents(false);
	FarMesh->SetCanEverAffectNavigation(false);
	FarMesh->SetCastShadow(false);
	FarMesh->bAffectDistanceFieldLighting = false;
	UMaterialInstanceDynamic* FarMid = UMaterialInstanceDynamic::Create(&FarSurfaceMaterial, &Actor);
	if (!FarMid)
	{
		OutError = TEXT("far sea water material instance allocation failed");
		return nullptr;
	}
	ConfigureSurfaceMid(FarMid);
	FarMesh->SetMaterial(0, FarMid);
	return FarMesh;
}

bool UAcWaterDomain::TryGetAbsoluteCameraCm(FVector& OutAbsoluteCameraCm) const
{
#if WITH_DEV_AUTOMATION_TESTS
	if (bUseTestCameraSample)
	{
		OutAbsoluteCameraCm = TestCameraSampleCm;
		return true;
	}
#endif
	if (RuntimeWorld)
	{
		if (APlayerController* PC = RuntimeWorld->GetFirstPlayerController())
		{
			if (APlayerCameraManager* Cam = PC->PlayerCameraManager)
			{
				OutAbsoluteCameraCm = Cam->GetCameraLocation() + FVector(RuntimeWorld->OriginLocation);
				return true;
			}
		}
	}
	return false;
}

void UAcWaterDomain::UpdateSeaMeshLods()
{
	const AcWaterDomainInternal::FAcFarSeaDistanceRangeCm Range =
		AcWaterDomainInternal::ComputeFarSeaDistanceRangeCm(
			WaterQuality, AcWaterDomainInternal::GetFarSeaDistanceOverrideM());
	static const FName WaterFarSeaRangeName(TEXT("WaterFarSeaRangeCm"));
	UMaterialParameterCollectionInstance* WeatherCollection =
		RuntimeWorld && AssetLibrary && AssetLibrary->WeatherMPC
			? RuntimeWorld->GetParameterCollectionInstance(AssetLibrary->WeatherMPC) : nullptr;
	if (WeatherCollection)
	{
		const FLinearColor DesiredRange(Range.FadeStartCm, Range.FadeEndCm, 0.0f, 0.0f);
		if (LastMpcFarSeaCollection.Get() != WeatherCollection || LastMpcFarSeaRange != DesiredRange)
		{
			WeatherCollection->SetVectorParameterValue(WaterFarSeaRangeName, DesiredRange);
			LastMpcFarSeaCollection = WeatherCollection;
			LastMpcFarSeaRange = DesiredRange;
		}
	}
	if (StagedLandblocks.IsEmpty())
	{
		return;
	}
	FVector AbsoluteCameraCm = FVector::ZeroVector;
	if (!TryGetAbsoluteCameraCm(AbsoluteCameraCm))
	{
		return;
	}
	for (const TPair<uint32, TSharedPtr<FStagedLandblock>>& Pair : StagedLandblocks)
	{
		FStagedLandblock* Staged = Pair.Value.Get();
		if (!Staged || !Staged->bDedicatedCommitted || !Staged->bSeaMesh ||
			Staged->FarComponents.IsEmpty())
		{
			continue;
		}
		const float DistCm = AcWaterDomainInternal::HorizontalDistanceToRegionBoundsCm(
			AbsoluteCameraCm, Staged->OwnershipBinding);
		const bool bWantFar = Staged->bUsingFarSeaLod
			? (DistCm > Range.ExitFarCm)
			: (DistCm >= Range.EnterFarCm);
		if (bWantFar != Staged->bUsingFarSeaLod)
		{
			Staged->bUsingFarSeaLod = bWantFar;
			AcWaterDomainInternal::ApplySeaLodVisibility(
				Staged->NearComponents, Staged->FarComponents, bWantFar);
		}
	}
}
