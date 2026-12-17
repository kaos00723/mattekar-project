#include "AcFireplaceFireComponent.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "AcAuthoredPropComponent.h"
#include "AcBridgeReaderTypes.h"
#include "AcFireComponent.h"
#include "AcFireKitTestFixture.h"
#include "AcFireLightLook.h"
#include "AcFireProfiles.h"
#include "AcFurnishedChamber.h"
#include "AcFurnishedChamberHearthComponent.h"
#include "AcHoltburgPresentationComponent.h"
#include "AcParticles.h"
#include "AcRetailFlame.h"
#include "AcStaticParticles.h"
#include "AcWorldStreamerHelpers.h"
#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcFireplaceFireTest,
	"Mattekar.Rendering.AuthoredProps.FireplaceFire",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcFireplaceFireTest::RunTest(const FString& Parameters)
{
	const UStaticMesh* Embers = LoadObject<UStaticMesh>(nullptr,
		TEXT("/Game/Mattekar/Rendition/Holtburg/Fixtures/Props/SM_fireplace_ember"));
	if (!TestNotNull(TEXT("Fireplace embers"), Embers)) { return false; }
	const FBox Bed = Embers->GetBoundingBox();
	UWorld* World = UWorld::CreateWorld(EWorldType::EditorPreview, false);
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	AActor* Building = World->SpawnActor<AActor>();
	UStaticMeshComponent* Source = NewObject<UStaticMeshComponent>(Building);
	Building->SetRootComponent(Source);
	Source->RegisterComponent();
	Source->SetWorldLocationAndRotation(FVector(1000, 2000, 300), FRotator(0, 90, 0));
	UAcAuthoredPropComponent* Fireplace = NewObject<UAcAuthoredPropComponent>(Building);
	Building->AddInstanceComponent(Fireplace);
	Fireplace->RegisterComponent();
	Fireplace->Source = Source;
	Fireplace->Identity = 0x01000A2F;
	// LoadParts only resolves what is already loaded; preparing loads every part it names.
	Fireplace->PrepareAssets();
	FlushAsyncLoading();
	TestTrue(TEXT("The fireplace's assets resolve"), Fireplace->PrepareAssets());
	TestTrue(TEXT("The fireplace loads"), Fireplace->LoadParts());
	auto OnTheBed = [&](const UAcFireComponent& Fire)
	{
		// Measured against the embers themselves, not the profile it was placed from.
		const FVector Local = Source->GetComponentTransform().InverseTransformPosition(Fire.GetComponentLocation());
		return Local.X > Bed.Min.X && Local.X < Bed.Max.X && Local.Y > Bed.Min.Y && Local.Y < Bed.Max.Y &&
			FMath::Abs(Local.Z - Bed.Max.Z) < 2.;
	};

	// Unlit by the game, the fireplace smoulders on its bed.
	TArray<UAcFireComponent*> HearthFire;
	if (TestNotNull(TEXT("The fireplace smoulders"), Fireplace->HearthFire.Get()))
	{
		HearthFire = FAcFireKitTestFixture::FiresOn(*Fireplace->HearthFire);
		if (TestEqual(TEXT("One smoulder"), HearthFire.Num(), 1))
		{
			TestTrue(TEXT("The smoulder lies on the bed"), OnTheBed(*HearthFire[0]));
		}
	}

	// The game's fire in its mouth finds it and burns the kit's fire on the same bed.
	AActor* Mouth = World->SpawnActor<AActor>();
	USceneComponent* MouthRoot = NewObject<USceneComponent>(Mouth);
	Mouth->SetRootComponent(MouthRoot);
	MouthRoot->RegisterComponent();
	MouthRoot->SetWorldLocation(Source->GetComponentTransform().TransformPosition(FVector(-75, 0, -95)));
	UAcStaticParticleComponent* Program = NewObject<UAcStaticParticleComponent>(Mouth);
	Mouth->AddInstanceComponent(Program);
	Program->SetupAttachment(MouthRoot);
	Program->RegisterComponent();
	UAcFireplaceFireComponent::Attach(*Program, 0x02000484);
	TestNull(TEXT("Another setup is untouched"), Mouth->FindComponentByClass<UAcFireplaceFireComponent>());
	UAcFireplaceFireComponent::Attach(*Program, 0x02000485);
	UAcFireplaceFireComponent* Fire = Mouth->FindComponentByClass<UAcFireplaceFireComponent>();
	if (!TestNotNull(TEXT("The fireplace's fire attaches"), Fire)) { return false; }
	TArray<UAcFireComponent*> Burning;
	if (TestTrue(TEXT("It finds its fireplace"), Fire->LoadPresentation()))
	{
		Burning = FAcFireKitTestFixture::FiresOn(*Fire->StandIn);
		if (TestEqual(TEXT("One fire"), Burning.Num(), 1))
		{
			TestTrue(TEXT("The fire burns on the bed"), OnTheBed(*Burning[0]));
		}
	}
	// A fire that has gone out shows no kit fire, hands its fading sprite back and lets the
	// fireplace smoulder.
	UAcParticleComponent* Sprite = NewObject<UAcParticleComponent>(Mouth);
	Mouth->AddInstanceComponent(Sprite);
	Sprite->SetupAttachment(Program);
	Sprite->RegisterComponent();
	Sprite->SetScheduleDark(true);
	Sprite->SetPresentationReplaced(true);
	Program->Emitters.Add(1).Component = Sprite;
	Fireplace->bApplied = true;
	Fireplace->Parts[0]->SetVisibility(true);
	UAcAuthoredPropComponent::SetFireplaceBurning(*Source, *Fire, true);
	Fire->UpdatePresentation(true);
	TestFalse(TEXT("A fire gone out shows no kit fire"), Fire->StandIn->IsVisible());
	TestFalse(TEXT("A fire gone out hands its sprite back"), Sprite->bPresentationReplaced);
	TestFalse(TEXT("A fire gone out lets the fireplace smoulder"), Fireplace->IsFireplaceBurning());
	UAcAuthoredPropComponent::SetFireplaceBurning(*Source, *Fire, true);
	TestTrue(TEXT("A burning fire sends the smoulder out"), Fireplace->IsFireplaceBurning());

	// Removing the fire hands the bed back to the smoulder and retires the fire.
	Fire->DestroyComponent();
	TestFalse(TEXT("The smoulder returns"), Fireplace->IsFireplaceBurning());
	for (const UAcFireComponent* Retired : Burning)
	{
		TestFalse(TEXT("Removing the fire retires it"), IsValid(Retired) && Retired->IsRegistered());
	}
	Fireplace->ClearParts();
	TestNull(TEXT("Clearing the parts drops the smoulder"), Fireplace->HearthFire.Get());

	// The swamp hearth burns a coal fire of its own on the same-shaped bed.
	const UStaticMesh* SwampEmbers = LoadObject<UStaticMesh>(nullptr,
		TEXT("/Game/Mattekar/Rendition/Holtburg/Fixtures/Props/SM_swamp_fireplace_ember"));
	if (!TestNotNull(TEXT("Swamp embers"), SwampEmbers)) { return false; }
	AActor* Dungeon = World->SpawnActor<AActor>();
	UStaticMeshComponent* SwampSource = NewObject<UStaticMeshComponent>(Dungeon);
	Dungeon->SetRootComponent(SwampSource);
	SwampSource->RegisterComponent();
	SwampSource->SetWorldLocation(FVector(-500, 300, 155));
	UAcAuthoredPropComponent* SwampHearth = NewObject<UAcAuthoredPropComponent>(Dungeon);
	Dungeon->AddInstanceComponent(SwampHearth);
	SwampHearth->RegisterComponent();
	SwampHearth->Source = SwampSource;
	SwampHearth->Identity = 0x02000344;
	SwampHearth->PrepareAssets();
	FlushAsyncLoading();
	TestTrue(TEXT("The swamp hearth's assets resolve"), SwampHearth->PrepareAssets());
	TestTrue(TEXT("The swamp hearth loads"), SwampHearth->LoadParts());
	if (TestNotNull(TEXT("The swamp hearth has its fire"), SwampHearth->HearthFire.Get()))
	{
		const TArray<UAcFireComponent*> Coals = FAcFireKitTestFixture::FiresOn(*SwampHearth->HearthFire);
		const FBox SwampBed = SwampEmbers->GetBoundingBox();
		const FVector Local = Coals.Num() == 1 ?
			SwampSource->GetComponentTransform().InverseTransformPosition(Coals[0]->GetComponentLocation()) : FVector::ZeroVector;
		TestTrue(TEXT("Its coal fire lies on its embers"), Coals.Num() == 1 &&
			Local.X > SwampBed.Min.X && Local.X < SwampBed.Max.X && Local.Y > SwampBed.Min.Y && Local.Y < SwampBed.Max.Y &&
			FMath::Abs(Local.Z - SwampBed.Max.Z) < 2.);
		SwampHearth->ClearParts();
		for (const UAcFireComponent* Retired : Coals)
		{
			TestFalse(TEXT("Clearing the swamp hearth retires its fire"), IsValid(Retired) && Retired->IsRegistered());
		}
	}
	for (const UAcFireComponent* Retired : HearthFire)
	{
		TestFalse(TEXT("Clearing the parts retires the smoulder"), IsValid(Retired) && Retired->IsRegistered());
	}

	// An oven's fire lays the coal bed in the oven cell's frame; its coals glow only while it burns.
	if (!TestNotNull(TEXT("The oven's coal bed"), LoadObject<UStaticMesh>(nullptr,
		TEXT("/Game/Mattekar/Rendition/WorldArt/DryreachCottage/SM_oven_coal_bed")))) { return false; }
	AActor* Cottage = World->SpawnActor<AActor>();
	UStaticMeshComponent* OvenShell = NewObject<UStaticMeshComponent>(Cottage);
	Cottage->SetRootComponent(OvenShell);
	OvenShell->RegisterComponent();
	OvenShell->SetWorldLocationAndRotation(FVector(-2000, 400, 900), FRotator(0, 198, 0));
	AActor* OvenMouth = World->SpawnActor<AActor>();
	USceneComponent* OvenRoot = NewObject<USceneComponent>(OvenMouth);
	OvenMouth->SetRootComponent(OvenRoot);
	OvenRoot->RegisterComponent();
	UAcStaticParticleComponent* OvenProgram = NewObject<UAcStaticParticleComponent>(OvenMouth);
	OvenMouth->AddInstanceComponent(OvenProgram);
	OvenProgram->SetupAttachment(OvenRoot);
	OvenProgram->RegisterComponent();
	UAcFireplaceFireComponent::Attach(*OvenProgram, 0x02000485);
	UAcFireplaceFireComponent* OvenFire = OvenMouth->FindComponentByClass<UAcFireplaceFireComponent>();
	if (!TestNotNull(TEXT("The oven's fire attaches"), OvenFire)) { return false; }
	OvenFire->Host = UAcFireplaceFireComponent::EHost::Oven;
	OvenFire->Fireplace = OvenShell;
	OvenFire->UpdateCoalBed(true, true);
	UStaticMeshComponent* CoalBed = OvenFire->CoalBed;
	if (!TestNotNull(TEXT("A shown oven lays its coal bed"), CoalBed)) { return false; }
	TestTrue(TEXT("The bed lies in the oven's frame"),
		CoalBed->GetComponentTransform().Equals(OvenShell->GetComponentTransform(), 0.01));
	auto Heat = [&]
	{
		return OvenFire->CoalHeat.Num() == 2 ? OvenFire->CoalHeat[1]->K2_GetScalarParameterValue(TEXT("HeatEnabled")) : -1.f;
	};
	TestEqual(TEXT("Its coals glow while the fire burns"), Heat(), 1.f);
	OvenFire->UpdateCoalBed(true, false);
	TestEqual(TEXT("They go cold when it goes out"), Heat(), 0.f);
	TestTrue(TEXT("A cold bed still shows"), CoalBed->IsVisible());
	OvenFire->UpdateCoalBed(false, false);
	TestFalse(TEXT("Classic art hides the bed"), CoalBed->IsVisible());

	// Retail's own fire pieces in the oven give way while the kit's fire burns, and get back only
	// what the fire hid.
	AActor* RetailFire = World->SpawnActor<AActor>();
	UStaticMeshComponent* RetailBed = NewObject<UStaticMeshComponent>(RetailFire);
	RetailFire->SetRootComponent(RetailBed);
	RetailBed->RegisterComponent();
	UPointLightComponent* RetailLight = NewObject<UPointLightComponent>(RetailFire);
	RetailFire->AddInstanceComponent(RetailLight);
	RetailLight->SetupAttachment(RetailBed);
	RetailLight->RegisterComponent();
	UStaticMeshComponent* Unshown = NewObject<UStaticMeshComponent>(RetailFire);
	RetailFire->AddInstanceComponent(Unshown);
	Unshown->SetupAttachment(RetailBed);
	Unshown->RegisterComponent();
	Unshown->SetVisibility(false);
	UAcParticleComponent* RetailSprite = NewObject<UAcParticleComponent>(RetailFire);
	RetailFire->AddInstanceComponent(RetailSprite);
	RetailSprite->SetupAttachment(RetailBed);
	RetailSprite->RegisterComponent();
	OvenFire->FireStandIns.Add(RetailFire);
	OvenFire->UpdateFireStandIns(true);
	TestFalse(TEXT("Its fire bed gives way"), RetailBed->IsVisible());
	TestFalse(TEXT("Its light gives way"), RetailLight->IsVisible());
	TestTrue(TEXT("Its sprites give way"), RetailSprite->bPresentationReplaced);
	OvenFire->UpdateFireStandIns(false);
	TestTrue(TEXT("A fire gone out hands its bed back"), RetailBed->IsVisible());
	TestTrue(TEXT("And its light"), RetailLight->IsVisible());
	TestFalse(TEXT("And its sprites"), RetailSprite->bPresentationReplaced);
	TestFalse(TEXT("What the fire never hid stays as it was"), Unshown->IsVisible());
	OvenFire->DestroyComponent();
	TestFalse(TEXT("Removing the fire takes its bed"), IsValid(CoalBed) && CoalBed->IsRegistered());

	// A kit may hold the game's fire as its own (#3657). A log stack lit at its origin burns the
	// kit's log fire there, turned with the stack, with a hearth light while it burns.
	auto PlaceKit = [&](uint32 Identity, const FVector& Where, const FRotator& Turn)
	{
		return FAcFireKitTestFixture::SpawnKit(*World, Identity, Where, Turn);
	};
	auto PlaceFire = [&](const FVector& Where) { return FAcFireKitTestFixture::SpawnGameFire(*World, Where); };
	auto SpriteOf = [](const UAcFireplaceFireComponent& Fire) { return Fire.Source->Emitters[1].Component.Get(); };
	auto ShowKit = [](UAcAuthoredPropComponent& Kit, bool bShown)
	{
		Kit.bApplied = bShown;
		Kit.Parts[0]->SetVisibility(bShown);
	};
	const FVector Stack(4000, -3000, 500);
	UAcAuthoredPropComponent* Logs = PlaceKit(0x0200010A, Stack, FRotator(0, 37, 0));
	if (!TestNotNull(TEXT("The log stack loads"), Logs)) { return false; }
	UAcFireplaceFireComponent* Beside = PlaceFire(Stack + FVector(150, 0, 0));
	if (TestNotNull(TEXT("A fire beside the stack attaches"), Beside))
	{
		TestFalse(TEXT("A stack 1.5 m away does not take a fire"), Beside->LoadPresentation());
	}
	UAcFireplaceFireComponent* LogFire = PlaceFire(Stack);
	if (!TestNotNull(TEXT("The stack's fire attaches"), LogFire)) { return false; }
	if (TestTrue(TEXT("The stack holds the fire at its origin"), LogFire->LoadPresentation()))
	{
		TestTrue(TEXT("As a kit host"), LogFire->Host == UAcFireplaceFireComponent::EHost::Kit);
		TestEqual(TEXT("One fire on the logs"), FAcFireKitTestFixture::FiresOn(*LogFire->StandIn).Num(), 1);
		TestTrue(TEXT("In the stack's own frame"),
			LogFire->StandIn->GetComponentTransform().Equals(Logs->Source->GetComponentTransform(), 1e-3));
		// Only a stack drawn Remastered takes the fire from its sprite.
		const UMeshComponent& Shown = *LogFire->Fireplace;
		ShowKit(*Logs, false);
		TestFalse(TEXT("A Classic stack keeps the retail sprite"), LogFire->IsHostDrawn(Shown));
		ShowKit(*Logs, true);
		TestTrue(TEXT("A Remastered stack is drawn"), LogFire->IsHostDrawn(Shown));
		// Lit, the kit's fire burns with its light and the sprite gives way; out, both hand back.
		LogFire->ApplyPresentation(true, true);
		TestTrue(TEXT("The log fire burns"), LogFire->StandIn->IsVisible());
		TestTrue(TEXT("The sprite gives way to it"), SpriteOf(*LogFire)->bPresentationReplaced);
		if (TestEqual(TEXT("A log fire carries its light"), LogFire->HearthLights.Num(), 1))
		{
			TestTrue(TEXT("Lit while it burns"), LogFire->HearthLights[0]->IsVisible());
		}
		LogFire->ApplyPresentation(true, false);
		TestFalse(TEXT("A fire gone out shows no log fire"), LogFire->StandIn->IsVisible());
		TestFalse(TEXT("And hands its sprite back"), SpriteOf(*LogFire)->bPresentationReplaced);
		TestFalse(TEXT("Its light goes out with it"), LogFire->HearthLights[0]->IsVisible());
	}

	// The stone brazier burns its own kit fire: the game's fire in its bowl stands no fire of its
	// own, and only gives its sprite way.
	const FVector Bowl(-4000, 3000, 500);
	UAcAuthoredPropComponent* Brazier = PlaceKit(0x02000285, Bowl, FRotator::ZeroRotator);
	if (TestNotNull(TEXT("The brazier loads"), Brazier))
	{
		UAcFireplaceFireComponent* BrazierFire = PlaceFire(Bowl + FVector(0, 0, 220));
		if (TestNotNull(TEXT("The brazier's fire attaches"), BrazierFire) &&
			TestTrue(TEXT("The brazier holds the fire in its bowl"), BrazierFire->LoadPresentation()))
		{
			TestNull(TEXT("It stands no fire of its own"), BrazierFire->StandIn.Get());
			TestTrue(TEXT("Yet it presents there"), BrazierFire->HasPresentation());
			ShowKit(*Brazier, true);
			TestTrue(TEXT("A Remastered brazier is drawn"), BrazierFire->IsHostDrawn(*BrazierFire->Fireplace));
			BrazierFire->ApplyPresentation(true, true);
			TestTrue(TEXT("Lit, its sprite gives way to the brazier's own fire"), SpriteOf(*BrazierFire)->bPresentationReplaced);
			TestTrue(TEXT("Without lights of its own"), BrazierFire->HearthLights.IsEmpty());
			BrazierFire->ApplyPresentation(true, false);
			TestFalse(TEXT("Out, the sprite comes back"), SpriteOf(*BrazierFire)->bPresentationReplaced);
		}
	}

	// The bare setup on the brazier's model (0x02000104, #3668) has no light: the game's fire in its
	// bowl is its fire. The kit burns one fire while that one is lit, and none once it goes out.
	const FVector BareBowl(-4000, 6000, 500);
	UAcAuthoredPropComponent* Bare = PlaceKit(0x02000104, BareBowl, FRotator(0, 45, 0));
	if (TestNotNull(TEXT("The bare brazier takes the stone brazier kit"), Bare))
	{
		UAcFireplaceFireComponent* BareFire = PlaceFire(BareBowl + FVector(0, 0, 227));
		if (TestNotNull(TEXT("The bare brazier's game fire attaches"), BareFire) &&
			TestTrue(TEXT("The bare brazier holds it"), BareFire->LoadPresentation()))
		{
			TestNull(TEXT("The game's fire stands no fire of its own there"), BareFire->StandIn.Get());
			ShowKit(*Bare, true);
			Bare->UpdateStoneBrazier(true, true);
			TestTrue(TEXT("Unlit by the game, the bare brazier burns nothing"),
				Bare->Fires.IsEmpty() || !Bare->Fires[0]->IsLit());
			BareFire->ApplyPresentation(true, true);
			Bare->UpdateStoneBrazier(true, true);
			TestTrue(TEXT("Lit, the game's sprite gives way"), SpriteOf(*BareFire)->bPresentationReplaced);
			TestEqual(TEXT("And the kit burns exactly one fire in the bowl"), Bare->Fires.Num(), 1);
			TestTrue(TEXT("Which burns"), Bare->Fires.Num() == 1 && Bare->Fires[0]->IsLit());
			BareFire->ApplyPresentation(true, false);
			Bare->UpdateStoneBrazier(true, true);
			TestFalse(TEXT("Out, the sprite comes back"), SpriteOf(*BareFire)->bPresentationReplaced);
			TestTrue(TEXT("And the kit's fire goes out with it"), Bare->Fires.Num() == 1 && !Bare->Fires[0]->IsLit());
			BareFire->ApplyPresentation(true, true);
			BareFire->DestroyComponent();
			Bare->UpdateStoneBrazier(true, true);
			TestTrue(TEXT("A game fire that goes away puts the kit's fire out"), Bare->Fires.Num() == 1 && !Bare->Fires[0]->IsLit());
		}
	}

	// The stone fire ring holds the game's fire over its centre, up to half a metre up, and burns
	// the kit's fire on its heap in the ring's own frame.
	const FVector Ring(0, 6000, 500);
	UAcAuthoredPropComponent* FireRing = PlaceKit(0x02000354, Ring, FRotator(0, -20, 0));
	if (TestNotNull(TEXT("The fire ring loads"), FireRing))
	{
		UAcFireplaceFireComponent* RingFire = PlaceFire(Ring + FVector(0, 0, 50));
		if (TestNotNull(TEXT("The ring's fire attaches"), RingFire) &&
			TestTrue(TEXT("The ring holds the fire over its centre"), RingFire->LoadPresentation()))
		{
			TestEqual(TEXT("One fire on the ring's heap"), FAcFireKitTestFixture::FiresOn(*RingFire->StandIn).Num(), 1);
			TestTrue(TEXT("In the ring's own frame"),
				RingFire->StandIn->GetComponentTransform().Equals(FireRing->Source->GetComponentTransform(), 1e-3));
			// The flat fire some rings hold (0x020005AE, the 0567 huts) gives way to the ring's kit
			// fire while it burns, as it does in an oven.
			AActor* FlatFire = World->SpawnActor<AActor>();
			UStaticMeshComponent* FlatBed = NewObject<UStaticMeshComponent>(FlatFire);
			FlatFire->SetRootComponent(FlatBed);
			FlatBed->RegisterComponent();
			UPointLightComponent* FlatLight = NewObject<UPointLightComponent>(FlatFire);
			FlatFire->AddInstanceComponent(FlatLight);
			FlatLight->SetupAttachment(FlatBed);
			FlatLight->RegisterComponent();
			RingFire->FireStandIns.Add(FlatFire);
			RingFire->ApplyPresentation(true, true);
			TestFalse(TEXT("The ring's flat retail fire gives way while the kit's fire burns"), FlatLight->IsVisible());
			RingFire->ApplyPresentation(true, false);
			TestTrue(TEXT("And comes back when it goes out"), FlatLight->IsVisible());
		}
		// The cooking tripod and pot that usually stand over it are the kit's too; they hold no fire.
		UAcAuthoredPropComponent* Tripod = PlaceKit(0x02000345, Ring, FRotator(0, -20, 0));
		if (TestNotNull(TEXT("The cooking tripod over the ring loads"), Tripod))
		{
			TestEqual(TEXT("Its poles and lashing, and what hangs: rope and sling, rings, lip, kettle and stew"), Tripod->Parts.Num(), 7);
			uint32 Identity = 0;
			UAcAuthoredPropComponent::FindFireHostNear(*RingFire->Source, Identity);
			TestEqual(TEXT("The ring, not the tripod, holds the fire"), Identity, 0x02000354u);
			// A kettle that streams in after the ring's fire burns is found on the next look: the
			// fire is let go, and built again under it.
			if (IsValid(RingFire->StandIn))
			{
				RingFire->RecheckUnderPot(2.5f);
				TestNull(TEXT("A kettle hung after the fire lit lets the ring's fire go"), RingFire->StandIn.Get());
				TestTrue(TEXT("And it burns again under the kettle"), RingFire->LoadPresentation() && RingFire->bUnderPot);
			}
			// Under its pot the ring's fire burns low, its flame volume under the pot's belly, and the
			// ring's own light, retail's a hand under the pot, sits down in the coals.
			RingFire->DestroyComponent();
			UPointLightComponent* RingLight = NewObject<UPointLightComponent>(FireRing->GetOwner());
			RingLight->SetupAttachment(FireRing->Source);
			RingLight->RegisterComponent();
			RingLight->SetWorldLocation(Ring + FVector(0, 0, 63));
			const FVector RetailLightPoint = RingLight->GetRelativeLocation();
			UAcFireplaceFireComponent* PotFire = PlaceFire(Ring + FVector(0, 0, 50));
			if (TestNotNull(TEXT("A fire under the pot attaches"), PotFire) &&
				TestTrue(TEXT("The ring holds it"), PotFire->LoadPresentation()))
			{
				// The flame volume is the fire's box: its top stays under the kettle's point, 70 cm up.
				const TArray<UAcFireComponent*> Fires = FAcFireKitTestFixture::FiresOn(*PotFire->StandIn);
				double Top = TNumericLimits<double>::Max();
				if (Fires.Num() == 1)
				{
					for (USceneComponent* Piece : Fires[0]->GetAttachChildren())
					{
						const UStaticMeshComponent* Mesh = Cast<UStaticMeshComponent>(Piece);
						if (Mesh && Mesh->GetStaticMesh() && Mesh->GetStaticMesh()->GetName() == TEXT("Cube"))
						{
							Top = Mesh->Bounds.GetBox().Max.Z - Ring.Z;
						}
					}
				}
				TestTrue(TEXT("Its flame volume stays under the kettle"), Top < 70.);
				TestEqual(TEXT("The ring's light glows from its coals"), RingLight->GetComponentLocation().Z - Ring.Z, 20., .1);
				PotFire->ReleaseHost();
				TestTrue(TEXT("And goes back to retail's point when the fire lets the ring go"),
					RingLight->GetRelativeLocation().Equals(RetailLightPoint, .1));
			}
		}
	}
	return true;
}

