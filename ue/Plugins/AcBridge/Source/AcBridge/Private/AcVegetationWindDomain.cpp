#include "AcVegetationWindDomain.h"
#include "AcAssetLibrary.h"
#include "AcBridgeSubsystem.h"
#include "AcFrameContext.h"
#include "AcInstancedLod.h"
#include "AcSeasonAssets.h"
#include "AcSeasonDomain.h"
#include "AcVegetationWind.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Util/AcWindWake.h"
#include "Util/AcSeasonVegetation.h"

static bool FindCameraLocation(const UWorld* World, FVector& OutLocation)
{
	const APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
	if (!Controller || !Controller->PlayerCameraManager)
	{
		return false;
	}
	OutLocation = Controller->PlayerCameraManager->GetCameraLocation();
	return true;
}

void UAcVegetationWindDomain::Initialize(UAcBridgeSubsystem& Owner)
{
	Assets = Owner.GetDomain<UAcAssetLibrary>();
	Season = Owner.GetDomain<UAcSeasonDomain>();
}

// Card and bough gates span [0, 1). The ease reaches exactly 1, the only
// weight where every eligible crown has shed its last spray in the material.
static bool ShouldUseBareTree(float WinterWeight)
{
	return WinterWeight >= 1.0f;
}

void UAcVegetationWindDomain::TickDomain(const FAcFrameContextV2& Ctx, float Dt)
{
	FVector Camera{FVector::ZeroVector};
	if (!Ctx.bInWorld || !FindCameraLocation(Ctx.World, Camera))
	{
		return;
	}
	// The wind fade in MF_AcBiomeMotion measures from the main camera in every pass, as the
	// engine's own disable distance does; shadow passes cannot see it otherwise.
	// The spell wakes the plants feel this frame (#4951; the spell wake domain writes them before this ticks).
	AcWindWake::FState Wakes;
	if (Assets && Assets->BiomeMotionMPC)
	{
		if (UMaterialParameterCollectionInstance* Instance =
			Ctx.World->GetParameterCollectionInstance(Assets->BiomeMotionMPC))
		{
			Instance->SetVectorParameterValue(TEXT("WindView"),
				FLinearColor(Camera.X, Camera.Y, Camera.Z, 1.0f));
			AcWindWake::Read(*Instance, Wakes);
		}
	}
	const float GroundCoverRadius = AcVegetationWind::GroundCoverRadiusCm();
	const float TreeRadius = AcVegetationWind::TreeRadiusCm();
	// A still camera re-checks one slice a tick: a component's bounds still grow after it is tracked
	// (staging adds its instances afterwards), so every component is revisited within the slice count.
	const float EngineScale = AcVegetationWind::EngineDistanceScale();
	const bool bWinterPoseActive = Season && Season->GetWinterWeight() > 0.0f;
	const bool bFullPass = FVector::DistSquared(Camera, LastPassCamera) >= FMath::Square(100.0) ||
		GroundCoverRadius != LastPassGroundCoverRadius || TreeRadius != LastPassTreeRadius ||
		EngineScale != LastPassEngineScale || bWinterPoseActive != bLastPassWinterPose;
	if (bFullPass)
	{
		LastPassCamera = Camera;
		LastPassEngineScale = EngineScale;
		LastPassGroundCoverRadius = GroundCoverRadius;
		LastPassTreeRadius = TreeRadius;
		bLastPassWinterPose = bWinterPoseActive;
	}
	// A passing spell's wake must show wherever the camera stands, so while one reaches a component its radius is
	// raised to take in the wake's stretch (AcVegetationWind::WakeRadiusCm), and dropped back the tick after. Not
	// where wind is off by choice (a zero radius) or already unlimited (the -1 baseline).
	const bool bWakes = !Wakes.Slots.IsEmpty() && GroundCoverRadius > 0.0f;
	constexpr uint32 Slices = AcVegetationWind::ShadowRefreshSlices;
	const uint32 Slice = SliceTick++ % Slices;
	// The effective season changes before the first leaf falls on ease-in. Follow the material
	// weight instead. Refresh cached casters -- crowns and seasonal ground cover such as the winter
	// fern's opacity mask -- one slice a tick in sweeps while it eases and for one sweep after it
	// settles (#8049, FSeasonShadowRefresh), since the MPC alone does not invalidate virtual shadow pages.
	// Winter and Spring ease through zero. Opposite signs make a direct snap
	// from one to the other visible even when both are at full strength.
	const float SeasonPhase = Season ? Season->GetWinterWeight() - Season->GetSpringWeight() : 0.0f;
	const bool bRefreshShadows = ShadowRefresh.Advance(SeasonPhase);
	for (auto It = Tracked.CreateIterator(); It; ++It)
	{
		const bool bInSlice = It.Value().Slice == Slice;
		// Spread the swap over the existing shadow sweep. A snap out of Winter
		// (including Original View) must restore all remaining trees immediately.
		const bool bRestore = It.Value().bBare && SeasonPhase <= 0.0f;
		const bool bInPass = bFullPass || bInSlice || bRestore;
		if (!bInPass && !bWakes && WakeRaised.IsEmpty())
		{
			continue;
		}
		UStaticMeshComponent* Mesh = It.Key().Get();
		if (!Mesh)
		{
			WakeRaised.Remove(It.Key());
			It.RemoveCurrent();
			continue;
		}
		if (!Mesh->IsRegistered() || Mesh->GetWorld() != Ctx.World)
		{
			continue;
		}
		if ((bInSlice || bRestore) && !It.Value().LeafyTree.IsNone())
		{
			UpdateTree(*Mesh, It.Value(), ShouldUseBareTree(SeasonPhase), false);
		}
		if (bRefreshShadows && bInSlice &&
			Mesh->CastShadow && Mesh->bCastDynamicShadow)
		{
			Mesh->MarkRenderStateDirty();
		}
		const float WakeRadius = bWakes && It.Value().bVisibleMotion
			? AcVegetationWind::WakeRadiusCm(Mesh->Bounds.GetBox(), Camera, Wakes) : 0.0f;
		const bool bWasRaised = WakeRaised.Contains(It.Key());
		if (WakeRadius > 0.0f)
		{
			WakeRaised.Add(It.Key());
		}
		else if (bWasRaised)
		{
			WakeRaised.Remove(It.Key());
		}
		else if (!bInPass)
		{
			continue;
		}
		Apply(*Mesh, It.Value(), Camera, FMath::Max(GroundCoverRadius, WakeRadius),
			TreeRadius > 0.0f ? FMath::Max(TreeRadius, WakeRadius) : TreeRadius);
	}
}

