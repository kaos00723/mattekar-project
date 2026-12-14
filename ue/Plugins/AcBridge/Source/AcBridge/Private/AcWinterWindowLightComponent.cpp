#include "AcWinterWindowLightComponent.h"

#include "AcLightingController.h"
#include "AcWorldStreamerTypes.h"
#include "Util/AcWinterWindows.h"

#include "Components/PrimitiveComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Math/RotationMatrix.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/IConsoleManager.h"

static TAutoConsoleVariable<float> CVarWindowLightIntensity(
	TEXT("ac.Seasons.WindowLightIntensity"), 1100.0f,
	TEXT("Unitless intensity of a winter room lamp at full weight, before the room's share and the glow exposure ")
	TEXT("compensation (#7916). 0 = off."),
	ECVF_Default);

// The window lamps of every world, compacted as they are applied. Few hundred at most: one per built room.
static TArray<TWeakObjectPtr<UAcWinterWindowLightComponent>> GWindowLights;

// A lamp's warm colour: candle and hearth light through a window, about 2300 K.
static const FLinearColor WindowLampColor(1.0f, 0.43f, 0.14f);

UAcWinterWindowLightComponent::UAcWinterWindowLightComponent()
{
	SetMobility(EComponentMobility::Movable);
	bAffectsWorld = true;
	CastShadows = false;
	bAffectTranslucentLighting = false;
	bUseInverseSquaredFalloff = false;
	LightFalloffExponent = 2.0f;
	IntensityUnits = ELightUnits::Unitless;
	Intensity = 0.0f;
	LightColor = WindowLampColor.ToFColor(true);
	// Leave the landscape on its normal channel.
	LightingChannels.bChannel0 = false;
	LightingChannels.bChannel1 = false;
	LightingChannels.bChannel2 = true;
	SetVisibleFlag(false);
}

void UAcWinterWindowLightComponent::AttachCell(uint32 FullCellId, const FAcEnvCell& Cell, AActor& Shell)
{
	bool bOutside = false;
	if (!Cell.TryGetSeenOutside(bOutside) || !bOutside || !Cell.Portals.ContainsByPredicate(
		[](const FAcEnvCellPortal& Opening) { return Opening.OtherCell == 0xFFFF && Opening.bHasBounds &&
			Opening.Max.Z - Opening.Min.Z > 0.5; }))
	{
		return;
	}
	const float Share = AcWinterWindows::RoomShare(FullCellId);
	if (Share <= 0.0f)
	{
		return;
	}
	const FBox Bounds = Shell.GetComponentsBoundingBox(false, false);
	if (!Bounds.IsValid)
	{
		return;
	}
	TArray<FTransform> Openings;
	for (const FAcEnvCellPortal& Opening : Cell.Portals)
	{
		if (Opening.OtherCell != 0xFFFF || !Opening.bHasBounds)
		{
			continue;
		}
		const FVector Size = Opening.Max - Opening.Min;
		if (AcWinterWindows::IsWindow(Size))
		{
			// Same cell-local frame as the shell. The engine plane is one metre square in XY.
			const FVector Middle = (Opening.Min + Opening.Max) * 0.5;
			const FVector Across = Size.X > Size.Y ? FVector::ForwardVector : FVector::RightVector;
			Openings.Emplace(FRotationMatrix::MakeFromXY(Across, FVector::UpVector).ToQuat(),
				FVector(Middle.X, -Middle.Y, Middle.Z) * 100.0, FVector(FMath::Max(Size.X, Size.Y), Size.Z, 1.0));
		}
	}
	if (Openings.IsEmpty() && !AcWinterWindows::IsRoom(Shell.CalculateComponentsBoundingBoxInLocalSpace(true).GetSize()))
	{
		return;
	}
	UAcWinterWindowLightComponent* Lamp = NewObject<UAcWinterWindowLightComponent>(&Shell);
	Lamp->Openings = MoveTemp(Openings);
	Lamp->RoomShare = Share;
	const FVector Extent = Bounds.GetExtent();
	FVector Position = Bounds.GetCenter() - FVector(0.0, 0.0, Extent.Z * 0.2);
	if (!Lamp->Openings.IsEmpty())
	{
		// Let a little light fall across the sill and the snow below it. Anchor it just
		// outside the glass and keep the radius short so it cannot light the whole street.
		const FTransform Pane = Lamp->Openings[0] * Shell.GetActorTransform();
		FVector Normal = Pane.GetUnitAxis(EAxis::Z);
		if (FVector::DotProduct(Normal, Pane.GetLocation() - Bounds.GetCenter()) < 0.0)
		{
			Normal *= -1.0;
		}
		Position = Pane.GetLocation() + Normal * 48.0;
		Lamp->LightingChannels.bChannel0 = true;
		Lamp->LightingChannels.bChannel2 = false;
		Lamp->AttenuationRadius = 320.0f;
		Lamp->RoomShare *= 0.44f;
	}
	else
	{
		Lamp->AttenuationRadius = FMath::Clamp(static_cast<float>(Extent.GetMax()) * 1.7f, 300.0f, 1400.0f);
	}
	Lamp->SetupAttachment(Shell.GetRootComponent());
	Lamp->SetWorldLocation(Position);
	Lamp->RegisterComponent();
}

