#include "AcPalisadeComponent.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "AcHoltburgPresentationComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcPalisadeTest,
	"Mattekar.Rendering.Palisade.ReplacesItsWall",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

static UStaticMeshComponent* SpawnPalisadeWall(UWorld& World)
{
	AActor* Actor = World.SpawnActor<AActor>();
	UStaticMeshComponent* Wall = NewObject<UStaticMeshComponent>(Actor);
	Actor->SetRootComponent(Wall);
	Wall->SetStaticMesh(NewObject<UStaticMesh>(Wall));
	Wall->RegisterComponent();
	return Wall;
}

bool FAcPalisadeTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::EditorPreview, false);
	for (const uint32 ModelId : {0x010021D4u, 0x010021D6u, 0x010021D7u, 0x010021D9u, 0x01002EF6u})
	{
		UStaticMeshComponent* Wall = SpawnPalisadeWall(*World);
		UAcPalisadeComponent::Attach(*Wall, ModelId);
		UAcPalisadeComponent* Pending = Wall->GetOwner()->FindComponentByClass<UAcPalisadeComponent>();
		if (!TestNotNull(TEXT("a palisade wall waits for its kit"), Pending) ||
			!TestFalse(TEXT("every part loads"),
				Pending->PartPaths.ContainsByPredicate([](const FSoftObjectPath& Path) { return !Path.TryLoad(); })) ||
			!TestTrue(TEXT("the kit goes up"), Pending->Raise()))
		{
			continue;
		}
		const int32 Parts = Pending->PartPaths.Num();
		UAcHoltburgPresentationComponent* Owner = Wall->GetOwner()->FindComponentByClass<UAcHoltburgPresentationComponent>();
		Owner->Present(true);
		TestFalse(TEXT("the original wall is not drawn under the kit"), Wall->IsVisible());
		int32 Drawn = 0;
		for (UStaticMeshComponent* Part : TInlineComponentArray<UStaticMeshComponent*>(Wall->GetOwner()))
		{
			Drawn += Part != Wall && Part->IsVisible() ? 1 : 0;
		}
		TestEqual(TEXT("every part of the kit is drawn"), Drawn, Parts);
		Owner->Present(false);
		TestTrue(TEXT("Classic restores the original wall"), Wall->IsVisible());
	}

	UStaticMeshComponent* Unfitted = SpawnPalisadeWall(*World);
	UAcPalisadeComponent::Attach(*Unfitted, 0x010021D7);
	UAcPalisadeComponent* Pending = Unfitted->GetOwner()->FindComponentByClass<UAcPalisadeComponent>();
	Pending->PartPaths[0].Reset();
	TestTrue(TEXT("a wall without its timber is left alone"), !Pending->Raise() && Unfitted->IsVisible());

	UStaticMeshComponent* Other = SpawnPalisadeWall(*World);
	UAcPalisadeComponent::Attach(*Other, 0x010021D5);
	TestNull(TEXT("another building is not touched"), Other->GetOwner()->FindComponentByClass<UAcPalisadeComponent>());
	World->DestroyWorld(false);
	return !HasAnyErrors();
}
#endif
