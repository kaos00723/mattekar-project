#include "AcAuthoredPropComponent.h"

#include "AcAuthoredPropPolicy.h"
#include "AcBridgeLog.h"
#include "AcChandelierChain.h"
#include "AcDungeonAmbientChannels.h"
#include "AcSetupLightService.h"
#include "AcTownDecorationAssets.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Util/AcHangingSway.h"
#include "Util/AcMeshCollision.h"

// PropParts(Chandelier): the seven parts that hang, then the ceiling plate's three.
static constexpr int32 AcChandelierPlateFirstPart = 7;
// The drop chain's repeat unit (art-lab build_drop_scene.py): two links that hang from the ceiling eye.
static const TCHAR* AcChandelierLinkPath = TEXT("/Game/Mattekar/Rendition/Holtburg/Fixtures/Props/SM_hex_chandelier_link_chain");

void UAcAuthoredPropComponent::SetChainSections(const UMeshComponent& Source, int32 Sections)
{
	TInlineComponentArray<UAcAuthoredPropComponent*> Props(Source.GetOwner());
	for (UAcAuthoredPropComponent* Prop : Props)
	{
		if (Prop->Source != &Source || AcAuthoredProp::Role(Prop->Identity) != AcAuthoredProp::ERole::Chandelier) { continue; }
		Prop->ChainSections = FMath::Max(Sections, 0);
		if (!Prop->Parts.IsEmpty()) { Prop->PlaceChandelierChain(); }
	}
}

void UAcAuthoredPropComponent::PlaceChandelierChain()
{
	if (Parts.Num() <= AcChandelierPlateFirstPart || !IsValid(Source)) { return; }
	const FTransform Mount = PartMount();
	// The plate rises a section's length for every section hung under it, so the top section hangs from it as
	// the first hangs from the ceiling eye.
	const FTransform Raised(FVector(0.0, 0.0, ChainSections * AcChandelierChain::SectionCm));
	for (int32 Index = AcChandelierPlateFirstPart; Index < Parts.Num(); ++Index)
	{
		Parts[Index]->SetRelativeTransform(Raised * Mount);
	}
	if (ChainSections == 0)
	{
		if (DropChain)
		{
			DropChain->DestroyComponent();
			DropChain = nullptr;
		}
		return;
	}
	if (!DropChain)
	{
		UStaticMesh* Link = AcTownDecorationAssets::Resolve<UStaticMesh>(AcChandelierLinkPath);
		if (!Link)
		{
			UE_LOG(LogAcBridge, Warning, TEXT("Chandelier %s: no drop chain mesh %s"), *Source->GetPathName(), AcChandelierLinkPath);
			return;
		}
		DropChain = NewObject<UInstancedStaticMeshComponent>(GetOwner());
		GetOwner()->AddInstanceComponent(DropChain);
		DropChain->SetupAttachment(Source);
		DropChain->SetMobility(EComponentMobility::Movable);
		DropChain->SetStaticMesh(Link);
		DropChain->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		DropChain->SetCollisionResponseToAllChannels(ECR_Ignore);
		AcUtil::OptOutOfCameraCollision(*DropChain);
		DropChain->SetGenerateOverlapEvents(false);
		DropChain->SetCanEverAffectNavigation(false);
		// A thin light housing, as the chandelier's own parts are (AcAuthoredProp::IsThinLightHousing).
		DropChain->SetAffectDistanceFieldLighting(false);
		DropChain->SetAffectDynamicIndirectLighting(false);
		DropChain->ComponentTags.Add(TEXT("MattekarAuthoredProp"));
		AcDungeonAmbientChannels::SelectProp(*DropChain);
		DropChain->SetVisibility(false);
		DropChain->SetRelativeTransform(Mount);
		DropChain->RegisterComponent();
	}
	DropChain->ClearInstances();
	for (int32 Section = 0; Section < ChainSections; ++Section)
	{
		DropChain->AddInstance(FTransform(FVector(0.0, 0.0, Section * AcChandelierChain::SectionCm)), false);
	}
}

void UAcAuthoredPropComponent::UpdateChandelierSway(bool bEnabled, bool bEffects)
{
	if (AcAuthoredProp::Role(Identity) != AcAuthoredProp::ERole::Chandelier || Parts.Num() <= AcChandelierPlateFirstPart ||
		!IsValid(Source))
	{
		return;
	}
	if (DropChain) { DropChain->SetVisibility(bEnabled && Parts[0]->GetVisibleFlag()); }
	const FTransform Mount = PartMount();
	// Only a dungeon's breeze swings it: a building's room is sheltered, as its plants are, and the weather's wind
	// moving a tavern's chandelier read wrong. Retail's own flames stay where its particle program draws them, so
	// only the kit's flames, which burn on the cups, let it swing (Effects Remastered, its own program). Out of
	// reach it hangs straight.
	const bool bSway = bEnabled && bEffects && FlameCups && FlamePrimitives.IsEmpty() &&
		AcHangingSway::IsInReach(*GetWorld(), Source->GetComponentLocation()) &&
		!UAcSetupLightService::IsOutdoorPlacement(*GetOwner());
	if (!bSway)
	{
		if (bChandelierSwaying)
		{
			for (int32 Index = 0; Index < AcChandelierPlateFirstPart; ++Index) { Parts[Index]->SetRelativeTransform(Mount); }
			if (DropChain) { DropChain->SetRelativeTransform(Mount); }
			bChandelierSwaying = false;
		}
		return;
	}
	const FVector Pivot(0., 0., AcChandelierChain::PivotZCm + ChainSections * AcChandelierChain::SectionCm);
	const FTransform Hang = AcHangingSway::Pose(*GetWorld(), WindCollection, Mount * Source->GetComponentTransform(),
		Pivot, FVector(0., 0., AcChandelierChain::RingZCm));
	for (int32 Index = 0; Index < AcChandelierPlateFirstPart; ++Index) { Parts[Index]->SetRelativeTransform(Hang * Mount); }
	if (DropChain) { DropChain->SetRelativeTransform(Hang * Mount); }
	bChandelierSwaying = true;
}