void UAcVegetationWindDomain::OnBridgeLost()
{
	Tracked.Reset();
	LeafyTrees.Reset();
	WakeRaised.Reset();
	LastPassTreeRadius = -1.0f;
	bLastPassWinterPose = false;
}

static int32 FindWinterWindIndex(const UStaticMeshComponent& Mesh)
{
	// Only masters with the separate sway input can keep a Winter pose beyond the wind radius.
	static const FName WinterWindParameter(TEXT("BiomeWinterWindRadiusCm"));
	return Mesh.GetCustomPrimitiveDataIndexForScalarParameter(WinterWindParameter);
}

void UAcVegetationWindDomain::AddWorldArt(UStaticMeshComponent& Mesh, bool bSheltered)
{
	const UStaticMesh* Asset = Mesh.GetStaticMesh();
	const AcVegetationWind::EClass Class = Asset
		? AcVegetationWind::ClassifyWorldArt(Asset->GetPathName()) : AcVegetationWind::EClass::None;
	if (Class == AcVegetationWind::EClass::None)
	{
		return;
	}
	if (bSheltered)
	{
		// The material's wind reads the one outdoor wind, so only the component can keep it still.
		Mesh.SetEvaluateWorldPositionOffset(false);
		return;
	}
	// These two crowns lift the wood itself in Winter, even before the reduced mesh streams in.
	// Keep the apple on the same ground-cover wind budget as its fitted blossom.
	const bool bLiftBranches = Asset->GetFName() == TEXT("temperate-wind-broadleaf") ||
		Asset->GetFName() == TEXT("yaraq-apple-tree");
	Track(Mesh, FTracked{Class == AcVegetationWind::EClass::Tree, true,
		bLiftBranches ? FindWinterWindIndex(Mesh) : INDEX_NONE});
}

