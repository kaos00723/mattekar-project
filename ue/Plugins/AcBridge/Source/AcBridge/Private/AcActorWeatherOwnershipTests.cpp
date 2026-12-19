// One actor's surface weather reaches no other actor (#7384): a shared cached material left on an actor's mesh
// becomes a copy of its own before the actor's snow history is written, and the shared one is never written.

#include "AcAssetLibrary.h"
#include "AcBakedTerrainReader.h"
#include "AcCharacterPresentationDomain.h"
#include "AcObjectMirror.h"
#include "AcWorldStreamer.h"
#include "AcWorldStreamerState.h"
#include "Util/AcFrameMath.h"
#include "Util/AcSurfaceMath.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcActorWeatherOwnershipTest,
	"Mattekar.SurfaceResponse.ActorWeatherOwnership",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

static float OwnershipScalar(const UMaterialInterface* Material, const TCHAR* Name)
{
	float Value = -1.0f;
	if (Material)
	{
		Material->GetScalarParameterValue(FName(Name), Value);
	}
	return Value;
}

static UStaticMeshComponent* OwnershipPart(AActor& Actor, UMaterialInterface& Finish)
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

bool FAcActorWeatherOwnershipTest::RunTest(const FString&)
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
	Assets->SetSurfaceShaderTier(2);
	TStrongObjectPtr<UAcWorldStreamer> Streamer(NewObject<UAcWorldStreamer>());
	Streamer->Assets = Assets.Get();

	// The runtime content cache's instance, as two actors in the same armour wear it.
	UMaterialInstanceDynamic* Shared = UMaterialInstanceDynamic::Create(RuntimeOpaque, GetTransientPackage());
	Shared->SetScalarParameterValue(TEXT("DiffuseScale"), 0.5f);
	AStaticMeshActor* Snowy = World->SpawnActor<AStaticMeshActor>(FVector::ZeroVector, FRotator::ZeroRotator);
	AStaticMeshActor* Indoor = World->SpawnActor<AStaticMeshActor>(FVector::ZeroVector, FRotator::ZeroRotator);
	UStaticMeshComponent* SnowyPart = OwnershipPart(*Snowy, *Shared);
	UStaticMeshComponent* IndoorPart = OwnershipPart(*Indoor, *Shared);
	TestFalse(TEXT("a shared cached instance is no actor's to write"),
		UAcWorldStreamer::IsActorSurfaceWeatherMaterial(*Shared, *Snowy));

	Streamer->OwnSharedSurfaceWeatherMaterials(*SnowyPart, *Snowy);
	UMaterialInterface* Own = SnowyPart->GetMaterial(0);
	TestTrue(TEXT("the actor wears a copy of its own"), Own != Shared && Own && Own->GetOuter() == Snowy);
	TestTrue(TEXT("the copy is the actor's to write"), Own && UAcWorldStreamer::IsActorSurfaceWeatherMaterial(*Own, *Snowy));
	TestEqual(TEXT("the copy keeps the dress"), OwnershipScalar(Own, TEXT("DiffuseScale")), 0.5f);
	TestEqual(TEXT("the other actor still wears the shared one"), IndoorPart->GetMaterial(0),
		static_cast<UMaterialInterface*>(Shared));

	if (UMaterialInstanceDynamic* OwnDynamic = Cast<UMaterialInstanceDynamic>(Own))
	{
		OwnDynamic->SetScalarParameterValue(TEXT("SurfaceSnowHistory"), 0.9f);
	}
	TestEqual(TEXT("one actor's snow stays on it"), OwnershipScalar(Shared, TEXT("SurfaceSnowHistory")), 0.0f);

	Streamer->OwnSharedSurfaceWeatherMaterials(*SnowyPart, *Snowy);
	TestEqual(TEXT("a second pass keeps the actor's copy"), SnowyPart->GetMaterial(0), Own);

	// The copy wears the current surface shader tier, and follows a tier change as a wrapper does.
	UMaterialInstanceDynamic* OwnDynamic = Cast<UMaterialInstanceDynamic>(Own);
	TestEqual(TEXT("the copy is on the current tier's variant"),
		OwnDynamic ? OwnDynamic->Parent.Get() : nullptr, Assets->ResolveSurfaceShaderVariant(Shared));
	UMaterialInterface* HighParent = OwnDynamic ? OwnDynamic->Parent.Get() : nullptr;
	Assets->SetSurfaceShaderTier(3);
	Streamer->RefreshSurfaceWeatherMaterialsForTier(SnowyPart);
	UMaterialInstanceDynamic* Rebased = Cast<UMaterialInstanceDynamic>(SnowyPart->GetMaterial(0));
	TestTrue(TEXT("a tier change rebases the copy"), Rebased && Rebased->Parent.Get() != HighParent &&
		Rebased->Parent.Get() == Assets->ResolveSurfaceShaderVariant(Shared));
	TestTrue(TEXT("the rebased copy is still the actor's"), Rebased && Rebased->GetOuter() == Snowy);
	TestEqual(TEXT("the rebased copy keeps the actor's snow"), OwnershipScalar(Rebased, TEXT("SurfaceSnowHistory")), 0.9f);

	// A component's own instance is its owner's to drive.
	UMaterialInstanceDynamic* ComponentOwned = UMaterialInstanceDynamic::Create(RuntimeOpaque, IndoorPart);
	IndoorPart->SetMaterial(0, ComponentOwned);
	Streamer->OwnSharedSurfaceWeatherMaterials(*IndoorPart, *Indoor);
	TestEqual(TEXT("a component-owned instance stays"), IndoorPart->GetMaterial(0),
		static_cast<UMaterialInterface*>(ComponentOwned));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcActorSnowShelterTest,
	"Mattekar.SurfaceResponse.ActorSnowShelter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcActorSnowShelterTest::RunTest(const FString&)
{
	// Pure shelter decision and walk-in dusting decay (#8432).
	TestTrue(TEXT("interior EnvCell shelters even when sky sample is open"),
		AcSurfaceMath::IsDynamicActorSheltered(false, 0xCE950142u, 1.0f));
	TestFalse(TEXT("exterior cell under open sky is not sheltered"),
		AcSurfaceMath::IsDynamicActorSheltered(false, 0xCE950032u, 1.0f));
	TestTrue(TEXT("exterior cell under roof coverage is sheltered"),
		AcSurfaceMath::IsDynamicActorSheltered(false, 0xCE950032u, 0.2f));
	TestEqual(TEXT("indoor NPC starts clean despite snowy terrain outside"),
		AcSurfaceMath::InitialDynamicSnowDepth(false, 0xCE950142u, 1.0f, 1.0f, 0.22f), 0.0f);
	float Carried = AcSurfaceMath::InitialDynamicSnowDepth(false, 0xCE950032u, 1.0f, 1.0f, 0.22f);
	TestEqual(TEXT("outdoor character in snow starts with terrain cover"), Carried, AcSurfaceMath::DynamicSnowFullDepthM);
	const float After10s = AcSurfaceMath::AdvanceDynamicSnowDepth(Carried, 0.0f, true, false, 10.0f, 10.0f, 0.0f);
	TestTrue(TEXT("walk-in dusting fades steadily over tens of seconds"), After10s > 0.05f && After10s < Carried);
	const float After35s = AcSurfaceMath::AdvanceDynamicSnowDepth(After10s, 0.0f, true, false, 25.0f, 25.0f, 0.0f);
	TestEqual(TEXT("walk-in dusting clears completely indoors"), After35s, 0.0f);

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
	TStrongObjectPtr<UAcWorldStreamer> Streamer(NewObject<UAcWorldStreamer>());
	Streamer->Assets = Assets.Get();
	constexpr uint32 Word = 0xCE95u;
	FAcBakedTerrainReader::FAcCoverageEntry Coverage;
	Coverage.RoofBaseM = 19.5f;
	Coverage.RoofRangeM = 13.0f;
	Coverage.bHasHeight = true;
	Streamer->BakedTerrain->WorldCoverageV3.Add(Word, Coverage);
	Streamer->State().CoverageTextureCache.Add(Word, UTexture2D::CreateTransient(4, 4));
	Streamer->BakedTerrain->bCoverageWorldValid = true;

	TStrongObjectPtr<UAcObjectMirror> Mirror(NewObject<UAcObjectMirror>());
	TStrongObjectPtr<UAcCharacterPresentationDomain> Domain(NewObject<UAcCharacterPresentationDomain>());
	Domain->Mirror = Mirror.Get();

	const float BlockCm = AcUtil::AcLandblockMeters * AcUtil::AcToUe;
	const FVector BlockPos(0xCE * BlockCm + 15500.0f, -(0x95 * BlockCm + 2900.0f), 2000.0f);
	UMaterialInstanceDynamic* Shared = UMaterialInstanceDynamic::Create(RuntimeOpaque, GetTransientPackage());

	// 1. Indoor NPC in an interior EnvCell: starts dry and snow-free on wrap (never Mode 1).
	constexpr uint32 IndoorNpcId = 0x7CE9501Fu;
	AStaticMeshActor* IndoorNpc = World->SpawnActor<AStaticMeshActor>(BlockPos, FRotator::ZeroRotator);
	UStaticMeshComponent* IndoorMesh = OwnershipPart(*IndoorNpc, *Shared);
	Mirror->Actors.Add(IndoorNpcId, IndoorNpc);
	FAcActorMirrorState& IndoorState = Domain->PresentationStates.Add(IndoorNpcId);
	IndoorState.bInInteriorCell = true;

	// 2. Outdoor actor in a snowstorm.
	constexpr uint32 OutdoorPlayerId = 0x50000159u;
	AStaticMeshActor* OutdoorPlayer = World->SpawnActor<AStaticMeshActor>(BlockPos, FRotator::ZeroRotator);
	UStaticMeshComponent* OutdoorMesh = OwnershipPart(*OutdoorPlayer, *Shared);
	Mirror->Actors.Add(OutdoorPlayerId, OutdoorPlayer);
	FAcActorMirrorState& OutdoorState = Domain->PresentationStates.Add(OutdoorPlayerId);
	OutdoorState.bInInteriorCell = false;

	Domain->RefreshSurfaceWeatherMaterials(*Streamer);
	TestEqual(TEXT("indoor NPC starts with snow mode 0, not global SnowCover fallback"),
		OwnershipScalar(IndoorMesh->GetMaterial(0), TEXT("SurfaceSnowHistoryMode")), 0.0f);
	TestEqual(TEXT("indoor NPC starts dry"),
		OwnershipScalar(IndoorMesh->GetMaterial(0), TEXT("SurfaceResponseStrength")), 0.0f);
	TestEqual(TEXT("indoor NPC carries landblock coverage height"),
		OwnershipScalar(IndoorMesh->GetMaterial(0), TEXT("CoverageHasHeight")), 1.0f);

	// Recomposition wipes overrides and resets AppliedSurfaceWeatherBlock; the next wrap restores shelter.
	IndoorMesh->EmptyOverrideMaterials();
	IndoorMesh->SetMaterial(0, Shared);
	IndoorState.AppliedSurfaceWeatherBlock.Reset();
	Domain->RefreshSurfaceWeatherMaterials(*Streamer);
	TestTrue(TEXT("rewrapped indoor NPC no longer wears the shared unwrapped material"),
		IndoorMesh->GetMaterial(0) != Shared);
	TestEqual(TEXT("rewrapped indoor NPC stays snow mode 0"),
		OwnershipScalar(IndoorMesh->GetMaterial(0), TEXT("SurfaceSnowHistoryMode")), 0.0f);
	TestEqual(TEXT("rewrapped indoor NPC stays dry"),
		OwnershipScalar(IndoorMesh->GetMaterial(0), TEXT("SurfaceResponseStrength")), 0.0f);

	// Outdoor actor accumulates storm snow and keeps full outdoor response and coverage height.
	TestTrue(TEXT("outdoor snow history publish succeeds"),
		Domain->SetDynamicSurfaceSnowHistory(OutdoorPlayerId, 0.8f, 2, false, true));
	TestEqual(TEXT("outdoor actor wears its snow history"),
		OwnershipScalar(OutdoorMesh->GetMaterial(0), TEXT("SurfaceSnowHistory")), 0.8f);
	TestEqual(TEXT("outdoor actor uses history mode 2"),
		OwnershipScalar(OutdoorMesh->GetMaterial(0), TEXT("SurfaceSnowHistoryMode")), 2.0f);
	TestTrue(TEXT("outdoor actor keeps outdoor wetness response"),
		OwnershipScalar(OutdoorMesh->GetMaterial(0), TEXT("SurfaceResponseStrength")) > 0.5f);
	TestEqual(TEXT("outdoor actor keeps landblock coverage height"),
		OwnershipScalar(OutdoorMesh->GetMaterial(0), TEXT("CoverageHasHeight")), 1.0f);

	// Walking indoors from the storm keeps the carried dusting visible while fading, with zero wetness.
	TestTrue(TEXT("walk-in carried dusting publish succeeds"),
		Domain->SetDynamicSurfaceSnowHistory(OutdoorPlayerId, 0.45f, 2, true, true));
	TestEqual(TEXT("walk-in actor is dry indoors"),
		OwnershipScalar(OutdoorMesh->GetMaterial(0), TEXT("SurfaceResponseStrength")), 0.0f);
	TestEqual(TEXT("walk-in actor keeps fading dusting in mode 2"),
		OwnershipScalar(OutdoorMesh->GetMaterial(0), TEXT("SurfaceSnowHistoryMode")), 2.0f);
	TestEqual(TEXT("walk-in actor shows remaining dusting"),
		OwnershipScalar(OutdoorMesh->GetMaterial(0), TEXT("SurfaceSnowHistory")), 0.45f);
	TestEqual(TEXT("walk-in actor suspends per-pixel roof cut while dusting melts"),
		OwnershipScalar(OutdoorMesh->GetMaterial(0), TEXT("CoverageHasHeight")), 0.0f);

	// Once faded out indoors, snow mode drops to 0 and landblock coverage height restores.
	TestTrue(TEXT("melted indoor publish succeeds"),
		Domain->SetDynamicSurfaceSnowHistory(OutdoorPlayerId, 0.0f, 2, true, true));
	TestEqual(TEXT("melted actor drops to snow mode 0"),
		OwnershipScalar(OutdoorMesh->GetMaterial(0), TEXT("SurfaceSnowHistoryMode")), 0.0f);
	TestEqual(TEXT("melted actor restores landblock coverage height"),
		OwnershipScalar(OutdoorMesh->GetMaterial(0), TEXT("CoverageHasHeight")), 1.0f);

	// Mirrored static object inside an interior EnvCell also stays dry and snow-free.
	constexpr uint32 IndoorStaticId = 0x8000AA64u;
	AStaticMeshActor* IndoorProp = World->SpawnActor<AStaticMeshActor>(BlockPos, FRotator::ZeroRotator);
	UStaticMeshComponent* PropRoot = IndoorProp->GetStaticMeshComponent();
	PropRoot->SetMobility(EComponentMobility::Movable);
	UStaticMesh* PropMesh = NewObject<UStaticMesh>(IndoorProp);
	PropMesh->GetStaticMaterials().Add(FStaticMaterial(Shared));
	PropRoot->SetStaticMesh(PropMesh);
	Mirror->Actors.Add(IndoorStaticId, IndoorProp);
	FAcCoherentPresentationFrameV1 Presentation;
	FAcAnimatedObjectPresentationFrameV1 Published{};
	Published.Object.object_id = IndoorStaticId;
	Published.Object.cell_id = (Word << 16) | 0x0142u;
	Presentation.Objects.Add(Published);
	Domain->TrackStaticSurfaceWeather(Presentation);
	Domain->RefreshSurfaceWeatherMaterials(*Streamer);
	TestEqual(TEXT("indoor static prop stays snow mode 0"),
		OwnershipScalar(PropRoot->GetMaterial(0), TEXT("SurfaceSnowHistoryMode")), 0.0f);
	TestEqual(TEXT("indoor static prop stays dry"),
		OwnershipScalar(PropRoot->GetMaterial(0), TEXT("SurfaceResponseStrength")), 0.0f);
	return true;
}
#endif