int32 UAcWinterWindowLightComponent::ApplyWeight(const UWorld& World, float Weight, UMaterialInterface* Glass)
{
	int32 Lit = 0;
	for (int32 Index = GWindowLights.Num() - 1; Index >= 0; --Index)
	{
		UAcWinterWindowLightComponent* Lamp = GWindowLights[Index].Get();
		if (!Lamp)
		{
			GWindowLights.RemoveAtSwap(Index);
			continue;
		}
		if (Lamp->GetWorld() != &World)
		{
			continue;
		}
		Lamp->ApplyWeight(Weight, Glass);
		Lit += Weight > 0.0f ? 1 : 0;
	}
	return Lit;
}

int32 UAcWinterWindowLightComponent::CountInWorld(const UWorld& World)
{
	int32 Count = 0;
	for (const TWeakObjectPtr<UAcWinterWindowLightComponent>& Weak : GWindowLights)
	{
		if (const UAcWinterWindowLightComponent* Lamp = Weak.Get(); Lamp && Lamp->GetWorld() == &World)
		{
			++Count;
		}
	}
	return Count;
}

void UAcWinterWindowLightComponent::OnRegister()
{
	Super::OnRegister();
	GWindowLights.AddUnique(this);
}

void UAcWinterWindowLightComponent::OnUnregister()
{
	SetLit(false, nullptr);
	SetVisibleFlag(false);
	GWindowLights.RemoveSingleSwap(this);
	Super::OnUnregister();
}

void UAcWinterWindowLightComponent::SetLit(bool bLit, UMaterialInterface* Glass)
{
	if (!bLit)
	{
		for (const TWeakObjectPtr<UPrimitiveComponent>& Weak : Receivers)
		{
			if (UPrimitiveComponent* Part = Weak.Get())
			{
				Part->SetLightingChannels(Part->LightingChannels.bChannel0, Part->LightingChannels.bChannel1, false);
			}
		}
		Receivers.Reset();
		for (const TWeakObjectPtr<UStaticMeshComponent>& Weak : Windows)
		{
			if (UStaticMeshComponent* Window = Weak.Get())
			{
				Window->DestroyComponent();
			}
		}
		Windows.Reset();
		return;
	}
	AActor* Shell = GetOwner();
	if (Openings.IsEmpty())
	{
		Shell->ForEachComponent<UMeshComponent>(false, [this](UMeshComponent* Part)
		{
			if (!Part->LightingChannels.bChannel2)
			{
				Receivers.Add(Part);
				Part->SetLightingChannels(Part->LightingChannels.bChannel0, Part->LightingChannels.bChannel1, true);
			}
		});
		return;
	}
	if (!Glass)
	{
		return;
	}
	UStaticMesh* Plane = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
	if (!Plane)
	{
		return;
	}
	USceneComponent* ShellRoot = Shell->GetRootComponent();
	for (const FTransform& Opening : Openings)
	{
		UStaticMeshComponent* Window = NewObject<UStaticMeshComponent>(Shell);
		Window->SetupAttachment(ShellRoot);
		if (ShellRoot)
		{
			Window->SetMobility(ShellRoot->Mobility);
		}
		Window->SetRelativeTransform(Opening);
		Window->SetStaticMesh(Plane);
		Window->SetMaterial(0, Glass);
		Window->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Window->SetCanEverAffectNavigation(false);
		Window->SetCastShadow(false);
		Window->SetAffectDistanceFieldLighting(false);
		Window->SetAffectDynamicIndirectLighting(false);
		Window->bVisibleInRayTracing = false;
		Window->RegisterComponent();
		Windows.Add(Window);
	}
}

void UAcWinterWindowLightComponent::ApplyWeight(float Weight, UMaterialInterface* Glass)
{
	// The exposure ramps through the dusk, so the compensated intensity moves with it; skip changes under a percent.
	const float Target = Weight > 0.0f
		? FMath::Max(CVarWindowLightIntensity.GetValueOnGameThread(), 0.0f) * RoomShare * Weight *
			UAcLightingController::GetGlowExposureCompensation()
		: 0.0f;
	if (IsVisible() != (Weight > 0.0f))
	{
		SetLit(Weight > 0.0f, Glass);
		SetVisibility(Weight > 0.0f);
	}
	if (Target == Intensity || (Target > 0.0f && FMath::Abs(Target - Intensity) <= 0.01f * Intensity))
	{
		return;
	}
	SetIntensity(Target);
}
