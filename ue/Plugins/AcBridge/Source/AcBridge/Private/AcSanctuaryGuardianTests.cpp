#include "AcCragstoneStructures.h"
#include "AcTownDecorationAssets.h"
#include "AcWinterRoofSnow.h"
#include "AcHoltburgPresentationComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInterface.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "StaticMeshResources.h"
#include "AcSavedMeshSlotTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSanctuaryGuardianTest, "Mattekar.Cragstone.SanctuaryGuardian",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSanctuaryGuardianTest::RunTest(const FString& Parameters)
{
	for (const uint32 Identity : {0x02000398u, 0x02000397u, 0x0200039Cu})
	{
		TestTrue(TEXT("Guardian preloads outside Holtburg"), AcTownDecorationAssets::RequiredSets(0x9A68, Identity)
			.Contains(AcTownDecorationAssets::ESet::SanctuaryGuardian));
		TestTrue(TEXT("Guardian takes rain and snow outdoors"), AcCragstoneStructures::HasWeather(Identity));
		TestTrue(TEXT("Guardian wears its finish's snow, not a roof slab"), UAcWinterRoofSnow::WearsNoSlab(Identity, 0));
	}
	TestTrue(TEXT("Native guardian parts are not separately replaced"),
		AcCragstoneStructures::FamilyFor(0x01000F3D) == AcCragstoneStructures::EFamily::None &&
		AcCragstoneStructures::FamilyFor(0x01000F3C) == AcCragstoneStructures::EFamily::None);
	TestFalse(TEXT("The sanctuary shell keeps its roof slab"), UAcWinterRoofSnow::WearsNoSlab(0x01000F69, 0));

	struct FGuardian
	{
		uint32 Identity = 0;
		const TCHAR* Path = nullptr;
		UStaticMesh* Mesh = nullptr;
	};
	FGuardian Guardians[] = {
		{0x02000398, TEXT("/Game/Mattekar/Rendition/WorldArt/CragstoneStructures/Guardian/SM_large.SM_large")},
		{0x02000397, TEXT("/Game/Mattekar/Rendition/WorldArt/CragstoneStructures/Guardian/SM_small.SM_small")},
		{0x0200039C, TEXT("/Game/Mattekar/Rendition/WorldArt/CragstoneStructures/Guardian/SM_pillar.SM_pillar")}};
	const TArray<FSoftObjectPath> Paths = AcCragstoneStructures::AssetPaths(AcCragstoneStructures::EFamily::Guardian);
	TestEqual(TEXT("Each setup preloads its own figure"), Paths.Num(), static_cast<int32>(UE_ARRAY_COUNT(Guardians)));
	for (FGuardian& Guardian : Guardians)
	{
		Guardian.Mesh = LoadObject<UStaticMesh>(nullptr, Guardian.Path);
		if (!TestNotNull(TEXT("Saved guardian"), Guardian.Mesh)) { return false; }
		TestTrue(TEXT("Guardian is preloaded"), Paths.Contains(FSoftObjectPath(Guardian.Mesh)));
		const FStaticMeshRenderData* Render = Guardian.Mesh->GetRenderData();
		if (!TestNotNull(TEXT("Guardian render data"), Render)) { return false; }
		if (!TestEqual(TEXT("Four authored LODs"), Render->LODResources.Num(), 4)) { return false; }
		TestTrue(TEXT("Near guardian stays under ten thousand triangles"), Render->LODResources[0].GetNumTriangles() < 10000);
		for (int32 Level = 0; Level < 4; ++Level)
		{
			TestEqual(TEXT("One section at every distance"), Render->LODResources[Level].Sections.Num(), 1);
			if (Level > 0)
			{
				TestTrue(TEXT("Each LOD reduces"), Render->LODResources[Level].GetNumTriangles() <
					Render->LODResources[Level - 1].GetNumTriangles());
			}
		}
		const UMaterialInterface* Finish = Guardian.Mesh->GetMaterial(0);
		if (!TestNotNull(TEXT("Saved stone finish"), Finish)) { return false; }
		TestTrue(TEXT("Opaque one-sided stone"), Finish->GetBlendMode() == BLEND_Opaque && !Finish->IsTwoSided());
	}
	UWorld::InitializationValues Initialization;
	Initialization.AllowAudioPlayback(false).RequiresHitProxies(false).CreatePhysicsScene(false)
		.CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).SetTransactional(false).CreateFXSystem(false);
	UWorld* World = UWorld::CreateWorld(EWorldType::EditorPreview, false, NAME_None, nullptr,
		true, ERHIFeatureLevel::Num, &Initialization);
	if (!TestNotNull(TEXT("Isolated guardian world"), World)) { return false; }
	GEngine->CreateNewWorldContext(World->WorldType).SetCurrentWorld(World);
	ON_SCOPE_EXIT { GEngine->DestroyWorldContext(World); World->DestroyWorld(false); };
	for (const FGuardian& Guardian : Guardians)
	{
		const uint32 Identity = Guardian.Identity;
		UStaticMesh* ExpectedMesh = Guardian.Mesh;
		UMaterialInterface* Finish = ExpectedMesh->GetMaterial(0);
		AActor* Owner = World->SpawnActor<AActor>();
		UStaticMeshComponent* Source = NewObject<UStaticMeshComponent>(Owner);
		Owner->SetRootComponent(Source);
		Source->SetMobility(EComponentMobility::Movable);
		UStaticMesh* Native = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		Source->SetStaticMesh(Native);
		Source->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		Source->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
		Source->RegisterComponent();
		const FTransform NativePlacement(FRotator(0, 137, 0), FVector(3000000, -2300000, 3000), FVector(0.8, 1.1, 1.25));
		Owner->SetActorTransform(NativePlacement);
		SetSavedMeshSlot(*ExpectedMesh, 0, nullptr);
		const TArray<UStaticMeshComponent*> Incomplete = AcCragstoneStructures::Attach(*Source, Identity);
		SetSavedMeshSlot(*ExpectedMesh, 0, Finish);
		TestTrue(TEXT("Missing finish leaves native source retryable"), Incomplete.IsEmpty() && Source->IsVisible() &&
			!Source->ComponentHasTag(TEXT("CragstoneAuthoredBound")));
		const TArray<UStaticMeshComponent*> Pieces = AcCragstoneStructures::Attach(*Source, Identity);
		if (!TestEqual(TEXT("Guardian attaches after retry"), Pieces.Num(), 1)) { return false; }
		UAcHoltburgPresentationComponent* Presentation = Owner->FindComponentByClass<UAcHoltburgPresentationComponent>();
		if (!TestNotNull(TEXT("Shared presentation owner"), Presentation)) { return false; }
		Presentation->Present(true);
		TestTrue(TEXT("Remastered shows saved guardian"), !Source->IsVisible() && Pieces[0]->IsVisible());
		TestTrue(TEXT("Guardian stands exactly where its setup does"),
			Pieces[0]->GetRelativeTransform().Equals(FTransform::Identity) &&
			Pieces[0]->GetComponentTransform().Equals(NativePlacement));
		TestTrue(TEXT("Native placement is unchanged"), Source->GetComponentTransform().Equals(NativePlacement));
		TestTrue(TEXT("Each setup selects its exact saved mesh"), Pieces[0]->GetStaticMesh() == ExpectedMesh);
		TestEqual(TEXT("Automatic distance LODs"), Pieces[0]->ForcedLodModel, 0);
		TestTrue(TEXT("Native gameplay collision retained"), Source->GetStaticMesh() == Native &&
			Source->GetCollisionEnabled() == ECollisionEnabled::QueryOnly && Source->GetCollisionResponseToChannel(ECC_Pawn) == ECR_Block &&
			Pieces[0]->GetCollisionResponseToChannel(ECC_Pawn) == ECR_Ignore);
		TestTrue(TEXT("Idempotent attach"), AcCragstoneStructures::Attach(*Source, Identity).IsEmpty());
		Presentation->Present(false);
		TestTrue(TEXT("Classic restores native display"), Source->IsVisible() && !Pieces[0]->IsVisible());
	}
	return true;
}

#endif
