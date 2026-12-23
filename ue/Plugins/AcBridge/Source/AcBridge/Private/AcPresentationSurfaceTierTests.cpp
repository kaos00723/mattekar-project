// Raw authored slots on presentation owners follow the surface shader tier (issue #2761): a master
// swaps to its tier MIC, a child instance keeps its parameters on a shared MID, and only slots the
// owner still controls are rebound.

#include "AcAssetLibrary.h"
#include "AcHoltburgPresentationComponent.h"

#include "Components/StaticMeshComponent.h"
#include "Containers/StaticArray.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInstanceDynamic.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcPresentationSurfaceTierTest,
	"Mattekar.SurfaceResponse.PresentationSurfaceTiers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

static UMaterialInterface* LoadMaterial(const FString& Folder, const FString& Name)
{
	return LoadObject<UMaterialInterface>(nullptr, *FString::Printf(TEXT("%s%s.%s"), *Folder, *Name, *Name));
}

bool FAcPresentationSurfaceTierTest::RunTest(const FString&)
{
	UAcAssetLibrary* Assets = NewObject<UAcAssetLibrary>();
	Assets->LoadSurfaceShaderVariants();
	if (!TestTrue(TEXT("surface shader tiers load"), Assets->IsSurfaceShaderTierReady())) { return false; }
	Assets->SetSurfaceShaderTier(2);

	const FString Forts = TEXT("/Game/Mattekar/Rendition/WorldArt/SharedFortifications/");
	const FString Bridge = TEXT("/Game/Mattekar/Rendition/WorldArt/RiverBridge/");
	const FString Remaster = TEXT("/Game/Mattekar/Rendition/Holtburg/Town/Remaster/");
	UMaterialInterface* Fort = LoadMaterial(Forts, TEXT("M_fort_0"));
	UMaterialInterface* BridgeChild = LoadMaterial(Bridge, TEXT("MI_01000D72_fort_4"));
	UMaterialInterface* Thatch = LoadMaterial(Remaster, TEXT("M_Thatch"));
	UStaticMesh* BridgeMesh = LoadObject<UStaticMesh>(nullptr, *(Bridge + TEXT("SM_01000D72.SM_01000D72")));
	if (!TestNotNull(TEXT("fortification master"), Fort) || !TestNotNull(TEXT("bridge child instance"), BridgeChild) ||
		!TestNotNull(TEXT("remaster thatch"), Thatch) || !TestNotNull(TEXT("bridge mesh"), BridgeMesh))
	{
		return false;
	}

	TestEqual(TEXT("a master swaps to its tier MIC"), Assets->ResolveSurfaceShaderMaterial(Fort),
		LoadMaterial(Forts + TEXT("SurfaceTiers/"), TEXT("MI_fort_0_SurfaceHigh")));
	UMaterialInstanceDynamic* Shared = Cast<UMaterialInstanceDynamic>(Assets->ResolveSurfaceShaderMaterial(BridgeChild));
	if (TestNotNull(TEXT("a child instance gets a MID over its tier MIC"), Shared))
	{
		TestEqual(TEXT("the MID's parent is the master's tier MIC"), Shared->Parent.Get(),
			Assets->ResolveSurfaceShaderVariant(BridgeChild));
		FLinearColor Expected = FLinearColor::Black;
		FLinearColor Actual = FLinearColor::White;
		BridgeChild->GetVectorParameterValue(TEXT("BridgeTint"), Expected);
		Shared->GetVectorParameterValue(TEXT("BridgeTint"), Actual);
		TestEqual(TEXT("the child's tint rides along"), Actual, Expected);
		TestEqual(TEXT("one shared MID per child and tier"),
			Assets->ResolveSurfaceShaderMaterial(BridgeChild), static_cast<UMaterialInterface*>(Shared));
	}

	UWorld* World = UWorld::CreateWorld(EWorldType::EditorPreview, false);
	if (!TestNotNull(TEXT("preview world"), World)) { return false; }
	AActor* Actor = World->SpawnActor<AActor>();
	UStaticMeshComponent* Source = NewObject<UStaticMeshComponent>(Actor);
	Actor->SetRootComponent(Source);
	Source->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
	Source->RegisterComponent();
	UMaterialInterface* NativeMaterial = Source->GetMaterial(0);
	// This copy is assigned the bridge's finish below, and comes before the bridge that owns it.
	UStaticMesh* Plain = Source->GetStaticMesh();
	UStaticMeshComponent* EarlyCopy =
		UAcHoltburgPresentationComponent::AddMesh(*Source, *Source, Plain, EAcPresentationLighting::RetainSource);
	UStaticMeshComponent* Addition = UAcHoltburgPresentationComponent::AddMesh(*Source, *Source, BridgeMesh, EAcPresentationLighting::RetainSource);
	UStaticMeshComponent* Refinished = UAcHoltburgPresentationComponent::AddMesh(*Source, *Source, BridgeMesh,
		EAcPresentationLighting::RetainSource, NAME_None, FTransform::Identity, Thatch);
	UAcHoltburgPresentationComponent::AddSurface(*Source, 0, Thatch);
	UAcHoltburgPresentationComponent* Owner = Actor->FindComponentByClass<UAcHoltburgPresentationComponent>();
	if (!TestNotNull(TEXT("bridge addition"), Addition) || !TestNotNull(TEXT("refinished addition"), Refinished) ||
		!TestNotNull(TEXT("presentation owner"), Owner) ||
		!TestTrue(TEXT("bridge has several slots"), Addition->GetNumMaterials() > 1))
	{
		World->DestroyWorld(false);
		return false;
	}
	// During async loading another part on this owner can return the same
	// master as the override before its tier instance becomes available.
	Owner->SurfaceTier.Remember(Thatch, Thatch);
	TestFalse(TEXT("A sibling's master does not belong to the mesh default"),
		Owner->SurfaceTier.IsOwn(Thatch, BridgeMesh->GetMaterial(0)));
	// Another owner's MID (a weather wrapper) on the last slot is never rebound.
	const int32 ForeignSlot = Addition->GetNumMaterials() - 1;
	UMaterialInstanceDynamic* Foreign = UMaterialInstanceDynamic::Create(BridgeMesh->GetMaterial(ForeignSlot), Actor);
	Addition->SetMaterial(ForeignSlot, Foreign);
	// Copies whose owner assigned them a finish that a sibling wears as its own, one with tiers and one
	// without: a refresh keeps that finish at its tier and never puts back the copy mesh's asset material
	// (the ancient sanctuary's room, #9273).
	const TStaticArray<UMaterialInterface*, 2> AssignedFinishes{BridgeMesh->GetMaterial(0), NativeMaterial};
	const TStaticArray<UStaticMeshComponent*, 2> Assigned{
		EarlyCopy,
		UAcHoltburgPresentationComponent::AddMesh(*Source, *Source, BridgeMesh, EAcPresentationLighting::RetainSource)};
	UStaticMeshComponent* PlainSibling =
		UAcHoltburgPresentationComponent::AddMesh(*Source, *Source, Plain, EAcPresentationLighting::RetainSource);
	if (!TestTrue(TEXT("assigned copies"), Assigned[0] && Assigned[1] && PlainSibling))
	{
		World->DestroyWorld(false);
		return false;
	}
	for (int32 Index = 0; Index < Assigned.Num(); ++Index) { Assigned[Index]->SetMaterial(0, AssignedFinishes[Index]); }

	auto CheckAddition = [&](const TCHAR* When)
	{
		UMaterialInterface* TierFinish = Assets->ResolveSurfaceShaderMaterial(Thatch);
		TestEqual(FString::Printf(TEXT("%s: the placement keeps its own finish"), When),
			Refinished->GetMaterial(0), TierFinish);
		TestFalse(TEXT("A sibling's tier does not belong to the mesh default"),
			Owner->SurfaceTier.IsOwn(TierFinish, BridgeMesh->GetMaterial(0)));
		TestEqual(TEXT("Other slots still use the mesh's finish"), Refinished->GetMaterial(1),
			Assets->ResolveSurfaceShaderMaterial(BridgeMesh->GetMaterial(1)));
		bool bAnyTiered = false;
		for (int32 Slot = 0; Slot < ForeignSlot; ++Slot)
		{
			UMaterialInterface* Authored = BridgeMesh->GetMaterial(Slot);
			UMaterialInterface* Expected = Assets->ResolveSurfaceShaderMaterial(Authored);
			TestEqual(FString::Printf(TEXT("%s: addition slot %d wears its tier material"), When, Slot),
				Addition->GetMaterial(Slot), Expected);
			bAnyTiered |= Expected != Authored;
		}
		TestTrue(FString::Printf(TEXT("%s: the bridge has tiered slots"), When), bAnyTiered);
		TestEqual(FString::Printf(TEXT("%s: a foreign MID is left to its owner"), When),
			Addition->GetMaterial(ForeignSlot), static_cast<UMaterialInterface*>(Foreign));
		for (int32 Index = 0; Index < Assigned.Num(); ++Index)
		{
			TestEqual(FString::Printf(TEXT("%s: assigned finish %d stays, at its tier"), When, Index),
				Assigned[Index]->GetMaterial(0), Assets->ResolveSurfaceShaderMaterial(AssignedFinishes[Index]));
		}
	};
	Owner->RefreshSurfaceTier(*Assets);
	CheckAddition(TEXT("High"));
	TestEqual(TEXT("the surface wears the High thatch"), Owner->Materials[0].Get(),
		LoadMaterial(Remaster + TEXT("SurfaceTiers/"), TEXT("MI_Thatch_SurfaceHigh")));

	// An applied surface follows a tier change at once, and Restore still finds the native original.
	Owner->bApplied = true;
	Source->SetMaterial(0, Owner->Materials[0]);
	Assets->SetSurfaceShaderTier(0);
	Owner->RefreshSurfaceTier(*Assets);
	CheckAddition(TEXT("Off"));
	TestEqual(TEXT("the applied surface follows the Off tier"), Source->GetMaterial(0),
		LoadMaterial(Remaster + TEXT("SurfaceTiers/"), TEXT("MI_Thatch_SurfaceOff")));
	TestTrue(TEXT("a superseded tier still counts as the owner's surface"),
		Owner->IsOwnSurface(0, LoadMaterial(Remaster + TEXT("SurfaceTiers/"), TEXT("MI_Thatch_SurfaceHigh"))));
	Owner->Restore();
	TestEqual(TEXT("Classic restores the native material"), Source->GetMaterial(0), NativeMaterial);
	Refinished->SetMaterial(0, Foreign);
	Assets->SetSurfaceShaderTier(2);
	Owner->RefreshSurfaceTier(*Assets);
	TestEqual(TEXT("A wrapper over the placement finish stays with its owner"),
		Refinished->GetMaterial(0), static_cast<UMaterialInterface*>(Foreign));
	World->DestroyWorld(false);
	return true;
}
#endif
