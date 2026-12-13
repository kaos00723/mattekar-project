// A quality change rebases only the terrain's own splat surface (#8063): the Winter drifts and the
// Ultra snow shell ride on the terrain actor with their own materials, and rebasing them onto the
// splat drew them black until Winter was toggled. An imported fallback root keeps its authored material.

#include "AcAssetLibrary.h"
#include "AcWorldStreamer.h"
#include "AcWorldStreamerHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcTerrainTierRefreshTest,
	"Mattekar.Winter.Drifts.SurviveQualityChange",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

static UStaticMesh* TierRefreshMesh(AActor& Actor, UMaterialInterface& Finish)
{
	UStaticMesh* Mesh = NewObject<UStaticMesh>(&Actor);
	Mesh->GetStaticMaterials().Add(FStaticMaterial(&Finish));
	return Mesh;
}

static UStaticMeshComponent* TierRefreshRider(AActor& Actor, UMaterialInterface& Finish, FName Tag)
{
	UStaticMeshComponent* Part = NewObject<UStaticMeshComponent>(&Actor);
	if (!Tag.IsNone())
	{
		Part->ComponentTags.Add(Tag);
	}
	Actor.AddInstanceComponent(Part);
	Part->SetupAttachment(Actor.GetRootComponent());
	Part->SetStaticMesh(TierRefreshMesh(Actor, Finish));
	Part->RegisterComponent();
	return Part;
}

bool FAcTerrainTierRefreshTest::RunTest(const FString&)
{
	UMaterialInterface* RuntimeOpaque = LoadObject<UMaterialInterface>(nullptr,
		TEXT("/Game/Mattekar/RuntimeContent/M_RuntimeContentOpaque.M_RuntimeContentOpaque"));
	if (!TestNotNull(TEXT("runtime content master"), RuntimeOpaque))
	{
		return false;
	}
	UWorld::InitializationValues Initialization;
	Initialization.AllowAudioPlayback(false).RequiresHitProxies(false).CreatePhysicsScene(false)
		.CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false)
		.SetTransactional(false).CreateFXSystem(false);
	UWorld* World = UWorld::CreateWorld(EWorldType::EditorPreview, false, NAME_None, nullptr,
		true, ERHIFeatureLevel::Num, &Initialization);
	GEngine->CreateNewWorldContext(EWorldType::EditorPreview).SetCurrentWorld(World);
	ON_SCOPE_EXIT
	{
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
	};
	TStrongObjectPtr<UAcAssetLibrary> Assets(NewObject<UAcAssetLibrary>());
	Assets->LoadSurfaceShaderVariants();
	Assets->SetSurfaceShaderTier(3);
	Assets->SplatMaterial = RuntimeOpaque;
	TStrongObjectPtr<UAcWorldStreamer> Streamer(NewObject<UAcWorldStreamer>());
	Streamer->Assets = Assets.Get();

	// A generated terrain block: its splat surface is the root, wearing the block's own instance.
	AStaticMeshActor* Terrain = World->SpawnActor<AStaticMeshActor>(FVector::ZeroVector, FRotator::ZeroRotator);
	UStaticMeshComponent* Surface = Terrain->GetStaticMeshComponent();
	UMaterialInstanceDynamic* Splat = UMaterialInstanceDynamic::Create(RuntimeOpaque, Terrain);
	Splat->SetScalarParameterValue(TEXT("DiffuseScale"), 0.5f);
	Surface->SetStaticMesh(TierRefreshMesh(*Terrain, *RuntimeOpaque));
	Surface->SetMaterial(0, Splat);

	// What rides on it with a material of its own: a Winter drift, and an untagged rider such as the snow shell.
	UMaterialInstanceDynamic* DriftFinish = UMaterialInstanceDynamic::Create(RuntimeOpaque, GetTransientPackage());
	UMaterialInstanceDynamic* ShellFinish = UMaterialInstanceDynamic::Create(RuntimeOpaque, GetTransientPackage());
	UStaticMeshComponent* Drift = TierRefreshRider(*Terrain, *DriftFinish, TEXT("MattekarWinterDrift"));
	UStaticMeshComponent* Shell = TierRefreshRider(*Terrain, *ShellFinish, NAME_None);
	Surface->ComponentTags.Add(AcWorldStreamerPrivate::TerrainSplatSurfaceTag); // as SpawnTerrainGenerated does
	Streamer->TerrainActors.Add(0xA9B4FFFFu, Terrain);

	// An imported fallback block, here one whose generated build failed although its terrain record
	// exists: its root wears its authored material, wrapped in a component-owned instance as the water
	// binding does.
	AStaticMeshActor* Imported = World->SpawnActor<AStaticMeshActor>(FVector::ZeroVector, FRotator::ZeroRotator);
	UStaticMeshComponent* ImportedSurface = Imported->GetStaticMeshComponent();
	ImportedSurface->SetStaticMesh(TierRefreshMesh(*Imported, *RuntimeOpaque));
	UMaterialInstanceDynamic* ImportedWrapped = UMaterialInstanceDynamic::Create(RuntimeOpaque, ImportedSurface);
	ImportedSurface->SetMaterial(0, ImportedWrapped);
	Streamer->TerrainActors.Add(0xA9B5FFFFu, Imported);
	Streamer->WorldTerrain.Add(0xA9B5FFFFu, FAcLandblockTerrain{});

	// Ultra -> High.
	Assets->SetSurfaceShaderTier(2);
	Streamer->RefreshResidentSurfaceShaderMaterials();

	UMaterialInstanceDynamic* Rebased = Cast<UMaterialInstanceDynamic>(Surface->GetMaterial(0));
	TestTrue(TEXT("the splat surface is rebased onto a fresh instance of the block's own"),
		Rebased && Rebased != Splat && Rebased->GetOuter() == Terrain);
	if (Rebased)
	{
		float DiffuseScale = 0.0f;
		Rebased->GetScalarParameterValue(TEXT("DiffuseScale"), DiffuseScale);
		TestEqual(TEXT("the rebased splat keeps the block's parameters"), DiffuseScale, 0.5f);
	}
	TestEqual(TEXT("the drift keeps its material"), Drift->GetMaterial(0),
		static_cast<UMaterialInterface*>(DriftFinish));
	TestEqual(TEXT("an untagged rider keeps its material"), Shell->GetMaterial(0),
		static_cast<UMaterialInterface*>(ShellFinish));
	TestEqual(TEXT("an imported fallback root keeps its own material"), ImportedSurface->GetMaterial(0),
		static_cast<UMaterialInterface*>(ImportedWrapped));
	return true;
}
#endif
