#include "AcTownBannerFrameLoadComponent.h"
#include "AcHoltburgPresentationComponent.h"
#include "AcBridgeLog.h"
#include "AcBridgeSubsystem.h"
#include "AcTownBanners.h"
#include "AcWorldStreamer.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Util/AcMeshCollision.h"

static const FName FrameBoundTag(TEXT("AluvianTownBannerFrame"));
static const FName MastSlot(TEXT("surface_0x080001C8"));
static const FName RailsSlot(TEXT("surface_0x080001C9"));
static const FSoftObjectPath FieldFramePath(TEXT("/Game/Mattekar/Rendition/WorldArt/Signs/AluvianFrame/SM_FieldFrame.SM_FieldFrame"));
static const FSoftObjectPath ClothPath(TEXT("/Game/Mattekar/Rendition/WorldArt/Signs/AluvianFrame/SM_TownCloth.SM_TownCloth"));
static const FSoftObjectPath FoundingPaintingPath(TEXT("/Game/Mattekar/Rendition/Holtburg/Fixtures/T_FoundingBanner.T_FoundingBanner"));
static const FSoftObjectPath FrameMaskPath(TEXT("/Game/Mattekar/Rendition/Holtburg/Grocer/M_Hidden.M_Hidden"));

UAcTownBannerFrameLoadComponent::UAcTownBannerFrameLoadComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickInterval = .25f;
}

// The slot that carries the banner's own art, and the painting that replaces it.
static int32 FindClothSlot(const UMeshComponent& Source, uint32 SetupId, FSoftObjectPath& OutPainting)
{
	if (SetupId == AcTownBanners::HoltburgSetupId)
	{
		OutPainting = FoundingPaintingPath;
		return Source.GetMaterialIndex(TEXT("surface_0x08000D13"));
	}
	return AcTownBanners::FindBannerSlot(Source, OutPainting);
}

bool UAcTownBannerFrameLoadComponent::Attach(UMeshComponent& Source, uint32 SetupId)
{
	AActor* Actor = Source.GetOwner();
	FSoftObjectPath Painting;
	if (!Actor || SetupId < 0x020006EA || SetupId > AcTownBanners::LastSetupId ||
		Source.GetMaterialIndex(MastSlot) == INDEX_NONE || Source.GetMaterialIndex(RailsSlot) == INDEX_NONE ||
		FindClothSlot(Source, SetupId, Painting) == INDEX_NONE)
	{
		return false;
	}
	if (Source.ComponentHasTag(FrameBoundTag) || Actor->FindComponentByClass<UAcTownBannerFrameLoadComponent>())
	{
		return true;
	}
	UAcTownBannerFrameLoadComponent* Component = NewObject<UAcTownBannerFrameLoadComponent>(Actor);
	Component->Source = &Source;
	Component->SetupId = SetupId;
	Component->Load.Request({FieldFramePath, FrameMaskPath, ClothPath, Painting});
	Actor->AddInstanceComponent(Component);
	Component->RegisterComponent();
	return true;
}

// The painted cloth between the two rails, moved by the wind.
static bool AddCloth(UMeshComponent& Source, UStaticMesh& Cloth, UTexture& Painting, bool bFounding)
{
	UMaterialInstanceDynamic* Paint = UMaterialInstanceDynamic::Create(Cloth.GetMaterial(0), Source.GetOwner());
	UStaticMeshComponent* Sheets = Paint ? UAcHoltburgPresentationComponent::AddMesh(
		Source, Source, &Cloth, EAcPresentationLighting::RetainSource) : nullptr;
	if (!Sheets)
	{
		return false;
	}
	Paint->SetTextureParameterValue(TEXT("Painting"), &Painting);
	Paint->SetScalarParameterValue(TEXT("Founding"), bFounding ? 1.0f : 0.0f);
	Sheets->SetMaterial(0, Paint);
	if (bFounding)
	{
		// Holtburg's cloth takes the whole sky as a native surface does; the other towns' take the frame's share.
		Sheets->SetLightingChannels(Source.LightingChannels.bChannel0, Source.LightingChannels.bChannel1,
			Source.LightingChannels.bChannel2);
	}
	AcUtil::OptOutOfCameraCollision(*Sheets);
	const UWorld* World = Source.GetWorld();
	UAcBridgeSubsystem* Bridge = World ? World->GetSubsystem<UAcBridgeSubsystem>() : nullptr;
	if (UAcWorldStreamer* Weather = Bridge ? Bridge->GetDomain<UAcWorldStreamer>() : nullptr)
	{
		UStaticMeshComponent* Part = Sheets;
		Weather->BindPlacedPartsWeather(Source, MakeArrayView(&Part, 1), TEXT("TownBannerCloth"));
	}
	return true;
}

void UAcTownBannerFrameLoadComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (!Load.IsComplete())
	{
		return;
	}
	// The cloth takes the weather of the banner's first slot, so it waits for the mirror to wrap it.
	WaitedSeconds += DeltaTime;
	if (IsValid(Source) && AcTownBanners::AwaitsWeather(*Source, Source->GetMaterial(0), WaitedSeconds))
	{
		return;
	}
	FSoftObjectPath PaintingPath;
	const int32 Art = IsValid(Source) ? FindClothSlot(*Source, SetupId, PaintingPath) : INDEX_NONE;
	const int32 Mast = IsValid(Source) ? Source->GetMaterialIndex(MastSlot) : INDEX_NONE;
	const int32 Rails = IsValid(Source) ? Source->GetMaterialIndex(RailsSlot) : INDEX_NONE;
	UStaticMesh* Frame = Cast<UStaticMesh>(FieldFramePath.ResolveObject());
	UStaticMesh* Cloth = Cast<UStaticMesh>(ClothPath.ResolveObject());
	UMaterialInterface* Mask = Cast<UMaterialInterface>(FrameMaskPath.ResolveObject());
	UTexture* Painting = Cast<UTexture>(PaintingPath.ResolveObject());
	if (Art != INDEX_NONE && Mast != INDEX_NONE && Rails != INDEX_NONE)
	{
		if (!Frame || !Cloth || !Mask || !Painting)
		{
			UE_LOG(LogAcObjectMirror, Warning, TEXT("Town banner 0x%08X on %s: %s did not load; keeping the retail banner"),
				SetupId, *GetNameSafe(GetOwner()), !Painting ? *PaintingPath.ToString() : TEXT("its frame"));
		}
		else if (AddCloth(*Source, *Cloth, *Painting, SetupId == AcTownBanners::HoltburgSetupId))
		{
			if (UStaticMeshComponent* Timber = UAcHoltburgPresentationComponent::AddMesh(
				*Source, *Source, Frame, EAcPresentationLighting::RetainSource))
			{
				AcUtil::OptOutOfCameraCollision(*Timber);
			}
			for (const int32 Slot : {Art, Mast, Rails})
			{
				UAcHoltburgPresentationComponent::AddSurface(*Source, Slot, Mask);
			}
			Source->ComponentTags.Add(FrameBoundTag);
		}
	}
	Load.Reset();
	DestroyComponent();
}
