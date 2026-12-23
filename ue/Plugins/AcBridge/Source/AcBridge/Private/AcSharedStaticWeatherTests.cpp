// A split composite's parts wear the weather their placed static wears (#4476): the static's landblock
// coverage and response, and its placement's snow history, across a tier refresh and for a part that joins
// late. A mirrored or unwrapped source leaves its parts to their other owners. The parts of a Remastered prop
// drawn over a placement, or over instanced scenery, wear that placement's snow too (#9199).

#include "AcAssetLibrary.h"
#include "AcSanctuaryWatchtower.h"
#include "AcWorldStreamer.h"
#include "AcWorldStreamerRecords.h"
#include "AcWorldStreamerState.h"
#include "AcBakedTerrainReader.h"
#include "Util/AcFrameMath.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "UObject/StrongObjectPtr.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSharedStaticWeatherTest,
	"Mattekar.SurfaceResponse.SharedStaticWeather",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

static float SharedWeatherScalar(const UMaterialInterface* Material, const TCHAR* Name)
{
	float Value = -1.0f;
	if (Material) { Material->GetScalarParameterValue(FName(Name), Value); }
	return Value;
}

static UStaticMeshComponent* SharedWeatherPart(AActor& Actor, UMaterialInterface& Finish)
{
	UStaticMesh* Mesh = NewObject<UStaticMesh>(&Actor);
	Mesh->GetStaticMaterials().Add(FStaticMaterial(&Finish));
	UStaticMeshComponent* Part = NewObject<UStaticMeshComponent>(&Actor);
	Actor.AddInstanceComponent(Part);
	Part->SetupAttachment(Actor.GetRootComponent());
	Part->SetStaticMesh(Mesh);
	Part->RegisterComponent();
	return Part;
}

