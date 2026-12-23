// Issue #4568: a town owns about a thousand presentation owners, and most only reconcile state that
// changes on discrete events. An owner settles to a slow tick once nothing it reconciles has changed for
// a second, wakes on any change it finds or on a new mesh, and never settles while it animates a lantern.

#include "AcHoltburgPresentationComponent.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/IConsoleManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcPresentationSettleTest,
	"Mattekar.Rendering.Presentation.SettleAndSleep",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcPresentationSettleTest::RunTest(const FString&)
{
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (!TestNotNull(TEXT("Engine cube"), Cube)) { return false; }
	UWorld* World = UWorld::CreateWorld(EWorldType::EditorPreview, false);
	if (!TestNotNull(TEXT("Preview world"), World)) { return false; }
	AActor* Actor = World->SpawnActor<AActor>();
	auto* Source = NewObject<UStaticMeshComponent>(Actor);
	Actor->SetRootComponent(Source);
	Source->SetStaticMesh(Cube);
	Source->RegisterComponent();
	UAcHoltburgPresentationComponent::AddMesh(*Source, *Source, Cube, EAcPresentationLighting::RetainSource);
	UAcHoltburgPresentationComponent* Owner = Actor->FindComponentByClass<UAcHoltburgPresentationComponent>();
	if (!TestNotNull(TEXT("Presentation owner"), Owner)) { World->DestroyWorld(false); return false; }
	const auto Tick = [Owner](float Seconds) { Owner->TickComponent(Seconds, LEVELTICK_All, nullptr); };

	TestEqual(TEXT("A new mesh ticks every frame"), Owner->GetComponentTickInterval(), 0.0f);
	Tick(.1f);
	Tick(.5f);
	TestFalse(TEXT("Half a second of quiet is not settled"), Owner->bSettled);
	Tick(.6f);
	TestTrue(TEXT("A second of quiet settles"), Owner->bSettled);
	TestEqual(TEXT("A settled owner ticks every quarter second"), Owner->GetComponentTickInterval(), .25f);

	Source->SetVisibility(false);
	Tick(.25f);
	TestFalse(TEXT("A change it finds wakes it"), Owner->bSettled);
	TestEqual(TEXT("Awake, it ticks every frame"), Owner->GetComponentTickInterval(), 0.0f);
	Tick(.6f);
	Tick(.6f);
	TestTrue(TEXT("It settles again once quiet"), Owner->bSettled);

	UAcHoltburgPresentationComponent::AddMesh(*Source, *Source, Cube, EAcPresentationLighting::RetainSource);
	TestFalse(TEXT("A new mesh wakes it"), Owner->bSettled);
	TestEqual(TEXT("Woken by a new mesh, it ticks every frame"), Owner->GetComponentTickInterval(), 0.0f);

	// A lantern's glow follows its light every frame: an animating owner never settles.
	Owner->LanternLight = NewObject<UPointLightComponent>(Actor);
	for (int32 Step = 0; Step < 5; ++Step) { Tick(.6f); }
	TestFalse(TEXT("An owner with a lantern never settles"), Owner->bSettled);
	TestEqual(TEXT("An owner with a lantern ticks every frame"), Owner->GetComponentTickInterval(), 0.0f);

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcMaskedSourceShadowTest,
	"Mattekar.Rendering.Presentation.MaskedSourceShadow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// Issue #9386: a source whose every slot is masked away still cost a draw per section in every shadow map.
bool FAcMaskedSourceShadowTest::RunTest(const FString&)
{
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	UMaterialInterface* Mask = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Mattekar/Rendition/WorldArt/Sho/Smith/M_hidden.M_hidden"));
	UMaterialInterface* Drawn = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineMaterials/WorldGridMaterial.WorldGridMaterial"));
	if (!TestNotNull(TEXT("Engine cube"), Cube) || !TestNotNull(TEXT("Mask"), Mask) || !TestNotNull(TEXT("Drawn finish"), Drawn)) { return false; }
	IConsoleVariable* FieldShadows = IConsoleManager::Get().FindConsoleVariable(TEXT("r.DistanceFieldShadowing"));
	if (!TestNotNull(TEXT("Distance field shadow switch"), FieldShadows)) { return false; }
	const int32 SavedFieldShadows = FieldShadows->GetInt();
	const auto SetFieldShadows = [FieldShadows](int32 Value) { FieldShadows->SetWithCurrentPriority(Value); };
	ON_SCOPE_EXIT { SetFieldShadows(SavedFieldShadows); };
	SetFieldShadows(0);
	UWorld* World = UWorld::CreateWorld(EWorldType::EditorPreview, false);
	if (!TestNotNull(TEXT("Preview world"), World)) { return false; }
	const auto MakeOwner = [World, Cube](UMaterialInterface* Finish, EComponentMobility::Type Mobility = EComponentMobility::Static)
	{
		AActor* Actor = World->SpawnActor<AActor>();
		auto* Source = NewObject<UStaticMeshComponent>(Actor);
		Actor->SetRootComponent(Source);
		Source->SetStaticMesh(Cube);
		Source->SetMobility(Mobility);
		Source->RegisterComponent();
		UAcHoltburgPresentationComponent::AddSurface(*Source, 0, Finish);
		return Actor->FindComponentByClass<UAcHoltburgPresentationComponent>();
	};

	UAcHoltburgPresentationComponent* Masked = MakeOwner(Mask);
	Masked->Present(true);
	TestFalse(TEXT("A masked-away source casts no dynamic shadow"), Masked->Source->bCastDynamicShadow);
	TestTrue(TEXT("It keeps CastShadow for the owners that read it"), Masked->Source->CastShadow);
	TestTrue(TEXT("It stays in the main pass, and so in Lumen"), Masked->Source->bRenderInMainPass);
	Masked->Source->SetMaterial(0, Drawn);
	Masked->UpdateSourceShadow(true);
	TestFalse(TEXT("A slot that shows something else gives the shadow back"), Masked->bSourceShadowSuppressed);
	Masked->Present(true);
	TestTrue(TEXT("Its own mask suppresses it again"), Masked->bSourceShadowSuppressed);
	SetFieldShadows(1);
	TestTrue(TEXT("With distance field shadows on, which ignore the mask, it keeps its shadow"), Masked->Source->bCastDynamicShadow);
	SetFieldShadows(0);
	TestTrue(TEXT("Turning them off suppresses it again, without waiting for a tick"), Masked->bSourceShadowSuppressed);
	Masked->Present(false);
	TestTrue(TEXT("Classic gives the source its shadow back"), Masked->Source->bCastDynamicShadow);

	UAcHoltburgPresentationComponent* Movable = MakeOwner(Mask, EComponentMobility::Movable);
	Movable->Present(true);
	TestTrue(TEXT("A movable source, whose slots a fade can swap, keeps its shadow"), Movable->Source->bCastDynamicShadow);

	UAcHoltburgPresentationComponent* Restyled = MakeOwner(Drawn);
	Restyled->Present(true);
	TestTrue(TEXT("A restyled source that draws keeps its shadow"), Restyled->Source->bCastDynamicShadow);

	World->DestroyWorld(false);
	return true;
}

#endif