void UAcVegetationWindDomain::AddEnclosedWorldArt(UStaticMeshComponent& Mesh)
{
	const UStaticMesh* Asset = Mesh.GetStaticMesh();
	if (!Asset || AcVegetationWind::ClassifyWorldArt(Asset->GetPathName()) == AcVegetationWind::EClass::None)
	{
		return;
	}
	Mesh.ShadowCacheInvalidationBehavior = EShadowCacheInvalidationBehavior::Rigid;
	Mesh.SetEvaluateWorldPositionOffset(true);
	AddWorldArt(Mesh, false);
}

void UAcVegetationWindDomain::AddGroundCover(UStaticMeshComponent& Mesh, bool bVisibleMotion, bool bWinterBurial)
{
	Track(Mesh, FTracked{false, bVisibleMotion, bWinterBurial ? FindWinterWindIndex(Mesh) : INDEX_NONE});
}

void UAcVegetationWindDomain::AddRegionalGroundCover(UStaticMeshComponent& Mesh)
{
	const int32 WinterWindIndex = FindWinterWindIndex(Mesh);
	if (WinterWindIndex != INDEX_NONE && Mesh.WorldPositionOffsetDisableDistance > 0)
	{
		// Regional pages keep their fixed wind budget and do not participate in wake expansion.
		Track(Mesh, FTracked{false, false, WinterWindIndex, Mesh.WorldPositionOffsetDisableDistance});
	}
}

// Only substitute wood where TREE_WEIGHT_CODE reaches full leaf loss.
// Mixed batches keep per-root leaf masks at every distance.
static bool HasWinterRoots(const UStaticMeshComponent& Mesh, float StaticAffinity)
{
	constexpr float BareCover = AcSeasonVegetation::BareTreeRootCoverThreshold;
	const UInstancedStaticMeshComponent* Instances = Cast<UInstancedStaticMeshComponent>(&Mesh);
	if (!Instances)
	{
		return StaticAffinity >= BareCover;
	}
	constexpr int32 CoverIndex = AcSeasonVegetation::SceneryWinterCoverCustomData;
	const int32 Stride = Instances->NumCustomDataFloats;
	const int32 Count = Instances->GetInstanceCount();
	if (Count == 0 || Stride <= CoverIndex || Instances->PerInstanceSMCustomData.Num() < Count * Stride)
	{
		return false;
	}
	for (int32 Index = 0; Index < Count; ++Index)
	{
		if (Instances->PerInstanceSMCustomData[Index * Stride + CoverIndex] < BareCover)
		{
			return false;
		}
	}
	return true;
}

void UAcVegetationWindDomain::BindWinterTree(UStaticMeshComponent& Mesh, float StaticAffinity)
{
	FTracked* Entry = Tracked.Find(&Mesh);
	UStaticMesh* Tree = Mesh.GetStaticMesh();
	if (!Entry || !Tree || !AcSeasonAssets::BareTrees().Contains(Tree->GetFName()) ||
		!HasWinterRoots(Mesh, StaticAffinity))
	{
		return;
	}
	Entry->LeafyTree = Tree->GetFName();
	LeafyTrees.Add(Entry->LeafyTree, Tree);
	UpdateTree(Mesh, *Entry, Season && ShouldUseBareTree(Season->GetWinterWeight()), true);
}

