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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcFixtureFireTest,
	"Mattekar.Rendering.AuthoredProps.DungeonFixtureFire",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcFixtureFireTest::RunTest(const FString& Parameters)
{
	// #3668: the game's fire set on a retail dungeon fixture's top burns the kit's fire there.
	const FTransform Column(FRotator(0, 37, 0), FVector(1000, -2000, 300));
	FTransform Bed = FTransform::Identity;
	const FVector OnTop = Column.TransformPosition(FVector(0, 0, 575));
	TestTrue(TEXT("A fire a hand over a column's bowl burns on it"),
		UAcFireplaceFireComponent::FitFixtureFire(0x020003C7, Column, OnTop, Bed) == &AcFire::ColumnBowl());
	TestEqual(TEXT("Seated on the rim"), Bed.GetLocation().Z, Column.GetLocation().Z + 555., 1e-3);
	TestEqual(TEXT("Where the game set it across the top"), FVector::Dist2D(Bed.GetLocation(), OnTop), 0., 1e-3);
	TestEqual(TEXT("Turned with the column"), Bed.Rotator().Yaw, 37., 1e-3);
	TestNull(TEXT("A fire partway up the column is not on its top"),
		UAcFireplaceFireComponent::FitFixtureFire(0x020003C7, Column, Column.TransformPosition(FVector(0, 0, 274)), Bed));
	TestNull(TEXT("Nor one beside it"),
		UAcFireplaceFireComponent::FitFixtureFire(0x020003C7, Column, OnTop + FVector(120, 0, 0), Bed));
	const FTransform Pedestal(FVector(0, 0, 100));
	TestTrue(TEXT("A fire in a smoking pedestal's bowl burns in it"),
		UAcFireplaceFireComponent::FitFixtureFire(0x02000242, Pedestal, FVector(0, 0, 130), Bed) == &AcFire::PedestalBowl());
	// Its 4-placement twin on the same model holds the same fire (#4561).
	TestTrue(TEXT("So does the pedestal's twin setup"),
		UAcFireplaceFireComponent::FitFixtureFire(0x02000273, Pedestal, FVector(0, 0, 130), Bed) == &AcFire::PedestalBowl());
	TestNull(TEXT("Another setup holds no fire"),
		UAcFireplaceFireComponent::FitFixtureFire(0x02000243, Pedestal, FVector(0, 0, 130), Bed));
	TestNull(TEXT("And has no profile"), UAcFireplaceFireComponent::FixtureProfile(0x02000243));

	// While the kit's fire burns there, the fixture's own sprites (a pedestal's smoke) give way, and they
	// come back when it goes out or lets the fixture go.
	UWorld* World = UWorld::CreateWorld(EWorldType::EditorPreview, false);
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	for (const FSoftObjectPath& Path : UAcFireComponent::AssetPaths()) { Path.TryLoad(); }
	AActor* Fixture = World->SpawnActor<AActor>();
	UStaticMeshComponent* Stone = NewObject<UStaticMeshComponent>(Fixture);
	Fixture->SetRootComponent(Stone);
	Stone->RegisterComponent();
	UAcParticleComponent* Smoke = NewObject<UAcParticleComponent>(Fixture);
	Fixture->AddInstanceComponent(Smoke);
	Smoke->SetupAttachment(Stone);
	Smoke->RegisterComponent();
	UAcFireplaceFireComponent* Fire = FAcFireKitTestFixture::SpawnGameFire(*World, FVector(0, 0, 130));
	if (!TestNotNull(TEXT("The game's fire attaches"), Fire)) { return false; }
	// The emitter that burns the fixture's fire, as LoadPresentation leaves it.
	auto HostOn = [&](UAcFireplaceFireComponent& Emitter, bool bBurnsIt)
	{
		Emitter.Host = UAcFireplaceFireComponent::EHost::Fixture;
		Emitter.HostIdentity = 0x02000242;
		Emitter.Fireplace = Stone;
		if (bBurnsIt)
		{
			Emitter.StandIn = NewObject<UStaticMeshComponent>(Emitter.GetOwner());
			Emitter.StandIn->RegisterComponent();
		}
	};
	HostOn(*Fire, true);
	TestTrue(TEXT("The retail fixture is drawn"), Fire->IsHostDrawn(*Stone));
	Fire->ApplyPresentation(true, true);
	TestTrue(TEXT("Lit, the fire's sprite gives way"), Fire->GetOwner()->FindComponentByClass<UAcParticleComponent>()->bPresentationReplaced);
	TestTrue(TEXT("And the fixture's own"), Smoke->bPresentationReplaced);
	Fire->ApplyPresentation(true, false);
	TestFalse(TEXT("Out, the fixture's sprites come back"), Smoke->bPresentationReplaced);
	Fire->ApplyPresentation(true, true);
	// A second emitter on the same top shares that fire: letting go, it leaves the fixture's sprites to it.
	UAcFireplaceFireComponent* Sharer = FAcFireKitTestFixture::SpawnGameFire(*World, FVector(10, 0, 130));
	if (TestNotNull(TEXT("A second fire attaches"), Sharer))
	{
		HostOn(*Sharer, false);
		Sharer->SharedFire = Fire;
		Sharer->ReleaseHost();
		TestTrue(TEXT("A sharing emitter letting go leaves them replaced"), Smoke->bPresentationReplaced);
	}
	Fire->ReleaseHost();
	TestFalse(TEXT("The burning one letting go hands them back"), Smoke->bPresentationReplaced);

	// The meeting halls set retail's flat fire (0x020005AE) on their square pillars' tops instead. It takes the
	// kit's fire only there; in a fire ring its sprites are the ring's fire's to hide, so it leaves them alone.
	UAcFireplaceFireComponent* FlatFire = FAcFireKitTestFixture::SpawnGameFire(*World, FVector(500, 0, 528), AcBurning::FlatFire);
	if (!TestNotNull(TEXT("The flat fire attaches"), FlatFire)) { return false; }
	TestTrue(TEXT("Only for a fixture's top"), FlatFire->bFixtureOnly);
	UAcParticleComponent* FlatSprite = FlatFire->GetOwner()->FindComponentByClass<UAcParticleComponent>();
	// The flat fire's own cards, its program set on them as a placement's program is on its setup's mesh.
	UStaticMeshComponent* FlatCards = NewObject<UStaticMeshComponent>(FlatFire->GetOwner());
	FlatFire->GetOwner()->AddInstanceComponent(FlatCards);
	FlatCards->SetupAttachment(FlatFire->GetOwner()->GetRootComponent());
	FlatCards->RegisterComponent();
	FlatFire->Source->AttachToComponent(FlatCards, FAttachmentTransformRules::KeepRelativeTransform);
	// And its own light, at the flames' foot where retail put it.
	const FVector RetailLight(0, 0, 25.8);
	UPointLightComponent* FlatLight = NewObject<UPointLightComponent>(FlatFire->GetOwner());
	FlatFire->GetOwner()->AddInstanceComponent(FlatLight);
	FlatLight->SetupAttachment(FlatCards);
	FlatLight->SetMobility(EComponentMobility::Movable);
	FlatLight->RegisterComponent();
	FlatLight->SetRelativeLocation(RetailLight);
	FlatSprite->SetPresentationReplaced(true);
	FlatFire->TickComponent(.1f, LEVELTICK_All, nullptr);
	TestTrue(TEXT("Held by nothing, it leaves its sprites as a ring's fire left them"), FlatSprite->bPresentationReplaced);
	TestTrue(TEXT("And its cards"), FlatCards->IsVisible());
	AActor* Pillar = World->SpawnActor<AActor>();
	UStaticMeshComponent* PillarStone = NewObject<UStaticMeshComponent>(Pillar);
	Pillar->SetRootComponent(PillarStone);
	PillarStone->RegisterComponent();
	FlatFire->Host = UAcFireplaceFireComponent::EHost::Fixture;
	FlatFire->HostIdentity = 0x02000415;
	FlatFire->Fireplace = PillarStone;
	FlatFire->StandIn = NewObject<UStaticMeshComponent>(FlatFire->GetOwner());
	FlatFire->StandIn->RegisterComponent();
	FlatFire->StandIn->SetWorldLocation(FVector(500, 0, 542));
	// As a tick on the pillar leaves it (a tick there samples the player's camera, which a test world has none of).
	FlatFire->bFixturePresented = true;
	FlatFire->ApplyPresentation(true, true);
	TestTrue(TEXT("On the pillar's top its sprites give way to the kit's fire"), FlatSprite->bPresentationReplaced);
	TestTrue(TEXT("Its own light stays the fire's: it adds none"), FlatFire->HearthLights.IsEmpty());
	TestFalse(TEXT("Its cards, which stick through the pillar's top, give way"), FlatCards->IsVisible());
	TestTrue(TEXT("Its light stands in the flames, well over the top"),
		FlatLight->GetComponentLocation().Z > FlatFire->StandIn->GetComponentLocation().Z + 40.);
	FlatFire->ApplyPresentation(false, false);
	TestTrue(TEXT("Back to retail, the cards come back"), FlatCards->IsVisible());
	TestTrue(TEXT("And the light goes back where retail had it"), FlatLight->GetRelativeLocation().Equals(RetailLight, .01));
	FlatFire->ApplyPresentation(true, true);
	FlatFire->Fireplace.Reset();
	FlatFire->TickComponent(.1f, LEVELTICK_All, nullptr);
	TestFalse(TEXT("The pillar streaming out hands its sprites back"), FlatSprite->bPresentationReplaced);
	TestTrue(TEXT("And its cards"), FlatCards->IsVisible());
	TestTrue(TEXT("And its light"), FlatLight->GetRelativeLocation().Equals(RetailLight, .01));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcServerGameFireTest,
	"Mattekar.Rendering.AuthoredProps.ServerGameFire",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// The server's Flames HotSpot (#4660) is the game's fire as an object: on its mirror it finds the stone fire ring it
// burns in as a placed game fire does (the campfires of 0147 and 00F1), and its native rows give way while it burns.
bool FAcServerGameFireTest::RunTest(const FString& Parameters)
{
	AcObject Object{};
	Object.object_id = 0x7A000456;
	Object.weenie_class_id = 5148;
	Object.setup_id = 0x02000485;
	Object.cell_id = 0x01470141;
	TestTrue(TEXT("The Flames HotSpot is the game's fire"), UAcFireplaceFireComponent::IsServerFire(Object));
	Object.flags = AC_OBJ_IS_CREATURE;
	TestFalse(TEXT("A creature wearing its setup is not"), UAcFireplaceFireComponent::IsServerFire(Object));
	Object.flags = 0;
	Object.weenie_class_id = 5400;
	TestTrue(TEXT("So is Boiling Magma, the same fire scaled up over a lava floor"), UAcFireplaceFireComponent::IsServerFire(Object));
	Object.weenie_class_id = 3644;
	TestFalse(TEXT("But not another weenie on the setup"), UAcFireplaceFireComponent::IsServerFire(Object));
	Object.weenie_class_id = 5148;
	Object.setup_id = 0x020006F9;
	TestFalse(TEXT("Nor the HotSpot on a setup it is not"), UAcFireplaceFireComponent::IsServerFire(Object));
	Object.setup_id = 0x02000485;

	for (const FSoftObjectPath& Path : UAcFireComponent::AssetPaths())
	{
		if (!TestNotNull(*Path.ToString(), Path.TryLoad())) { return false; }
	}
	UWorld* World = UWorld::CreateWorld(EWorldType::EditorPreview, false);
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	const FVector Ring(0, 6000, 500);
	UAcAuthoredPropComponent* FireRing = FAcFireKitTestFixture::SpawnKit(*World, 0x02000354, Ring, FRotator(0, -20, 0));
	if (!TestNotNull(TEXT("The fire ring loads"), FireRing)) { return false; }
	AActor* Mirror = World->SpawnActor<AActor>();
	UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(Mirror);
	Mirror->SetRootComponent(Mesh);
	Mesh->SetMobility(EComponentMobility::Movable);
	Mesh->RegisterComponent();
	Mesh->SetWorldLocation(Ring + FVector(0, 0, 50));

	UAcFireplaceFireComponent::ReconcileMirror(*Mesh, Object, false, nullptr);
	TestNull(TEXT("A held or pending object keeps retail's"), Mirror->FindComponentByClass<UAcFireplaceFireComponent>());
	UAcFireplaceFireComponent::ReconcileMirror(*Mesh, Object, true, nullptr);
	UAcFireplaceFireComponent* Fire = Mirror->FindComponentByClass<UAcFireplaceFireComponent>();
	if (!TestNotNull(TEXT("A resting HotSpot takes the fire owner"), Fire)) { return false; }
	UAcFireplaceFireComponent::ReconcileMirror(*Mesh, Object, true, nullptr);
	TInlineComponentArray<UAcFireplaceFireComponent*> Owners(Mirror);
	TestEqual(TEXT("Repeated reconciles keep one owner"), Owners.Num(), 1);
	TestEqual(TEXT("It stands in the object's cell"), Fire->GetFireCellId(), 0x01470141u);
	TestEqual(TEXT("And is the game's fire"), Fire->GetFireSetupId(), 0x02000485u);

	if (TestTrue(TEXT("The ring holds the server's fire as it holds a placed one"), Fire->LoadPresentation()) &&
		TestNotNull(TEXT("And burns the ring's fire"), Fire->StandIn.Get()))
	{
		TestEqual(TEXT("One fire on the ring's heap"), FAcFireKitTestFixture::FiresOn(*Fire->StandIn).Num(), 1);
		TestTrue(TEXT("In the ring's own frame"),
			Fire->StandIn->GetComponentTransform().Equals(FireRing->GetOwner()->GetRootComponent()->GetComponentTransform(), 1e-3));
		Fire->ApplyPresentation(true, true);
		TestTrue(TEXT("The kit's fire shows while retail's flame would"), Fire->StandIn->IsVisible());
		TestTrue(TEXT("And retail's native rows give way to it"), AcRetailFlame::IsPresented(*Mirror));
		Fire->ApplyPresentation(true, false);
		TestFalse(TEXT("It goes out with retail's"), Fire->StandIn->IsVisible());
		TestFalse(TEXT("And hands the rows back"), AcRetailFlame::IsPresented(*Mirror));
		Fire->ApplyPresentation(true, true);
	}
	// It may have been standing in a remastered hearth that stays behind when the server moves it.
	UAcFurnishedChamberHearthComponent* OldHearth = NewObject<UAcFurnishedChamberHearthComponent>(World->SpawnActor<AActor>());
	Fire->HoldingHearth = OldHearth;
	Object.cell_id = 0x01470148;
	UAcFireplaceFireComponent::ReconcileMirror(*Mesh, Object, true, nullptr);
	TestNull(TEXT("A fire the server moves to another cell lets its host go, to be fitted again"), Fire->StandIn.Get());
	TestFalse(TEXT("Including a hearth it stood in"), Fire->HoldingHearth.IsValid());
	TestFalse(TEXT("And hands its rows back meanwhile"), AcRetailFlame::IsPresented(*Mirror));
	Fire->ApplyPresentation(true, true);
	Object.flags = AC_OBJ_IS_CREATURE;
	UAcFireplaceFireComponent::ReconcileMirror(*Mesh, Object, true, nullptr);
	TestNull(TEXT("An object that turns out a creature loses the owner"), Mirror->FindComponentByClass<UAcFireplaceFireComponent>());
	TestFalse(TEXT("And claims no rows"), AcRetailFlame::IsPresented(*Mirror));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcServerBonfireTest,
	"Mattekar.Rendering.AuthoredProps.ServerBonfire",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// The Drudge Bonfire (#4777) is the burning A-frame as a server object, mirrored on a rig: it burns the A-frame's own fire
// on its mirror, as a placed A-frame burns on its program's parent, and claims its native rows while it does. The Keh Fire,
// the same standing A-frame as a creature weenie, burns it too; no other creature or player on the frame does.
bool FAcServerBonfireTest::RunTest(const FString& Parameters)
{
	AcObject Object{};
	Object.object_id = 0x80029331;
	Object.weenie_class_id = 35464;
	Object.setup_id = AcBurning::FrameSetup;
	Object.cell_id = 0x00EE018F;
	TestTrue(TEXT("The Drudge Bonfire is a server fire"), UAcFireplaceFireComponent::IsServerFire(Object));
	Object.flags = AC_OBJ_IS_CREATURE;
	TestFalse(TEXT("A creature with the bonfire's weenie is not"), UAcFireplaceFireComponent::IsServerFire(Object));
	Object.weenie_class_id = 36114;
	TestTrue(TEXT("The Keh Fire creature on its A-frame is"), UAcFireplaceFireComponent::IsServerFire(Object));
	Object.flags = AC_OBJ_IS_PLAYER | AC_OBJ_IS_CREATURE;
	TestFalse(TEXT("A player wearing the frame is not"), UAcFireplaceFireComponent::IsServerFire(Object));
	Object.flags = 0;
	TestFalse(TEXT("Nor the Keh Fire's weenie as no creature"), UAcFireplaceFireComponent::IsServerFire(Object));
	Object.flags = AC_OBJ_IS_CREATURE;
	Object.weenie_class_id = 5148;
	TestFalse(TEXT("Nor another creature on the A-frame"), UAcFireplaceFireComponent::IsServerFire(Object));
	Object.setup_id = AcBurning::OutdoorFire;
	TestFalse(TEXT("Nor a creature on the game's fire"), UAcFireplaceFireComponent::IsServerFire(Object));
	Object.setup_id = AcBurning::FrameSetup;
	Object.flags = 0;
	Object.weenie_class_id = 35464;
	Object.setup_id = AcBurning::OutdoorFire;
	TestFalse(TEXT("Nor the bonfire's weenie on the game's fire"), UAcFireplaceFireComponent::IsServerFire(Object));
	Object.setup_id = AcBurning::FrameSetup;

	for (const FSoftObjectPath& Path : UAcFireComponent::AssetPaths())
	{
		if (!TestNotNull(*Path.ToString(), Path.TryLoad())) { return false; }
	}
	UWorld* World = UWorld::CreateWorld(EWorldType::EditorPreview, false);
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	AActor* Mirror = World->SpawnActor<AActor>();
	USkeletalMeshComponent* Rig = NewObject<USkeletalMeshComponent>(Mirror);
	Mirror->SetRootComponent(Rig);
	Rig->SetMobility(EComponentMobility::Movable);
	Rig->RegisterComponent();
	const FVector Where(1600, -2000, -600);
	Rig->SetWorldLocationAndRotation(Where, FRotator(0, 15, 0));
	Rig->SetWorldScale3D(FVector(1.2));

	UAcFireplaceFireComponent::ReconcileMirror(*Rig, Object, true, nullptr);
	UAcFireplaceFireComponent* Fire = Mirror->FindComponentByClass<UAcFireplaceFireComponent>();
	if (!TestNotNull(TEXT("A resting bonfire on its rig takes the fire owner"), Fire)) { return false; }
	TestTrue(TEXT("It burns the A-frame's own fire"), Fire->bOwnFire);
	TestEqual(TEXT("Keyed by its own setup"), Fire->GetFireSetupId(), AcBurning::FrameSetup);
	if (TestTrue(TEXT("It burns on its mirror"), Fire->LoadPresentation()) &&
		TestNotNull(TEXT("And draws the A-frame's fire"), Fire->StandIn.Get()))
	{
		TestTrue(TEXT("A loose fire"), Fire->Host == UAcFireplaceFireComponent::EHost::Loose);
		TestTrue(TEXT("On the mirror's mesh"), Fire->Fireplace.Get() == Rig);
		TestTrue(TEXT("Where the A-frame stands"), Fire->StandIn->GetComponentLocation().Equals(Where, 1e-3));
		Fire->ApplyPresentation(true, true);
		TestTrue(TEXT("Retail's native rows give way while it burns"), AcRetailFlame::IsPresented(*Mirror));
		Fire->ApplyPresentation(true, false);
		TestFalse(TEXT("And come back when it goes out"), AcRetailFlame::IsPresented(*Mirror));
	}
	Object.flags = AC_OBJ_IS_CREATURE;
	UAcFireplaceFireComponent::ReconcileMirror(*Rig, Object, true, nullptr);
	TestNull(TEXT("A creature on the A-frame loses the owner"), Mirror->FindComponentByClass<UAcFireplaceFireComponent>());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcFloorHotSpotClusterTest,
	"Mattekar.Rendering.AuthoredProps.FloorHotSpotClusters",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// The HotSpots carpeting a dungeon floor (0095, #4660) burn a kit fire each but share a light per cluster: one fire
// within reach of a cluster's leader joins it, and only the leader carries the light, over the cluster's centre.
bool FAcFloorHotSpotClusterTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::EditorPreview, false);
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	auto PlaceFloorFire = [World](uint32 ObjectId, const FVector& Where)
	{
		AActor* Mirror = World->SpawnActor<AActor>();
		UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(Mirror);
		Mirror->SetRootComponent(Mesh);
		Mesh->RegisterComponent();
		Mesh->SetWorldLocation(Where);
		UAcFireplaceFireComponent* Fire = NewObject<UAcFireplaceFireComponent>(Mirror);
		Fire->ObjectId = ObjectId;
		Fire->MirrorMesh = Mesh;
		Mirror->AddInstanceComponent(Fire);
		Fire->RegisterComponent();
		Fire->StandIn = NewObject<UStaticMeshComponent>(Mirror);
		Fire->StandIn->SetupAttachment(Mesh);
		Fire->StandIn->RegisterComponent();
		Fire->StandIn->SetWorldLocation(Where);
		Fire->bFloorHotSpot = true;
		return Fire;
	};
	// Three flames a metre apart, and one across the room.
	UAcFireplaceFireComponent* First = PlaceFloorFire(0x70095051, FVector(0, 0, 0));
	UAcFireplaceFireComponent* Second = PlaceFloorFire(0x70095050, FVector(100, 0, 0));
	UAcFireplaceFireComponent* Third = PlaceFloorFire(0x70095052, FVector(200, 0, 0));
	UAcFireplaceFireComponent* Far = PlaceFloorFire(0x70095060, FVector(2000, 0, 0));
	UAcFireplaceFireComponent::ClusterFloorLights(*World);
	TestTrue(TEXT("The lowest object id leads its cluster"), Second->ClusterLeader.Get() == Second);
	TestTrue(TEXT("Flames within reach join it"), First->ClusterLeader.Get() == Second && Third->ClusterLeader.Get() == Second);
	TestEqual(TEXT("The cluster counts its flames"), Second->ClusterCount, 3);
	TestTrue(TEXT("Over their centre"), Second->ClusterCentre.Equals(FVector(100, 0, 0), .01));
	TestTrue(TEXT("A flame across the room leads its own"), Far->ClusterLeader.Get() == Far && Far->ClusterCount == 1);

	for (UAcFireplaceFireComponent* Fire : {First, Second, Third, Far}) { Fire->UpdateClusterLight(true); }
	TestEqual(TEXT("The leader carries the cluster's one light"), Second->HearthLights.Num(), 1);
	TestEqual(TEXT("Its followers carry none"), First->HearthLights.Num() + Third->HearthLights.Num(), 0);
	TestEqual(TEXT("A lone flame lights itself"), Far->HearthLights.Num(), 1);
	if (Second->HearthLights.Num() == 1 && Far->HearthLights.Num() == 1)
	{
		TestTrue(TEXT("A bigger cluster's light is brighter"),
			Second->HearthLights[0]->Intensity > Far->HearthLights[0]->Intensity);
		TestEqual(TEXT("Over the cluster's centre"), Second->HearthLights[0]->GetComponentLocation().X, 100., 1.);
	}
	// The leader goes out: another of its flames leads, and the old leader's light goes.
	Second->StandIn->SetVisibility(false);
	Second->UpdateClusterLight(false);
	TestEqual(TEXT("A leader gone out drops its light"), Second->HearthLights.Num(), 0);
	UAcFireplaceFireComponent::ClusterFloorLights(*World);
	TestTrue(TEXT("The next flame leads"), First->ClusterLeader.Get() == First && Third->ClusterLeader.Get() == First);
	TestEqual(TEXT("Over two flames now"), First->ClusterCount, 2);
	TestFalse(TEXT("The flame gone out is in no cluster"), Second->ClusterLeader.IsValid());
	return true;
}
#endif