// A stone vat standing in a 0364 hearth's bed holds the hearth's lights in its stone (#4779): while the hearth holds its
// fire the vat casts no shadow, and it gets its shadow back when the fire lets the hearth go.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcHearthVatShadowTest,
	"Mattekar.Rendering.AuthoredProps.HearthVatShadow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcHearthVatShadowTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::EditorPreview, false);
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	auto PlaceKit = [&](uint32 Identity, const FVector& Where, const FRotator& Turn)
	{
		return FAcFireKitTestFixture::SpawnKit(*World, Identity, Where, Turn);
	};
	auto PlaceFire = [&](const FVector& Where) { return FAcFireKitTestFixture::SpawnGameFire(*World, Where); };
	const FVector Hearth(8000, -6000, 500);
	UAcAuthoredPropComponent* Vat = PlaceKit(0x0200043C, Hearth + FVector(10, -15, 0), FRotator(0, -95, 0));
	if (TestNotNull(TEXT("The stone vat loads"), Vat) && TestTrue(TEXT("With parts"), !Vat->Parts.IsEmpty()))
	{
		auto VatShadows = [&] { return Vat->Parts.ContainsByPredicate([](const UStaticMeshComponent* Part) { return Part->CastShadow; }); };
		TestTrue(TEXT("A vat casts its shadow"), VatShadows());
		auto HoldHearth = [&](const FVector& Bed)
		{
			UAcFireplaceFireComponent* Fire = PlaceFire(Bed);
			if (!Fire) { return Fire; }
			Fire->Host = UAcFireplaceFireComponent::EHost::Hearth;
			Fire->StandIn = NewObject<UStaticMeshComponent>(Fire->GetOwner());
			Fire->StandIn->RegisterComponent();
			Fire->StandIn->SetWorldLocation(Bed);
			return Fire;
		};
		UAcFireplaceFireComponent* Far = HoldHearth(Hearth + FVector(0, 300, 0));
		if (TestNotNull(TEXT("A hearth 3 m off holds its fire"), Far))
		{
			Far->RecheckHearthVat(2.5f);
			TestFalse(TEXT("A vat outside its bed is not the hearth's"), Far->HearthVat.IsValid());
			TestTrue(TEXT("And keeps its shadow"), VatShadows());
			Far->DestroyComponent();
		}
		UAcFireplaceFireComponent* VatHearth = HoldHearth(Hearth);
		if (TestNotNull(TEXT("The hearth holds its fire"), VatHearth))
		{
			VatHearth->RecheckHearthVat(2.5f);
			TestTrue(TEXT("It finds the vat in its bed"), VatHearth->HearthVat.Get() == Vat->Source.Get());
			TestFalse(TEXT("Which casts no shadow while the hearth holds its fire"), VatShadows());
			// Parts the vat draws again (a rendition swap) are kept shadowless on the next tick.
			Vat->Parts[0]->SetCastShadow(true);
			VatHearth->RecheckHearthVat(.1f);
			TestFalse(TEXT("A part drawn again loses its shadow too"), VatShadows());
			VatHearth->ReleaseHost();
			TestTrue(TEXT("Let go, the vat casts its shadow again"), VatShadows());
			TestFalse(TEXT("And the fire forgets it"), VatHearth->HearthVat.IsValid());
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcCookingStoveFireTest,
	"Mattekar.Rendering.AuthoredProps.CookingStoveFire",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcCookingStoveFireTest::RunTest(const FString& Parameters)
{
	// #3665: the cooking stove holds the game's fire in its pit beside the pot and burns the kit's
	// coal fire round it; retail's flat fire in the oven it stands in gives way while it burns.
	UWorld* World = UWorld::CreateWorld(EWorldType::EditorPreview, false);
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	for (const FSoftObjectPath& Path : UAcFireComponent::AssetPaths()) { Path.TryLoad(); }
	const FVector StovePit(0, 9000, 500);
	UAcAuthoredPropComponent* Stove = FAcFireKitTestFixture::SpawnKit(*World, 0x02000351, StovePit, FRotator(0, 115, 0));
	if (!TestNotNull(TEXT("The stove loads"), Stove)) { return false; }
	UAcFireplaceFireComponent* StoveFire = FAcFireKitTestFixture::SpawnGameFire(*World, StovePit + FVector(0, 26, 0));
	if (!TestNotNull(TEXT("The stove's fire attaches"), StoveFire) ||
		!TestTrue(TEXT("The stove holds the fire in its pit"), StoveFire->LoadPresentation()))
	{
		return false;
	}
	TestEqual(TEXT("One coal fire round the pot"), FAcFireKitTestFixture::FiresOn(*StoveFire->StandIn).Num(), 1);
	AActor* FlatFire = World->SpawnActor<AActor>();
	UStaticMeshComponent* FlatBed = NewObject<UStaticMeshComponent>(FlatFire);
	FlatFire->SetRootComponent(FlatBed);
	FlatBed->RegisterComponent();
	UPointLightComponent* FlatLight = NewObject<UPointLightComponent>(FlatFire);
	FlatFire->AddInstanceComponent(FlatLight);
	FlatLight->SetupAttachment(FlatBed);
	FlatLight->RegisterComponent();
	StoveFire->FireStandIns.Add(FlatFire);
	StoveFire->ApplyPresentation(true, true);
	TestFalse(TEXT("The oven's flat retail fire gives way while the stove's fire burns"), FlatLight->IsVisible());
	StoveFire->ApplyPresentation(true, false);
	TestTrue(TEXT("And comes back when it goes out"), FlatLight->IsVisible());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcHearthHeldFireTest,
	"Mattekar.Rendering.AuthoredProps.HearthHeldFire",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// The game's fire set in a remastered hearth (dungeon 0163's two hearths, #4088) gives way to the
// hearth's own kit fire while it burns, so one fire burns there; one beside the hearth is not its.
bool FAcHearthHeldFireTest::RunTest(const FString& Parameters)
{
	TArray<FSoftObjectPath> Paths = AcFurnishedChamber::HearthAssetPaths();
	Paths.Append(UAcFireComponent::AssetPaths());
	for (const FSoftObjectPath& Path : Paths)
	{
		if (!TestNotNull(*Path.ToString(), Path.TryLoad())) { return false; }
	}
	UWorld* World = UWorld::CreateWorld(EWorldType::EditorPreview, false);
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	// The fixture, with a mesh to give it bounds, and its own fire program.
	AActor* Fixture = World->SpawnActor<AActor>();
	UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(Fixture);
	Fixture->SetRootComponent(Mesh);
	Mesh->SetStaticMesh(Cast<UStaticMesh>(Paths[0].ResolveObject()));
	Mesh->RegisterComponent();
	Mesh->SetWorldLocationAndRotation(FVector(100, 200, 300), FRotator(0, 90, 0));
	UAcStaticParticleComponent* HearthProgram = NewObject<UAcStaticParticleComponent>(Fixture);
	Fixture->AddInstanceComponent(HearthProgram);
	HearthProgram->SetupAttachment(Mesh);
	HearthProgram->RegisterComponent();
	HearthProgram->bExamination = true;
	const FBox Bounds = Mesh->GetStaticMesh()->GetBoundingBox();
	const FVector InHearth = Mesh->GetComponentTransform().TransformPosition(Bounds.GetCenter());
	// A fire that streamed in first and found another host (here a stand-in on a loose fire's bed).
	UAcFireplaceFireComponent* Early = FAcFireKitTestFixture::SpawnGameFire(*World, InHearth);
	if (!TestNotNull(TEXT("The early fire attaches"), Early)) { return false; }
	Early->StandIn = NewObject<UStaticMeshComponent>(Early->GetOwner());
	Early->StandIn->RegisterComponent();
	Early->Fireplace = Mesh;
	Early->Host = UAcFireplaceFireComponent::EHost::Loose;
	const UStaticMeshComponent* EarlyStandIn = Early->StandIn;
	UAcFurnishedChamberHearthComponent::Attach(*HearthProgram, AcFurnishedChamber::HearthId);
	UAcFurnishedChamberHearthComponent* Hearth = Fixture->FindComponentByClass<UAcFurnishedChamberHearthComponent>();
	if (!TestNotNull(TEXT("The hearth attaches to its fixture"), Hearth) ||
		!TestTrue(TEXT("The hearth loads"), Hearth->LoadPresentation()))
	{
		return false;
	}
	// The hearth streaming in later takes that fire over: it lets its host go and gives way to the hearth.
	TestTrue(TEXT("A hearth streaming in later holds the early fire"), Early->HoldingHearth.Get() == Hearth);
	TestFalse(TEXT("The early fire's own stand-in is gone"), IsValid(EarlyStandIn) && EarlyStandIn->IsRegistered());
	TestFalse(TEXT("The early fire let its host go"), Early->Fireplace.IsValid());
	UAcFireplaceFireComponent* Fire = FAcFireKitTestFixture::SpawnGameFire(*World, InHearth);
	UAcFireplaceFireComponent* Beside = FAcFireKitTestFixture::SpawnGameFire(*World,
		Mesh->GetComponentTransform().TransformPosition(FVector(Bounds.Max.X + 150., Bounds.GetCenter().Y, Bounds.Min.Z)));
	if (!TestNotNull(TEXT("The fire attaches"), Fire) || !TestNotNull(TEXT("The other fire attaches"), Beside))
	{
		return false;
	}
	TestTrue(TEXT("The fire in the hearth finds it"), Fire->LoadPresentation());
	TestTrue(TEXT("It is held by the hearth"), Fire->HoldingHearth.Get() == Hearth);
	TestNull(TEXT("It burns no kit fire of its own"), Fire->StandIn.Get());
	TestNull(TEXT("A fire beside the hearth is not its"), UAcFurnishedChamberHearthComponent::FindHolding(*Beside->Source));
	UAcParticleComponent* Sprite = Fire->Source->Emitters.FindChecked(1).Component;

	// Remastered World Art and Effects: the hearth's kit fire burns, and the game's sprite gives way.
	Hearth->UpdatePresentation(true, true);
	TestTrue(TEXT("The hearth burns its kit fire"), Hearth->IsBurningKitFire());
	TestTrue(TEXT("The fire yields to the hearth"), Fire->YieldToHearth(true));
	TestTrue(TEXT("Its sprite gives way"), Sprite->bPresentationReplaced);
	// Classic effects in the remastered hearth keep the native flames: the sprite comes back too.
	Hearth->UpdatePresentation(true, false);
	TestFalse(TEXT("No kit fire under Classic effects"), Hearth->IsBurningKitFire());
	Fire->YieldToHearth(true);
	TestFalse(TEXT("The sprite shows with the native flames"), Sprite->bPresentationReplaced);
	// The fire's own presentation off (Classic): the sprite shows whatever the hearth does.
	Hearth->UpdatePresentation(true, true);
	Fire->YieldToHearth(false);
	TestFalse(TEXT("A disabled fire keeps its sprite"), Sprite->bPresentationReplaced);

	// The hearth going away hands the fire back to its own search.
	Fire->YieldToHearth(true);
	Hearth->DestroyComponent();
	TestFalse(TEXT("A removed hearth burns no kit fire"), Hearth->IsBurningKitFire());
	TestFalse(TEXT("Nothing holds the fire once the hearth is gone"), Fire->YieldToHearth(true));
	return true;
}
#endif