void UAcVegetationWindDomain::UpdateTree(UStaticMeshComponent& Mesh, FTracked& Entry, bool bBare, bool bStaging)
{
	if (Entry.bBare == bBare)
	{
		return;
	}
	UStaticMesh* Target = bBare
		? Cast<UStaticMesh>(AcSeasonAssets::BareTrees().FindChecked(Entry.LeafyTree).ResolveObject())
		: LeafyTrees.FindRef(Entry.LeafyTree).Get();
	if (!Target || !Target->GetRenderData() || Target->IsCompiling())
	{
		// Still streaming. Stay on the material path and retry on the next slice.
		return;
	}
	// Registered static components reject mesh changes. Both meshes share
	// slots, so weather bindings, placement data and palette pins stay put.
	const bool bRegistered = Mesh.IsRegistered();
	if (bRegistered)
	{
		Mesh.UnregisterComponent();
	}
	if (Mesh.SetStaticMesh(Target))
	{
		Entry.bBare = bBare;
	}
	if (bRegistered)
	{
		Mesh.RegisterComponent();
	}
	if (bStaging)
	{
		// The streamer finishes LOD matching and the cluster build itself.
		return;
	}
	if (UInstancedStaticMeshComponent* Instances = Cast<UInstancedStaticMeshComponent>(&Mesh))
	{
		AcInstancedLod::MatchComponentSwaps(*Instances);
		AcInstancedLod::BuildTree(*Instances);
	}
}

void UAcVegetationWindDomain::Track(UStaticMeshComponent& Mesh, const FTracked& Entry)
{
	FTracked& Stored = Tracked.Add(&Mesh, Entry);
	Stored.bKeepRigidShadows = Mesh.ShadowCacheInvalidationBehavior == EShadowCacheInvalidationBehavior::Rigid;
	// A new proxy already draws the current season, so a caster tracked mid-sweep needs no refresh of its own.
	Stored.Slice = NextSlice++ % AcVegetationWind::ShadowRefreshSlices;
	// Resolve now so a newly streamed block never draws one frame of far-away wind.
	FVector Camera{FVector::ZeroVector};
	if (FindCameraLocation(Mesh.GetWorld(), Camera))
	{
		Apply(Mesh, Stored, Camera, AcVegetationWind::GroundCoverRadiusCm(), AcVegetationWind::TreeRadiusCm());
	}
}

void UAcVegetationWindDomain::Apply(UStaticMeshComponent& Mesh, const FTracked& Entry,
	const FVector& Camera, float GroundCoverRadius, float TreeRadius) const
{
	const bool bWinterPose = Entry.WinterWindIndex != INDEX_NONE && Season && Season->GetWinterWeight() > 0.0f;
	const double DistanceCm = FMath::Sqrt(Mesh.Bounds.GetBox().ComputeSquaredDistanceToPoint(Camera));
	const bool bSwaying = Mesh.bEvaluateWorldPositionOffset && Mesh.bWorldPositionOffsetWritesVelocity;
	const auto ApplyStaticPoseState = [&Mesh, &Entry](const AcVegetationWind::FSetting& Setting)
	{
		const bool bStaticPose = Setting.bEvaluate && !Setting.bWritesVelocity;
		const bool bTargetVelocity = !bStaticPose;
		const EShadowCacheInvalidationBehavior TargetInvalidation = (Entry.bKeepRigidShadows || bStaticPose)
			? EShadowCacheInvalidationBehavior::Rigid
			: EShadowCacheInvalidationBehavior::Auto;
		bool bRenderStateDirty = false;
		if (Mesh.bWorldPositionOffsetWritesVelocity != bTargetVelocity)
		{
			Mesh.bWorldPositionOffsetWritesVelocity = bTargetVelocity;
			bRenderStateDirty = true;
		}
		if (Mesh.ShadowCacheInvalidationBehavior != TargetInvalidation)
		{
			Mesh.ShadowCacheInvalidationBehavior = TargetInvalidation;
			bRenderStateDirty = true;
		}
		if (bRenderStateDirty)
		{
			Mesh.MarkRenderStateDirty();
		}
	};
	if (Entry.RegionalCutoffCm > 0)
	{
		const AcVegetationWind::FSetting Regional = AcVegetationWind::ResolveRegional(
			Entry.RegionalCutoffCm, AcVegetationWind::EngineDistanceScale(), bWinterPose, DistanceCm, bSwaying);
		Mesh.SetCustomPrimitiveDataFloat(Entry.WinterWindIndex, Regional.WinterWindRadiusCm);
		Mesh.SetWorldPositionOffsetDisableDistance(Regional.DisableDistanceCm);
		ApplyStaticPoseState(Regional);
		return;
	}
	const AcVegetationWind::FSetting Setting = AcVegetationWind::Resolve(
		Entry.bTree ? AcVegetationWind::EClass::Tree : AcVegetationWind::EClass::GroundCover,
		Entry.bVisibleMotion, TreeRadius, GroundCoverRadius, DistanceCm, bSwaying, bWinterPose);
	if (Entry.WinterWindIndex != INDEX_NONE)
	{
		Mesh.SetCustomPrimitiveDataFloat(Entry.WinterWindIndex, Setting.WinterWindRadiusCm);
	}
	// Both setters return early when nothing changes, so the per-tick pass is a bounds check. The engine scales the
	// disable distance by the view distance (#4968); this undoes it, so the edge stays at the wind radius.
	Mesh.SetWorldPositionOffsetDisableDistance(
		AcVegetationWind::EngineDisableDistance(Setting.DisableDistanceCm, AcVegetationWind::EngineDistanceScale()));
	Mesh.SetEvaluateWorldPositionOffset(Setting.bEvaluate);
	ApplyStaticPoseState(Setting);
}

