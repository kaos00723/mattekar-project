#include "AcFittedSigns.h"
#include "AcHoltburgPresentationComponent.h"
#include "AcRemasterSourceMaterials.h"
#include "AcWallArtAmbient.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Math/Color.h"
#include "Util/AcMeshCollision.h"

namespace AcFittedSigns
{
const FSoftObjectPath Marker(TEXT("/Game/Mattekar/Rendition/WorldArt/Signs/Sho/SM_Marker.SM_Marker"));
static const FSoftObjectPath Projecting(TEXT("/Game/Mattekar/Rendition/WorldArt/Signs/Aluvian/SM_Projecting.SM_Projecting"));
const FSoftObjectPath Arch(TEXT("/Game/Mattekar/Rendition/WorldArt/Signs/Gharundim/SM_Arch.SM_Arch"));
static const FSoftObjectPath Bracket(TEXT("/Game/Mattekar/Rendition/WorldArt/Signs/Gharundim/SM_Bracket.SM_Bracket"));
const FSoftObjectPath Mask(TEXT("/Game/Mattekar/Rendition/Holtburg/Grocer/M_Hidden.M_Hidden"));

static const FSoftObjectPath Scroll(TEXT("/Game/Mattekar/Rendition/WorldArt/Signs/Sho/SM_Scroll.SM_Scroll"));
static constexpr uint32 Trader = 0x05001767;
static constexpr uint32 GoldenBird = 0x05002A99;
static constexpr uint32 Crane = 0x050013EC;

uint32 DefaultFace(uint32 Setup)
{
	switch (Setup)
	{
	case 0x020005C5: return Trader;
	case 0x02000489: return GoldenBird;
	case 0x0200048A: return Crane;
	default: return 0;
	}
}

const FSoftObjectPath* ShopModel(uint32 Texture)
{
	if (Texture == Trader || (Texture >= 0x050017D4 && Texture <= 0x050017DD))
	{
		return &Bracket;
	}
	if (Texture >= 0x050013E9 && Texture <= 0x050013F1)
	{
		return &Scroll;
	}
	return Texture == GoldenBird ? &Projecting : nullptr;
}

FSoftObjectPath ShopRelief(uint32 Texture)
{
	if (ShopModel(Texture) != &Bracket)
	{
		return FSoftObjectPath();
	}
	return FSoftObjectPath(FString::Printf(
		TEXT("/Game/Mattekar/Rendition/WorldArt/Signs/Gharundim/T_%08X_Relief.T_%08X_Relief"), Texture, Texture));
}

bool Mount(UMeshComponent& Source, FName Socket, const FSoftObjectPath& Model, UTexture& Painting,
	uint32 BannerSetup, UTexture* Relief)
{
	UStaticMesh* Mesh = Cast<UStaticMesh>(Model.ResolveObject());
	UMaterialInterface* Hidden = Cast<UMaterialInterface>(Mask.ResolveObject());
	const int32 Face = Mesh ? Mesh->GetMaterialIndex(TEXT("Plaque")) : INDEX_NONE;
	UMaterialInterface* Master = Face != INDEX_NONE ? Mesh->GetMaterial(Face) : nullptr;
	UTexture* DefaultPainting = nullptr;
	if (!Hidden || !Master || !Master->GetTextureParameterValue(FMaterialParameterInfo(TEXT("Painting")), DefaultPainting))
	{
		return false;
	}
	// Actor-owned so the mirror wraps the painting in the same weather as the metal.
	UMaterialInstanceDynamic* Paint = UMaterialInstanceDynamic::Create(Master, Source.GetOwner());
	Paint->SetTextureParameterValue(TEXT("Painting"), &Painting);
	if (Relief)
	{
		Paint->SetTextureParameterValue(TEXT("Relief"), Relief);
	}
	// Flanking stone sampled clear of the ink, in setup order from Baishi through Yanshi.
	static constexpr FColor Stone[] = {
		{140, 148, 107}, {98, 103, 49}, {62, 93, 82}, {102, 83, 57}, {99, 105, 66},
		{104, 117, 86}, {119, 129, 86}, {66, 93, 74}, {86, 95, 58}
	};
	const uint32 MarkerIndex = BannerSetup - 0x020006D7;
	if (MarkerIndex < UE_ARRAY_COUNT(Stone))
	{
		Paint->SetVectorParameterValue(TEXT("Stone"), FLinearColor::FromSRGBColor(Stone[MarkerIndex]));
	}
	UStaticMeshComponent* Visual = UAcHoltburgPresentationComponent::AddMesh(
		Source, Source, Mesh, EAcPresentationLighting::RetainSource, Socket);
	if (!Visual)
	{
		return false;
	}
	Visual->SetMaterial(Face, Paint);
	// The round shop sign is one Setup for every shop. A banner names its own.
	AcWallArtAmbient::Select(*Visual, Model == Bracket ? 0x020005C5u : BannerSetup);
	AcUtil::OptOutOfCameraCollision(*Visual);
	AcRemasterSourceMaterials::Visit(Source, [&Source, Hidden](int32 Slot)
	{
		UAcHoltburgPresentationComponent::AddSurface(Source, Slot, Hidden);
	});
	return true;
}
}
