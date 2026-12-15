#include "AcHoltburgDoorComponent.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "AcDrudgeDoorHeader.h"
#include "AcDungeonAmbientChannels.h"
#include "AcRuntimeSkeletalMesh.h"
#include "AcTownDecorationAssets.h"
#include "Animation/Skeleton.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Materials/Material.h"
#include "Misc/AutomationTest.h"

static USkeletalMesh* MakeDoorTestRig(UObject& Outer, int32 PartCount, FString& OutError)
{
	FAcRuntimeSkeletalMeshData Data;
	Data.Bones.Add({TEXT("Root"), INDEX_NONE, FTransform::Identity});
	for (int32 Part = 0; Part < PartCount; ++Part)
	{
		const FName Name(*FString::Printf(TEXT("Part%02d"), Part));
		Data.Bones.Add({Name, 0, FTransform::Identity});
	}
	for (int32 Corner = 0; Corner < 3; ++Corner)
	{
		FAcRuntimeSkinnedVertex& Vertex = Data.Vertices.AddDefaulted_GetRef();
		Vertex.Position = FVector3f(Corner == 1 ? 100.0f : 0.0f, 0.0f, Corner == 2 ? 100.0f : 0.0f);
		Vertex.BoneIndex = PartCount > 0 ? 1 : 0;
	}
	Data.Indices = {0u, 1u, 2u};
	USkeleton* Skeleton = NewObject<USkeleton>(&Outer, NAME_None, RF_Transient);
	TArray<UMaterialInterface*> Materials = {UMaterial::GetDefaultMaterial(MD_Surface)};
	return FAcRuntimeSkeletalMesh::BuildWithSkeleton(Data, {}, Materials, *Skeleton, OutError);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcHoltburgDoorTest,
	"Mattekar.Rendering.HoltburgDoor",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcHoltburgDoorTest::RunTest(const FString&)
{
	TestTrue(TEXT("Three-part oak door is supported"), UAcHoltburgDoorComponent::Supports(0x020019FF));
	TestTrue(TEXT("Single-part Aluvian right door is supported"), UAcHoltburgDoorComponent::Supports(0x0200027C));
	TestTrue(TEXT("Single-part Aluvian left door is supported"), UAcHoltburgDoorComponent::Supports(0x02000311));
	TestTrue(TEXT("Double oak door is supported"), UAcHoltburgDoorComponent::Supports(AcDrudgeDoorHeader::DoubleDoorSetup));
	TestFalse(TEXT("Unrelated setup is rejected"), UAcHoltburgDoorComponent::Supports(0x020019FE));

	const FString Root(TEXT("/Game/Mattekar/Rendition/WorldArt/OakDoors/"));
	for (const TCHAR* Name : {TEXT("SM_OakLeaf"), TEXT("SM_OakFrontPull"), TEXT("SM_OakBackPull")})
	{
		if (!TestNotNull(Name, AcTownDecorationAssets::ObjectPath(Root + Name).TryLoad()))
		{
			return false;
		}
	}

	UWorld* World = UWorld::CreateWorld(EWorldType::EditorPreview, false);
	if (!TestNotNull(TEXT("Preview world"), World))
	{
		return false;
	}

	// Verify both single-part Aluvian wooden doors attach all three oak pieces onto Part00,
	// seat SM_OakLeaf and both pulls at 0x020019FF's closed doorway pose, hide the retail leaf
	// on a 1-socket rig, and restore cleanly on teardown.
	struct FSingleHingedCase
	{
		uint32 SetupId = 0;
		double ClosedPartYawDeg = 0.0;
		double ExpectedLeafYCm = 0.0;
	};
	const FSingleHingedCase Cases[] = {
		{0x0200027C, -2.62, -13.0},
		{0x02000311, 2.62, 13.0},
	};
	for (const FSingleHingedCase& Case : Cases)
	{
		AActor* Actor = World->SpawnActor<AActor>();
		USkeletalMeshComponent* Source = NewObject<USkeletalMeshComponent>(Actor);
		Actor->AddInstanceComponent(Source);
		Actor->SetRootComponent(Source);
		FString RigError;
		USkeletalMesh* Rig = MakeDoorTestRig(*World, 1, RigError);
		if (!TestNotNull(*FString::Printf(TEXT("Single-part rig builds (%s)"), *RigError), Rig))
		{
			World->DestroyWorld(false);
			return false;
		}
		Source->SetSkeletalMesh(Rig);
		Source->RegisterComponent();

		UAcHoltburgDoorComponent::AttachIfSupported(*Actor, Case.SetupId);
		UAcHoltburgDoorComponent::AttachIfSupported(*Actor, Case.SetupId);
		TInlineComponentArray<UAcHoltburgDoorComponent*> Owners(Actor);
		if (!TestEqual(TEXT("Single-part door attaches once"), Owners.Num(), 1))
		{
			World->DestroyWorld(false);
			return false;
		}
		UAcHoltburgDoorComponent* Owner = Owners[0];
		Owner->RequestPieces();
		Owner->CreatePieces();
		if (!TestEqual(TEXT("Single-part door creates leaf and both pulls"), Owner->Pieces.Num(), 3))
		{
			World->DestroyWorld(false);
			return false;
		}
		for (UStaticMeshComponent* Piece : Owner->Pieces)
		{
			TestEqual(TEXT("All single-part pieces follow Part00"), Piece->GetAttachSocketName(), FName(TEXT("Part00")));
			TestTrue(TEXT("Piece uses prop ambient channel"),
				AcDungeonAmbientChannels::ReceiverFor(GetLightingChannelMaskForStruct(Piece->LightingChannels)) ==
				AcDungeonAmbientChannels::EReceiver::Prop);
		}
		const FTransform Part00Closed(FRotator(0.0, Case.ClosedPartYawDeg, 0.0), FVector(-95.0, 0.0, 124.5));
		const FTransform LeafClosed = Owner->Pieces[0]->GetRelativeTransform() * Part00Closed;
		TestTrue(TEXT("Leaf seats at closed doorway center"),
			LeafClosed.GetLocation().Equals(FVector(0.0, Case.ExpectedLeafYCm, 118.0), 1e-2));
		TestTrue(TEXT("Leaf sits square to the doorway when closed"),
			LeafClosed.GetRotation().Equals(FQuat::Identity, 1e-4));

		const FTransform FrontPullClosed = Owner->Pieces[1]->GetRelativeTransform() * Part00Closed;
		TestTrue(TEXT("Front pull seats on front staple bridge"),
			FrontPullClosed.GetLocation().Equals(FVector(70.0, Case.ExpectedLeafYCm + 13.14, 118.0), 1e-2));
		const FTransform BackPullClosed = Owner->Pieces[2]->GetRelativeTransform() * Part00Closed;
		TestTrue(TEXT("Back pull seats on back staple bridge"),
			BackPullClosed.GetLocation().Equals(FVector(70.0, Case.ExpectedLeafYCm - 11.58, 118.0), 1e-2));
		TestTrue(TEXT("Back pull faces the opposite leaf face"),
			BackPullClosed.GetRotation().Equals(FRotator(0.0, 180.0, 0.0).Quaternion(), 1e-4));

		TestTrue(TEXT("Single-part door hides retail leaf with only Part00"), Owner->HideLeafSections());
		TestFalse(TEXT("Retail slot 0 is hidden while remastered"), Source->IsMaterialSectionShown(0, 0));
		Owner->RestoreSections();
		TestTrue(TEXT("Classic restoration shows retail slot 0 again"), Source->IsMaterialSectionShown(0, 0));

		TestTrue(TEXT("Re-hiding works after restoration"), Owner->HideLeafSections());
		Owner->DestroyComponent();
		TestTrue(TEXT("Owner teardown restores retail slot 0"), Source->IsMaterialSectionShown(0, 0));
		TInlineComponentArray<UStaticMeshComponent*> Remaining(Actor);
		TestTrue(TEXT("Owner teardown destroys created door pieces"), Remaining.IsEmpty());
	}

	// Verify the three-part oak door still requires Part01 and Part02 sockets.
	AActor* ThreePartActor = World->SpawnActor<AActor>();
	USkeletalMeshComponent* OneSocketSource = NewObject<USkeletalMeshComponent>(ThreePartActor);
	ThreePartActor->AddInstanceComponent(OneSocketSource);
	ThreePartActor->SetRootComponent(OneSocketSource);
	FString ThreePartRigError;
	USkeletalMesh* OneSocketRig = MakeDoorTestRig(*World, 1, ThreePartRigError);
	if (TestNotNull(*FString::Printf(TEXT("One-socket rig builds (%s)"), *ThreePartRigError), OneSocketRig))
	{
		OneSocketSource->SetSkeletalMesh(OneSocketRig);
		OneSocketSource->RegisterComponent();
		UAcHoltburgDoorComponent::AttachIfSupported(*ThreePartActor, 0x020019FF);
		UAcHoltburgDoorComponent* ThreePartOwner = ThreePartActor->FindComponentByClass<UAcHoltburgDoorComponent>();
		if (TestNotNull(TEXT("Three-part door attaches"), ThreePartOwner))
		{
			TestFalse(TEXT("Three-part door does not hide retail leaf when Part01/Part02 are absent"),
				ThreePartOwner->HideLeafSections());
		}
	}

	World->DestroyWorld(false);
	return !HasAnyErrors();
}
#endif
