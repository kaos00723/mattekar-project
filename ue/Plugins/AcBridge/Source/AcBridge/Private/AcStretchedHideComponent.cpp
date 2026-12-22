#include "AcStretchedHideComponent.h"

#include "AcBridgeLog.h"
#include "AcDungeonAmbientChannels.h"
#include "AcFittedSigns.h"
#include "AcHoltburgPresentationComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInterface.h"
#include "StaticMeshResources.h"
#include "Util/AcMeshCollision.h"

static const FName PaintedHideSlot(TEXT("surface_0x080005D5"));
static const FName StretchedHideTag(TEXT("StretchedHideBound"));

bool UAcStretchedHideComponent::IsHideSection(const UPrimitiveComponent& Source, int32 SectionIndex)
{
	if (!Source.ComponentHasTag(StretchedHideTag))
	{
		return false;
	}
	// The native assembly still shelters from weather and its poles still stop the camera.
	// Only the painted sheet has a camera-free replacement. The hit gives a section, not a slot.
	const UStaticMeshComponent* AssemblyMesh = Cast<UStaticMeshComponent>(&Source);
	const UStaticMesh* Mesh = AssemblyMesh ? AssemblyMesh->GetStaticMesh() : nullptr;
	const FStaticMeshRenderData* Data = Mesh ? Mesh->GetRenderData() : nullptr;
	if (!Data || !Data->LODResources.IsValidIndex(Mesh->LODForCollision))
	{
		return false;
	}
	const FStaticMeshLODResources& Lod = Data->LODResources[Mesh->LODForCollision];
	return Lod.Sections.IsValidIndex(SectionIndex) &&
		Lod.Sections[SectionIndex].MaterialIndex == AssemblyMesh->GetMaterialIndex(PaintedHideSlot);
}

UAcStretchedHideComponent::UAcStretchedHideComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickInterval = 0.1f;
}

void UAcStretchedHideComponent::Attach(UMeshComponent& Source, uint32 ModelId)
{
	switch (ModelId)
	{
	case 0x02000B65:
	case 0x02000B66:
	case 0x02000B67:
	case 0x02000B68:
	case 0x02000A50:
	case 0x02000A51:
	case 0x02001745:
	case 0x0100221E:
	case 0x01002235:
	case 0x01002237:
	case 0x0100260D:
		break;
	default:
		return;
	}

	AActor* Owner = Source.GetOwner();
	if (!Owner || Source.GetMaterialIndex(PaintedHideSlot) == INDEX_NONE)
	{
		return;
	}
	const FString Name = FString::Printf(TEXT("hide-%08x"), ModelId);
	UAcStretchedHideComponent* Pending = NewObject<UAcStretchedHideComponent>(Owner);
	Pending->Assembly = &Source;
	Pending->HidePath = FSoftObjectPath(FString::Printf(
		TEXT("/Game/Mattekar/Rendition/WorldArt/StretchedHides/%s/StaticMeshes/%s.%s"), *Name, *Name, *Name));
	Pending->Load.Request({Pending->HidePath, AcFittedSigns::Mask});
	Owner->AddInstanceComponent(Pending);
	Pending->RegisterComponent();
}

void UAcStretchedHideComponent::TickComponent(float DeltaTime, ELevelTick TickType,
	FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (!Load.IsComplete())
	{
		return;
	}

	const int32 Slot = IsValid(Assembly) ? Assembly->GetMaterialIndex(PaintedHideSlot) : INDEX_NONE;
	UStaticMesh* Hide = Cast<UStaticMesh>(HidePath.ResolveObject());
	UMaterialInterface* Mask = Cast<UMaterialInterface>(AcFittedSigns::Mask.ResolveObject());
	if (Slot != INDEX_NONE && Hide && Mask)
	{
		// The original assembly keeps its collision and unrelated surfaces. One presentation
		// owner switches the mask and hide together and copies weather data from the frame.
		if (UStaticMeshComponent* Visual = UAcHoltburgPresentationComponent::AddMesh(
			*Assembly, *Assembly, Hide, EAcPresentationLighting::RetainSource))
		{
			AcDungeonAmbientChannels::SelectProp(*Visual);
			AcUtil::OptOutOfCameraCollision(*Visual);
			UAcHoltburgPresentationComponent::AddSurface(*Assembly, Slot, Mask);
			// These slots are timber only within the assemblies selected by Attach.
			// The canopy paintings, guys and feather ornaments remain in place.
			static const FName SupportSlots[] = {
				TEXT("surface_0x08000568"), TEXT("surface_0x08000709"),
				TEXT("surface_0x08001411"), TEXT("surface_0x08001414")};
			for (const FName Support : SupportSlots)
			{
				const int32 Index = Assembly->GetMaterialIndex(Support);
				if (Index != INDEX_NONE)
				{
					UAcHoltburgPresentationComponent::AddSurface(*Assembly, Index, Mask);
				}
			}
			Assembly->ComponentTags.AddUnique(StretchedHideTag);
		}
	}
	else if (Slot != INDEX_NONE)
	{
		UE_LOG(LogAcBridge, Warning, TEXT("Missing hide or mask for %s, keeping the original hide"), *HidePath.ToString());
	}
	DestroyComponent();
}

void UAcStretchedHideComponent::OnComponentDestroyed(bool bDestroyingHierarchy)
{
	Load.Reset();
	Super::OnComponentDestroyed(bDestroyingHierarchy);
}