bool FAcSharedStaticWeatherTest::RunTest(const FString&)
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
	ON_SCOPE_EXIT { GEngine->DestroyWorldContext(World); World->DestroyWorld(false); };

	TStrongObjectPtr<UAcAssetLibrary> Assets(NewObject<UAcAssetLibrary>());
	Assets->LoadSurfaceShaderVariants();
	Assets->SetSurfaceShaderTier(2);
	TStrongObjectPtr<UAcWorldStreamer> Streamer(NewObject<UAcWorldStreamer>());
	Streamer->Assets = Assets.Get();
	constexpr uint32 Word = 0x49B8;
	constexpr uint32 Placement = 7;
	FAcBakedTerrainReader::FAcCoverageEntry Coverage;
	Coverage.RoofBaseM = 237.0f;
	Coverage.bHasHeight = true;
	Streamer->BakedTerrain->WorldCoverageV3.Add(Word, Coverage);
	Streamer->State().CoverageTextureCache.Add(Word, UTexture2D::CreateTransient(4, 4));
	Streamer->BakedTerrain->bCoverageWorldValid = true;

	// An outdoor landblock object as AdvanceSceneObjects places it: wrapped, then snow-bound.
	const float BlockCm = AcUtil::AcLandblockMeters * AcUtil::AcToUe;
	AStaticMeshActor* Table = World->SpawnActor<AStaticMeshActor>(
		FVector(0x49 * BlockCm + 100.0f, -(0xB8 * BlockCm + 100.0f), 0.0f), FRotator::ZeroRotator);
	UStaticMeshComponent* Source = Table->GetStaticMeshComponent();
	UStaticMesh* Merged = NewObject<UStaticMesh>(Table);
	Merged->GetStaticMaterials().Add(FStaticMaterial(UMaterialInstanceDynamic::Create(RuntimeOpaque, Table)));
	Source->SetStaticMesh(Merged);
	Streamer->ApplySurfaceWeatherMaterials(Source, Word);
	Streamer->BindStaticSurfaceSnow(Source, Word, Placement);
	UMaterialInstanceDynamic* PartFinish = UMaterialInstanceDynamic::Create(RuntimeOpaque, Table);
	UStaticMeshComponent* Part = SharedWeatherPart(*Table, *PartFinish);

	Streamer->ShareStaticSurfaceWeather(*Source, *Part);
	UMaterialInterface* Worn = Part->GetMaterial(0);
	TestEqual(TEXT("the part wears a wrapper of its own finish"),
		Streamer->GetSurfaceWeatherSource(Worn), static_cast<UMaterialInterface*>(PartFinish));
	TestEqual(TEXT("the wrapper carries the static's landblock coverage"),
		SharedWeatherScalar(Worn, TEXT("CoverageRoofBaseM")), 237.0f);
	TestEqual(TEXT("the part responds as the static does"),
		SharedWeatherScalar(Worn, TEXT("SurfaceResponseStrength")),
		SharedWeatherScalar(Source->GetMaterial(0), TEXT("SurfaceResponseStrength")));

	TestTrue(TEXT("snow reaches the placement"),
		Streamer->SetStaticSurfaceSnowHistory(Word, Placement, 0.5f, 1));
	TestEqual(TEXT("the part takes the placement's snow"),
		SharedWeatherScalar(Part->GetMaterial(0), TEXT("SurfaceSnowHistory")), 0.5f);
	// A tier change rebuilds the binding's instances from the components: the part stays in it.
	Streamer->RefreshStaticSnowBindingMaterialInstances();
	Streamer->SetStaticSurfaceSnowHistory(Word, Placement, 0.75f, 1);
	TestEqual(TEXT("the part keeps the placement's snow after a tier refresh"),
		SharedWeatherScalar(Part->GetMaterial(0), TEXT("SurfaceSnowHistory")), 0.75f);
	// A split rebuilt later joins with the snow already lying there.
	UStaticMeshComponent* Late = SharedWeatherPart(*Table, *UMaterialInstanceDynamic::Create(RuntimeOpaque, Table));
	Streamer->ShareStaticSurfaceWeather(*Source, *Late);
	TestEqual(TEXT("a late part starts with the current snow"),
		SharedWeatherScalar(Late->GetMaterial(0), TEXT("SurfaceSnowHistory")), 0.75f);

	// A mirrored object's wrapper carries its object id; its own weather pass wraps its parts.
	AStaticMeshActor* Mirrored = World->SpawnActor<AStaticMeshActor>(FVector::ZeroVector, FRotator::ZeroRotator);
	UStaticMeshComponent* MirroredSource = Mirrored->GetStaticMeshComponent();
	UStaticMesh* MirroredMesh = NewObject<UStaticMesh>(Mirrored);
	MirroredMesh->GetStaticMaterials().Add(FStaticMaterial(UMaterialInstanceDynamic::Create(RuntimeOpaque, Mirrored)));
	MirroredSource->SetStaticMesh(MirroredMesh);
	Streamer->ApplySurfaceWeatherMaterials(MirroredSource, Word, 166.0f / 255.0f, 0, 0, 0, 0, 0x8000A001);
	UMaterialInstanceDynamic* Untouched = UMaterialInstanceDynamic::Create(RuntimeOpaque, Mirrored);
	UStaticMeshComponent* MirroredPart = SharedWeatherPart(*Mirrored, *Untouched);
	Streamer->ShareStaticSurfaceWeather(*MirroredSource, *MirroredPart);
	TestEqual(TEXT("a mirrored source leaves its part to the mirror"),
		MirroredPart->GetMaterial(0), static_cast<UMaterialInterface*>(Untouched));

	// A source with no wrapper (none was bound) is dry, and so is its part.
	AStaticMeshActor* Dry = World->SpawnActor<AStaticMeshActor>(FVector::ZeroVector, FRotator::ZeroRotator);
	UStaticMesh* DryMesh = NewObject<UStaticMesh>(Dry);
	DryMesh->GetStaticMaterials().Add(FStaticMaterial(RuntimeOpaque));
	Dry->GetStaticMeshComponent()->SetStaticMesh(DryMesh);
	UMaterialInstanceDynamic* Bare = UMaterialInstanceDynamic::Create(RuntimeOpaque, Dry);
	UStaticMeshComponent* DryPart = SharedWeatherPart(*Dry, *Bare);
	Streamer->ShareStaticSurfaceWeather(*Dry->GetStaticMeshComponent(), *DryPart);
	TestEqual(TEXT("an unwrapped source leaves its part as it is"),
		DryPart->GetMaterial(0), static_cast<UMaterialInterface*>(Bare));

	// Two placed barrels share a finish and a landblock, but not the snow lying on them.
	UMaterialInterface* Crate = LoadObject<UMaterialInterface>(nullptr,
		TEXT("/Game/Mattekar/Rendition/Holtburg/Fixtures/Props/M_baked_crate.M_baked_crate"));
	if (!TestNotNull(TEXT("placed prop finish"), Crate)) { return false; }
	UStaticMeshComponent* Drawn[2] = {};
	for (uint32 Index = 0; Index < 2; ++Index)
	{
		AStaticMeshActor* Barrel = World->SpawnActor<AStaticMeshActor>(Table->GetActorLocation(), FRotator::ZeroRotator);
		UStaticMeshComponent* Native = Barrel->GetStaticMeshComponent();
		Native->SetStaticMesh(Merged);
		Streamer->ApplySurfaceWeatherMaterials(Native, Word);
		Streamer->BindStaticSurfaceSnow(Native, Word, Placement + 1 + Index);
		Drawn[Index] = SharedWeatherPart(*Barrel, *Crate);
		Drawn[Index]->GetStaticMesh()->GetStaticMaterials().Add(FStaticMaterial(RuntimeOpaque));
		Streamer->BindPartsToPlacement(*Native, MakeArrayView(&Drawn[Index], 1), TEXT("AuthoredPropExterior"));
		TestTrue(TEXT("the prop is on its placement's snow before any is sampled"),
			Streamer->FollowsPlacementSnow(*Native, *Drawn[Index]->GetMaterial(0)));
		TestFalse(TEXT("a finish with no exterior gate is not"),
			Streamer->FollowsPlacementSnow(*Native, *Drawn[Index]->GetMaterial(1)));
	}
	Streamer->SetStaticSurfaceSnowHistory(Word, Placement + 1, 0.9f, 2);
	Streamer->SetStaticSurfaceSnowHistory(Word, Placement + 2, 0.2f, 2);
	TestEqual(TEXT("the first prop wears its own snow"),
		SharedWeatherScalar(Drawn[0]->GetMaterial(0), TEXT("SurfaceSnowHistory")), 0.9f);
	TestEqual(TEXT("the second prop wears its own snow"),
		SharedWeatherScalar(Drawn[1]->GetMaterial(0), TEXT("SurfaceSnowHistory")), 0.2f);
	TestEqual(TEXT("a placed prop follows its placement, not the player"),
		SharedWeatherScalar(Drawn[0]->GetMaterial(0), TEXT("SurfaceSnowHistoryMode")), 2.0f);
	// So do two statics whose own slot wears the replacement finish.
	UMaterialInterface* Surfaces[2] = {};
	for (uint32 Index = 0; Index < 2; ++Index)
	{
		AStaticMeshActor* Wall = World->SpawnActor<AStaticMeshActor>(Table->GetActorLocation(), FRotator::ZeroRotator);
		UStaticMeshComponent* Native = Wall->GetStaticMeshComponent();
		Native->SetStaticMesh(Merged);
		Streamer->ApplySurfaceWeatherMaterials(Native, Word);
		Streamer->BindStaticSurfaceSnow(Native, Word, Placement + 5 + Index);
		UMaterialInterface* Original = Native->GetMaterial(0);
		Native->SetMaterial(0, Crate);
		Surfaces[Index] = Streamer->BindPresentationSurfaceWeather(*Native, 0, Original);
		TestEqual(TEXT("the owner is told what the slot wears"), Native->GetMaterial(0), Surfaces[Index]);
	}
	Streamer->SetStaticSurfaceSnowHistory(Word, Placement + 5, 0.9f, 2);
	Streamer->SetStaticSurfaceSnowHistory(Word, Placement + 6, 0.2f, 2);
	TestEqual(TEXT("the first finish wears its own snow"), SharedWeatherScalar(Surfaces[0], TEXT("SurfaceSnowHistory")), 0.9f);
	TestEqual(TEXT("the second finish wears its own snow"), SharedWeatherScalar(Surfaces[1], TEXT("SurfaceSnowHistory")), 0.2f);
	// A placed pier post is dressed by an owner that binds a landblock-shared wrapper of its own.
	TArray<TStrongObjectPtr<UObject>> TownSet;
	for (const FSoftObjectPath& Path : AcSanctuaryWatchtower::AssetPaths()) { TownSet.Emplace(Path.TryLoad()); }
	UMaterialInterface* Posts[2] = {};
	for (uint32 Index = 0; Index < 2; ++Index)
	{
		AStaticMeshActor* Pier = World->SpawnActor<AStaticMeshActor>(Table->GetActorLocation(), FRotator::ZeroRotator);
		UStaticMeshComponent* Native = Pier->GetStaticMeshComponent();
		Native->SetStaticMesh(Merged);
		Streamer->ApplySurfaceWeatherMaterials(Native, Word);
		Streamer->BindStaticSurfaceSnow(Native, Word, Placement + 3 + Index);
		Streamer->FinishCragstoneStructure(*Native, 0x020003B4);
		TInlineComponentArray<UStaticMeshComponent*> Meshes(Pier);
		for (UStaticMeshComponent* Mesh : Meshes)
		{
			if (Mesh != Native) { Posts[Index] = Mesh->GetMaterial(0); }
		}
		if (!TestNotNull(TEXT("the pier post is dressed"), Posts[Index])) { return false; }
	}
	Streamer->SetStaticSurfaceSnowHistory(Word, Placement + 3, 0.9f, 2);
	Streamer->SetStaticSurfaceSnowHistory(Word, Placement + 4, 0.2f, 2);
	TestEqual(TEXT("the first post wears its own snow"), SharedWeatherScalar(Posts[0], TEXT("SurfaceSnowHistory")), 0.9f);
	TestEqual(TEXT("the second post wears its own snow"), SharedWeatherScalar(Posts[1], TEXT("SurfaceSnowHistory")), 0.2f);
	TestEqual(TEXT("a finish with no exterior gate stays as it is"), Drawn[0]->GetMaterial(1), RuntimeOpaque);

	// Instanced scenery: each instance of the part takes the snow of the instance it replaces.
	UInstancedStaticMeshComponent* Rocks = NewObject<UInstancedStaticMeshComponent>(Table);
	Rocks->SetStaticMesh(Merged);
	Rocks->RegisterComponent();
	Rocks->SetNumCustomDataFloats(2);
	UInstancedStaticMeshComponent* RockParts = NewObject<UInstancedStaticMeshComponent>(Table);
	RockParts->SetStaticMesh(Drawn[0]->GetStaticMesh());
	RockParts->RegisterComponent();
	for (int32 Index = 0; Index < 2; ++Index)
	{
		Rocks->AddInstance(FTransform::Identity);
		RockParts->AddInstance(FTransform::Identity);
		Rocks->SetCustomDataValue(Index, 0, 0.25f);
		Rocks->SetCustomDataValue(Index, 1, 2.0f);
		FAcStaticSnowBinding Binding;
		Binding.Component = Rocks;
		Binding.InstanceIndex = Index;
		Binding.History = 0.25f;
		Binding.Mode = 2;
		Streamer->AddStaticSnowBinding(Word, Placement + 3 + Index, MoveTemp(Binding));
	}
	Streamer->ApplySurfaceWeatherMaterials(Rocks, Word, 0.95f, /*SnowBindingClass=*/1);
	UStaticMeshComponent* RockPart = RockParts;
	Streamer->BindPartsToPlacement(*Rocks, MakeArrayView(&RockPart, 1), TEXT("AuthoredPropExterior"));
	Streamer->SetStaticSurfaceSnowHistory(Word, Placement + 4, 0.75f, 2);
	TestEqual(TEXT("the part reads its instance data"),
		SharedWeatherScalar(RockParts->GetMaterial(0), TEXT("SurfaceSnowUseInstanceData")), 1.0f);
	TestTrue(TEXT("each instance has its own snow, joined and updated"),
		RockParts->PerInstanceSMCustomData == TArray<float>({0.25f, 2.0f, 0.75f, 2.0f}));
	TestEqual(TEXT("the single props keep their own wrapper"),
		SharedWeatherScalar(Drawn[0]->GetMaterial(0), TEXT("SurfaceSnowUseInstanceData")), 0.0f);
	return true;
}
#endif
