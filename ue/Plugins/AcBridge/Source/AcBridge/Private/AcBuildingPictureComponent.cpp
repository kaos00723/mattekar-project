#include "AcBuildingPictureComponent.h"

#include "AcBridgeLog.h"
#include "AcBridgeSubsystem.h"
#include "AcEffectsDomain.h"
#include "AcHoltburgPresentationComponent.h"
#include "AcWallArtAmbient.h"
#include "AcWinterRoofSnow.h"
#include "AcWorldStreamer.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInterface.h"
#include "Util/AcMeshCollision.h"

/** One picture painted on a building. The painted quad is the wall itself, so it takes the wall's
 *  own finish from a neighbouring slot instead of being hidden, and the model hangs in front of it. */
struct FAcBuildingPicture
{
	uint32 ModelId;
	const TCHAR* PictureSlot;
	const TCHAR* WallSlot;
	const TCHAR* Model;
	FVector Location; // building-local centimetres
	FVector Scale;
	bool bShedsSnow = false; // winter's roof snow leaves the picture bare
};

static const FAcBuildingPicture BuildingPictures[] = {
	// The scarlet hanging, 190 by 180 cm on the building's +Y wall. Its fringe falls over the gap above the door.
	{0x010025E0, TEXT("surface_0x0800021F"), TEXT("surface_0x080008FD"),
		TEXT("/Game/Mattekar/Rendition/WorldArt/Coverings/scarlet-panel/StaticMeshes/scarlet-panel.scarlet-panel"),
		FVector(650.0, 452.0, 248.0), FVector(0.95, 1.0, 0.92)},
	// The smith's painted hammer on the sloping front, built in the building's own axes.
	{0x01002F25, TEXT("surface_0x0800036A"), TEXT("surface_0x080007B6"),
		TEXT("/Game/Mattekar/Rendition/WorldArt/SmithySigns/smithy-front-sign/StaticMeshes/smithy-front-sign.smithy-front-sign"),
		FVector(-986.78, -223.8, 520.0), FVector::OneVector, true},
	// The carved hammer over the smith's door. Its plaster runs on over the walls beside it, so no seam shows.
	{0x01002F25, TEXT("surface_0x08000876"), TEXT("surface_0x08000875"),
		TEXT("/Game/Mattekar/Rendition/WorldArt/SmithySigns/smithy-door-hammer/StaticMeshes/smithy-door-hammer.smithy-door-hammer"),
		FVector(173.58, 864.3, 520.0), FVector::OneVector},
};

UAcBuildingPictureComponent::UAcBuildingPictureComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickInterval = 0.1f;
}

void UAcBuildingPictureComponent::Attach(UMeshComponent& Source, uint32 ModelId)
{
	AActor* Owner = Source.GetOwner();
	for (const FAcBuildingPicture& Row : BuildingPictures)
	{
		if (Row.ModelId != ModelId || !Owner || Source.GetMaterialIndex(Row.PictureSlot) == INDEX_NONE)
		{
			continue;
		}
		UAcBuildingPictureComponent* Pending = NewObject<UAcBuildingPictureComponent>(Owner);
		Pending->Building = &Source;
		Pending->Picture = &Row;
		Pending->Load.Request({FSoftObjectPath(Row.Model)});
		Owner->AddInstanceComponent(Pending);
		Pending->RegisterComponent();
	}
}

bool UAcBuildingPictureComponent::Hang()
{
	const int32 PictureSlot = Building->GetMaterialIndex(Picture->PictureSlot);
	const int32 WallSlot = Building->GetMaterialIndex(Picture->WallSlot);
	UStaticMesh* Model = Cast<UStaticMesh>(FSoftObjectPath(Picture->Model).ResolveObject());
	if (PictureSlot == INDEX_NONE || WallSlot == INDEX_NONE || !Model)
	{
		return false;
	}
	UMaterialInterface* Wall = UAcEffectsDomain::ResolveStableMaterial(this, Building->GetMaterial(WallSlot));
	const UWorld* World = GetWorld();
	const UAcBridgeSubsystem* Bridge = World ? World->GetSubsystem<UAcBridgeSubsystem>() : nullptr;
	const UAcWorldStreamer* Streamer = Bridge ? Bridge->GetDomain<UAcWorldStreamer>() : nullptr;
	if (UMaterialInterface* Unwrapped = Streamer ? Streamer->GetSurfaceWeatherSource(Wall) : nullptr)
	{
		Wall = Unwrapped; // the presentation owner wraps the picture's slot in its own weather
	}
	if (!Wall)
	{
		return false;
	}
	UStaticMeshComponent* Visual = UAcHoltburgPresentationComponent::AddMesh(*Building, *Building, Model,
		EAcPresentationLighting::RetainSource, NAME_None,
		FTransform(FQuat::Identity, Picture->Location, Picture->Scale));
	if (!Visual)
	{
		return false;
	}
	if (Picture->bShedsSnow)
	{
		Visual->ComponentTags.Add(UAcWinterRoofSnow::ShedsSnowTag);
	}
	AcWallArtAmbient::Select(*Visual, Picture->ModelId);
	AcUtil::OptOutOfCameraCollision(*Visual);
	UAcHoltburgPresentationComponent::AddSurface(*Building, PictureSlot, Wall);
	return true;
}

void UAcBuildingPictureComponent::TickComponent(float DeltaTime, ELevelTick TickType,
	FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (!Load.IsComplete())
	{
		return;
	}
	if (IsValid(Building) && !Hang())
	{
		UE_LOG(LogAcBridge, Warning, TEXT("Cannot hang %s on 0x%08X, keeping the painted wall"),
			Picture->Model, Picture->ModelId);
	}
	DestroyComponent();
}

void UAcBuildingPictureComponent::OnComponentDestroyed(bool bDestroyingHierarchy)
{
	Load.Reset();
	Super::OnComponentDestroyed(bDestroyingHierarchy);
}
