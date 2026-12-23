#include "AcPalisadeComponent.h"

#include "AcBridgeLog.h"
#include "AcHoltburgPresentationComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Actor.h"
#include "Util/AcMeshCollision.h"

// The straight bay, its two corners, the gate and the free-standing wall.
static constexpr uint32 PalisadeWalls[] = {0x010021D4, 0x010021D6, 0x010021D7, 0x010021D9, 0x01002EF6};
static constexpr uint32 PalisadeGate = 0x010021D9;

static FSoftObjectPath PalisadeModel(const TCHAR* Folder, const TCHAR* Part, uint32 ModelId)
{
	const FString Name = FString::Printf(TEXT("%s-%08x"), Part, ModelId);
	return FSoftObjectPath(FString::Printf(
		TEXT("/Game/Mattekar/Rendition/WorldArt/%s/%s/StaticMeshes/%s.%s"), Folder, *Name, *Name, *Name));
}

UAcPalisadeComponent::UAcPalisadeComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickInterval = 0.1f;
}

bool UAcPalisadeComponent::IsPalisade(uint32 ModelId)
{
	return MakeArrayView(PalisadeWalls).Contains(ModelId);
}

void UAcPalisadeComponent::Attach(UMeshComponent& Source, uint32 ModelId)
{
	AActor* Owner = Source.GetOwner();
	if (!Owner || !IsPalisade(ModelId))
	{
		return;
	}
	UAcPalisadeComponent* Pending = NewObject<UAcPalisadeComponent>(Owner);
	Pending->Wall = &Source;
	Pending->PartPaths = {PalisadeModel(TEXT("LogPalisades"), TEXT("palisade"), ModelId),
		PalisadeModel(TEXT("StretchedHides"), TEXT("hide"), ModelId)};
	if (ModelId == PalisadeGate)
	{
		// Its carved posts and mask board wear their own painting.
		Pending->PartPaths.Add(PalisadeModel(TEXT("LogPalisades"), TEXT("gate"), ModelId));
	}
	Pending->Load.Request(Pending->PartPaths);
	Owner->AddInstanceComponent(Pending);
	Pending->RegisterComponent();
}

bool UAcPalisadeComponent::Raise()
{
	TArray<UStaticMesh*, TInlineAllocator<3>> Parts;
	for (const FSoftObjectPath& Path : PartPaths)
	{
		UStaticMesh* Part = Cast<UStaticMesh>(Path.ResolveObject());
		if (!Part)
		{
			return false;
		}
		Parts.Add(Part);
	}
	for (UStaticMesh* Part : Parts)
	{
		UStaticMeshComponent* Raised = UAcHoltburgPresentationComponent::AddMesh(
			*Wall, *Wall, Part, EAcPresentationLighting::RetainSource);
		if (Raised && Part != Parts[0])
		{
			// The logs behind the rest already stop the camera.
			AcUtil::OptOutOfCameraCollision(*Raised);
		}
	}
	// The original wall keeps its collision.
	UAcHoltburgPresentationComponent::ReplaceSource(*Wall, nullptr, EAcPresentationLighting::RetainSource);
	return true;
}

void UAcPalisadeComponent::TickComponent(float DeltaTime, ELevelTick TickType,
	FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (!Load.IsComplete())
	{
		return;
	}
	if (IsValid(Wall) && !Raise())
	{
		UE_LOG(LogAcBridge, Warning, TEXT("Missing a part of %s, keeping the original wall"), *PartPaths[0].ToString());
	}
	DestroyComponent();
}

void UAcPalisadeComponent::OnComponentDestroyed(bool bDestroyingHierarchy)
{
	Load.Reset();
	Super::OnComponentDestroyed(bDestroyingHierarchy);
}
