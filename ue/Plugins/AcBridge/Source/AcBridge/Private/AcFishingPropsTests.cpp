#include "AcAuthoredPropPolicy.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "AcAuthoredPropComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcFishingPropsTest,
	"Mattekar.Rendering.AuthoredProps.Fishing", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcFishingPropsTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("Room glow is outside the prop replacement set"),
		AcAuthoredProp::Role(0x020005B2) == AcAuthoredProp::ERole::None);
	UWorld* World = UWorld::CreateWorld(EWorldType::EditorPreview, false);
	if (!TestNotNull(TEXT("Preview world"), World)) { return false; }
	for (const uint32 Identity : {0x01002E29u, 0x01002DE6u, 0x02000602u, 0x02000603u, 0x02000CB0u})
	{
		AActor* Actor = World->SpawnActor<AActor>();
		UStaticMeshComponent* Source = NewObject<UStaticMeshComponent>(Actor);
		Actor->SetRootComponent(Source);
		UStaticMesh* Original = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		Source->SetStaticMesh(Original);
		Source->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		Source->SetWorldTransform(FTransform(FRotator(12, 37, 0), FVector(4000, -18000, 600), FVector(.7, 1.2, .9)));
		Source->RegisterComponent();
		UAcAuthoredPropComponent::Attach(*Source, Identity);
		UAcAuthoredPropComponent::Attach(*Source, Identity);
		TestEqual(TEXT("Repeated attach uses one owner"), TInlineComponentArray<UAcAuthoredPropComponent*>(Actor).Num(), 1);
		UAcAuthoredPropComponent* Owner = Actor->FindComponentByClass<UAcAuthoredPropComponent>();
		if (TestNotNull(TEXT("Identity replacement owner"), Owner))
		{
			Owner->PrepareAssets();
			FlushAsyncLoading();
			TestTrue(TEXT("Saved fishing prop prepared"), Owner->PrepareAssets() && Owner->LoadParts());
			TestEqual(TEXT("Complete finish set"), Owner->Parts.Num(), Identity == 0x02000602u ? 2 : 1);
			for (UStaticMeshComponent* Part : Owner->Parts)
			{
				if (Identity == 0x02000602u)
				{
					TestTrue(TEXT("Jar parts share the jar's own turn"), Part->GetRelativeTransform().Equals(Owner->PartMount()));
					TestTrue(TEXT("Jar turns about its own axis only"), Part->GetRelativeLocation().IsNearlyZero() &&
						Part->GetRelativeScale3D().Equals(FVector::OneVector) &&
						Part->GetRelativeTransform().GetUnitAxis(EAxis::Z).Equals(FVector::UpVector));
				}
				else
				{
					TestTrue(TEXT("Mounted prop retains rotation and scale"), Part->GetComponentTransform().Equals(Source->GetComponentTransform()));
				}
				TestEqual(TEXT("Three authored LODs"), Part->GetStaticMesh()->GetNumLODs(), 3);
				TestEqual(TEXT("Replacement adds no collision"), Part->GetCollisionEnabled(), ECollisionEnabled::NoCollision);
			}
			Owner->bApplied = true;
			Source->SetVisibility(false);
			Owner->Restore();
			TestTrue(TEXT("Classic restores original visibility"), Source->IsVisible());
			TestTrue(TEXT("Source geometry retained"), Source->GetStaticMesh() == Original);
			TestEqual(TEXT("Source collision retained"), Source->GetCollisionEnabled(), ECollisionEnabled::QueryOnly);
			const TArray<TObjectPtr<UStaticMeshComponent>> Parts = Owner->Parts;
			Owner->DestroyComponent();
			for (UStaticMeshComponent* Part : Parts) { TestFalse(TEXT("Unload retires fishing prop"), Part->IsRegistered()); }
		}
		Actor->Destroy();
	}
	// A row of jars batched into one instanced source: each instance is turned by its own place.
	{
		AActor* Actor = World->SpawnActor<AActor>();
		auto* Row = NewObject<UInstancedStaticMeshComponent>(Actor);
		Actor->SetRootComponent(Row);
		Row->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
		Row->SetWorldLocation(FVector(4000, -18000, 600));
		Row->RegisterComponent();
		for (int32 Place = 0; Place < 3; ++Place) { Row->AddInstance(FTransform(FVector(45. * Place, 0., 0.))); }
		UAcAuthoredPropComponent::Attach(*Row, 0x02000602u);
		UAcAuthoredPropComponent* Owner = Actor->FindComponentByClass<UAcAuthoredPropComponent>();
		if (TestNotNull(TEXT("Jar row owner"), Owner))
		{
			Owner->PrepareAssets();
			FlushAsyncLoading();
			TestTrue(TEXT("Jar row prepared"), Owner->PrepareAssets() && Owner->LoadParts());
			TestEqual(TEXT("Jar row finish set"), Owner->Parts.Num(), 2);
			TArray<FTransform> First;
			for (UStaticMeshComponent* Part : Owner->Parts)
			{
				const auto* Jars = Cast<UInstancedStaticMeshComponent>(Part);
				if (!TestNotNull(TEXT("Instanced jar part"), Jars) ||
					!TestEqual(TEXT("Every jar in the row is replaced"), Jars->GetInstanceCount(), 3)) { continue; }
				TArray<FTransform> Placed;
				Placed.SetNum(3);
				for (int32 Place = 0; Place < 3; ++Place)
				{
					Jars->GetInstanceTransform(Place, Placed[Place], true);
					TestTrue(TEXT("Jar stands at its own place"),
						Placed[Place].GetLocation().Equals(Row->GetComponentLocation() + FVector(45. * Place, 0., 0.), .01));
				}
				TestFalse(TEXT("Neighbours in a row are turned differently"),
					Placed[0].GetRotation().Equals(Placed[1].GetRotation(), .01) ||
					Placed[1].GetRotation().Equals(Placed[2].GetRotation(), .01));
				if (First.IsEmpty()) { First = Placed; }
				TestTrue(TEXT("Glass and body turn together"), Placed[0].Equals(First[0]) && Placed[1].Equals(First[1]) &&
					Placed[2].Equals(First[2]));
			}
		}
		Actor->Destroy();
	}
	// A jar is turned by where it stands, and keeps that turn when it settles on its table or the origin moves (#9268).
	for (const uint32 Identity : {0x02000602u, 0x02000609u})
	{
		AActor* Actor = World->SpawnActor<AActor>();
		auto* Source = NewObject<UStaticMeshComponent>(Actor);
		Actor->SetRootComponent(Source);
		Source->SetMobility(EComponentMobility::Movable);
		Source->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
		const FVector Place(4489490.4, -653205.3, 343.);
		Source->SetWorldLocation(Place);
		Source->RegisterComponent();
		UAcAuthoredPropComponent::Attach(*Source, Identity);
		if (UAcAuthoredPropComponent* Owner = Actor->FindComponentByClass<UAcAuthoredPropComponent>();
			TestNotNull(TEXT("Jar owner"), Owner))
		{
			const FQuat Turn = Owner->PartMount().GetRotation();
			Source->SetWorldLocation(Place - FVector(0., 0., 1.3));
			TestTrue(TEXT("A settled jar keeps its turn"), Owner->PartMount().GetRotation().Equals(Turn));
			World->OriginLocation = FIntVector(4480000, -650000, 200);
			Source->SetWorldLocation(Place - FVector(World->OriginLocation));
			TestTrue(TEXT("A jar keeps its turn when the origin moves"), Owner->PartMount().GetRotation().Equals(Turn));
			World->OriginLocation = FIntVector::ZeroValue;
			Source->SetWorldLocation(Place + FVector(0., 31., 0.));
			TestFalse(TEXT("The next jar is turned differently"), Owner->PartMount().GetRotation().Equals(Turn, .01));
		}
		Actor->Destroy();
	}
	World->DestroyWorld(false);
	return !HasAnyErrors();
}
#endif
