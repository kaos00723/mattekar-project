#include "AcWeatherCanopies.h"

#include "AcFoliageCanopy.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/OverlapResult.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"

void FAcWeatherCanopies::Gather(const UWorld& World, const FBox& InRegion, const FCollisionQueryParams& Params)
{
	Instances.Reset();
	Region = InRegion;
	if (!Region.IsValid)
	{
		return;
	}
	// A tree whose leaves reach over the region stands within its reach of it.
	const FBox Search = Region.ExpandBy(FVector(MaxCanopyReachCm, MaxCanopyReachCm, 0.0));
	TArray<FOverlapResult> Overlaps;
	World.OverlapMultiByChannel(Overlaps, Search.GetCenter(), FQuat::Identity, ECC_GameTraceChannel1, // WeatherBlocker
		FCollisionShape::MakeBox(Search.GetExtent()), Params);
	TSet<TPair<const UPrimitiveComponent*, int32>> Seen;
	for (const FOverlapResult& Overlap : Overlaps)
	{
		const UStaticMeshComponent* Mesh = Cast<UStaticMeshComponent>(Overlap.GetComponent());
		UStaticMesh* StaticMesh = Mesh ? Mesh->GetStaticMesh() : nullptr;
		const UAcFoliageCanopy* Canopy = StaticMesh ? StaticMesh->GetAssetUserData<UAcFoliageCanopy>() : nullptr;
		if (!Canopy || Canopy->IsEmpty())
		{
			continue;
		}
		const UInstancedStaticMeshComponent* Instanced = Cast<UInstancedStaticMeshComponent>(Mesh);
		const int32 Item = Instanced ? Overlap.ItemIndex : INDEX_NONE;
		bool bAlreadySeen = false;
		Seen.Add(TPair<const UPrimitiveComponent*, int32>(Mesh, Item), &bAlreadySeen);
		if (bAlreadySeen)
		{
			continue;
		}
		FInstance Instance;
		if (Instanced)
		{
			if (!Instanced->GetInstanceTransform(Item, Instance.Transform, true))
			{
				continue;
			}
		}
		else
		{
			Instance.Transform = Mesh->GetComponentTransform();
		}
		Instance.WorldBounds = Canopy->GetBounds().TransformBy(Instance.Transform);
		if (!Instance.WorldBounds.Intersect(Region))
		{
			continue;
		}
		Instance.Canopy = Canopy;
		Instances.Add(MoveTemp(Instance));
	}
}

bool FAcWeatherCanopies::Intersect(const FVector& Start, const FVector& End, double& OutFraction) const
{
	bool bHit = false;
	double Nearest = 1.0;
	const FVector Delta = End - Start;
	for (const FInstance& Instance : Instances)
	{
		const UAcFoliageCanopy* Canopy = Instance.Canopy.Get();
		if (!Canopy || !FMath::LineBoxIntersection(Instance.WorldBounds, Start, End, Delta))
		{
			continue;
		}
		// The placement is affine, so a fraction along the mesh-space segment is the same along the world one.
		double Fraction = 1.0;
		if (Canopy->IntersectSegment(Instance.Transform.InverseTransformPosition(Start),
			Instance.Transform.InverseTransformPosition(End), Fraction) && Fraction <= Nearest)
		{
			Nearest = Fraction;
			bHit = true;
		}
	}
	if (bHit)
	{
		OutFraction = Nearest;
	}
	return bHit;
}
