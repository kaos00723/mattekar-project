// One actor's surface weather reaches no other actor (#7384): a shared cached material left on an actor's mesh
// becomes a copy of its own before the actor's snow history is written, and the shared one is never written.

#include "AcAssetLibrary.h"
#include "AcBakedTerrainReader.h"
#include "AcCharacterPresentationDomain.h"
#include "AcEffectsDomain.h"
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
#include "UObject/UObjectGlobals.h"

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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcTranslucentActorWeatherTest,
	"Mattekar.SurfaceResponse.TranslucentActorWeather",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// #9062: a steady-translucent actor wearing DissolveFront (e.g. a Diamond Golem) must receive
// snow-history and landblock-weather updates in place without resetting AppliedSurfaceWeatherBlock,
// overwriting the slot opaque, or wrapping a weather wrapper inside another wrapper.
bool FAcTranslucentActorWeatherTest::RunTest(const FString&)
{
	UMaterialInterface* RuntimeOpaque = LoadObject<UMaterialInterface>(nullptr,
		TEXT("/Game/Mattekar/RuntimeContent/M_RuntimeContentOpaque.M_RuntimeContentOpaque"));
	UMaterialInterface* DissolveFront = LoadObject<UMaterialInterface>(nullptr,
		TEXT("/Game/Mattekar/RuntimeContent/M_RuntimeContentSurfaceDissolveFront.M_RuntimeContentSurfaceDissolveFront"));
	if (!TestNotNull(TEXT("runtime content master"), RuntimeOpaque) ||
		!TestNotNull(TEXT("front-surface twin"), DissolveFront))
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
	TStrongObjectPtr<UAcEffectsDomain> Effects(NewObject<UAcEffectsDomain>());
	Effects->Assets = Assets.Get();
	TStrongObjectPtr<UAcWorldStreamer> Streamer(NewObject<UAcWorldStreamer>());
	Streamer->Assets = Assets.Get();
	Streamer->Effects = Effects.Get();
	constexpr uint32 BlockA = 0xCE95u;
	constexpr uint32 BlockB = 0xCE96u;
	FAcBakedTerrainReader::FAcCoverageEntry CoverageA;
	CoverageA.RoofBaseM = 19.5f;
	CoverageA.RoofRangeM = 13.0f;
	CoverageA.bHasHeight = true;
	FAcBakedTerrainReader::FAcCoverageEntry CoverageB;
	CoverageB.RoofBaseM = 42.0f;
	CoverageB.RoofRangeM = 10.0f;
	CoverageB.bHasHeight = true;
	Streamer->BakedTerrain->WorldCoverageV3.Add(BlockA, CoverageA);
	Streamer->BakedTerrain->WorldCoverageV3.Add(BlockB, CoverageB);
	Streamer->State().CoverageTextureCache.Add(BlockA, UTexture2D::CreateTransient(4, 4));
	Streamer->State().CoverageTextureCache.Add(BlockB, UTexture2D::CreateTransient(4, 4));
	Streamer->BakedTerrain->bCoverageWorldValid = true;

	TStrongObjectPtr<UAcObjectMirror> Mirror(NewObject<UAcObjectMirror>());
	TStrongObjectPtr<UAcCharacterPresentationDomain> Domain(NewObject<UAcCharacterPresentationDomain>());
	Domain->Mirror = Mirror.Get();
	Domain->Effects = Effects.Get();

	const float BlockCm = AcUtil::AcLandblockMeters * AcUtil::AcToUe;
	const FVector PosA(0xCE * BlockCm + 15500.0f, -(0x95 * BlockCm + 2900.0f), 2000.0f);
	const FVector PosB(0xCE * BlockCm + 15500.0f, -(0x96 * BlockCm + 2900.0f), 2000.0f);
	UMaterialInstanceDynamic* Shared = UMaterialInstanceDynamic::Create(RuntimeOpaque, GetTransientPackage());

	constexpr uint32 GolemId = 0x8001B503u;
	AStaticMeshActor* Golem = World->SpawnActor<AStaticMeshActor>(PosA, FRotator::ZeroRotator);
	UStaticMeshComponent* Mesh = OwnershipPart(*Golem, *Shared);
	Mirror->Actors.Add(GolemId, Golem);
	FAcActorMirrorState& State = Domain->PresentationStates.Add(GolemId);
	State.bInInteriorCell = false;

	// 1. Effects domain applies steady translucency (DissolveFront) BEFORE the first weather wrap,
	//    matching UAcBridgeSubsystem's domain order.
	Effects->TranslucencyHold.Add(GolemId, 0.3f);
	Effects->ApplyMeshDissolve(GolemId, Golem, 0.3f);
	UMaterialInterface* InitialFade = Mesh->GetMaterial(0);
	TestTrue(TEXT("translucent golem wears DissolveFront"),
		InitialFade && InitialFade->GetBaseMaterial() == DissolveFront->GetBaseMaterial());

	// 2. First weather wrap rebases the dissolve source in place without flashing the slot opaque.
	Domain->RefreshSurfaceWeatherMaterials(*Streamer);
	TestEqual(TEXT("first weather wrap keeps the live DissolveFront MID"), Mesh->GetMaterial(0), InitialFade);
	TestTrue(TEXT("AppliedSurfaceWeatherBlock is recorded"), State.AppliedSurfaceWeatherBlock.IsSet());
	TestEqual(TEXT("fade preserves AcDissolve across wrap"), OwnershipScalar(InitialFade, TEXT("AcDissolve")), 0.3f);
	TestEqual(TEXT("fade preserves ShadowDissolve across wrap"), OwnershipScalar(InitialFade, TEXT("ShadowDissolve")), 0.3f);
	TestEqual(TEXT("fade receives BlockA coverage roof base"), OwnershipScalar(InitialFade, TEXT("CoverageRoofBaseM")), 19.5f);
	UMaterialInterface* WrapperA = Effects->ResolveDissolveOriginal(InitialFade);
	TestTrue(TEXT("underlying dissolve source is now the streamer's weather wrapper"),
		WrapperA && UAcWorldStreamer::IsActorSurfaceWeatherMaterial(*WrapperA, *Golem));
	TestEqual(TEXT("weather wrapper keys off the true shared base"),
		Streamer->GetSurfaceWeatherSource(WrapperA), static_cast<UMaterialInterface*>(Shared));

	// 3. Repeated dynamic snow-history ticks succeed and never reset AppliedSurfaceWeatherBlock.
	TestTrue(TEXT("snow history update commits on DissolveFront actor"),
		Domain->SetDynamicSurfaceSnowHistory(GolemId, 0.65f, 2, false, true));
	TestTrue(TEXT("AppliedSurfaceWeatherBlock stays set after snow update"),
		State.AppliedSurfaceWeatherBlock.IsSet());
	TestEqual(TEXT("live DissolveFront MID receives snow history"),
		OwnershipScalar(InitialFade, TEXT("SurfaceSnowHistory")), 0.65f);
	TestEqual(TEXT("live DissolveFront MID receives snow mode 2"),
		OwnershipScalar(InitialFade, TEXT("SurfaceSnowHistoryMode")), 2.0f);
	TestEqual(TEXT("underlying weather wrapper also receives snow history"),
		OwnershipScalar(WrapperA, TEXT("SurfaceSnowHistory")), 0.65f);
	TestEqual(TEXT("slot still wears the exact same DissolveFront MID"), Mesh->GetMaterial(0), InitialFade);

	// 4. Crossing into BlockB updates coverage in place without flashing opaque or wrapping a wrapper.
	Golem->SetActorLocation(PosB);
	Domain->RefreshSurfaceWeatherMaterials(*Streamer);
	TestEqual(TEXT("landblock crossing keeps the live DissolveFront MID"), Mesh->GetMaterial(0), InitialFade);
	TestEqual(TEXT("fade receives BlockB coverage roof base"), OwnershipScalar(InitialFade, TEXT("CoverageRoofBaseM")), 42.0f);
	TestEqual(TEXT("fade keeps AcDissolve across landblock crossing"), OwnershipScalar(InitialFade, TEXT("AcDissolve")), 0.3f);
	TestEqual(TEXT("fade keeps snow history across landblock crossing"), OwnershipScalar(InitialFade, TEXT("SurfaceSnowHistory")), 0.65f);
	UMaterialInterface* WrapperB = Effects->ResolveDissolveOriginal(InitialFade);
	TestTrue(TEXT("new underlying wrapper differs for BlockB"), WrapperB && WrapperB != WrapperA);
	TestEqual(TEXT("BlockB wrapper keys off the true shared base, never wrapping WrapperA"),
		Streamer->GetSurfaceWeatherSource(WrapperB), static_cast<UMaterialInterface*>(Shared));

	// 5. Ending translucency restores the up-to-date BlockB weather wrapper.
	Effects->TranslucencyHold.Remove(GolemId);
	Effects->ApplyMeshDissolve(GolemId, Golem, 0.0f);
	TestEqual(TEXT("ending translucency restores BlockB weather wrapper"), Mesh->GetMaterial(0), WrapperB);
	TestEqual(TEXT("restored wrapper retains snow history"), OwnershipScalar(WrapperB, TEXT("SurfaceSnowHistory")), 0.65f);

	// 6. OwnSharedSurfaceWeatherMaterials fallback on a multi-slot dissolving actor (slot 0 shared,
	//    slot 1 null): the actor-owned copy rebased behind slot 0 must stay strongly referenced across
	//    GC, and rebuilding source roots must keep tracking the null-source dissolve MID on slot 1.
	constexpr uint32 FallbackId = 0x8001B504u;
	UMaterialInstanceDynamic* SharedFallback = UMaterialInstanceDynamic::Create(RuntimeOpaque, GetTransientPackage());
	SharedFallback->SetScalarParameterValue(TEXT("DiffuseScale"), 0.5f);
	AStaticMeshActor* FallbackGolem = World->SpawnActor<AStaticMeshActor>(PosA, FRotator::ZeroRotator);
	UStaticMesh* FallbackStaticMesh = NewObject<UStaticMesh>(FallbackGolem);
	FallbackStaticMesh->GetStaticMaterials().Add(FStaticMaterial(SharedFallback));
	FallbackStaticMesh->GetStaticMaterials().Add(FStaticMaterial(nullptr));
	UStaticMeshComponent* FallbackMesh = NewObject<UStaticMeshComponent>(FallbackGolem);
	FallbackGolem->AddInstanceComponent(FallbackMesh);
	FallbackMesh->SetupAttachment(FallbackGolem->GetRootComponent());
	FallbackMesh->SetStaticMesh(FallbackStaticMesh);
	FallbackMesh->RegisterComponent();
	Mirror->Actors.Add(FallbackId, FallbackGolem);
	FAcActorMirrorState& FallbackState = Domain->PresentationStates.Add(FallbackId);
	FallbackState.bInInteriorCell = false;

	Effects->TranslucencyHold.Add(FallbackId, 0.3f);
	Effects->ApplyMeshDissolve(FallbackId, FallbackGolem, 0.3f);
	UMaterialInterface* FallbackFade = FallbackMesh->GetMaterial(0);
	UMaterialInterface* NullSlotFade = FallbackMesh->GetMaterial(1);
	TestTrue(TEXT("fallback golem wears DissolveFront on slot 0"),
		FallbackFade && FallbackFade->GetBaseMaterial() == DissolveFront->GetBaseMaterial());
	TestTrue(TEXT("null original slot wears a tracked dissolve MID"),
		NullSlotFade && Effects->IsDissolveOverride(NullSlotFade));

	Streamer->OwnSharedSurfaceWeatherMaterials(*FallbackMesh, *FallbackGolem);
	TestEqual(TEXT("owning shared material keeps live DissolveFront MID"),
		FallbackMesh->GetMaterial(0), FallbackFade);
	TestTrue(TEXT("rebuilding source roots keeps tracking null-source dissolve MID"),
		Effects->IsDissolveOverride(NullSlotFade));
	TWeakObjectPtr<UMaterialInterface> WeakOwn = Effects->ResolveDissolveOriginal(FallbackFade);
	TestTrue(TEXT("rebased fallback source is actor-owned copy"),
		WeakOwn.IsValid() && WeakOwn.Get() != SharedFallback && WeakOwn->GetOuter() == FallbackGolem &&
		UAcWorldStreamer::IsActorSurfaceWeatherMaterial(*WeakOwn.Get(), *FallbackGolem));
	TestEqual(TEXT("rebased fallback fade keeps source parameters"),
		OwnershipScalar(FallbackFade, TEXT("DiffuseScale")), 0.5f);
	TestTrue(TEXT("snow history writes onto actor-owned rebased fallback"),
		Domain->SetDynamicSurfaceSnowHistory(FallbackId, 0.55f, 2, false, true));

	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	TestTrue(TEXT("rebased actor-owned source survives GC during active dissolve"), WeakOwn.IsValid());
	TestEqual(TEXT("ResolveDissolveOriginal still resolves actor-owned copy after GC"),
		Effects->ResolveDissolveOriginal(FallbackFade), WeakOwn.Get());
	TestEqual(TEXT("slot still wears live DissolveFront MID after GC"),
		FallbackMesh->GetMaterial(0), FallbackFade);
	TestTrue(TEXT("null-source dissolve MID stays tracked after GC"),
		Effects->IsDissolveOverride(NullSlotFade));

	Effects->TranslucencyHold.Remove(FallbackId);
	Effects->ApplyMeshDissolve(FallbackId, FallbackGolem, 0.0f);
	TestEqual(TEXT("ending dissolve after GC restores actor-owned copy rather than nullptr"),
		FallbackMesh->GetMaterial(0), WeakOwn.Get());
	TestNull(TEXT("ending dissolve restores null original slot instead of leaving fade MID bound"),
		FallbackMesh->GetMaterial(1));
	TestFalse(TEXT("null-source dissolve MID is forgotten after restore"),
		Effects->IsDissolveOverride(NullSlotFade));
	TestEqual(TEXT("restored actor-owned copy retains snow history"),
		OwnershipScalar(FallbackMesh->GetMaterial(0), TEXT("SurfaceSnowHistory")), 0.55f);
	TestFalse(TEXT("ending dissolve releases strong source root"),
		Effects->DissolveSourceRoots.Contains(WeakOwn.Get()));

	// Once the mesh no longer wears the restored copy, nothing keeps it pinned across GC.
	FallbackMesh->EmptyOverrideMaterials();
	FallbackMesh->SetMaterial(0, SharedFallback);
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	TestFalse(TEXT("released actor-owned copy is collected once unbound"), WeakOwn.IsValid());
	return true;
}
#endif
