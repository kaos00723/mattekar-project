#include "AcFireKitTestFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "AcAuthoredPropComponent.h"
#include "AcFireComponent.h"
#include "AcFireplaceFireComponent.h"
#include "AcParticles.h"
#include "AcStaticParticles.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "UObject/UObjectGlobals.h"

// The fires a kit stand-in burns: its UAcFireComponent children.
TArray<UAcFireComponent*> FAcFireKitTestFixture::FiresOn(const USceneComponent& StandIn)
{
	TArray<UAcFireComponent*> Fires;
	for (USceneComponent* Child : StandIn.GetAttachChildren())
	{
		if (UAcFireComponent* Fire = Cast<UAcFireComponent>(Child)) { Fires.Add(Fire); }
	}
	return Fires;
}

// An authored kit standing in for a placed setup, its parts loaded; null where they do not load.
UAcAuthoredPropComponent* FAcFireKitTestFixture::SpawnKit(UWorld& World, uint32 Identity, const FVector& Where,
	const FRotator& Turn)
{
	AActor* Kit = World.SpawnActor<AActor>();
	UStaticMeshComponent* KitSource = NewObject<UStaticMeshComponent>(Kit);
	Kit->SetRootComponent(KitSource);
	KitSource->RegisterComponent();
	KitSource->SetWorldLocationAndRotation(Where, Turn);
	UAcAuthoredPropComponent* Replacement = NewObject<UAcAuthoredPropComponent>(Kit);
	Kit->AddInstanceComponent(Replacement);
	Replacement->RegisterComponent();
	Replacement->Source = KitSource;
	Replacement->Identity = Identity;
	Replacement->PrepareAssets();
	FlushAsyncLoading();
	return Replacement->PrepareAssets() && Replacement->LoadParts() ? Replacement : nullptr;
}

// The game's fire (0x02000485, or another fire setup), with one retail sprite.
UAcFireplaceFireComponent* FAcFireKitTestFixture::SpawnGameFire(UWorld& World, const FVector& Where, uint32 Setup)
{
	AActor* Emitter = World.SpawnActor<AActor>();
	USceneComponent* Root = NewObject<USceneComponent>(Emitter);
	Emitter->SetRootComponent(Root);
	Root->RegisterComponent();
	Root->SetWorldLocation(Where);
	UAcStaticParticleComponent* KitProgram = NewObject<UAcStaticParticleComponent>(Emitter);
	Emitter->AddInstanceComponent(KitProgram);
	KitProgram->SetupAttachment(Root);
	KitProgram->RegisterComponent();
	UAcParticleComponent* KitSprite = NewObject<UAcParticleComponent>(Emitter);
	Emitter->AddInstanceComponent(KitSprite);
	KitSprite->SetupAttachment(KitProgram);
	KitSprite->RegisterComponent();
	KitProgram->Emitters.Add(1).Component = KitSprite;
	UAcFireplaceFireComponent::Attach(*KitProgram, Setup);
	return Emitter->FindComponentByClass<UAcFireplaceFireComponent>();
}

#endif