bool AcVegetationWind::FSeasonShadowRefresh::Advance(float Weight)
{
	const bool bChanged = Weight != LastWeight;
	LastWeight = Weight;
	// Settling (or snapping) at an endpoint always (re)starts a full sweep. Otherwise a sweep starts once the weight
	// stands a step from where the last one began, checked whenever none runs (a weight that moved during a sweep and
	// then holds still gets its catch-up sweep), never cutting a running sweep short.
	const bool bEndpoint = bChanged && (Weight == 0.0f || FMath::Abs(Weight) == 1.0f);
	if (bEndpoint || (SweepTicksLeft == 0 && FMath::Abs(Weight - SweepWeight) >= ShadowRefreshStep))
	{
		SweepWeight = Weight;
		SweepTicksLeft = ShadowRefreshSlices;
	}
	if (SweepTicksLeft > 0)
	{
		--SweepTicksLeft;
		return true;
	}
	return false;
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcWinterTreeRootsTest, "Mattekar.Seasons.WinterTreeRoots",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcWinterTreeRootsTest::RunTest(const FString&)
{
	TestFalse(TEXT("Late sprays still fall at the former swap point"), ShouldUseBareTree(0.95f));
	TestFalse(TEXT("Partial Winter needs the card mask in either direction"), ShouldUseBareTree(0.9999f));
	TestTrue(TEXT("Settled Winter can use reduced wood"), ShouldUseBareTree(1.0f));

	UStaticMeshComponent* Single = NewObject<UStaticMeshComponent>();
	TestFalse(TEXT("Dry placement stays leafy"), HasWinterRoots(*Single, 0.0f));
	TestFalse(TEXT("Light frost keeps some leaves"), HasWinterRoots(*Single, 0.15f));
	TestTrue(TEXT("Outdoor placement loses leaves"), HasWinterRoots(*Single, 0.16f));

	UInstancedStaticMeshComponent* Trees = NewObject<UInstancedStaticMeshComponent>();
	Trees->SetNumCustomDataFloats(3);
	TestFalse(TEXT("Wait for the scenery batch"), HasWinterRoots(*Trees, 0.0f));
	Trees->AddInstance(FTransform::Identity);
	Trees->AddInstance(FTransform(FVector(500.0, 0.0, 0.0)));
	Trees->SetCustomDataValue(0, AcSeasonVegetation::SceneryWinterCoverCustomData, 0.65f);
	TestFalse(TEXT("Mixed roots need per-instance leaf masks"), HasWinterRoots(*Trees, 0.0f));
	Trees->SetCustomDataValue(1, AcSeasonVegetation::SceneryWinterCoverCustomData, 0.19f);
	TestTrue(TEXT("Both riverbank trees can use reduced wood"), HasWinterRoots(*Trees, 0.0f));
	return true;
}
#endif
